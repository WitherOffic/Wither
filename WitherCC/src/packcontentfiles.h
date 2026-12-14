#pragma once
#include "packfiles.h"
#include "contentthumbnails.h"
#include "localcontentmetadata.h"
#include "contenttransfer.h"
#include "worldzip.h"
#include <QElapsedTimer>
#include <atomic>
#include <QDateTime>
#include <QDirIterator>
#include <QLocale>
#include <QVariant>
#include <QTemporaryFile>
#include <QTemporaryDir>
#include <QSet>
#include <algorithm>
#include <QLockFile>
#include <QtEndian>

namespace PackContentFiles {
inline QString subdir(int kind) {
    switch(kind) {
    case 1:return QStringLiteral("mods");
    case 2:return QStringLiteral("resourcepacks");
    case 3:return QStringLiteral("shaderpacks");
    case 4:return QStringLiteral("saves");
    default:return {};
    }
}
inline QString folder(const QString &instance,int kind,bool create) {
    const auto leaf=subdir(kind);
    if(instance.isEmpty() || leaf.isEmpty() || !PackFiles::plainDirectoryTree(instance)) return {};
    QDir dir(instance);
    for(const auto &part:{QStringLiteral("game"),leaf}) {
        const auto next=dir.filePath(part);
        const QFileInfo info(next);
        if(PackFiles::redirected(info)) return {};
        if(!info.exists() && (!create || (!dir.mkdir(part) && !QFileInfo(next).isDir()))) return {};
        if(!PackFiles::plainDirectoryTree(next)) return {};
        dir.setPath(next);
    }
    return dir.absolutePath();
}
inline bool isMod(const QString &name) {
    return name.endsWith(".jar",Qt::CaseInsensitive) || name.endsWith(".jar.disabled",Qt::CaseInsensitive);
}
inline bool validLeaf(const QString &name) {
    return !name.isEmpty() && name.size()<=255 && name!="." && name!=".." &&
        !name.contains('/') && !name.contains('\\') && !name.contains(':') && PackFiles::plain(name);
}
inline bool marker(const QFileInfo &item,QString name,bool directory=false) {
    const QFileInfo candidate(QDir(item.absoluteFilePath()).filePath(name));
    return !PackFiles::redirected(candidate) && (directory?candidate.isDir():candidate.isFile());
}
inline QFileInfo stampFile(const QFileInfo &item,int kind) {
    if(item.isDir()) {
        const auto leaf=kind==2?"pack.mcmeta":kind==4?"level.dat":nullptr;
        if(leaf) return QFileInfo(QDir(item.absoluteFilePath()).filePath(leaf));
    }
    return item;
}
inline QVariantMap scan(const QString &root,const QString &id,int kind) {
    QVariantList rows;
    const auto leaf=subdir(kind);
    if(leaf.isEmpty()) return {{"rows",rows}};
    const auto instance=PackFiles::ensureFolder(root,id,false);
    if(instance.isEmpty() && !QFileInfo(root).exists()) return {{"rows",rows}};
    if(instance.isEmpty()) {
        const auto expected=PackFiles::instancePath(root,id);
        if(!expected.isEmpty() && !QFileInfo(expected).exists()) return {{"rows",rows}};
        return {{"rows",rows},{"notice",QStringLiteral("Папка сборки недоступна.")}};
    }
    const auto path=folder(instance,kind,false);
    if(path.isEmpty()) {
        const QFileInfo game(QDir(instance).filePath("game"));
        const QFileInfo target(QDir(game.absoluteFilePath()).filePath(leaf));
        if(!instance.isEmpty() && !PackFiles::redirected(game) && (!game.exists() || game.isDir()) &&
            !PackFiles::redirected(target) && !target.exists()) return {{"rows",rows}};
        return {{"rows",rows},{"notice",QStringLiteral("Папка содержимого недоступна.")}};
    }
    if(!QFileInfo(path).isReadable()) return {{"rows",rows},{"notice",QStringLiteral("Нет доступа к папке содержимого.")}};
    QDirIterator entries(path,QDir::Files|QDir::Dirs|QDir::NoDotAndDotDot);
    int scanned=0;
    while(scanned<4096 && entries.hasNext()) {
        ++scanned;
        entries.next();
        const auto item=entries.fileInfo();
        const auto name=item.fileName();
        if(!validLeaf(name) || PackFiles::redirected(item)) continue;
        const bool disabled=name.endsWith(".jar.disabled",Qt::CaseInsensitive);
        if(kind==1 && !(item.isFile() && isMod(name))) continue;
        if(kind==2 && !(item.isDir()?marker(item,"pack.mcmeta"):(item.isFile() && name.endsWith(".zip",Qt::CaseInsensitive)))) continue;
        if(kind==3 && !(item.isDir()?marker(item,"shaders",true):(item.isFile() && name.endsWith(".zip",Qt::CaseInsensitive)))) continue;
        if(kind==4 && !(item.isDir() && marker(item,"level.dat"))) continue;
        const auto base=name.left(disabled && kind==1 ? name.size()-9 : name.size());
        const auto stem=item.isDir()?base:QFileInfo(base).completeBaseName();
        const auto label=kind==1?ModMetadata::fallback(stem):stem;
        const auto changed=stampFile(item,kind).lastModified();
        rows.append(QVariantMap{{"id",name},{"file",name},{"name",label},{"kind",kind},{"enabled",kind!=1 || !disabled},
            {"version",QStringLiteral("—")},{"date",changed.date().toString(Qt::ISODate)},{"modified",changed.toMSecsSinceEpoch()},
            {"size",item.isDir()?QStringLiteral("Папка"):QLocale().formattedDataSize(item.size())}});
    }
    if(entries.hasNext()) return {{"rows",rows},{"notice",QStringLiteral("Показано содержимое первых 4096 элементов папки.")}};
    return {{"rows",rows}};
}
inline bool supportedArchiveItem(const QFileInfo &item,int kind);

inline QVariantMap contentLabels(const QString &root,const QString &id,int kind,const std::atomic_bool &obsolete,const QString &loader={}) {
    QVariantMap labels;
    if(obsolete.load()) return labels;
    const auto path=folder(PackFiles::ensureFolder(root,id,false),kind,false);
    if(path.isEmpty()) return labels;
    QElapsedTimer timer;
    timer.start();
    QDirIterator entries(path,QDir::Files|QDir::Dirs|QDir::NoDotAndDotDot);
    int iconAttempts=0;
    for(int i=0;i<4096 && timer.elapsed()<4000 && !obsolete.load() && entries.hasNext();++i) {
        const auto info=entries.nextFileInfo();
        const auto name=info.fileName();
        if(!validLeaf(name) || PackFiles::redirected(info)) continue;
        const auto stamp=stampFile(info,kind);
        if(!(stamp.isFile() || (kind==3 && stamp.isDir())) || PackFiles::redirected(stamp)) continue;
        const auto modified=stamp.lastModified();
        const auto length=stamp.size();
        ModMetadata::Label label;
        if(kind==1 && isMod(name)) label=ModMetadata::read(info,loader);
        if(kind==2 && (info.isDir() || name.endsWith(".zip",Qt::CaseInsensitive))) {
            const auto v=LocalContentMetadata::resourceFormat(info);
            if(v>0) label.version=QStringLiteral("Формат пакета %1").arg(v);
        }
        if(kind==4 && info.isDir()) {
            const auto v=LocalContentMetadata::dataVersion(info,obsolete);
            if(v>0) label.version=QStringLiteral("DataVersion %1").arg(v);
        }
        QString thumbnail;
        if(iconAttempts<128 && !obsolete.load() && supportedArchiveItem(info,kind)) {
            ++iconAttempts;
            thumbnail=ContentThumbnails::read(info,kind,obsolete);
        }
        const QFileInfo after(stamp.absoluteFilePath());
        if(!obsolete.load() && (!label.name.isEmpty() || !label.version.isEmpty() || !thumbnail.isEmpty()) &&
           (after.isFile() || (kind==3 && after.isDir())) && !PackFiles::redirected(after) &&
           after.lastModified()==modified && after.size()==length)
            labels.insert(name,QVariantMap{{"name",label.name},{"version",label.version},{"thumbnail",thumbnail},{"modified",modified.toMSecsSinceEpoch()}});
    }
    return labels;
}

inline QString archiveFolder(const QString &instance,int kind,bool create) {
    if(instance.isEmpty() || subdir(kind).isEmpty() || !PackFiles::plainDirectoryTree(instance)) return {};
    QStringList parts{kind==4?QStringLiteral("removed-worlds"):QStringLiteral("removed-content")};
    if(kind!=4) parts.append(subdir(kind));
    QDir dir(instance);
    for(const auto &part:parts) {
        const auto path=dir.filePath(part);
        const QFileInfo target(path);
        if(PackFiles::redirected(target)) return {};
        if(!target.exists() && create) dir.mkdir(part);
        if(!PackFiles::plainDirectoryTree(path)) return {};
        dir.setPath(path);
    }
    return dir.absolutePath();
}

inline bool supportedArchiveItem(const QFileInfo &item,int kind) {
    const auto name=item.fileName();
    if(!validLeaf(name) || PackFiles::redirected(item)) return false;
    switch(kind) {
    case 1:return item.isFile() && isMod(name);
    case 2:return item.isDir()?marker(item,"pack.mcmeta"):(item.isFile() && name.endsWith(".zip",Qt::CaseInsensitive));
    case 3:return item.isDir()?marker(item,"shaders",true):(item.isFile() && name.endsWith(".zip",Qt::CaseInsensitive));
    case 4:return item.isDir() && marker(item,"level.dat");
    default:return false;
    }
}

inline QString archiveKey(QString name,int kind) {
    if(kind==4) return WorldZip::portableKey(name);
    if(kind==1 && isMod(name) && name.endsWith(".disabled",Qt::CaseInsensitive)) name.chop(9);
    return name.toCaseFolded();
}

inline QVariantList archivedContent(const QString &instance,int kind) {
    QVariantList rows;
    const auto path=archiveFolder(instance,kind,false);
    if(path.isEmpty()) return rows;
    QDirIterator entries(path,QDir::Files|QDir::Dirs|QDir::NoDotAndDotDot);
    for(int i=0;i<4096 && entries.hasNext();++i) {
        const auto info=entries.nextFileInfo();
        if(!supportedArchiveItem(info,kind)) continue;
        const auto name=info.fileName();
        const auto modified=stampFile(info,kind).lastModified();
        rows.append(QVariantMap{{"id",name},{"name",name},{"file",name},{"kind",kind},{"archived",true},
            {"modified",modified.isValid()?modified.toMSecsSinceEpoch():0}});
    }
    return rows;
}

inline QString moveContent(const QString &instance,int kind,const QString &name,bool restore) {
    const auto failure=QStringLiteral("Не удалось переместить содержимое. Проверь доступ к папке сборки.");
    if(instance.isEmpty() || subdir(kind).isEmpty() || !validLeaf(name) || !PackFiles::plainDirectoryTree(instance))
        return failure;
    QLockFile lock(QDir(instance).filePath(kind==4?".withercc-worlds.lock":".withercc-content.lock"));
    if(!lock.tryLock(0)) return QStringLiteral("Архив сборки сейчас используется.");
    const auto active=folder(instance,kind,restore);
    const auto removed=archiveFolder(instance,kind,!restore);
    if(active.isEmpty() || removed.isEmpty()) return failure;
    QLockFile importLock(QDir(active).filePath(".withercc-import.lock"));
    if(kind!=4 && !importLock.tryLock(0)) return QStringLiteral("Дождись завершения импорта.");
    const auto from=restore?removed:active;
    const auto to=restore?active:removed;
    const QFileInfo source(QDir(from).filePath(name));
    if(!supportedArchiveItem(source,kind)) return failure;
    const auto key=archiveKey(name,kind);
    const auto target=QDir(to).filePath(name);
    QDirIterator entries(to,QDir::AllEntries|QDir::System|QDir::Hidden|QDir::NoDotAndDotDot);
    for(int i=0;entries.hasNext();++i) {
        if(i>=4096) return failure;
        if(archiveKey(entries.nextFileInfo().fileName(),kind)==key)
            return restore?QStringLiteral("В сборке уже есть элемент с таким именем. Архив не изменён."):
                           QStringLiteral("В архиве уже есть элемент с таким именем. Сначала верни его.");
    }
    if(!PackFiles::plainDirectoryTree(from) || !PackFiles::plainDirectoryTree(to) ||
       QFileInfo(target).exists() || PackFiles::redirected(QFileInfo(target))) return failure;
#ifdef Q_OS_WIN
    // Fail on a collision or another volume. Never replace or fall back to copying.
    const auto nativeFrom=QDir::toNativeSeparators(source.absoluteFilePath()).toStdWString();
    const auto nativeTo=QDir::toNativeSeparators(target).toStdWString();
    if(!MoveFileExW(nativeFrom.c_str(),nativeTo.c_str(),0)) return failure;
#else
    if(!QDir().rename(source.absoluteFilePath(),target)) return failure;
#endif
    return {};
}

// Check the ZIP envelope without extracting or trusting embedded file names.
inline bool hasZipEnvelope(QFile &file) {
    constexpr qint64 maxTail=65535+22;
    const auto len=file.size();
    if(len<22 || !file.seek(0) || file.read(4)!=QByteArray::fromHex("504b0304") ||
        !file.seek(qMax<qint64>(0,len-maxTail))) return false;
    const auto tail=file.read(maxTail);
    for(qsizetype i=tail.size()-22;i>=0;--i) {
        const auto *p=reinterpret_cast<const uchar *>(tail.constData()+i);
        if(qFromLittleEndian<quint32>(p)!=0x06054b50U) continue;
        if(i+22+qFromLittleEndian<quint16>(p+20)!=tail.size()) continue;
        const auto count=qFromLittleEndian<quint16>(p+10);
        if(qFromLittleEndian<quint16>(p+4) || qFromLittleEndian<quint16>(p+6) || !count ||
            qFromLittleEndian<quint16>(p+8)!=count) return false;
        const qint64 offset=qFromLittleEndian<quint32>(p+16);
        const qint64 bytes=qFromLittleEndian<quint32>(p+12);
        if(offset<4 || bytes<46 || offset+bytes>len-tail.size()+i || !file.seek(offset) ||
            file.read(4)!=QByteArray::fromHex("504b0102")) return false;
        return file.seek(0);
    }
    return false;
}

// Compare regular local archives by bytes, even if the user renamed them.
enum class Match { None, Found, Limit };
inline Match matchingArchive(const QString &path,int kind,qint64 size,const QByteArray &digest,const ContentTransfer &transfer) {
    QDirIterator rows(path,QDir::Files|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
    int seen=0;
    qint64 budget=8LL<<30;
    while(rows.hasNext() && !transfer.cancelled()) {
        if(++seen>4096) return Match::Limit;
        const auto row=rows.nextFileInfo();
        if(!row.isFile() || PackFiles::redirected(row) || row.size()!=size ||
           !(kind==1?(row.fileName().endsWith(".jar",Qt::CaseInsensitive) ||
                       row.fileName().endsWith(".jar.disabled",Qt::CaseInsensitive)):
                       row.fileName().endsWith(".zip",Qt::CaseInsensitive))) continue;
        if(size>budget) return Match::Limit;
        budget-=size;
        QFile file(row.absoluteFilePath());
        if(!file.open(QIODevice::ReadOnly)) return Match::Limit;
        QCryptographicHash sha(QCryptographicHash::Sha512);
        qint64 total=0;
        while(total<size && !transfer.cancelled()) {
            const auto part=file.read(qMin<qint64>(128*1024,size-total));
            if(part.isEmpty()) return Match::Limit;
            sha.addData(part);
            total+=part.size();
        }
        if(!transfer.cancelled() && file.size()==size && sha.result()==digest) return Match::Found;
    }
    return Match::None;
}
inline QString duplicateWarning(Match match) {
    if(match==Match::Found) return QStringLiteral("Этот файл уже установлен. Повторное скачивание не требуется.");
    if(match==Match::Limit) return QStringLiteral("Не удалось проверить существующие ZIP на дубликаты. Сборка не изменена.");
    return {};
}

inline QString importFile(const QString &root,const QString &id,int kind,const QString &source,ContentTransfer &transfer,
                          const QByteArray &sha512={}) {
    if(transfer.cancelled()) return ContentTransfer::cancelMessage();
    constexpr qint64 limit=1024LL*1024*1024;
    const QFileInfo original(source);
    const auto name=original.fileName();
    if(kind<1 || kind>3 || !validLeaf(name) ||
        !name.endsWith(kind==1?".jar":".zip",Qt::CaseInsensitive))
        return QStringLiteral("Выбери JAR для модов или ZIP для ресурспаков и шейдеров.");
    if(!original.isAbsolute() || !original.isFile() || PackFiles::redirected(original) ||
        !PackFiles::plainDirectoryTree(original.absolutePath()))
        return QStringLiteral("Исходный файл недоступен.");
    QFile input(original.absoluteFilePath());
    if(!input.open(QIODevice::ReadOnly)) return QStringLiteral("Не удалось открыть выбранный файл.");
    const auto size=input.size();
    transfer.expected.store(size);
    if(size<22 || size>limit || !hasZipEnvelope(input))
        return QStringLiteral("Файл повреждён, не является JAR/ZIP или превышает 1 ГиБ.");
    const auto instance=PackFiles::ensureFolder(root,id);
    const auto path=folder(instance,kind,true);
    if(path.isEmpty()) return QStringLiteral("Папка содержимого недоступна.");
    const QDir output(path);
    QLockFile lock(output.filePath(".withercc-import.lock"));
    if(!lock.tryLock(0)) return QStringLiteral("Папку уже использует другой импорт.");
    const auto destination=output.filePath(name);
    const auto collides=[&]{
        for(const auto &candidate : {destination,kind==1?destination+".disabled":destination}) {
            const QFileInfo existing(candidate);
            if(existing.exists() || PackFiles::redirected(existing)) return true;
        }
        // Keep names portable between case-sensitive and case-insensitive systems.
        QDirIterator rows(path,QDir::Files|QDir::Dirs|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
        int checked=0;
        while(rows.hasNext()) {
            if(++checked>4096) return true;
            const auto leaf=rows.nextFileInfo().fileName();
            if(leaf.compare(name,Qt::CaseInsensitive)==0 ||
               (kind==1 && leaf.compare(name+".disabled",Qt::CaseInsensitive)==0)) return true;
        }
        return false;
    };
    if(collides()) return QStringLiteral("Такое имя уже занято или в папке слишком много файлов.");
    if(!sha512.isEmpty()) {
        const auto warning=duplicateWarning(matchingArchive(path,kind,size,sha512,transfer));
        if(!warning.isEmpty()) return warning;
        if(transfer.cancelled()) return ContentTransfer::cancelMessage();
    }
    QCryptographicHash digest(QCryptographicHash::Sha512);
    QTemporaryFile stage(output.filePath(".withercc-import-XXXXXX"));
    if(!stage.open()) return QStringLiteral("Не удалось создать временный файл.");
    QByteArray buffer(128*1024,Qt::Uninitialized);
    qint64 copied=0;
    while(copied<size) {
        if(transfer.cancelled()) return ContentTransfer::cancelMessage();
        const auto got=input.read(buffer.data(),qMin<qint64>(buffer.size(),size-copied));
        if(got<=0 || stage.write(buffer.constData(),got)!=got)
            return QStringLiteral("Копирование не завершилось. Сборка не изменена.");
        if(!sha512.isEmpty()) digest.addData(QByteArrayView(buffer.constData(),got));
        copied+=got;
        transfer.copied.store(copied);
    }
    if(!sha512.isEmpty() && digest.result()!=sha512)
        return QStringLiteral("SHA-512 скачанного файла не совпадает. Сборка не изменена.");
    const QFileInfo current(source);
    if(input.size()!=size || current.size()!=size || current.lastModified()!=original.lastModified() ||
        PackFiles::redirected(current) || !stage.flush())
        return QStringLiteral("Исходный файл изменился или не удалось сохранить копию.");
    stage.close();
    if(!PackFiles::plainDirectoryTree(path) || collides())
        return QStringLiteral("Не удалось добавить файл. Существующие файлы не перезаписаны.");
    if(!transfer.beginCommit()) return ContentTransfer::cancelMessage();
    if(!stage.rename(destination))
        return QStringLiteral("Не удалось добавить файл. Существующие файлы не перезаписаны.");
    stage.setAutoRemove(false);
    return {};
}

// An incomplete folder stays under a private staging name and is never listed as installed.
inline bool worldNameOccupied(const QString &path,const QString &name) {
    if(path.isEmpty()) return false;
    const auto key=WorldZip::portableKey(name);
    QDirIterator entries(path,QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
    for(int i=0;entries.hasNext();++i)
        if(i>=4096 || WorldZip::portableKey(entries.nextFileInfo().fileName())==key) return true;
    return false;
}

inline QString importDirectory(const QString &root,const QString &id,int kind,const QString &source,ContentTransfer &transfer) {
    if(transfer.cancelled()) return ContentTransfer::cancelMessage();
    constexpr qint64 byteLimit=8LL*1024*1024*1024;
    constexpr int entryLimit=50000;
    constexpr int depthLimit=32;
    const auto bad=QStringLiteral("Копирование папки не завершилось. Сборка не изменена.");
    const QFileInfo original(source);
    const auto name=original.fileName();
    if(kind<2 || kind>4 || !original.isAbsolute() || !original.isDir() ||
       !PackFiles::plainDirectoryTree(original.absoluteFilePath()) || !supportedArchiveItem(original,kind))
        return QStringLiteral("Выбери папку нужного типа: с pack.mcmeta, подпапкой shaders или файлом level.dat.");
    if(kind==4 && !WorldZip::safeName(name)) return QStringLiteral("Имя папки мира не поддерживается.");
    const auto sourceDir=original.canonicalFilePath();
    if(sourceDir.isEmpty()) return bad;
    const auto instance=PackFiles::ensureFolder(root,id);
    if(instance.isEmpty()) return bad;
    QLockFile worldLock(QDir(instance).filePath(".withercc-worlds.lock"));
    if(kind==4 && !worldLock.tryLock(0)) return QStringLiteral("Папка миров сейчас используется.");
    const auto path=folder(instance,kind,true);
    if(path.isEmpty()) return QStringLiteral("Папка содержимого недоступна.");
    const auto targetRoot=QFileInfo(path).canonicalFilePath();
    if(targetRoot.isEmpty()) return bad;
    const auto within=[](const QString &child,const QString &parent) {
        const auto clean=QDir::cleanPath(parent);
        const auto prefix=clean.endsWith('/')?clean:clean+'/';
        return child.compare(clean,Qt::CaseInsensitive)==0 || child.startsWith(prefix,Qt::CaseInsensitive);
    };
    if(within(targetRoot,sourceDir))
        return QStringLiteral("Нельзя импортировать родительскую папку этой сборки.");
    const QDir output(path);
    QLockFile lock(output.filePath(".withercc-import.lock"));
    if(kind!=4 && !lock.tryLock(0)) return QStringLiteral("Папку уже использует другой импорт.");
    const auto destination=output.filePath(name);
    const auto collides=[&] {
        if(kind==4) return worldNameOccupied(path,name);
        QDirIterator entries(path,QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
        for(int i=0;entries.hasNext();++i)
            if(i>=4096 || entries.nextFileInfo().fileName().compare(name,Qt::CaseInsensitive)==0) return true;
        return false;
    };
    if(collides()) return QStringLiteral("Такое имя уже занято или в папке слишком много файлов.");
    QTemporaryDir stage(output.filePath(".withercc-folder-XXXXXX"));
    if(!stage.isValid() || !QDir(stage.path()).mkdir("value")) return bad;
    const auto staging=stage.filePath("value");
    int count=0;
    qint64 total=0;
    QByteArray buffer(128*1024,Qt::Uninitialized);
    QVector<QFileInfo> files;
    const auto unchanged=[](const QFileInfo &was) {
        const QFileInfo now(was.absoluteFilePath());
        return now.isFile() && !PackFiles::redirected(now) && now.size()==was.size() &&
            now.lastModified()==was.lastModified();
    };
    const auto copy=[&](auto &&self,const QString &from,const QString &to,int depth)->bool {
        if(depth>depthLimit || !PackFiles::plainDirectoryTree(from) ||
           !PackFiles::plainDirectoryTree(to)) return false;
        const QDir outputDir(to);
        QSet<QString> seen;
        QDirIterator rows(from,QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
        while(rows.hasNext()) {
            if(transfer.cancelled()) return false;
            const auto item=rows.nextFileInfo();
            const auto leaf=item.fileName();
            const auto key=kind==4?WorldZip::portableKey(leaf):leaf.toCaseFolded();
            if((kind==4 && !WorldZip::safeName(leaf)) || ++count>entryLimit || !validLeaf(leaf) || leaf.endsWith('.') || leaf.endsWith(' ') ||
               PackFiles::redirected(item) || seen.contains(key)) return false;
            seen.insert(key);
            const auto target=outputDir.filePath(leaf);
            if(item.isDir()) {
                if(!outputDir.mkdir(leaf) || !self(self,item.absoluteFilePath(),target,depth+1)) return false;
            } else if(item.isFile()) {
                const auto size=item.size();
                if(size<0 || size>byteLimit-total || !unchanged(item)) return false;
                QFile input(item.absoluteFilePath()), out(target);
                if(!input.open(QIODevice::ReadOnly) || input.size()!=size ||
                   !out.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return false;
                qint64 copied=0;
                while(copied<size) {
                    if(transfer.cancelled()) return false;
                    const auto n=input.read(buffer.data(),qMin<qint64>(buffer.size(),size-copied));
                    if(n<=0 || out.write(buffer.constData(),n)!=n) return false;
                    copied+=n;
                    transfer.copied.store(total+copied);
                }
                if(!out.flush() || input.size()!=size || !unchanged(item)) return false;
                out.close();
                if(out.error()!=QFileDevice::NoError) return false;
                total+=size;
                files.append(item);
            } else return false;
        }
        return true;
    };
    if(!copy(copy,sourceDir,staging,0) || !supportedArchiveItem(QFileInfo(staging),kind) ||
       !PackFiles::plainDirectoryTree(sourceDir) ||
       std::any_of(files.cbegin(),files.cend(),[&](const QFileInfo &entry){
           return transfer.cancelled() || !PackFiles::plainDirectoryTree(entry.absolutePath()) || !unchanged(entry);
       }))
        return transfer.cancelled()?ContentTransfer::cancelMessage():
            QStringLiteral("Не удалось скопировать папку: проверь имена, доступ, ссылки, изменения файлов и лимит 8 ГиБ.");
    if(!PackFiles::plainDirectoryTree(path) || !PackFiles::plainDirectoryTree(staging) || collides())
        return bad;
    if(!transfer.beginCommit()) return ContentTransfer::cancelMessage();
#ifdef Q_OS_WIN
    const auto from=QDir::toNativeSeparators(staging).toStdWString();
    const auto to=QDir::toNativeSeparators(destination).toStdWString();
    if(!MoveFileExW(from.c_str(),to.c_str(),0)) return bad;
#else
    if(!QDir().rename(staging,destination)) return bad;
#endif
    return {};
}

inline QByteArray worldZipDigest(QFile &file,const ContentTransfer &meter) {
    if(!file.seek(0)) return {};
    QCryptographicHash sha(QCryptographicHash::Sha256);
    QByteArray slab(256*1024,Qt::Uninitialized);
    while(!file.atEnd()) {
        if(meter.cancelled()) return {};
        const auto n=file.read(slab.data(),slab.size());
        if(n<=0) return {};
        sha.addData(QByteArrayView(slab.constData(),n));
    }
    return meter.cancelled()?QByteArray{}:sha.result();
}
inline QVariantMap previewWorldZip(const QString &source,ContentTransfer &meter) {
    const auto bad=QStringLiteral("ZIP повреждён, не поддерживается или не содержит ровно один мир с level.dat.");
    const QFileInfo original(source);
    if(!original.isAbsolute() || !original.isFile() || original.suffix().compare("zip",Qt::CaseInsensitive)!=0 ||
       PackFiles::redirected(original) || !PackFiles::plainDirectoryTree(original.absolutePath()))
        return {{"notice",QStringLiteral("Выбери локальный ZIP с миром Java Edition.")}};
    QFile input(original.absoluteFilePath());
    WorldZip::Layout zip;
    if(!input.open(QIODevice::ReadOnly) || input.size()!=original.size() || !WorldZip::inspect(input,zip,meter))
        return {{"notice",bad}};
    const auto name=zip.prefix.isEmpty()?original.completeBaseName():zip.prefix.chopped(1).section('/',-1);
    if(!WorldZip::safeName(name)) return {{"notice",bad}};
    int count=0;
    for(const auto &entry:zip.entries)
        if(!entry.directory && (zip.prefix.isEmpty() || entry.path.startsWith(zip.prefix))) ++count;
    if(!WorldZip::verifyWorldPayload(input,zip,meter))
        return {{"notice",meter.cancelled()?QStringLiteral("Предпросмотр отменён."):
            QStringLiteral("Не удалось проверить содержимое мира: один или несколько файлов ZIP повреждены.")}};
    const auto digest=worldZipDigest(input,meter);
    const QFileInfo latest(original.absoluteFilePath());
    if(digest.isEmpty() || !latest.isFile() || PackFiles::redirected(latest) || latest.size()!=original.size() ||
       latest.lastModified()!=original.lastModified()) return {{"notice",bad}};
    return {{"name",name},{"entries",count},{"size",zip.payloadBytes<1024?QStringLiteral("%1 Б").arg(zip.payloadBytes):QLocale().formattedDataSize(zip.payloadBytes)},
        {"wrapped",!zip.prefix.isEmpty()},{"digest",digest}};
}

inline QString importWorldZip(const QString &root,const QString &id,const QString &source,ContentTransfer &transfer,
                              const QByteArray &previewDigest={}) {
    if(transfer.cancelled()) return ContentTransfer::cancelMessage();
    const auto bad=QStringLiteral("Не удалось импортировать ZIP. Существующие миры не изменены.");
    const QFileInfo original(source);
    if(!original.isAbsolute() || !original.isFile() || original.suffix().compare("zip",Qt::CaseInsensitive)!=0 ||
       PackFiles::redirected(original) || !PackFiles::plainDirectoryTree(original.absolutePath()))
        return QStringLiteral("Выбери ZIP-архив с миром Java Edition.");
    const auto initialStamp=original.lastModified();
    QFile input(original.absoluteFilePath());
    WorldZip::Layout zip;
    if(!input.open(QIODevice::ReadOnly) || input.size()!=original.size() ||
       !WorldZip::inspect(input,zip,transfer))
        return QStringLiteral("ZIP не поддерживается, повреждён или не содержит ровно один мир с level.dat.");
    const auto name=zip.prefix.isEmpty()?original.completeBaseName():zip.prefix.chopped(1).section('/',-1);
    if(!WorldZip::safeName(name)) return bad;
    const auto instance=PackFiles::ensureFolder(root,id);
    if(instance.isEmpty()) return bad;
    QLockFile lock(QDir(instance).filePath(".withercc-worlds.lock"));
    if(!lock.tryLock(0)) return QStringLiteral("Папка миров сейчас используется.");
    const auto active=folder(instance,4,true);
    if(active.isEmpty()) return bad;
    const QDir output(active);
    const auto destination=output.filePath(name);
    const auto collides=[&]{return worldNameOccupied(active,name);};
    if(collides()) return QStringLiteral("Мир с таким именем уже есть в сборке.");
    QTemporaryDir stage(output.filePath(".withercc-folder-XXXXXX"));
    if(!stage.isValid() || !QDir(stage.path()).mkdir("value")) return bad;
    const QDir payload(stage.filePath("value"));
    transfer.expected.store(zip.payloadBytes);
    qint64 written=0;
    for(const auto &item:zip.entries) {
        if(transfer.cancelled()) return ContentTransfer::cancelMessage();
        if(!zip.prefix.isEmpty() && !item.path.startsWith(zip.prefix)) continue;
        const auto relative=item.path.mid(zip.prefix.size());
        const auto target=payload.filePath(relative);
        const QFileInfo child(target);
        if(item.directory) {
            if(!payload.mkpath(relative) || !PackFiles::plainDirectoryTree(target)) return bad;
        } else {
            if(!payload.mkpath(QFileInfo(relative).path()) ||
               !PackFiles::plainDirectoryTree(child.absolutePath()) || PackFiles::redirected(child)) return bad;
            QFile file(target);
            if(!file.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
               !WorldZip::extractFile(input,file,item,transfer,written)) return bad;
            file.close();
            if(file.error()!=QFileDevice::NoError) return bad;
        }
    }
    if(!previewDigest.isEmpty()) {
        transfer.verifying.store(true);
        if(worldZipDigest(input,transfer)!=previewDigest)
            return transfer.cancelled()?ContentTransfer::cancelMessage():
                QStringLiteral("ZIP изменился после предпросмотра. Выбери его заново.");
    }
    const QFileInfo latest(source);
    if(written!=zip.payloadBytes || latest.size()!=original.size() || latest.lastModified()!=initialStamp ||
       PackFiles::redirected(latest) || !supportedArchiveItem(QFileInfo(payload.absolutePath()),4) ||
       !PackFiles::plainDirectoryTree(payload.absolutePath()) || !PackFiles::plainDirectoryTree(active) || collides())
        return bad;
    if(!transfer.beginCommit()) return ContentTransfer::cancelMessage();
#ifdef Q_OS_WIN
    const auto from=QDir::toNativeSeparators(payload.absolutePath()).toStdWString();
    const auto to=QDir::toNativeSeparators(destination).toStdWString();
    if(!MoveFileExW(from.c_str(),to.c_str(),0)) return bad;
#else
    if(!QDir().rename(payload.absolutePath(),destination)) return bad;
#endif
    return {};
}

inline bool toggleMod(const QString &dir,const QString &name) {
    if(!validLeaf(name) || !isMod(name) || !PackFiles::plainDirectoryTree(dir)) return false;
    const QDir folder(dir);
    QLockFile lock(folder.filePath(".withercc-import.lock"));
    if(!lock.tryLock(0)) return false;
    const QFileInfo from(folder.filePath(name));
    const auto target=name.endsWith(".disabled",Qt::CaseInsensitive)?name.left(name.size()-9):name+".disabled";
    if(!validLeaf(target) || !isMod(target)) return false;
    const QFileInfo dest(folder.filePath(target));
    if(!from.isFile() || PackFiles::redirected(from) || dest.exists() || PackFiles::redirected(dest)) return false;
    return QFile::rename(from.absoluteFilePath(),dest.absoluteFilePath());
}
}
