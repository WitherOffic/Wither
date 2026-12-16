#pragma once
#include "serverprismimport.h"
#include "servermrpack.h"

namespace ServerContentZip {
inline QString relativeContent(const QString &path,bool config,bool trustedKubeJs,QString &root) {
    const auto parts=path.split('/');
    for(qsizetype i=0;i<parts.size()-1 && i<3;++i) {
        const auto top=parts[i];
        if(top!="mods" && top!="config" && top!="kubejs")continue;
        const auto rel=parts.mid(i).join('/');
        const auto lower=rel.toLower();
        if(!PackReadiness::safeRelative(rel) || !ServerMrpack::allowed(rel))return {};
        if(top=="mods" && (parts.size()-i!=2 || !lower.endsWith(".jar")))return {};
        if(top=="kubejs"){
            if(!trustedKubeJs || parts.size()-i<3)return {};
            const auto group=parts[i+1];
            if(group=="server_scripts" || group=="startup_scripts"){
                if(!lower.endsWith(".js"))return {};
            }else if(group=="assets" || group=="data" || group=="config"){
                if(!(lower.endsWith(".json") || lower.endsWith(".json5") || lower.endsWith(".properties") ||
                     lower.endsWith(".png") || lower.endsWith(".ogg") || lower.endsWith(".txt") ||
                     lower.endsWith(".snbt") || lower.endsWith(".nbt")))return {};
            }else return {};
        }
        if(top=="config"){
            if(!config || !(lower.endsWith(".json") || lower.endsWith(".json5") || lower.endsWith(".toml") ||
               lower.endsWith(".cfg") || lower.endsWith(".properties") || lower.endsWith(".yml") ||
               lower.endsWith(".yaml") || lower.endsWith(".txt") || lower.endsWith(".snbt")))return {};
        }
        root=parts.first(i).join('/');
        return rel;
    }
    return {};
}
inline VanillaPrepare::Result transfer(const QString &path,const QString &stage,bool unknown,bool config,bool trustedKubeJs,ContentTransfer &task) {
    const auto fail=[](const QString &message){return VanillaPrepare::Result{message};};
    const auto cancelled=ContentTransfer::cancelMessage();
    const auto invalid=QStringLiteral("Invalid or ambiguous server content ZIP.");
    const auto io=QStringLiteral("Could not verify or copy a file from the server content ZIP.");
    const QFileInfo original(path);
    QFile file(path);
    if(!original.isAbsolute() || !original.isFile() || original.suffix().compare("zip",Qt::CaseInsensitive)!=0 ||
       PackFiles::redirected(original) || !PackFiles::plainDirectoryTree(original.absolutePath()) ||
       !PackFiles::plainDirectoryTree(stage) || !file.open(QIODevice::ReadOnly))return fail(invalid);
    WorldZip::Layout layout;
    if(!WorldZip::inspect(file,layout,task,false))return fail(task.cancelled()?cancelled:invalid);
    const auto before=PackExternalImport::snapshot(file,original,task);
    if(before.isEmpty())return fail(task.cancelled()?cancelled:invalid);
    struct Row { const WorldZip::Entry *entry; QString rel; };
    QList<Row> rows;
    QSet<QString> roots;
    QHash<QString,QString> spelling;
    qint64 size=0;
    for(const auto &row:layout.entries){
        if(task.cancelled())return fail(cancelled);
        if(row.directory)continue;
        QString root;
        const auto rel=relativeContent(row.path,config,trustedKubeJs,root);
        if(rel.isEmpty())continue;
        roots.insert(root);
        if(rows.size()>=5000 || row.size>256*1024*1024 || row.size>WorldZip::ByteLimit-size)return fail(invalid);
        QString part=rel;
        const auto leaf=WorldZip::portableKey(rel);
        if(spelling.contains(leaf))return fail(invalid);
        while(!part.isEmpty()){
            const auto key=WorldZip::portableKey(part);
            if(spelling.contains(key) && spelling.value(key)!=part)return fail(invalid);
            spelling.insert(key,part);
            part=part.contains('/')?part.section('/',0,-2):QString{};
        }
        rows.append({&row,rel});
        size+=row.size;
    }
    if(roots.size()!=1 || rows.isEmpty())return fail(invalid);
    int copied=0;
    qint64 written=0;
    const QDir output(stage);
    task.expected=size;task.copied=0;
    for(const auto &row:rows){
        if(task.cancelled())return fail(cancelled);
        const auto dest=output.filePath(row.rel);
        const QFileInfo info(dest);
        if(info.exists() || PackFiles::redirected(info) || !QDir().mkpath(info.absolutePath()) ||
           !PackFiles::plainDirectoryTree(info.absolutePath()))return fail(io);
        QTemporaryFile temp(output.filePath(".wither-content-XXXXXX"));
        if(!temp.open() || !WorldZip::extractFile(file,temp,*row.entry,task,written) || !temp.flush())return fail(task.cancelled()?cancelled:io);
        if(row.rel.startsWith("mods/")){
            const auto side=ServerPrismImport::classify(temp,task);
            if(task.cancelled())return fail(cancelled);
            if(side==ServerPrismImport::Side::Invalid)return fail(io);
            if(side==ServerPrismImport::Side::Client || (side==ServerPrismImport::Side::Unknown && !unknown))continue;
        }
        temp.close();
        if(!temp.rename(dest))return fail(io);
        temp.setAutoRemove(false);
        ++copied;
    }
    if(!copied)return fail(QStringLiteral("No server-compatible files were selected from this ZIP."));
    if(PackExternalImport::snapshot(file,original,task)!=before)return fail(task.cancelled()?cancelled:io);
    return {{},0,copied};
}
}