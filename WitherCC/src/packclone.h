#pragma once
#include "packshareimport.h"

namespace PackClone {
struct Stage { std::shared_ptr<QTemporaryDir> directory; QString error; qsizetype files=0; };
struct Entry { QString relative; qint64 size; QDateTime modified; };
inline QString cancelled() { return QStringLiteral("Копирование отменено. Оригинал не изменён."); }
inline Stage prepareGame(const QString &root,const QString &id,bool worlds,ContentTransfer &meter,
                          const QString &externalGame={}) {
    const auto fail=[](const QString &reason) {return Stage{{},reason,0};};
    const auto inaccessible=QStringLiteral("Не удалось безопасно прочитать файлы сборки.");
    const auto changed=QStringLiteral("Файлы сборки изменились или не читаются. Повтори копирование после закрытия игры.");
    const auto writeError=QStringLiteral("Не удалось записать копию. Проверь свободное место и доступ к папке.");
    if(meter.cancelled()) return fail(cancelled());
    if(!PackFiles::isCanonicalId(id) || !PackFiles::plainDirectoryTree(root)) return fail(inaccessible);
    const auto instances=QDir(root).filePath("instances");
    if(PackFiles::redirected(QFileInfo(instances)) || !QDir().mkpath(instances) ||
       !PackFiles::plainDirectoryTree(instances)) return fail(inaccessible);
    const auto instance=PackFiles::instancePath(root,id);
    if(instance.isEmpty()) return fail(inaccessible);
    const auto game=externalGame.isEmpty()?QDir(instance).filePath("game"):externalGame;
    const bool external=!externalGame.isEmpty();
    if(external && !PackFiles::plainDirectoryTree(game)) return fail(inaccessible);
    if(PackFiles::redirected(QFileInfo(instance)) || (QFileInfo::exists(instance) && !PackFiles::plainDirectoryTree(instance)) ||
       PackFiles::redirected(QFileInfo(game))) return fail(inaccessible);
    auto stage=std::make_shared<QTemporaryDir>(QDir(instances).filePath(".withercc-clone-XXXXXX"));
    const auto target=stage->filePath("instance/game");
    if(!stage->isValid() || !QDir().mkpath(target)) return fail(writeError);
    if(!QFileInfo::exists(game)) return {stage,{},0};
    static const QSet<QString> worldsOnly={"saves","backups","simplebackups","ftbbackups"};
    static const QSet<QString> localSettings={"options.txt","optionsshaders.txt","servers.dat","servers.dat_old","screenshots"};
    constexpr qint64 cap=32LL*1024*1024*1024;
    QStringList folders;
    QVector<Entry> files;
    QSet<QString> keys;
    qint64 total=0;
    int walked=0;
    const auto visit=[&](auto &&self,const QString &sub,int depth)->QString {
        const auto absolute=QDir(game).filePath(sub);
        if(meter.cancelled()) return cancelled();
        if(depth>32 || !PackFiles::plainDirectoryTree(absolute) || !QFileInfo(absolute).isReadable()) return inaccessible;
        QDirIterator entries(absolute,QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
        while(entries.hasNext()) {
            if(meter.cancelled()) return cancelled();
            entries.next();
            if(external) meter.scannedFiles=walked+1;
            if(++walked>100000) return QStringLiteral("Копия превышает лимит в 100 000 элементов.");
            const auto info=entries.fileInfo();
            const auto name=info.fileName(), key=name.toCaseFolded();
            if(external) {
                if(depth==0 && !PackShareZip::folders().contains(key) && !localSettings.contains(key) && key!="saves") continue;
                static const QRegularExpression excluded(QStringLiteral(
                    R"((?i)\A(?:(?:oauth|tokens?|credentials?|passwords?|secrets?)(?:\..*)?|cache|.+\.(?:exe|dll|msi|lnk|url|ps1|bat|cmd|sh))\z)"));
                if(excluded.match(name).hasMatch()) continue;
            }
            if(depth==0 && worldsOnly.contains(key)) { if(!worlds) continue; }
            else if(!(depth==0 && localSettings.contains(key)) && PackShareZip::privateName(name)) continue;
            const auto relative=sub.isEmpty()?name:sub+"/"+name;
            const auto relativeKey=WorldZip::portableKey(relative);
            if(relative.size()>800 || !WorldZip::safeName(name) || PackFiles::redirected(info) ||
               keys.contains(relativeKey)) return inaccessible;
            keys.insert(relativeKey);
            if(info.isDir()) {
#ifdef Q_OS_WIN
                if(external && depth==1 && sub.compare("saves",Qt::CaseInsensitive)==0) {
                    const auto lock=QDir(info.absoluteFilePath()).filePath("session.lock");
                    const QFileInfo guard(lock);
                    if(PackFiles::redirected(guard)) return inaccessible;
                    if(guard.exists()) {
                        const HANDLE probe=CreateFileW(QDir::toNativeSeparators(lock).toStdWString().c_str(),
                            GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
                        if(probe==INVALID_HANDLE_VALUE) return QStringLiteral("Закрой Minecraft перед переносом мира.");
                        CloseHandle(probe);
                    }
                }
#endif
                folders.append(relative);
                const auto problem=self(self,relative,depth+1);
                if(!problem.isEmpty()) return problem;
            } else if(info.isFile()) {
                const auto size=info.size();
                if(size<0 || size>cap-total) return QStringLiteral("Копия превышает лимит в 32 ГиБ.");
                total+=size;
                files.append({relative,size,info.lastModified()});
            } else return inaccessible;
        }
        return {};
    };
    const auto problem=visit(visit,{},0);
    if(!problem.isEmpty()) return fail(problem);
    const QStorageInfo disk(instances);
    if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<total)
        return fail(QStringLiteral("Недостаточно места для копии сборки."));
    meter.expected=total;
    for(const auto &rel:folders) {
        if(meter.cancelled()) return fail(cancelled());
        if(!QDir().mkpath(QDir(target).filePath(rel))) return fail(writeError);
    }
    const auto stable=[](const QFileInfo &info,const Entry &item) {
        return info.isFile() && !PackFiles::redirected(info) && PackFiles::plainDirectoryTree(info.absolutePath()) &&
            info.size()==item.size && info.lastModified()==item.modified;
    };
    QByteArray buffer(256*1024,Qt::Uninitialized);
    for(const auto &item:files) {
        if(meter.cancelled()) return fail(cancelled());
        const auto source=QDir(game).filePath(item.relative);
        const auto destination=QDir(target).filePath(item.relative);
        QFile input(source), output(destination);
        if(!stable(QFileInfo(source),item) || !input.open(QIODevice::ReadOnly)) return fail(changed);
        if(!output.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return fail(writeError);
        qint64 remaining=item.size;
        while(remaining) {
            if(meter.cancelled()) return fail(cancelled());
            const auto n=input.read(buffer.data(),qMin<qint64>(buffer.size(),remaining));
            if(n<=0) return fail(changed);
            if(output.write(buffer.constData(),n)!=n) return fail(writeError);
            remaining-=n; meter.copied.fetch_add(n);
        }
        if(!input.atEnd() || !stable(QFileInfo(source),item)) return fail(changed);
        if(!output.flush()) return fail(writeError);
        output.close();
        if(QFileInfo(destination).size()!=item.size) return fail(writeError);
    }
    if(external) meter.verifying=true;
    for(const auto &item:files) {
        if(meter.cancelled()) return fail(cancelled());
        const auto source=QDir(game).filePath(item.relative);
        if(!stable(QFileInfo(source),item)) return fail(changed);
        if(external) {
            QFile in(source), out(QDir(target).filePath(item.relative));
            QCryptographicHash left(QCryptographicHash::Sha256),right(QCryptographicHash::Sha256);
            if(!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::ReadOnly) ||
               !left.addData(&in) || !right.addData(&out) || left.result()!=right.result()) return fail(changed);
            ++meter.verifiedFiles;
        }
    }
    return {stage,{},files.size()};
}
inline Stage prepare(const QString &root,const QString &id,bool worlds,ContentTransfer &meter) {
    return prepareGame(root,id,worlds,meter);
}
}
