#include "packmodjournal_p.h"
#include "worldzip.h"
#include <QDirIterator>
#include <QSet>
#include <QScopeGuard>
#include <cstring>
#include <memory>
#include <vector>
#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#else
#include <sys/stat.h>
#include <fcntl.h>
#if defined(Q_OS_LINUX)
#include <linux/fs.h>
#include <sys/syscall.h>
#elif defined(Q_OS_MACOS)
#include <stdio.h>
#endif
#endif

namespace PackModInstall {
namespace {
constexpr auto prefix = ".withercc-mod-install-";
constexpr auto updatePrefix = ".withercc-mod-backup-";
constexpr auto removalPrefix = ".withercc-mod-removal-";
constexpr qint64 maxLog = 128*1024;
constexpr qint64 maxJar = 512LL << 20;
constexpr auto flags = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;

bool exists(const QString &path) {
    const QFileInfo item(path);
    return item.exists() || PackFiles::redirected(item);
}

QStringList journals(const QString &parent, const QString &pattern) {
    QStringList result;
    QDirIterator entries(parent,{pattern},flags);
    while (entries.hasNext()) {
        const auto info = entries.nextFileInfo();
        if (PackFiles::redirected(info) || exists(info.absoluteFilePath()+"/commit.json"))
            result.append(info.absoluteFilePath());
        if (result.size() > 1) break;
    }
    return result;
}

bool otherOperation(const QString &instance) {
    return exists(instance+"/.withercc-restore.json") ||
           !journals(instance+"/game",".wither-mod-update-*").isEmpty();
}
QStringList pendingJournals(const QString &instance) {
    return journals(instance,QString(prefix)+"*") + journals(instance,QString(updatePrefix)+"*") +
           journals(instance,QString(removalPrefix)+"*");
}

QByteArray checksum(const QJsonObject &obj) {
    return QCryptographicHash::hash(QJsonDocument(obj).toJson(QJsonDocument::Compact),
                                    QCryptographicHash::Sha512).toHex();
}
struct Entry {
    QString name, id;
    QByteArray hash;
    qint64 bytes;
    bool existing;
};
bool parse(const QByteArray &raw, const QString &pack, const QString &stage, QList<Entry> &entries,
           bool *isRestore = nullptr);

#ifdef Q_OS_WIN
HANDLE handle(const QFileDevice &file) {
    return reinterpret_cast<HANDLE>(_get_osfhandle(file.handle()));
}
#endif
}

namespace Journal {
bool lockNow(QLockFile &lock, const QString &path) {
    lock.setStaleLockTime(0);
    return !PackFiles::redirected(QFileInfo(path)) && lock.tryLock(0);
}

bool interrupted(const QString &instance, const QString &ownStage) {
    auto list = pendingJournals(instance);
    list.removeAll(ownStage);
    return !list.isEmpty() || otherOperation(instance) || cleanupPending(instance);
}

bool otherPending(const QString &instance) {
    return !pendingJournals(instance).isEmpty() || otherOperation(instance);
}

bool sync(QFileDevice &file) {
    if (!file.flush()) return false;
#ifdef Q_OS_WIN
    return FlushFileBuffers(handle(file));
#else
    return ::fsync(file.handle()) == 0;
#endif
}

QString identity(const QFile &file, bool includeCreationTime) {
#ifdef Q_OS_WIN
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(handle(file),&info) || info.nNumberOfLinks != 1 ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return {};
    // NTFS can transfer the previous file's creation time on a same-name
    // replacement. Update receipts use volume + file index and SHA-512.
    const auto id = QString("%1-%2-%3").arg(info.dwVolumeSerialNumber).arg(info.nFileIndexHigh).arg(info.nFileIndexLow);
    return includeCreationTime ? id+QString("-%1-%2").arg(info.ftCreationTime.dwHighDateTime)
                                                         .arg(info.ftCreationTime.dwLowDateTime) : id;
#else
    Q_UNUSED(includeCreationTime)
    struct stat s{};
    if (::fstat(file.handle(),&s) || !S_ISREG(s.st_mode)) return {};
    return QString("%1-%2").arg(qulonglong(s.st_dev)).arg(qulonglong(s.st_ino));
#endif
}

// The journal becomes visible only after the staged files and its own bytes
// have reached the filesystem. Never replace a concurrent marker.
bool write(const QString &stage, const QString &pack, const QJsonArray &entries,
           const QMap<QString,QByteArray> &required) {
    QJsonArray previous;
    for (auto it = required.cbegin(); it != required.cend(); ++it)
        previous.append(QJsonObject{{"file",it.key()},{"sha512",QString::fromLatin1(it.value().toHex())}});
    QJsonObject obj{{"format",2},{"pack",pack},{"stage",QFileInfo(stage).fileName()},
                    {"entries",entries},{"required",previous}};
    obj.insert("checksum",QString::fromLatin1(checksum(obj)));
    const auto bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    QList<Entry> checked;
    if (bytes.size() > maxLog || !parse(bytes,pack,stage,checked)) return false;
    return writeMarker(stage,bytes);
}

bool writeMarker(const QString &stage, const QByteArray &bytes, bool cleanupBatch) {
    if (bytes.isEmpty() || bytes.size() > (cleanupBatch ? cleanupLimit : maxLog) ||
        !PackFiles::plainDirectoryTree(stage)) return false;
    const auto path = stage+"/.journal-"+QUuid::createUuid().toString(QUuid::WithoutBraces);
    QFile temp(path);
    if (!temp.open(QIODevice::NewOnly | QIODevice::WriteOnly)) return false;
    const auto cleanup = qScopeGuard([&]{ temp.close(); if (QFileInfo::exists(path)) QFile::remove(path); });
    if (temp.write(bytes) != bytes.size() || !sync(temp)) return false;
    const auto marker = stage+(cleanupBatch ? cleanupName : "/commit.json");
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    if (cleanupBatch) {
        const auto id = removalDirectoryId(stage);
        return !id.isEmpty() && moveRemovalFile(temp,path,marker) && syncCleanupFolder(stage,id);
    }
#endif
    temp.close();
#ifdef Q_OS_WIN
    return MoveFileExW(QDir::toNativeSeparators(path).toStdWString().c_str(),
                       QDir::toNativeSeparators(marker).toStdWString().c_str(),MOVEFILE_WRITE_THROUGH);
#else
    if (!PackFiles::publishNewLocalFile(path,marker)) return false;
    return temp.remove();
#endif
}

bool renameNew(QFile &file, const QString &target, const QString &sourcePath) {
#ifdef Q_OS_WIN
    Q_UNUSED(sourcePath)
    const auto name = QDir::toNativeSeparators(target).toStdWString();
    const DWORD length = DWORD(name.size()*sizeof(wchar_t));
    QByteArray storage(sizeof(FILE_RENAME_INFO)+length,0);
    auto *info = reinterpret_cast<FILE_RENAME_INFO *>(storage.data());
    info->ReplaceIfExists = FALSE;
    info->FileNameLength = length;
    std::memcpy(info->FileName,name.data(),length);
    return SetFileInformationByHandle(handle(file),FileRenameInfo,info,DWORD(storage.size()));
#else
    const auto path = sourcePath.isEmpty() ? file.fileName() : sourcePath;
    const auto source = QFile::encodeName(path);
    struct stat fd{}, entry{};
    if (::fstat(file.handle(),&fd) || ::lstat(source.constData(),&entry) ||
        fd.st_dev != entry.st_dev || fd.st_ino != entry.st_ino) return false;
    if (!exists(target) && !PackFiles::publishNewLocalFile(path,target)) return false;
    struct stat part{};
    return ::lstat(QFile::encodeName(target).constData(),&part) == 0 &&
           fd.st_dev == part.st_dev && fd.st_ino == part.st_ino && ::unlink(source.constData()) == 0;
#endif
}
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
namespace {
int openRemovalDir(const QString &absolute) {
    if (!absolute.startsWith('/') || absolute.startsWith("//") ||
        absolute != QDir::cleanPath(absolute) || !PackFiles::plain(absolute)) return -1;
    constexpr int flags = O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW;
    int fd = ::open("/",flags);
    const auto parts=absolute.split('/',Qt::SkipEmptyParts);
    if(parts.size()>128) { if(fd>=0) ::close(fd); return -1; }
    for (const auto &part:parts) {
        if(fd<0) return -1;
        const auto leaf=QFile::encodeName(part);
        const int next=::openat(fd,leaf.constData(),flags);
        ::close(fd);
        fd=next;
    }
    return fd;
}

QString cleanupDirId(int fd) {
    struct stat s{};
    if (::fstat(fd,&s) != 0 || !S_ISDIR(s.st_mode)) return {};
    return QString("%1-%2").arg(qulonglong(s.st_dev)).arg(qulonglong(s.st_ino));
}

bool sameRemovalFile(const QFile &file,int parent,const QByteArray &leaf) {
    struct stat expected{},named{};
    return file.isOpen() && ::fstat(file.handle(),&expected)==0 &&
        ::fstatat(parent,leaf.constData(),&named,AT_SYMLINK_NOFOLLOW)==0 &&
        S_ISREG(expected.st_mode) && S_ISREG(named.st_mode) && named.st_nlink==1 &&
        expected.st_dev==named.st_dev && expected.st_ino==named.st_ino;
}
}
#endif

QString removalDirectoryId(const QString &path) {
#ifdef Q_OS_WIN
    return directoryId(path);
#elif defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    const int fd=openRemovalDir(path);
    if(fd<0) return {};
    const auto close=qScopeGuard([&]{::close(fd);});
    return cleanupDirId(fd);
#else
    Q_UNUSED(path)
    return {};
#endif
}

bool moveRemovalFile(QFile &file,const QString &source,const QString &target,bool *moved) {
    if(moved) *moved=false;
#ifdef Q_OS_WIN
    const auto ok=renameNew(file,target,source);
    if(moved) *moved=ok;
    return ok;
#elif defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    if(source==target || !QDir::isAbsolutePath(source) || !QDir::isAbsolutePath(target) ||
       source!=QDir::cleanPath(source) || target!=QDir::cleanPath(target)) return false;
    const QFileInfo from(source),to(target);
    if(!WorldZip::safeName(from.fileName()) || !WorldZip::safeName(to.fileName())) return false;
    const int src=openRemovalDir(from.absolutePath());
    if(src<0) return false;
    const auto closeSrc=qScopeGuard([&]{::close(src);});
    const int dst=openRemovalDir(to.absolutePath());
    if(dst<0) return false;
    const auto closeDst=qScopeGuard([&]{::close(dst);});
    const auto a=QFile::encodeName(from.fileName()), b=QFile::encodeName(to.fileName());
    if(!sameRemovalFile(file,src,a)) return false;
#if defined(Q_OS_LINUX)
    if(::syscall(SYS_renameat2,src,a.constData(),dst,b.constData(),RENAME_NOREPLACE)!=0) return false;
#else
    if(::renameatx_np(src,a.constData(),dst,b.constData(),RENAME_EXCL)!=0) return false;
#endif
    if(moved) *moved=true;
    return sameRemovalFile(file,dst,b);
#else
    Q_UNUSED(file) Q_UNUSED(source) Q_UNUSED(target)
    return false;
#endif
}

bool openCleanupFile(QFile &file,const QString &path,bool movable) {
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    Q_UNUSED(movable)
    if (!QDir::isAbsolutePath(path) || path != QDir::cleanPath(path)) return false;
    const QFileInfo info(path);
    if (!WorldZip::safeName(info.fileName())) return false;
    const int parent = openRemovalDir(info.absolutePath());
    if (parent < 0) return false;
    const auto closeParent = qScopeGuard([&]{ ::close(parent); });
    const auto leaf = QFile::encodeName(info.fileName());
    // NONBLOCK also makes a substituted FIFO fail without hanging.
    const int fd = ::openat(parent,leaf.constData(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
    if (fd < 0) return false;
    if (!file.open(fd,QIODevice::ReadOnly,QFileDevice::AutoCloseHandle)) { ::close(fd); return false; }
    return sameRemovalFile(file,parent,leaf);
#else
    return openRegular(file,path,movable);
#endif
}

bool cleanupFileWritable(const QFile &file) {
#ifdef Q_OS_WIN
    BY_HANDLE_FILE_INFORMATION info{};
    return GetFileInformationByHandle(handle(file),&info) && info.nNumberOfLinks == 1 &&
           !(info.dwFileAttributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_REPARSE_POINT));
#elif defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    struct stat s{};
    return file.isOpen() && ::fstat(file.handle(),&s) == 0 &&
           S_ISREG(s.st_mode) && s.st_nlink == 1 && (s.st_mode & S_IWUSR);
#else
    Q_UNUSED(file)
    return false;
#endif
}

bool syncCleanupFolder(const QString &path,const QString &id) {
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    const int fd = openRemovalDir(path);
    if (fd < 0) return false;
    const auto close = qScopeGuard([&]{ ::close(fd); });
    return !id.isEmpty() && cleanupDirId(fd) == id && ::fsync(fd) == 0;
#else
    Q_UNUSED(path) Q_UNUSED(id)
    return true;
#endif
}

bool eraseCleanupFile(QFile &file,const QString &path,const QString &parentId) {
    if (!cleanupFileWritable(file)) return false;
#ifdef Q_OS_WIN
    Q_UNUSED(path) Q_UNUSED(parentId)
    FILE_DISPOSITION_INFO drop{TRUE};
    if (!SetFileInformationByHandle(handle(file),FileDispositionInfo,&drop,sizeof(drop))) return false;
#elif defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    const QFileInfo info(path);
    if (parentId.isEmpty() || !WorldZip::safeName(info.fileName())) return false;
    const int parent = openRemovalDir(info.absolutePath());
    if (parent < 0) return false;
    const auto close = qScopeGuard([&]{ ::close(parent); });
    const auto leaf = QFile::encodeName(info.fileName());
    if (cleanupDirId(parent) != parentId || !sameRemovalFile(file,parent,leaf) ||
        ::unlinkat(parent,leaf.constData(),0) != 0 || ::fsync(parent) != 0) return false;
#else
    Q_UNUSED(path) Q_UNUSED(parentId)
    return false;
#endif
    file.close();
    return true;
}

bool eraseCleanupFolder(const QString &path,const QString &id,const QString &parentId) {
    if (id.isEmpty() || parentId.isEmpty()) return false;
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    const QFileInfo info(path);
    if (!WorldZip::safeName(info.fileName())) return false;
    const int parent = openRemovalDir(info.absolutePath());
    if (parent < 0) return false;
    const auto close = qScopeGuard([&]{ ::close(parent); });
    const auto leaf = QFile::encodeName(info.fileName());
    struct stat named{};
    return cleanupDirId(parent) == parentId &&
        ::fstatat(parent,leaf.constData(),&named,AT_SYMLINK_NOFOLLOW) == 0 && S_ISDIR(named.st_mode) &&
        QString("%1-%2").arg(qulonglong(named.st_dev)).arg(qulonglong(named.st_ino)) == id &&
        ::unlinkat(parent,leaf.constData(),AT_REMOVEDIR) == 0 && ::fsync(parent) == 0;
#else
    return directoryId(path) == id && directoryId(QFileInfo(path).absolutePath()) == parentId && QDir().rmdir(path);
#endif
}

bool discardRemovalMarker(QFile &file,const QString &path) {
    const auto name=QFileInfo(path).fileName();
    if(!file.isOpen() || (name!=QStringLiteral("commit.json") && name!=QStringLiteral("restored.json"))) return false;
#ifdef Q_OS_WIN
    FILE_DISPOSITION_INFO drop{TRUE};
    if(!SetFileInformationByHandle(handle(file),FileDispositionInfo,&drop,sizeof(drop))) return false;
#elif defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    const int parent=openRemovalDir(QFileInfo(path).absolutePath());
    if(parent<0) return false;
    const auto close=qScopeGuard([&]{::close(parent);});
    const auto leaf=QFile::encodeName(name);
    if(!sameRemovalFile(file,parent,leaf) || ::unlinkat(parent,leaf.constData(),0)!=0) return false;
#else
    return false;
#endif
    file.close();
    return true;
}
}

namespace {
bool parse(const QByteArray &raw, const QString &pack, const QString &stage, QList<Entry> &entries,
           bool *isRestore) {
    const auto doc = QJsonDocument::fromJson(raw);
    if (doc.isNull() || (raw != doc.toJson(QJsonDocument::Compact) && raw != doc.toJson(QJsonDocument::Indented)))
        return false;
    QJsonArray pending, required;
    const bool legacy = doc.isArray();
    const bool restoring = doc.object().value("format").toInteger() == 3;
    if (isRestore) *isRestore = restoring;
    if (legacy) {
        pending = doc.array();
    } else {
        auto body = doc.object();
        const auto digest = body.take("checksum").toString();
        if (restoring) {
            const auto directory = Journal::removalDirectoryId(stage);
            if (directory.isEmpty() || body.value("type") != "restore" ||
                body.value("stageId").toString() != directory || !body.value("required").toArray().isEmpty()) return false;
        }
        if (body.size() != (restoring ? 7 : 5) || body.value("format").toInteger() != (restoring ? 3 : 2) ||
            body.value("pack").toString() != pack || body.value("stage").toString() != QFileInfo(stage).fileName() ||
            !body.value("entries").isArray() || !body.value("required").isArray() ||
            digest != QString::fromLatin1(checksum(body))) return false;
        pending = body.value("entries").toArray();
        required = body.value("required").toArray();
    }
    if (pending.isEmpty() || pending.size()+required.size() > (restoring ? 64 : 36)) return false;
    static const QRegularExpression hex(R"(\A[0-9a-f]{128}\z)");
    QSet<QString> names, hashes, ids;
    qint64 total = 0;
    for (int i = 0; i < pending.size()+required.size(); ++i) {
        const bool existing = i >= pending.size();
        const auto obj = (existing ? required.at(i-pending.size()) : pending.at(i)).toObject();
        const auto name = obj.value("file").toString(), digest = obj.value("sha512").toString();
        const auto key = WorldZip::portableKey(name);
        const auto id = obj.value("id").toString();
        const auto size = obj.value("bytes").toInteger(-1);
        if (!WorldZip::safeName(name) || (!key.endsWith(".jar") && !(restoring && key.endsWith(".jar.disabled"))) ||
            names.contains(key) || !hex.match(digest).hasMatch() || hashes.contains(digest)) return false;
        if (legacy || existing) {
            if (obj.size() != 2) return false;
        } else {
            if (obj.size() != 4 || id.isEmpty() || id.size() > 100 || ids.contains(id) ||
                size < 22 || size > maxJar || (total += size) > (1LL<<30)) return false;
            ids.insert(id);
        }
        names.insert(key);
        hashes.insert(digest);
        entries.append({name,id,QByteArray::fromHex(digest.toLatin1()),size,existing});
    }
    return true;
}

}
namespace Journal {
QByteArray restoreRecord(const QString &stage, const QString &pack, const QJsonArray &entries) {
    QJsonObject body{{"format",3},{"type","restore"},{"pack",pack},{"stage",QFileInfo(stage).fileName()},
                     {"stageId",removalDirectoryId(stage)},{"entries",entries},{"required",QJsonArray{}}};
    body.insert("checksum",QString::fromLatin1(checksum(body)));
    const auto raw = QJsonDocument(body).toJson(QJsonDocument::Compact);
    QList<Entry> checked;
    if (raw.size() > maxLog || !parse(raw,pack,stage,checked)) return {};
    return raw;
}

// Keep handles open from validation through rollback. On Windows neither
// replacement nor writes to a checked JAR are allowed in that interval.
bool openRegular(QFile &file, const QString &path, bool movable) {
    const QFileInfo info(path);
    if (!info.isFile() || PackFiles::redirected(info) || !PackFiles::plainDirectoryTree(info.absolutePath()))
        return false;
#ifdef Q_OS_WIN
    // Extend only normalized, local drive paths. Keep the existing scope,
    // reparse-point checks and handle access/sharing rules unchanged.
    const auto absolute = info.absoluteFilePath();
    auto native = QDir::toNativeSeparators(absolute);
    static const QRegularExpression localDrive(QStringLiteral("\\A[A-Za-z]:/"));
    if (native.size() >= MAX_PATH && localDrive.match(absolute).hasMatch() &&
        absolute.indexOf(':',2) < 0 && QDir::cleanPath(absolute) == absolute)
        native.prepend(QStringLiteral("\\\\?\\"));
    HANDLE h = CreateFileW(native.toStdWString().c_str(),
        GENERIC_READ | (movable ? DELETE : 0),FILE_SHARE_READ,nullptr,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    const auto fd = _open_osfhandle(reinterpret_cast<intptr_t>(h),_O_BINARY | _O_RDONLY);
    if (fd < 0) { CloseHandle(h); return false; }
    if (!file.open(fd,QIODevice::ReadOnly,QFileDevice::AutoCloseHandle)) { _close(fd); return false; }
#else
    Q_UNUSED(movable)
    file.setFileName(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
#endif
    return !Journal::identity(file).isEmpty();
}
}
namespace {
using Journal::openRegular;

bool matches(QFile &file, const Entry &entry, const ContentTransfer *task, bool includeCreationTime = true) {
    if (!entry.id.isEmpty() && Journal::identity(file,includeCreationTime) != entry.id) return false;
    const auto size = file.size();
    if (size < 22 || size > maxJar || (entry.bytes >= 0 && size != entry.bytes)) return false;
    QCryptographicHash hash(QCryptographicHash::Sha512);
    for (qint64 left = size; left > 0;) {
        if (task && task->cancelled()) return false;
        const auto bytes = file.read(qMin<qint64>(left,128*1024));
        if (bytes.isEmpty()) return false;
        hash.addData(bytes);
        left -= bytes.size();
    }
    return file.size() == size && hash.result() == entry.hash;
}

struct UpdateEntry { Entry oldFile, newFile; };

bool parseUpdate(const QJsonArray &rows, QList<UpdateEntry> &output) {
    if (rows.isEmpty() || rows.size() > 64) return false;
    static const QRegularExpression hex(R"(\A[0-9a-f]{128}\z)");
    static const QRegularExpression id(R"(\A[a-zA-Z0-9]{8}\z)");
    static const QRegularExpression fileId(R"(\A[0-9-]{3,100}\z)");
    QSet<QString> paths, projects, ids;
    qint64 total = 0;
    for (const auto &row : rows) {
        const auto obj = row.toObject();
        const auto project = obj.value("project").toString();
        const auto from = obj.value("from").toString(), to = obj.value("to").toString();
        if (obj.size() != 11 || !id.match(project).hasMatch() || projects.contains(project) ||
            !id.match(from).hasMatch() || !id.match(to).hasMatch() || from == to) return false;
        projects.insert(project);
        auto read = [&](const QString &field,Entry &file) {
            file.name = obj.value(field).toString();
            file.bytes = obj.value(field+"Bytes").toInteger(-1);
            file.id = obj.value(field+"Id").toString();
            const auto sha = obj.value(field+"Sha512").toString();
            if (!WorldZip::safeName(file.name) || !hex.match(sha).hasMatch() ||
                !fileId.match(file.id).hasMatch() || ids.contains(file.id) ||
                file.bytes < 22 || file.bytes > maxJar) return false;
            file.hash = QByteArray::fromHex(sha.toLatin1());
            ids.insert(file.id);
            return true;
        };
        UpdateEntry change{};
        if (!read("old",change.oldFile) || !read("new",change.newFile) ||
            change.oldFile.hash == change.newFile.hash || (total += change.newFile.bytes) > (1LL<<30)) return false;
        const auto oldKey = WorldZip::portableKey(change.oldFile.name);
        const auto newKey = WorldZip::portableKey(change.newFile.name);
        const auto suffix = oldKey.endsWith(".jar.disabled") ? ".jar.disabled" : ".jar";
        if (!oldKey.endsWith(suffix) || !newKey.endsWith(suffix) ||
          (oldKey == newKey && change.oldFile.name != change.newFile.name) ||
          paths.contains(oldKey) || paths.contains(newKey)) return false;
        paths.insert(oldKey);
        paths.insert(newKey);
        output.append(change);
    }
    return true;
}
}

QByteArray Journal::updateRecord(const QString &stage, const QString &pack, const QJsonArray &entries) {
    QList<UpdateEntry> checked;
    if (!parseUpdate(entries,checked)) return {};
    QJsonObject body{{"format",1},{"type","update"},{"pack",pack},
                     {"stage",QFileInfo(stage).fileName()},{"entries",entries}};
    body.insert("checksum",QString::fromLatin1(checksum(body)));
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

namespace {
bool parseRemoval(const QJsonArray &rows, QList<Entry> &entries) {
    if (rows.isEmpty() || rows.size() > 64) return false;
    static const QRegularExpression hex(R"(\A[0-9a-f]{128}\z)");
    static const QRegularExpression id(R"(\A[a-zA-Z0-9]{8}\z)");
#ifdef Q_OS_WIN
    static const QRegularExpression fileId(R"(\A[0-9]+-[0-9]+-[0-9]+\z)");
#else
    static const QRegularExpression fileId(R"(\A[0-9]+-[0-9]+\z)");
#endif
    QSet<QString> files, projects, versions, ids;
    qint64 total = 0;
    for (const auto &value : rows) {
        const auto row = value.toObject();
        const auto project = row.value("project").toString(), version = row.value("version").toString();
        const auto file = row.value("file").toString(), key = WorldZip::portableKey(file);
        const auto identity = row.value("id").toString(), hash = row.value("sha512").toString();
        const auto size = row.value("bytes").toInteger(-1);
        if (row.size() != 6 || !WorldZip::safeName(file) || (!key.endsWith(".jar") && !key.endsWith(".jar.disabled")) ||
            !id.match(project).hasMatch() || !id.match(version).hasMatch() || !hex.match(hash).hasMatch() ||
            !fileId.match(identity).hasMatch() || identity.size() > 100 || size < 22 || size > maxJar ||
            (total += size) > (1LL<<30) || files.contains(key) || ids.contains(identity) ||
            projects.contains(project) || versions.contains(version)) return false;
        files.insert(key);
        ids.insert(identity);
        projects.insert(project);
        versions.insert(version);
        entries.append({file,identity,QByteArray::fromHex(hash.toLatin1()),size,true});
    }
    return true;
}
}

QByteArray Journal::removalRecord(const QString &stage,const QString &pack,const QJsonArray &entries) {
    static const QRegularExpression folder(R"(\A\.withercc-mod-removal-[a-zA-Z0-9]{6}\z)");
    const auto name = QFileInfo(stage).fileName();
    const auto stageId = removalDirectoryId(stage), originalsId = removalDirectoryId(stage+"/originals");
    QList<Entry> checked;
    if (!folder.match(name).hasMatch() || !PackFiles::isCanonicalId(pack) || stageId.isEmpty() ||
        originalsId.isEmpty() || !parseRemoval(entries,checked)) return {};
    QJsonObject body{{"format",1},{"type","removal"},{"pack",pack},{"stage",name},
                     {"stageId",stageId},{"originalsId",originalsId},{"entries",entries}};
    body.insert("checksum",QString::fromLatin1(checksum(body)));
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

namespace {
// Until commit.json becomes removed.json the entire removal is provisional.
// An interrupted rollback can leave any subset already restored.
Recovery undoRemoval(const QString &instance,const QString &stage,const QString &pack,const ContentTransfer *task) {
    const auto mods = instance+"/game/mods", originals = stage+"/originals";
    QFile receipt;
    if (!openRegular(receipt,stage+"/commit.json",true) || receipt.size() <= 0 || receipt.size() > maxLog)
        return {"journal",stage};
    const auto raw = receipt.read(maxLog+1);
    const auto rows = QJsonDocument::fromJson(raw).object().value("entries").toArray();
    QList<Entry> entries;
    if (raw.size() != receipt.size() || !parseRemoval(rows,entries) ||
        raw != Journal::removalRecord(stage,pack,rows)) return {"journal",stage};
    QSet<QString> allowed{"originals","commit.json"};
    QDirIterator top(stage,flags);
    while (top.hasNext()) {
        const auto info = top.nextFileInfo();
        if (PackFiles::redirected(info) || !allowed.remove(info.fileName())) return {"unexpected",stage,info.fileName()};
    }
    if (!allowed.isEmpty()) return {"journal",stage};
    for (const auto &entry : entries) allowed.insert(entry.name);
    QDirIterator savedFiles(originals,flags);
    while (savedFiles.hasNext()) {
        const auto info = savedFiles.nextFileInfo();
        if (!info.isFile() || PackFiles::redirected(info) || !allowed.remove(info.fileName()))
            return {"unexpected",stage,info.fileName()};
    }
    struct Restore { QFile *file; QString name; };
    std::vector<std::unique_ptr<QFile>> opened;
    QList<Restore> moves;
    for (const auto &entry : entries) {
        if (task && task->cancelled()) return {"cancelled",stage};
        const auto path = mods+"/"+entry.name, backup = originals+"/"+entry.name;
        const bool saved = exists(backup);
        if (saved == exists(path)) return {"ambiguous",stage,entry.name};
        auto &file = opened.emplace_back(std::make_unique<QFile>());
        if (!openRegular(*file,saved ? backup : path,saved) || !matches(*file,entry,task,false))
            return {"mismatch",stage,entry.name};
        if (saved) moves.append({file.get(),entry.name});
    }
    if (task && task->cancelled()) return {"cancelled",stage};
    if (!PackFiles::plainDirectoryTree(mods) || Journal::interrupted(instance,stage) ||
        Journal::removalRecord(stage,pack,rows) != raw) return {"blocked",stage};
    int moved = 0;
    for (auto it = moves.crbegin(); it != moves.crend(); ++it) {
        if (!Journal::moveRemovalFile(*it->file,originals+"/"+it->name,mods+"/"+it->name))
            return {"retry",stage,it->name,moved};
        ++moved;
    }
    if (!Journal::moveRemovalFile(receipt,stage+"/commit.json",stage+"/rolled-back.json"))
        return {"retry",stage,{},moved};
    return {"rolled-back",stage,{},moved};
}

// commit.json denotes a batch that was never accepted. Only the final
// rename to backup.json commits it, even if every replacement was visible.
Recovery undoUpdate(const QString &instance,const QString &stage,const QString &pack,const ContentTransfer *task) {
    static const QRegularExpression folder(R"(\A\.withercc-mod-backup-[a-zA-Z0-9]{6}\z)");
    const auto mods = instance+"/game/mods";
    const auto backups = stage+"/originals";
    QFile receipt;
    if (!folder.match(QFileInfo(stage).fileName()).hasMatch() || !PackFiles::plainDirectoryTree(backups) ||
        exists(stage+"/backup.json") || exists(stage+"/rolled-back.json") ||
        !openRegular(receipt,stage+"/commit.json",true) || receipt.size() <= 0 || receipt.size() > maxLog)
        return {"journal",stage};
    const auto raw = receipt.read(maxLog+1);
    const auto rows = QJsonDocument::fromJson(raw).object().value("entries").toArray();
    QList<UpdateEntry> entries;
    if (raw.size() != receipt.size() || !parseUpdate(rows,entries) || raw != Journal::updateRecord(stage,pack,rows))
        return {"journal",stage};

    struct Undo { QFile *original, *replacement; QString target, part, name; };
    std::vector<std::unique_ptr<QFile>> opened;
    QList<Undo> moves;
    auto verified = [&](const QString &path,const Entry &entry,bool move) -> QFile * {
        auto &file = opened.emplace_back(std::make_unique<QFile>());
        if (!openRegular(*file,path,move) || !matches(*file,entry,task,false)) return nullptr;
        return file.get();
    };
    for (int i = 0; i < entries.size(); ++i) {
        if (task && task->cancelled()) return {"cancelled",stage};
        const auto &entry = entries[i];
        const auto path = mods+"/"+entry.oldFile.name;
        const auto backup = backups+"/"+entry.oldFile.name;
        const auto target = mods+"/"+entry.newFile.name;
        const auto part = stage+"/"+QString::number(i)+".part";
        const bool same = WorldZip::portableKey(entry.oldFile.name) == WorldZip::portableKey(entry.newFile.name);
        const bool saved = exists(backup);
        auto *old = verified(saved ? backup : path,entry.oldFile,saved);
        if (!old) return {"mismatch",stage,entry.oldFile.name};
        if (saved && !same && exists(path)) return {"ambiguous",stage,entry.oldFile.name};
        QFile *fresh = nullptr;
        if (saved && exists(target)) {
            fresh = verified(target,entry.newFile,true);
            if (!fresh) return {"mismatch",stage,entry.newFile.name};
        }
        if (exists(part) && !verified(part,entry.newFile,false)) return {"mismatch",stage,entry.newFile.name};
        if (saved) moves.append({old,fresh,path,part,entry.oldFile.name});
    }
    if (task && task->cancelled()) return {"cancelled",stage};
    if (!PackFiles::plainDirectoryTree(backups) || !PackFiles::plainDirectoryTree(mods) ||
        Journal::interrupted(instance,stage)) return {"blocked",stage};
    int moved = 0;
    for (auto it = moves.crbegin(); it != moves.crend(); ++it) {
        if ((it->replacement && !Journal::renameNew(*it->replacement,it->part)) ||
            !Journal::renameNew(*it->original,it->target)) return {"retry",stage,it->name,moved};
        ++moved;
    }
    if (!Journal::renameNew(receipt,stage+"/rolled-back.json")) return {"retry",stage,{},moved};
    return {"rolled-back",stage,{},moved};
}

struct Move {
    QFile *file;
    QString part, name;
};

Recovery replay(const QString &instance, const QString &stage, const QString &pack, const ContentTransfer *task) {
    static const QRegularExpression folder(R"(\A\.withercc-mod-install-[a-zA-Z0-9]{6}\z)");
    const auto mods = instance+"/game/mods";
    const auto marker = stage+"/commit.json";
    QFile journal;
    if (!folder.match(QFileInfo(stage).fileName()).hasMatch() || !PackFiles::plainDirectoryTree(stage) ||
        !openRegular(journal,marker,false) || journal.size() <= 0 || journal.size() > maxLog)
        return {"journal",stage};
    const auto raw = journal.read(maxLog+1);
    QList<Entry> entries;
    bool restoring = false;
    if (raw.size() != journal.size() || !parse(raw,pack,stage,entries,&restoring)) return {"journal",stage};

    QSet<QString> allowed{"commit.json"};
    for (int i = 0; i < entries.size() && !entries[i].existing; ++i)
        allowed.insert(QString::number(i)+".part");
    QDirIterator list(stage,flags);
    while (list.hasNext()) {
        const auto f = list.nextFileInfo();
        if (!allowed.contains(f.fileName()) || !f.isFile() || PackFiles::redirected(f))
            return {"unexpected",stage,f.fileName()};
    }

    // A restore remains provisional until its own commit marker is closed,
    // even if the last JAR was already published when the process stopped.
    bool complete = !restoring;
    qint64 total = 0;
    std::vector<std::unique_ptr<QFile>> opened;
    QList<Move> moves;
    for (int i = 0; i < entries.size(); ++i) {
        if (task && task->cancelled()) return {"cancelled",stage};
        const auto &entry = entries[i];
        const auto target = mods+"/"+entry.name;
        const auto part = stage+"/"+QString::number(i)+".part";
        const bool installed = exists(target), staged = !entry.existing && exists(part);
        if (entry.existing && !installed) return {"dependency",stage,entry.name};
        if (!installed) complete = false;
        if (!installed && !staged) {
            // Legacy journals have no file identities. A missing slot makes
            // them ambiguous. New journals can survive interrupted discard.
            if (entry.id.isEmpty()) return {"ambiguous",stage,entry.name};
            continue;
        }
        auto &file = opened.emplace_back(std::make_unique<QFile>());
        if (!openRegular(*file,installed ? target : part,installed && !entry.existing))
            return {"unavailable",stage,entry.name};
        if (installed && staged) {
#ifdef Q_OS_WIN
            return {"ambiguous",stage,entry.name};
#else
            QFile temp;
            if (!openRegular(temp,part,false) || Journal::identity(temp) != Journal::identity(*file))
                return {"ambiguous",stage,entry.name};
#endif
        }
        if (!entry.existing && (total += file->size()) > (1LL<<30)) return {"limit",stage};
        if (!matches(*file,entry,task,!restoring))
            return {task && task->cancelled() ? "cancelled" : "mismatch",stage,entry.name};
        if (installed && !entry.existing) moves.append({file.get(),part,entry.name});
    }

    // No writes before the entire journal has been checked. An interrupted
    // reverse move leaves a valid subset of .part slots for the next run.
    if (task && task->cancelled()) return {"cancelled",stage};
    if (!PackFiles::plainDirectoryTree(stage) || !PackFiles::plainDirectoryTree(mods) ||
        Journal::interrupted(instance,stage)) return {"blocked",stage};
    int moved = 0;
    if (!complete) {
        for (auto it = moves.crbegin(); it != moves.crend(); ++it) {
            if (!Journal::renameNew(*it->file,it->part)) return {"retry",stage,it->name,moved};
            ++moved;
        }
    }
    opened.clear();
    journal.close();
    // Archive, never recursively delete. Also preserves the contents of
    // legacy journals which had hashes but no filesystem identities.
    const auto archive = instance+"/.withercc-mod-recovered-"+QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!PackFiles::plainDirectoryTree(stage) || !QDir().rename(stage,archive)) return {"retry",stage,{},moved};
    return {complete ? "completed" : "rolled-back",archive,{},moved};
}
}

Recovery recover(const QString &root, const QString &pack, const ContentTransfer *task) {
    const auto base = QDir::fromNativeSeparators(root);
    if (base.startsWith("//") || !QDir::isAbsolutePath(base) || base != QDir::cleanPath(base) ||
        !PackFiles::isCanonicalId(pack)) return {"path"};
    if (task && task->cancelled()) return {"cancelled"};
    const auto instance = PackFiles::ensureFolder(base,pack,false);
    if (instance.isEmpty()) return {"clean"};
    if (pendingJournals(instance).isEmpty() && !Journal::cleanupPending(instance)) return {"clean"};
    const auto mods = instance+"/game/mods";
    const auto restorePath = instance+"/.withercc-restore.lock";
    const auto contentPath = instance+"/.withercc-content.lock";
    const auto importPath = mods+"/.withercc-import.lock";
    QLockFile restore(restorePath), content(contentPath), importing(importPath);
    if (!Journal::lockNow(restore,restorePath) || !Journal::lockNow(content,contentPath))
        return {"busy",instance};
    if (!PackFiles::plainDirectoryTree(mods)) return {"path",instance};
    if (!Journal::lockNow(importing,importPath)) return {"busy",instance};
    const auto stages = pendingJournals(instance);
    if (Journal::cleanupPending(instance)) {
        if (!stages.isEmpty() || otherOperation(instance)) return {"blocked",instance};
        return Journal::resumeCleanup(instance,pack,task);
    }
    if (stages.isEmpty()) return {"clean"};
    if (stages.size() != 1 || otherOperation(instance)) return {"blocked",instance};
    if (QFileInfo(stages.first()).fileName().startsWith(removalPrefix))
        return undoRemoval(instance,stages.first(),pack,task);
    if (QFileInfo(stages.first()).fileName().startsWith(updatePrefix))
        return undoUpdate(instance,stages.first(),pack,task);
    return replay(instance,stages.first(),pack,task);
}
}
