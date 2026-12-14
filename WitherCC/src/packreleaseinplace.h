#pragma once
#include "pinnedmodpack.h"
#include <QSaveFile>

namespace PackReleaseInPlace {
struct Entry {
    QString name;
    qint64 size=-1;
    QDateTime stamp;
    QByteArray hash;
    bool dir() const { return size<0; }
};
using Tree=QMap<QString,Entry>;
inline QString instances(const QString &root) { return QDir(root).filePath("instances"); }
inline QString slot(const QString &root,const QString &id) { return PackFiles::instancePath(root,id); }
inline QString transaction(const QString &root,const QString &id) {
    return QDir(instances(root)).filePath(".withercc-release-"+id);
}
inline QString path(const QString &root,const QString &name) { return QDir(root).filePath(name); }
inline QString failure() { return QStringLiteral("Не удалось безопасно обновить сборку. Проверь исходные файлы и резервную копию."); }
inline bool present(const QString &file) {
    const QFileInfo f(file);return f.exists() || PackFiles::redirected(f);
}
inline QByteArray digest(const QString &file,ContentTransfer &meter) {
    QFile f(file);
    if(!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash sha(QCryptographicHash::Sha256);
    while(!f.atEnd()) {
        if(meter.cancelled()) return {};
        const auto block=f.read(256*1024);
        if(block.isEmpty()) return {};
        sha.addData(block);
    }
    return f.error()==QFileDevice::NoError?sha.result():QByteArray{};
}
inline bool inventory(const QString &root,Tree &out,ContentTransfer &meter,bool verify) {
    if(root.isEmpty() || !PackFiles::plainDirectoryTree(root)) return false;
    constexpr qint64 limit=32LL*1024*1024*1024;
    qint64 bytes=0;
    const auto visit=[&](auto &&self,const QString &base,int depth)->bool {
        const auto directory=path(root,base);
        if(depth>32 || !PackFiles::plainDirectoryTree(directory) || !QFileInfo(directory).isReadable()) return false;
        QDirIterator rows(directory,QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System);
        while(rows.hasNext()) {
            if(meter.cancelled() || out.size()>=100000) return false;
            rows.next();
            const auto leaf=rows.fileName(), rel=base.isEmpty()?leaf:base+"/"+leaf;
            const auto key=WorldZip::portableKey(rel);
            const auto f=rows.fileInfo();
            if(rel.size()>800 || !WorldZip::safeName(leaf) || PackFiles::redirected(f) || out.contains(key)) return false;
            // Do not copy Minecraft's process lock. Refuse an actively held world lock.
            if(key.startsWith("game/saves/") && key.endsWith("/session.lock") && f.isFile()) {
#ifdef Q_OS_WIN
                const auto lock=CreateFileW(QDir::toNativeSeparators(f.absoluteFilePath()).toStdWString().c_str(),
                    GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
                if(lock==INVALID_HANDLE_VALUE) return false;
                CloseHandle(lock);
#endif
                continue;
            }
            if(f.isDir()) {
                out.insert(key,{rel,-1,{},{}});
                if(!self(self,rel,depth+1)) return false;
            } else if(f.isFile()) {
                const auto size=f.size();
                if(size<0 || size>limit-bytes) return false;
                bytes+=size;
                const auto hash=verify?digest(f.absoluteFilePath(),meter):QByteArray{};
                const QFileInfo now(f.absoluteFilePath());
                if((verify && hash.isEmpty()) || now.size()!=size || now.lastModified()!=f.lastModified() ||
                   PackFiles::redirected(now) || !now.isFile()) return false;
                out.insert(key,{rel,size,f.lastModified(),hash});
            } else return false;
        }
        return true;
    };
    return visit(visit,{},0);
}
inline bool sameSnapshot(const QString &root,const Tree &prior,ContentTransfer &meter) {
    Tree now;
    if(!inventory(root,now,meter,false) || now.size()!=prior.size()) return false;
    for(auto at=prior.cbegin();at!=prior.cend();++at) {
        const auto seen=now.constFind(at.key());
        if(seen==now.cend() || seen->name!=at->name || seen->size!=at->size || seen->stamp!=at->stamp) return false;
    }
    return true;
}
inline bool userSettings(const QString &key) {
    const auto top=key.section('/',1,1);
    return key.startsWith("game/") &&
        (top=="saves" || top=="config" || top=="defaultconfigs" || top=="screenshots" ||
         top=="servers.dat" || top=="servers.dat_old" || top=="options.txt" || top=="optionsshaders.txt");
}
inline bool write(const QString &f,const QJsonObject &o) {
    QSaveFile out(f);out.setDirectWriteFallback(false);
    const auto bytes=QJsonDocument(o).toJson(QJsonDocument::Compact);
    return !PackFiles::redirected(QFileInfo(f)) && bytes.size()<=8*1024*1024 && out.open(QIODevice::WriteOnly) &&
        out.write(bytes)==bytes.size() && out.commit();
}
inline QJsonObject read(const QString &f,qint64 cap) {
    QFile file(f);const QFileInfo info(f);
    if(!info.isFile() || PackFiles::redirected(info) || !file.open(QIODevice::ReadOnly) || file.size()>cap) return {};
    const auto bytes=file.read(cap+1);
    return file.atEnd() && bytes.size()<=cap?QJsonDocument::fromJson(bytes).object():QJsonObject{};
}
inline bool copy(const QString &from,const QString &to,const Entry &row,ContentTransfer &meter) {
    QFile src(from),dst(to);
    if(meter.cancelled() || PackFiles::redirected(QFileInfo(from)) || !PackFiles::plainDirectoryTree(QFileInfo(from).absolutePath()) ||
       !src.open(QIODevice::ReadOnly) || !QDir().mkpath(QFileInfo(to).absolutePath()) ||
       !dst.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return false;
    QCryptographicHash sha(QCryptographicHash::Sha256);
    qint64 size=0;
    while(!src.atEnd()) {
        if(meter.cancelled()) return false;
        const auto b=src.read(256*1024);
        if(b.isEmpty() || b.size()>row.size-size || dst.write(b)!=b.size()) return false;
        size+=b.size();sha.addData(b);meter.copied.fetch_add(b.size());
    }
    if(size!=row.size || sha.result()!=row.hash || !dst.flush() ||
       !dst.setFileTime(row.stamp,QFileDevice::FileModificationTime)) return false;
    dst.close();
    return digest(to,meter)==row.hash;
}

struct Prepared { QString error,build; std::shared_ptr<QTemporaryDir> stage; Tree original; };
inline Prepared merge(const QString &root,const QString &id,const QString &oldRoot,const QString &nextRoot,
                      const QString &build,ContentTransfer &meter) {
    const auto fail=[](const QString &reason){return Prepared{reason};};
    const auto original=slot(root,id);
    Tree current,previous,incoming;
    if(!PackFiles::isCanonicalId(id) || !inventory(original,current,meter,true) ||
       !inventory(oldRoot,previous,meter,true) || !inventory(nextRoot,incoming,meter,true)) return fail(failure());
    if(!current.contains("game") || !current.value("game").dir()) return fail(failure());
    // Known protected payload: stored catalog-side receipts are generated from the new archive below.
    const QSet<QString> receipts={"import-pending.json","import-verified.json"};
    const QSet<QString> locks={".withercc-restore.json",".withercc-restore.lock","package-transaction.json"};
    for(const auto &key:locks) if(current.contains(key)) return fail(failure());
    struct Selection { Entry entry; bool newRelease; };
    QMap<QString,Selection> plan;
    QSet<QString> preserved;
    const auto conflict=[&](const QString &name){
        return fail(QStringLiteral("Обновление конфликтует с локальным файлом: %1. Сборка не изменена.").arg(name.left(140)));
    };
    bool modsChanged=false;
    for(auto it=incoming.cbegin();it!=incoming.cend();++it) {
        const auto before=previous.constFind(it.key());
        if(it.key().startsWith("game/mods/") && !it->dir() && (before==previous.cend() || before->hash!=it->hash)) modsChanged=true;
    }
    // An absent required upstream mod can be an intentional manual disable.
    for(auto it=previous.cbegin();it!=previous.cend();++it)
        if(!it->dir() && it.key().startsWith("game/mods/") && !current.contains(it.key()) &&
           (modsChanged || incoming.contains(it.key()))) return conflict(it->name);
    for(auto it=current.cbegin();it!=current.cend();++it) {
        if(receipts.contains(it.key()) || it.key()==".withercc-release-ready.json") continue;
        const auto old=previous.constFind(it.key()), next=incoming.constFind(it.key());
        if(modsChanged && !it->dir() && it.key().startsWith("game/mods/") &&
           (it.key().endsWith(".disabled") || it.key().endsWith(".off"))) return conflict(it->name);
        const bool managed=old!=previous.cend() && !old->dir() && !it->dir() && old->hash==it->hash && old->name==it->name;
        if(userSettings(it.key())) {
            if(next!=incoming.cend() && (next->dir()!=it->dir() || next->name!=it->name)) return conflict(it->name);
            plan.insert(it.key(),{*it,false});
            if(!it->dir()) preserved.insert(it.key());
        } else if(next!=incoming.cend()) {
            if(next->name!=it->name || next->dir()!=it->dir()) return conflict(it->name);
            if(it->dir() || managed || next->hash==it->hash) plan.insert(it.key(),{*next,true});
            else if(old!=previous.cend() && old->hash==next->hash) return conflict(it->name);
            else return conflict(it->name);
        } else if(!managed) plan.insert(it.key(),{*it,false});
    }
    for(auto it=incoming.cbegin();it!=incoming.cend();++it)
        if(!receipts.contains(it.key()) && !plan.contains(it.key())) plan.insert(it.key(),{*it,true});
    if(!incoming.contains("import-pending.json") || !incoming.contains("import-verified.json")) return fail(failure());
    qint64 total=0;
    for(const auto &item:plan) {
        if(item.entry.size>0) total+=item.entry.size;
        if(total>32LL*1024*1024*1024) return fail(failure());
    }
    const QStorageInfo disk(instances(root));
    if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<total+16*1024*1024)
        return fail(QStringLiteral("Недостаточно места для обновления и сохранения предыдущей сборки."));
    auto stage=std::make_shared<QTemporaryDir>(QDir(instances(root)).filePath(".withercc-release-stage-XXXXXX"));
    const auto out=stage->filePath("instance");
    if(!stage->isValid() || !QDir().mkdir(out)) return fail(failure());
    meter.expected=total;meter.copied=0;
    for(const auto &item:plan) {
        if(meter.cancelled()) return fail(ContentTransfer::cancelMessage());
        const auto to=path(out,item.entry.name);
        if(item.entry.dir()) { if(!QDir().mkpath(to)) return fail(failure()); }
        else if(!copy(path(item.newRelease?nextRoot:original,item.entry.name),to,item.entry,meter)) return fail(failure());
    }
    auto pending=read(path(nextRoot,"import-pending.json"),8*1024*1024);
    auto verified=read(path(nextRoot,"import-verified.json"),8*1024*1024);
    if(!pending["Required"].isArray() || !verified["Files"].isObject()) return fail(failure());
    QJsonArray required;
    for(const auto &value:pending["Required"].toArray())
        if(!preserved.contains(WorldZip::portableKey("game/"+value.toObject()["Path"].toString()))) required.append(value);
    pending["Required"]=required;
    auto files=verified["Files"].toObject();
    for(const auto &rel:files.keys()) {
        if(preserved.contains(WorldZip::portableKey("game/"+rel))) {files.remove(rel);continue;}
        auto receipt=files.value(rel).toObject();
        receipt["Stamp"]=QFileInfo(path(out,"game/"+rel)).lastModified().toUTC().toString(Qt::ISODateWithMs);
        files[rel]=receipt;
    }
    verified["Files"]=files;
    if(!write(path(out,"import-pending.json"),pending) || !write(path(out,"import-verified.json"),verified) ||
       !sameSnapshot(original,current,meter)) return fail(failure());
    return {{},build,stage,std::move(current)};
}
inline bool recover(const QString &root,const QString &id,const QJsonObject &pin) {
    if(!PackFiles::isCanonicalId(id)) return false;
    const auto tx=transaction(root,id), target=slot(root,id);
    if(!present(tx)) return true;
    if(target.isEmpty()) return false;
    if(!PackFiles::plainDirectoryTree(tx)) return false;
    const auto info=read(path(tx,"transaction.json"),8192);
    const auto nonce=info["Nonce"].toString();
    const auto oldPin=info["Old"].toObject(), next=info["New"].toObject();
    if(info["Id"]!=id || !PackFiles::isCanonicalId(nonce) || !PackFiles::validSource(oldPin) ||
       !PackFiles::validSource(next) || oldPin==next || (pin!=oldPin && pin!=next)) return false;
    const auto original=path(tx,"original"), receipt=path(target,".withercc-release-ready.json");
    const auto moved=present(target) && PackFiles::plainDirectoryTree(target) && read(receipt,512)["Nonce"]==nonce;
    if(pin==oldPin) {
        if(moved && (!PackFiles::plainDirectoryTree(original) || !PackShareImport::directoryMove(target,path(tx,"rejected"))))
            return false;
        if(!present(target) && !PackShareImport::directoryMove(original,target)) return false;
        if(!PackFiles::plainDirectoryTree(target) || present(original)) return false;
    } else if(!moved || !PackFiles::plainDirectoryTree(original)) return false;
    const auto retained=QDir(instances(root)).filePath(".withercc-release-backup-"+nonce);
    return PackShareImport::directoryMove(tx,retained);
}
inline QString commit(const QString &root,const QString &id,const QJsonObject &oldPin,const QJsonObject &newPin,
                      const Prepared &ready,ContentTransfer &meter,const std::function<bool()> &publish) {
    if(!PackFiles::isCanonicalId(id) || !PackFiles::validSource(oldPin) || !PackFiles::validSource(newPin) ||
       oldPin==newPin || !ready.stage || !publish || present(transaction(root,id)) ||
       !sameSnapshot(slot(root,id),ready.original,meter)) return failure();
    if(!meter.beginCommit()) return ContentTransfer::cancelMessage();
    const auto target=slot(root,id), tx=transaction(root,id), from=ready.stage->filePath("instance");
    const auto nonce=QUuid::createUuid().toString(QUuid::WithoutBraces);
    if(!write(path(from,".withercc-release-ready.json"),{{"Nonce",nonce}}) || !QDir().mkdir(tx))
        return failure();
    if(!write(path(tx,"transaction.json"),{{"Id",id},{"Nonce",nonce},{"Old",oldPin},{"New",newPin}})) {
        QDir().rmdir(tx);return failure();
    }
    if((QFileInfo(target).fileName()!=id && !PackFiles::bindInstanceOwner(from,id)) ||
       !PackShareImport::directoryMove(target,path(tx,"original")) || !PackShareImport::directoryMove(from,target) || !publish()) {
        recover(root,id,oldPin);
        return failure();
    }
    // The catalog already points to the new revision. Repeat this on next open if housekeeping cannot finish.
    recover(root,id,newPin);
    return {};
}
} // namespace PackReleaseInPlace
