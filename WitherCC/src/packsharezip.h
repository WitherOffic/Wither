#pragma once
#include "worldzip.h"
#include "packbackupwinread.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDirIterator>
#include <QJsonArray>
#include <QStorageInfo>
#include <QVector>
#include <QVersionNumber>
#include <utility>
#ifdef Q_OS_WIN
#include <io.h>
#else
#include <sys/stat.h>
#endif

namespace PackShareZip {
constexpr qint64 limit=2LL*1024*1024*1024;
constexpr int maxFiles=49998;
struct File { QString path; qint64 size; QDateTime modified; };
inline const QStringList &folders() {
    static const QStringList value={"mods","config","defaultconfigs","resourcepacks","shaderpacks","texturepacks",
        "kubejs","scripts","crafttweaker","groovy","datapacks","global_packs","globalpacks","global_data",
        "global_resources","openloader","paxi","configureddefaults","moonlight-global-datapacks","patchouli_books",
        "structures","schematics","coremods","tacz"};
    return value;
}
inline QString validateVersions(const QString &game,const QString &loader,const QString &build) {
    static const QRegularExpression version(QStringLiteral("\\A[0-9][A-Za-z0-9.+_-]{0,59}\\z"));
    if(!version.match(game).hasMatch()) return QStringLiteral("Укажи точную версию Minecraft.");
    if(loader!="Vanilla" && !version.match(build).hasMatch())
        return QStringLiteral("Укажи точную версию загрузчика перед сохранением ZIP.");
    if(loader=="Forge" || loader=="NeoForge") {
        qsizetype consumed=0;
        const auto n=QVersionNumber::fromString(game,&consumed);
        if(consumed!=game.size() || n.segmentCount()<2 || n.segmentCount()>4 ||
           n<(loader=="Forge"?QVersionNumber(1,7,10):QVersionNumber(1,20,1)))
            return QStringLiteral("Эта версия Minecraft не поддерживается выбранным загрузчиком.");
    }
    return {};
}
inline bool privateName(const QString &name) {
    static const QSet<QString> excluded={"saves","logs","crash-reports","screenshots","webcache","session.lock",
        "accounts.json","account.json","launcher_accounts.json","launcher_profiles.json","options.txt","servers.dat",
        "servers.dat_old","tokens.json","credentials.json",".git",".env",".index",".export-state.json"};
    const auto n=name.toCaseFolded();
    return excluded.contains(n) || n.startsWith(".env.") || n.startsWith(".withercc-") ||
           n.endsWith(".pem") || n.endsWith(".pfx") || n.endsWith(".key") || n.endsWith(".p12");
}
inline bool snapshotExcluded(const QString &name,int depth) {
    const auto key=name.toCaseFolded();
    return !(depth==0 && (key=="saves" || key=="screenshots" || key=="options.txt" ||
        key=="servers.dat" || key=="servers.dat_old")) && privateName(name);
}
inline void put16(QByteArray &bytes,quint16 value) {
    char part[2]; qToLittleEndian(value,part); bytes.append(part,2);
}
inline void put32(QByteArray &bytes,quint32 value) {
    char part[4]; qToLittleEndian(value,part); bytes.append(part,4);
}
struct Item {
    QByteArray name;
    quint32 pos,size,crc=0;
    quint16 method=0;
    quint32 compressed=0;
};
inline QByteArray local(const Item &item) {
    QByteArray h;
    put32(h,0x04034b50); put16(h,20); put16(h,0x800); put16(h,item.method);
    put16(h,0); put16(h,0x21); put32(h,item.crc); put32(h,item.method?item.compressed:item.size); put32(h,item.size);
    put16(h,quint16(item.name.size())); put16(h,0); return h+item.name;
}
inline QByteArray central(const Item &item) {
    QByteArray h;
    put32(h,0x02014b50); put16(h,20); put16(h,20); put16(h,0x800); put16(h,item.method);
    put16(h,0); put16(h,0x21); put32(h,item.crc); put32(h,item.method?item.compressed:item.size); put32(h,item.size);
    put16(h,quint16(item.name.size())); put16(h,0); put16(h,0); put16(h,0); put16(h,0);
    put32(h,item.name.endsWith('/')?0x10:0); put32(h,item.pos); return h+item.name;
}
enum class Layout { Share, Instance, Server };
inline bool serverRuntimeLock(const QString &leaf,bool root) {
    return leaf.compare(QStringLiteral("session.lock"),Qt::CaseInsensitive)==0 ||
           (root && leaf.compare(QStringLiteral(".wither-server.lock"),Qt::CaseInsensitive)==0);
}
inline bool singleServerFile(QFile &f) {
#ifdef Q_OS_WIN
    BY_HANDLE_FILE_INFORMATION info{};
    const auto handle=reinterpret_cast<HANDLE>(_get_osfhandle(f.handle()));
    return GetFileInformationByHandle(handle,&info) && info.nNumberOfLinks==1 &&
           !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
#else
    struct stat s{};
    return !::fstat(f.handle(),&s) && S_ISREG(s.st_mode) && s.st_nlink==1;
#endif
}
inline QString writeArchive(const QString &instance,const QUrl &to,const QJsonObject &manifest,ContentTransfer &meter,Layout layout,bool privateTemporary=false) {
    const bool server=layout==Layout::Server;
    const bool snapshot=layout!=Layout::Share;
    const QByteArray prefix=layout==Layout::Instance?QByteArray("instance/game/"):QByteArray{};
    const auto fail=QStringLiteral("Не удалось сохранить ZIP. Существующие файлы не изменены.");
    const auto occupied=QStringLiteral("ZIP уже существует. Выбери другое имя; старый файл не изменён.");
    const auto cancelled=QStringLiteral("Сохранение ZIP отменено. Архив не создан.");
    if(meter.cancelled()) return cancelled;
    if(instance.isEmpty() || !PackFiles::plainDirectoryTree(instance))
        return QStringLiteral("У сборки пока нет локальной папки.");
    const auto targetPath=QDir::cleanPath(to.toLocalFile());
    const QFileInfo target(targetPath);
    if(!to.isLocalFile() || !to.host().isEmpty() || to.toLocalFile().startsWith("//") ||
       to.toLocalFile().startsWith("\\\\") || !QDir::isAbsolutePath(targetPath) ||
       !WorldZip::safeName(target.fileName()) || !targetPath.endsWith(".zip",Qt::CaseInsensitive) ||
       target.fileName().size()<=4 || !PackFiles::plainDirectoryTree(target.absolutePath()))
        return QStringLiteral("Выбери доступный локальный файл с расширением .zip.");
    const auto root=QFileInfo(instance).canonicalFilePath();
    const auto parent=QFileInfo(target.absolutePath()).canonicalFilePath();
    if(root.isEmpty() || parent.isEmpty() || parent.compare(root,Qt::CaseInsensitive)==0 ||
       parent.startsWith(root+"/",Qt::CaseInsensitive))
        return QStringLiteral("Сохрани ZIP вне папки сборки.");
    if(target.exists() || PackFiles::redirected(target)) return occupied;
    const auto game=server?instance:QDir(instance).filePath("game");
    if(!PackFiles::plainDirectoryTree(game))
        return QStringLiteral("У сборки пока нет локальных файлов игры.");
    QVector<File> files;
    QVector<QByteArray> dirs;
    QSet<QString> keys;
    qint64 expected=0, overhead=0;
    int walked=0;
    const auto sizeProblem=QStringLiteral("Не удалось уложить сборку в лимит ZIP: 2 ГиБ и 49 998 файлов.");
    const auto list=[&](auto &&self,const QString &sub,int depth)->QString {
        if(depth>(snapshot?30:32) || QDir(game).filePath(sub).size()>32000) return sizeProblem;
        const auto absolute=QDir(game).filePath(sub);
        if(!PackFiles::plainDirectoryTree(absolute) || !QFileInfo(absolute).isReadable()) return fail;
        const auto raw=sub.toUtf8()+"/";
        overhead+=76+2*raw.size();
        if(expected+overhead+65536>=limit) return sizeProblem;
        if(!sub.isEmpty()) dirs.append(prefix+raw);
        QDirIterator entries(absolute,QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
        while(entries.hasNext()) {
            if(meter.cancelled()) return cancelled;
            entries.next();
            const auto info=entries.fileInfo();
            const auto name=info.fileName();
            if(++walked>100000) return sizeProblem;
            if(server) {
                if(PackFiles::redirected(info)) return fail;
                if(serverRuntimeLock(name,depth==0)) {
                    if(!info.isFile()) return fail;
                    continue;
                }
            } else if(snapshot?snapshotExcluded(name,depth):privateName(name)) continue;
            const auto path=sub.isEmpty()?name:sub+"/"+name;
            if(!WorldZip::safeName(name) || path.size()>(snapshot?785:800) ||
               (snapshot && path.toUtf8().size()>945) || PackFiles::redirected(info))
                return QStringLiteral("В составе сборки есть ссылка или неподдерживаемое имя файла.");
            const auto key=WorldZip::portableKey(path);
            if(keys.size()>=maxFiles || keys.contains(key))
                return QStringLiteral("В сборке слишком много элементов или есть совпадающие имена.");
            keys.insert(key);
            if(info.isDir()) {
                const auto reason=self(self,path,depth+1);
                if(!reason.isEmpty()) return reason;
            } else {
                if(!info.isFile() || info.size()<0 || info.size()>limit-expected) return sizeProblem;
                expected+=info.size();
                overhead+=76+3*path.toUtf8().size()+128;
                if(expected+overhead+65536>=limit) return sizeProblem;
                files.push_back({path,info.size(),info.lastModified()});
            }
        }
        return {};
    };
    if(snapshot) {
        const auto problem=list(list,{},0);
        if(!problem.isEmpty()) return problem;
    } else {
    QDirIterator top(game,QDir::Dirs|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
    while(top.hasNext()) {
        if(meter.cancelled()) return cancelled;
        top.next();
        const auto info=top.fileInfo();
        if(!folders().contains(info.fileName(),Qt::CaseInsensitive)) continue;
        const auto key=WorldZip::portableKey(info.fileName());
        if(keys.size()>=maxFiles || keys.contains(key) || PackFiles::redirected(info) || !info.isDir()) return fail;
        keys.insert(key);
        const auto reason=list(list,info.fileName(),1);
        if(!reason.isEmpty()) return reason;
    }
    }
    const QStorageInfo disk(target.absolutePath());
    if(server && (!disk.isValid() || !disk.isReady() || disk.bytesAvailable()<expected+overhead+64LL*1024*1024))
        return QStringLiteral("Не удалось подтвердить свободное место для копии сервера.");
    if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 &&
       disk.bytesAvailable()<expected+overhead+65536)
        return QStringLiteral("На диске недостаточно места для ZIP.");
    meter.expected=expected;
#ifdef Q_OS_WIN
        BackupWindowsRead pinned;
        const auto mode=layout==Layout::Instance && std::none_of(files.begin(),files.end(),[](const File &f) {
            for(const auto &part:f.path.split('/')) if(part.endsWith(".lnk",Qt::CaseInsensitive)) return true;
            return false;
        }) ? pinned.begin(game) : BackupWindowsRead::Unsupported;
        if(mode==BackupWindowsRead::Rejected) return fail;
#endif
    QString staged;
    const auto cleanup=qScopeGuard([&]{if(!staged.isEmpty()) QFile::remove(staged);});
    {
        QTemporaryFile output(QDir(parent).filePath(".withercc-share-XXXXXX"));
        if(!output.open()) return fail;
        QVector<Item> items;
        const auto emitBytes=[&](const QByteArray &name,const QByteArray &bytes) {
            if(output.pos()+bytes.size()+name.size()+30>=limit) return false;
            Item e{name,quint32(output.pos()),quint32(bytes.size()),quint32(crc32(0,reinterpret_cast<const Bytef *>(bytes.constData()),uInt(bytes.size())))};
            const auto h=local(e);
            if(output.write(h)!=h.size() || output.write(bytes)!=bytes.size()) return false;
            items.append(std::move(e)); return true;
        };
        if(!server && !emitBytes(snapshot?"wither-backup.json":"wither-share.json",QJsonDocument(manifest).toJson(QJsonDocument::Compact))) return fail;
        for(const auto &name:dirs) { if(meter.cancelled()) return cancelled; if(!emitBytes(name,{})) return fail; }
        QByteArray buffer(131072,Qt::Uninitialized);
        QJsonArray inventory;

        for(const auto &spec:files) {
            if(meter.cancelled()) return cancelled;
            const auto path=QDir(game).filePath(spec.path);
            const auto matches=[&] {
                const QFileInfo f(path);
                return f.isFile() && f.size()==spec.size && f.lastModified()==spec.modified && !PackFiles::redirected(f) &&
                       PackFiles::plainDirectoryTree(f.absolutePath());
            };
            const auto changed=QStringLiteral("Файл сборки изменился или недоступен. Закрой игру и повтори сохранение.");
            QFile input(path);
#ifdef Q_OS_WIN
            if(mode==BackupWindowsRead::Ready){
                if(!pinned.open(input,spec.path,spec.size,spec.modified)) return changed;
            }else
#endif
            if(!matches() || !input.open(QIODevice::ReadOnly)) return changed;
            if(server && !singleServerFile(input)) return QStringLiteral("В папке сервера обнаружена файловая ссылка.");
            Item e{prefix+spec.path.toUtf8(),quint32(output.pos()),quint32(spec.size),0,quint16(snapshot?8:0),0};
            const auto placeholder=local(e);
            if(output.write(placeholder)!=placeholder.size()) return fail;
            z_stream stream{};
            if(snapshot && deflateInit2(&stream,3,Z_DEFLATED,-MAX_WBITS,8,Z_DEFAULT_STRATEGY)!=Z_OK) return fail;
            const auto finishStream=qScopeGuard([&]{if(snapshot) deflateEnd(&stream);});
            QByteArray zipped(snapshot?131072:0,Qt::Uninitialized);
            const auto compress=[&](const char *bytes,qint64 count,int flush) {
                stream.next_in=reinterpret_cast<Bytef *>(const_cast<char *>(bytes));
                stream.avail_in=uInt(count);
                do {
                    if(meter.cancelled()) return false;
                    stream.next_out=reinterpret_cast<Bytef *>(zipped.data());
                    stream.avail_out=uInt(zipped.size());
                    const auto step=deflate(&stream,flush);
                    const auto length=zipped.size()-stream.avail_out;
                    if((step!=Z_OK && step!=Z_STREAM_END) || output.pos()+length>=limit ||
                       output.write(zipped.constData(),length)!=length) return false;
                    if(step==Z_STREAM_END) return true;
                } while(stream.avail_in || flush==Z_FINISH);
                return true;
            };
            QCryptographicHash sha(QCryptographicHash::Sha256);
            qint64 remaining=spec.size;
            while(remaining>0) {
                if(meter.cancelled()) return cancelled;
                const auto n=input.read(buffer.data(),qMin<qint64>(buffer.size(),remaining));
                if(n<=0) return changed;
                const QByteArrayView data(buffer.constData(),n);
                sha.addData(data);
                e.crc=quint32(crc32(e.crc,reinterpret_cast<const Bytef *>(data.data()),uInt(n)));
                if(snapshot?!compress(data.data(),n,Z_NO_FLUSH):output.write(data.data(),n)!=n)
                    return meter.cancelled()?cancelled:fail;
                meter.copied.fetch_add(n);
                remaining-=n;
            }
            if(snapshot && !compress(nullptr,0,Z_FINISH)) return meter.cancelled()?cancelled:fail;
#ifdef Q_OS_WIN
            if(mode==BackupWindowsRead::Ready){
                if(!input.atEnd() || !pinned.verify(input,spec.path,spec.size,spec.modified)) return changed;
            }else
#endif
            if(!matches() || !input.atEnd() || (server && !singleServerFile(input))) return changed;
            const auto end=output.pos();
            if(snapshot) e.compressed=quint32(end-e.pos-placeholder.size());
            const auto header=local(e);
            if(!output.seek(e.pos) || output.write(header)!=header.size() || !output.seek(end)) return fail;
            items.append(e);
            if(!server) inventory.append(QJsonObject{{"Path",spec.path},{"Size",spec.size},
                {"Sha256",QString::fromLatin1(sha.result().toHex())}});
        }
        if(meter.cancelled()) return cancelled;
        if(snapshot) {
#ifdef Q_OS_WIN
            if(mode==BackupWindowsRead::Ready && !pinned.current(game)) return fail;
#endif
            const auto priorFiles=std::exchange(files,{});
            const auto priorDirs=std::exchange(dirs,{});
            expected=0; overhead=0; walked=0; keys.clear();
            const auto current=list(list,{},0);
            if(!current.isEmpty()) return current;
            const auto changed=QStringLiteral("Содержимое сборки менялось во время копирования. Попробуй ещё раз.");
            if(files.size()!=priorFiles.size() || dirs.size()!=priorDirs.size() ||
               QSet<QByteArray>(dirs.cbegin(),dirs.cend())!=QSet<QByteArray>(priorDirs.cbegin(),priorDirs.cend())) return changed;
            QHash<QString,QPair<qint64,QDateTime>> again;
            for(const auto &spec:files) again.insert(spec.path,{spec.size,spec.modified});
            for(const auto &spec:priorFiles) {
                if(meter.cancelled()) return cancelled;
                if(!again.contains(spec.path) || again.value(spec.path)!=qMakePair(spec.size,spec.modified)) return changed;
            }
        }
        const auto json=QJsonDocument(inventory).toJson(QJsonDocument::Compact);
        if(!server && (json.size()>32*1024*1024 || !emitBytes("wither-files.json",json))) return sizeProblem;
        const auto centralStart=output.pos();
        for(const auto &item:items) {
            if(meter.cancelled()) return cancelled;
            const auto bytes=central(item);
            if(output.pos()+bytes.size()+22>=limit || output.write(bytes)!=bytes.size()) return fail;
        }
        QByteArray end;
        put32(end,0x06054b50); put16(end,0); put16(end,0); put16(end,quint16(items.size()));
        put16(end,quint16(items.size())); put32(end,quint32(output.pos()-centralStart));
        put32(end,quint32(centralStart)); put16(end,0);
        if(output.write(end)!=end.size() || !output.flush()) return fail;
        staged=output.fileName();
        output.setAutoRemove(false);
    }
    if((snapshot || privateTemporary) ? meter.cancelled() : !meter.beginCommit()) return cancelled;
#ifdef Q_OS_WIN
    if(mode==BackupWindowsRead::Ready && !pinned.current(game)) return fail;
#endif
    if(!PackFiles::plainDirectoryTree(parent) || !PackFiles::publishNewLocalFile(staged,target.absoluteFilePath())) {
        const QFileInfo now(target.absoluteFilePath());
        return now.exists() || PackFiles::redirected(now) ? occupied : fail;
    }
    return {};
}
inline QString write(const QString &instance,const QUrl &to,const QJsonObject &manifest,ContentTransfer &meter,bool snapshot=false) {
    return writeArchive(instance,to,manifest,meter,snapshot?Layout::Instance:Layout::Share);
}
}
