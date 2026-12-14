#include "screenshotgallery.h"
#include "packfiles.h"
#include <QBuffer>
#include <QDateTime>
#include <QDesktopServices>
#include <QDirIterator>
#include <QImageReader>
#include <QJsonArray>
#include <QLocale>
#include <QMutex>
#include <QMutexLocker>
#include <QProcess>
#include <QQuickImageProvider>
#include <QScopeGuard>
#include <QSet>
#include <QtConcurrentRun>
#include <algorithm>
#ifndef Q_OS_WIN
#include <fcntl.h>
#include <sys/stat.h>
#endif

namespace {
constexpr qint64 fileLimit=64*1024*1024;
constexpr qint64 catalogLimit=8*1024*1024;
struct Shot {
    QString id, pack, packId, filename, path;
    qint64 bytes=0, written=0;
};
struct Scan { QList<Shot> shots; QString error; };
struct Source { QByteArray bytes; QString mime; };

bool isLocalAbsolute(const QString &path) {
    return QDir::isAbsolutePath(path) && !path.startsWith("//") && !path.startsWith("\\\\");
}
bool sameFile(const QFileInfo &info,const Shot &s) {
    return info.isFile() && !PackFiles::redirected(info) && info.size()==s.bytes &&
        info.lastModified().toMSecsSinceEpoch()==s.written;
}
bool validFileName(const QString &name) {
    if(name.size()>255 || !PackFiles::plain(name) || name.contains('/') || name.contains('\\') || name.contains(':') ||
       name.endsWith(' ') || name.endsWith('.')) return false;
    const auto suffix=QFileInfo(name).suffix().toLower();
    return suffix=="png" || suffix=="jpg" || suffix=="jpeg";
}
bool samePath(QString left,QString right) {
    left=QDir::cleanPath(QDir::fromNativeSeparators(left)); right=QDir::cleanPath(QDir::fromNativeSeparators(right));
#ifdef Q_OS_WIN
    return left.compare(right,Qt::CaseInsensitive)==0;
#else
    return left==right;
#endif
}
QByteArray readPlain(const QString &path,qint64 expected,qint64 limit,qint64 stamp=-1) {
    const QFileInfo target(path);
    if(!isLocalAbsolute(path) || !target.isFile() || PackFiles::redirected(target) ||
       !PackFiles::plainDirectoryTree(target.absolutePath()) || target.size()<=0 || target.size()>limit ||
       (expected>=0 && target.size()!=expected) || (stamp>=0 && target.lastModified().toMSecsSinceEpoch()!=stamp)) return {};
#ifdef Q_OS_WIN
    const auto native=QDir::toNativeSeparators(target.absoluteFilePath());
    const auto longPath=(QStringLiteral("\\\\?\\")+native).toStdWString();
    const HANDLE handle=CreateFileW(longPath.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                                    FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    if(handle==INVALID_HANDLE_VALUE) return {};
    const auto guard=qScopeGuard([&]{CloseHandle(handle);});
    BY_HANDLE_FILE_INFORMATION info{};
    if(!GetFileInformationByHandle(handle,&info) || (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) ||
       info.nNumberOfLinks!=1 || info.nFileSizeHigh || info.nFileSizeLow!=target.size()) return {};
    const quint64 ticks=(quint64(info.ftLastWriteTime.dwHighDateTime)<<32)|info.ftLastWriteTime.dwLowDateTime;
    constexpr quint64 epoch=116444736000000000ULL;
    if(stamp>=0 && (ticks<epoch || qint64((ticks-epoch)/10000)!=stamp)) return {};
    std::wstring name(32768,L'\0');
    const DWORD chars=GetFinalPathNameByHandleW(handle,name.data(),DWORD(name.size()),FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
    if(chars<4 || chars>=name.size()) return {};
    const auto resolved=QString::fromWCharArray(name.data(),chars);
    if(!resolved.startsWith(QStringLiteral("\\\\?\\")) || !samePath(resolved.mid(4),native)) return {};
    QByteArray bytes(target.size(),Qt::Uninitialized);
    DWORD actual=0;
    if(!ReadFile(handle,bytes.data(),DWORD(bytes.size()),&actual,nullptr) || actual!=bytes.size()) return {};
    BY_HANDLE_FILE_INFORMATION after{};
    if(!GetFileInformationByHandle(handle,&after) || after.nFileSizeLow!=info.nFileSizeLow ||
       after.nFileSizeHigh!=info.nFileSizeHigh || CompareFileTime(&after.ftLastWriteTime,&info.ftLastWriteTime)!=0) return {};
#else
    // Open each ancestor through its parent's descriptor; a racing symlink cannot escape the root.
    const auto parts=target.absoluteFilePath().split('/',Qt::SkipEmptyParts);
    int directory=::open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(directory<0 || parts.isEmpty()) { if(directory>=0) ::close(directory); return {}; }
    const auto dirGuard=qScopeGuard([&]{::close(directory);});
    for(qsizetype i=0;i<parts.size()-1;++i) {
        const auto part=QFile::encodeName(parts[i]);
        const int next=::openat(directory,part.constData(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        if(next<0) return {};
        ::close(directory); directory=next;
    }
    const auto name=QFile::encodeName(parts.last());
    const int fd=::openat(directory,name.constData(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
    if(fd<0) return {};
    const auto fileGuard=qScopeGuard([&]{::close(fd);});
    struct stat info{},after{};
    if(::fstat(fd,&info)!=0 || !S_ISREG(info.st_mode) || info.st_nlink!=1 || info.st_size!=target.size()) return {};
#if defined(Q_OS_MACOS)
    const auto time=[](const struct stat &s){ return qint64(s.st_mtimespec.tv_sec)*1000+s.st_mtimespec.tv_nsec/1000000; };
#else
    const auto time=[](const struct stat &s){ return qint64(s.st_mtim.tv_sec)*1000+s.st_mtim.tv_nsec/1000000; };
#endif
    if(stamp>=0 && time(info)!=stamp) return {};
    QFile safe;
    if(!safe.open(fd,QIODevice::ReadOnly,QFileDevice::DontCloseHandle)) return {};
    const auto bytes=safe.read(target.size()+1);
    if(bytes.size()!=target.size() || ::fstat(fd,&after)!=0 || time(info)!=time(after) ||
       info.st_size!=after.st_size || info.st_dev!=after.st_dev || info.st_ino!=after.st_ino) return {};
#endif
    const QFileInfo current(path);
    if(PackFiles::redirected(current) || !PackFiles::plainDirectoryTree(current.absolutePath()) ||
       current.size()!=target.size() || current.lastModified()!=target.lastModified()) return {};
    return bytes;
}
QJsonArray owned(const QString &catalog,bool &ok) {
    ok=false;
    const QFileInfo info(catalog);
    if(!isLocalAbsolute(catalog) || PackFiles::redirected(info)) return {};
    if(!info.exists()) { ok=true; return {}; } // normal before creating the first pack
    const auto data=readPlain(catalog,-1,catalogLimit);
    const auto top=QJsonDocument::fromJson(data).object();
    const auto rows=top["packs"];
    if(top["version"].toInt(-1)!=1 || !rows.isArray() || rows.toArray().size()>5000) return {};
    ok=true;
    return rows.toArray();
}
QString directory(const QString &catalog,const QString &packId) {
    if(!PackFiles::isCanonicalId(packId)) return {};
    const auto instance=PackFiles::instancePath(QFileInfo(catalog).absolutePath(),packId);
    if(instance.isEmpty()) return {};
    const auto result=QDir(instance).filePath("game/screenshots");
    return PackFiles::plainDirectoryTree(result) ? result : QString{};
}
Scan scan(const QString &catalog) {
    Scan result;
    bool ok=false;
    const auto packs=owned(catalog,ok);
    if(!ok){result.error=QStringLiteral("Не удалось прочитать список сборок для галереи.");return result;}
    int examined=0;
    constexpr int maxExamined=50000, maxShown=5000;
    QSet<QString> visited;
    for(const auto &row:packs) {
        if(examined>=maxExamined) break;
        const auto p=row.toObject();
        const auto pack=p["Name"].toString();
        const auto packId=p["Id"].toString();
        if(pack.isEmpty() || pack.size()>84 || !PackFiles::plain(pack) || visited.contains(packId)) continue;
        visited.insert(packId);
        const auto folder=directory(catalog,packId);
        if(folder.isEmpty()) continue;
        QDirIterator entries(folder,QDir::Files|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System,QDirIterator::NoIteratorFlags);
        while(examined<maxExamined && entries.hasNext()) {
            entries.next(); ++examined;
            const auto info=entries.fileInfo();
            const auto name=info.fileName();
            if(!validFileName(name) || PackFiles::redirected(info) || !info.isFile() || info.size()<=0 || info.size()>fileLimit ||
               !info.lastModified().isValid()) continue;
            const auto written=info.lastModified().toMSecsSinceEpoch();
            const auto identity=packId.toUtf8()+'\0'+name.toUtf8()+'\0'+QByteArray::number(written)+'\0'+QByteArray::number(info.size());
            const auto key=QString::fromLatin1(QCryptographicHash::hash(identity,QCryptographicHash::Sha256).toHex());
            result.shots.append({key,pack,packId,name,info.absoluteFilePath(),info.size(),written});
        }
    }
    std::sort(result.shots.begin(),result.shots.end(),[](const Shot &a,const Shot &b){
        if(a.written!=b.written) return a.written>b.written;
        const int packOrder=a.pack.compare(b.pack,Qt::CaseInsensitive);
        if(packOrder!=0) return packOrder<0;
        const int fileOrder=a.filename.compare(b.filename,Qt::CaseInsensitive);
        return fileOrder ? fileOrder<0 : a.id<b.id;
    });
    if(result.shots.size()>maxShown || examined>=maxExamined) {
        if(result.shots.size()>maxShown) result.shots.resize(maxShown);
        result.error=QStringLiteral("Большая галерея: показана ограниченная подборка снимков.");
    }
    return result;
}
bool isCurrent(const QString &catalog,const Shot &s) {
    bool ok=false;
    const auto rows=owned(catalog,ok);
    if(!ok || !std::any_of(rows.begin(),rows.end(),[&](const QJsonValue &v){return v.toObject()["Id"].toString()==s.packId;})) return false;
    const auto folder=directory(catalog,s.packId);
    return !folder.isEmpty() && validFileName(s.filename) &&
        samePath(QDir(folder).filePath(s.filename),s.path) && sameFile(QFileInfo(s.path),s);
}
QSize inspect(QImageReader &reader,const QString &file,QString &mime) {
    const auto format=reader.format();
    const auto suffix=QFileInfo(file).suffix().toLower();
    if(format=="png" && suffix=="png") mime=QStringLiteral("image/png");
    else if((format=="jpg" || format=="jpeg") && (suffix=="jpg" || suffix=="jpeg")) mime=QStringLiteral("image/jpeg");
    else return {};
    const auto dimensions=reader.size();
    return dimensions.isValid() && qint64(dimensions.width())*dimensions.height()<=80000000 ? dimensions : QSize{};
}
Source source(const QString &catalog,const Shot &s) {
    if(!isCurrent(catalog,s)) return {};
    auto bytes=readPlain(s.path,s.bytes,fileLimit,s.written);
    if(bytes.isEmpty()) return {};
    QBuffer device(&bytes); device.open(QIODevice::ReadOnly);
    QImageReader reader(&device); reader.setDecideFormatFromContent(true);
    QString mime;
    if(!inspect(reader,s.filename,mime).isValid() || !isCurrent(catalog,s)) return {};
    return {std::move(bytes),std::move(mime)};
}
}
struct ScreenshotGallery::Shared {
    mutable QMutex mutex;
    QHash<QString,Shot> rows;
    Shot find(const QString &id) const { const QMutexLocker lock(&mutex); return rows.value(id); }
};
class ScreenshotGallery::ImageProvider final : public QQuickImageProvider {
public:
    explicit ImageProvider(std::shared_ptr<Shared> shared):QQuickImageProvider(Image,ForceAsynchronousImageLoading),shared_(std::move(shared)) {}
    QImage requestImage(const QString &input,QSize *size,const QSize &requestedSize) override {
        const bool full=input.endsWith("/full");
        const auto id=full ? input.chopped(5) : input;
        if(size) *size={};
        const auto shot=shared_->find(id);
        if(shot.path.isEmpty()) return {};
        auto bytes=readPlain(shot.path,shot.bytes,fileLimit,shot.written);
        if(bytes.isEmpty()) return {};
        QBuffer device(&bytes); device.open(QIODevice::ReadOnly);
        QImageReader reader(&device); reader.setDecideFormatFromContent(true);
        QString mime;
        const auto dimensions=inspect(reader,shot.filename,mime);
        if(!dimensions.isValid()) return {};
        const int cap=full ? 1440 : 360;
        const int edge=std::min(cap,requestedSize.isEmpty() ? cap : std::max(requestedSize.width(),requestedSize.height()));
        if(std::max(dimensions.width(),dimensions.height())>edge)
            reader.setScaledSize(dimensions.scaled(edge,edge,Qt::KeepAspectRatio).expandedTo({1,1}));
        auto image=reader.read(); if(size && !image.isNull()) *size=image.size();
        return image;
    }
private:
    std::shared_ptr<Shared> shared_;
};
ScreenshotGallery::ScreenshotGallery(QString trustedCatalog,QObject *parent)
    :QObject(parent),shared_(std::make_shared<Shared>()),catalog_(std::move(trustedCatalog)) {}
QQuickImageProvider *ScreenshotGallery::imageProvider() const { return new ImageProvider(shared_); }

bool ScreenshotGallery::refresh() {
    if(busy() || catalog_.isEmpty()) return false;
    scanning_=true; notice_.clear(); emit changed();
    auto *watcher=new QFutureWatcher<Scan>(this);
    connect(watcher,&QFutureWatcher<Scan>::finished,this,[this,watcher]{
        const auto result=watcher->result();
        watcher->deleteLater();
        QVariantList items;
        QHash<QString,Shot> index;
        for(const auto &s:result.shots) {
            const auto url=QStringLiteral("image://wither-screenshots/")+s.id;
            const auto date=QDateTime::fromMSecsSinceEpoch(s.written);
            items.append(QVariantMap{{"id",s.id},{"packId",s.packId},{"pack",s.pack},{"filename",s.filename},
                {"when",QLocale().toString(date,QLocale::ShortFormat)},
                {"size",QLocale().formattedDataSize(s.bytes,1)},
                {"art",url},{"fullArt",url+"/full"}});
            index.insert(s.id,s);
        }
        { const QMutexLocker lock(&shared_->mutex); shared_->rows=std::move(index); }
        shots_=std::move(items); notice_=result.error; scanning_=false; emit changed();
    });
    watcher->setFuture(QtConcurrent::run([catalog=catalog_]{return scan(catalog);}));
    return true;
}
bool ScreenshotGallery::moveToTrash(const QString &id) {
    if(busy() || preparing_) return false;
    const auto shot=shared_->find(id);
    if(shot.path.isEmpty()) return false;
    trashing_=true; notice_.clear(); emit changed();
    auto *watcher=new QFutureWatcher<bool>(this);
    connect(watcher,&QFutureWatcher<bool>::finished,this,[this,watcher,id]{
        const bool ok=watcher->result();
        watcher->deleteLater();
        trashing_=false;
        if(!ok) {
            notice_=QStringLiteral("Снимок изменился или корзина недоступна. Файл не удалён.");
            emit changed(); return;
        }
        emit trashed(id);
        refresh();
    });
    watcher->setFuture(QtConcurrent::run([catalog=catalog_,shot]{
        if(!isCurrent(catalog,shot) || readPlain(shot.path,shot.bytes,fileLimit,shot.written).isEmpty() ||
           !isCurrent(catalog,shot)) return false;
        return QFile::moveToTrash(shot.path);
    }));
    return true;
}

bool ScreenshotGallery::reveal(const QString &id) {
    if(revealing_) return false;
    const auto shot=shared_->find(id);
    if(shot.path.isEmpty()) return false;
    revealing_=true;
    auto *watcher=new QFutureWatcher<bool>(this);
    connect(watcher,&QFutureWatcher<bool>::finished,this,[this,watcher,shot]{
        const auto allowed=watcher->result();
        revealing_=false;
        watcher->deleteLater();
        bool opened=false;
        if(allowed) {
#ifdef Q_OS_WIN
            wchar_t windows[MAX_PATH];
            const UINT length=GetWindowsDirectoryW(windows,MAX_PATH);
            if(length>0 && length<MAX_PATH) {
                const auto explorer=QDir(QString::fromWCharArray(windows,length)).filePath("explorer.exe");
                opened=QProcess::startDetached(explorer,{QStringLiteral("/select,"),QDir::toNativeSeparators(shot.path)});
            }
#else
            opened=QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(shot.path).absolutePath()));
#endif
        }
        if(!opened){notice_=QStringLiteral("Снимок изменён или папка недоступна. Обновите галерею.");emit changed();}
    });
    watcher->setFuture(QtConcurrent::run([catalog=catalog_,shot]{return isCurrent(catalog,shot);}));
    return true;
}
bool ScreenshotGallery::requestSource(const QString &id) {
    if(preparing_) return false;
    const auto shot=shared_->find(id);
    if(shot.path.isEmpty()) return false;
    preparing_=true; emit changed();
    auto *watcher=new QFutureWatcher<Source>(this);
    connect(watcher,&QFutureWatcher<Source>::finished,this,[this,watcher,shot]{
        const auto result=watcher->result();
        watcher->deleteLater();
        preparing_=false; emit changed();
        if(result.bytes.isEmpty()) emit sourceFailed(shot.id);
        else emit sourceReady(shot.id,shot.filename,result.mime,result.bytes);
    });
    watcher->setFuture(QtConcurrent::run([catalog=catalog_,shot]{return source(catalog,shot);}));
    return true;
}
