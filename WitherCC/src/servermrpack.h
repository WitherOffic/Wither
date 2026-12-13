#pragma once
#include "packexternalimport.h"
#include "vanillaprepare.h"
#include "forgeserverprep.h"

namespace ServerMrpack {
inline bool allowed(const QString &path,bool manifestRequired=false) {
    const auto parts=path.split('/');
    const auto first=parts.value(0).toCaseFolded();
    return path.size()<=800 && (parts.size()>=2 || first=="mods" || first=="config") &&
        PackExternalImport::allowed(path,parts.size()==1) &&
        (first!="resourcepacks" || manifestRequired) && first!="shaderpacks" && first!="texturepacks" &&
        !path.startsWith("config/yosbr/",Qt::CaseInsensitive) && path.compare("config/yosbr",Qt::CaseInsensitive)!=0 &&
        std::all_of(parts.cbegin(),parts.cend(),[](const auto &part){
            const auto leaf=part.toCaseFolded();
            return !leaf.startsWith("wither-") && leaf!="eula.txt" && leaf!="server.properties" &&
                !leaf.endsWith(".exe") && !leaf.endsWith(".dll") && !leaf.endsWith(".bat") && !leaf.endsWith(".cmd") && !leaf.endsWith(".ps1");
        });
}
inline VanillaPrepare::Result install(const QString &archive,const QString &destination,
                                      const VanillaPrepare::Source &official,const ContentDownload::Source &download,
                                      ContentTransfer &meter,const QStringList &javaHomes={},
                                      const QStringList &expectedGames={},const QStringList &expectedLoaders={}) {
    using Result=VanillaPrepare::Result;
    const auto invalid=QStringLiteral("Некорректный архив или манифест Modrinth.");
    const auto conflict=QStringLiteral("Серверные слои содержат конфликт имён файлов.");
    const auto changed=QStringLiteral("Архив изменился во время подготовки. Выбери его снова.");
    const auto cancelled=ContentTransfer::cancelMessage();
    const auto fail=[](const QString &text){return Result{text};};
    const QFileInfo original(archive);
    QFile file(archive);
    if(!original.isAbsolute() || !original.isFile() || original.suffix().compare("mrpack",Qt::CaseInsensitive)!=0 ||
       PackFiles::redirected(original) || !PackFiles::plainDirectoryTree(original.absolutePath()) || !file.open(QIODevice::ReadOnly))
        return fail(invalid);
    const auto fingerprint=PackExternalImport::snapshot(file,original,meter);
    WorldZip::Layout layout;
    if(fingerprint.isEmpty() || !WorldZip::inspect(file,layout,meter,false)) return fail(meter.cancelled()?cancelled:invalid);
    const auto found=std::find_if(layout.entries.cbegin(),layout.entries.cend(),[](const auto &entry){
        return !entry.directory && entry.path=="modrinth.index.json";
    });
    QBuffer manifest; qint64 manifestRead=0;
    if(found==layout.entries.cend() || found->size>8*1024*1024 || !manifest.open(QIODevice::WriteOnly) ||
       !WorldZip::extract(file,manifest,*found,meter,manifestRead)) return fail(meter.cancelled()?cancelled:invalid);
    const auto data=QJsonDocument::fromJson(manifest.data()).object();
    const auto dependencies=data["dependencies"].toObject();
    const auto version=dependencies["minecraft"].toString();
    if(data["game"]!="minecraft" || data["formatVersion"].toInt(-1)!=1 || !data["files"].isArray() ||
       !data["dependencies"].isObject() || !FabricProfile::safeVersion(version) || !download)
        return fail(invalid);
    QString loader, forgeFamily;
    auto family=FabricProfile::Family::Fabric;
    if(dependencies.size()==2 && dependencies.contains("fabric-loader")) loader=dependencies["fabric-loader"].toString();
    else if(dependencies.size()==2 && dependencies.contains("quilt-loader")){
        loader=dependencies["quilt-loader"].toString();family=FabricProfile::Family::Quilt;
    } else if(dependencies.size()==2 && (dependencies.contains("forge") || dependencies.contains("neoforge"))){
        forgeFamily=dependencies.contains("neoforge")?"NeoForge":"Forge";
        loader=dependencies[forgeFamily=="NeoForge"?"neoforge":"forge"].toString();
        if(forgeFamily=="Forge" && loader.startsWith(version+"-")) loader=loader.mid(version.size()+1);
        if(!ForgeServerPrep::supported(version,loader,forgeFamily))
            return fail(QStringLiteral("Указанная в архиве версия %1 не поддерживается для сервера.").arg(forgeFamily));
    } else if(dependencies.size()!=1) {
        return fail(QStringLiteral("В архиве указан неизвестный загрузчик или несколько загрузчиков."));
    }
    if(dependencies.size()==2 && !FabricProfile::safeVersion(loader)) return fail(invalid);
    const auto tag=!forgeFamily.isEmpty()?forgeFamily.toLower():loader.isEmpty()?QString("vanilla"):
        family==FabricProfile::Family::Quilt?QString("quilt"):QString("fabric");
    if((!expectedGames.isEmpty() && !expectedGames.contains(version)) ||
       (!expectedLoaders.isEmpty() && !expectedLoaders.contains(tag)))
        return fail(QStringLiteral("Minecraft или загрузчик в архиве не совпадает с выпуском Modrinth."));
    const auto files=data["files"].toArray();
    if(files.size()>5000) return fail(invalid);
    struct File { QString path; QJsonObject row; QList<QUrl> mirrors; };
    QMap<QString,File> required;
    QHash<QString,QString> spelling;
    QSet<QString> excluded;
    QSet<QString> declared;
    static const QRegularExpression hex(QStringLiteral(R"(\A[0-9a-fA-F]{128}\z)"));
    qint64 size=0;
    for(const auto &item:files){
        if(meter.cancelled()) return fail(cancelled);
        const auto row=item.toObject();
        const auto path=row["path"].toString(), key=WorldZip::portableKey(path);
        if(path.isEmpty() || declared.contains(key) || (row.contains("env") && !row["env"].isObject())) return fail(invalid);
        declared.insert(key);
        const auto env=row["env"].toObject();
        const auto policy=env.contains("server")?env["server"].toString():QString("required");
        if(policy=="unsupported" || policy=="optional"){excluded.insert(key);continue;}
        if(policy!="required" || !path.contains('/') || !allowed(path,true)) return fail(invalid);
        const auto hash=row["hashes"].toObject()["sha512"].toString();
        const auto bytes=row["fileSize"].toInteger(-1);
        QList<QUrl> urls;
        for(const auto &mirror:row["downloads"].toArray()){
            const QUrl url(mirror.toString(),QUrl::StrictMode);
            if(MrpackFiles::allowedUrl(url) && !urls.contains(url)) urls.append(url);
            if(urls.size()==16) break;
        }
        if(!hex.match(hash).hasMatch() || bytes<0 || bytes>WorldZip::ByteLimit-size || urls.isEmpty()) return fail(invalid);
        size+=bytes;
        required.insert(key,{path,QJsonObject{{"Path",path},{"Sha512",hash.toLower()},{"Bytes",bytes}},urls});
    }
    const auto downloadSize=size;
    struct Override { QString path; const WorldZip::Entry *entry; int layer; };
    QMap<QString,Override> overrides;
    for(const auto &entry:layout.entries){
        if(meter.cancelled()) return fail(cancelled);
        const auto root=entry.path.section('/',0,0);
        const int layer=root=="server-overrides"?2:root=="overrides"?1:0;
        if(!layer || entry.directory || !entry.path.contains('/')) continue;
        const auto path=entry.path.section('/',1), key=WorldZip::portableKey(path);
        if(!allowed(path) || excluded.contains(key)) continue;
        const auto prior=overrides.constFind(key);
        if(prior!=overrides.cend() && prior->path!=path) return fail(conflict);
        if(prior==overrides.cend() || prior->layer<layer) overrides.insert(key,{path,&entry,layer});
    }
    if(required.isEmpty() && overrides.isEmpty()) return fail(QStringLiteral("В архиве нет обязательных файлов или настроек для сервера."));
    QSet<QString> leaves;
    for(auto it=required.cbegin();it!=required.cend();++it) leaves.insert(it.key());
    for(auto it=overrides.cbegin();it!=overrides.cend();++it){
        if(required.contains(it.key()) && required.value(it.key()).path!=it->path) return fail(conflict);
        if(it->entry->size>WorldZip::ByteLimit-size) return fail(invalid);
        size+=it->entry->size;leaves.insert(it.key());
    }
    const auto noCollision=[&](QString path){
        while(!path.isEmpty()){
            const auto key=WorldZip::portableKey(path);
            if(spelling.contains(key) && spelling.value(key)!=path) return false;
            spelling.insert(key,path);
            const auto slash=path.lastIndexOf('/');
            if(slash<0) break;
            path.truncate(slash);
            if(leaves.contains(WorldZip::portableKey(path))) return false;
        }
        return true;
    };
    for(const auto &entry:required) if(!noCollision(entry.path)) return fail(conflict);
    for(const auto &entry:overrides) if(!noCollision(entry.path)) return fail(conflict);
    const auto content=[&](const QString &stage,int,ContentTransfer &task)->Result {
        const QStorageInfo disk(stage);
        if(disk.isValid() && disk.isReady() && disk.bytesAvailable()<size+16*1024*1024)
            return fail(QStringLiteral("Недостаточно места для серверной сборки."));
        task.expected=size;task.copied=0;
        const QDir folder(stage);
        const auto io=QStringLiteral("Не удалось сохранить файлы серверной сборки.");
        for(auto it=required.cbegin();it!=required.cend();++it){
            const auto target=overrides.contains(it.key())?QString{}:folder.filePath(it->path);
            const auto error=MrpackFiles::fetch(it->row,it->mirrors,stage,target,download,task);
            if(!error.isEmpty()) return fail(error);
        }
        qint64 count=downloadSize;
        for(const auto &item:overrides){
            if(task.cancelled()) return fail(cancelled);
            const auto path=folder.filePath(item.path), parent=QFileInfo(path).absolutePath();
            QFile out(path);
            if(!QDir().mkpath(parent) || !PackFiles::plainDirectoryTree(parent) ||
               PackFiles::redirected(QFileInfo(path)) || !out.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
               !WorldZip::extractFile(file,out,*item.entry,task,count))
                return fail(task.cancelled()?cancelled:io);
        }
        if(PackExternalImport::snapshot(file,original,task)!=fingerprint) return fail(task.cancelled()?cancelled:changed);
        return {{},0,int(leaves.size())};
    };
    if(!forgeFamily.isEmpty()) return ForgeServerPrep::install(version,loader,destination,javaHomes,meter,forgeFamily,content);
    return VanillaPrepare::install(VanillaPrepare::Mode::Server,version,destination,official,meter,loader,{},family,content);
}
}

