#pragma once
#include "packshareimport.h"
#include "mrpackfiles.h"
#include "localpackarchive.h"
#include <QMap>

namespace PackExternalImport {
inline bool allowed(const QString &relative,bool directory) {
    const auto parts=relative.split('/');
    return !parts.isEmpty() && std::all_of(parts.cbegin(),parts.cend(),WorldZip::safeName) &&
        ((!directory && parts.size()==1 && relative.compare("options.txt",Qt::CaseInsensitive)==0) ||
         PackShareImport::payloadPath(relative,directory));
}
inline QByteArray snapshot(QFile &file,const QFileInfo &original,ContentTransfer &meter) {
    const auto size=original.size();
    if(size<22 || size>PackShareZip::limit || !file.seek(0)) return {};
    QCryptographicHash sha(QCryptographicHash::Sha256);
    QByteArray bytes(256*1024,Qt::Uninitialized);
    qint64 left=size;
    while(left>0) {
        if(meter.cancelled()) return {};
        const auto n=file.read(bytes.data(),qMin<qint64>(left,bytes.size()));
        if(n<=0) return {};
        sha.addData(QByteArrayView(bytes.constData(),n)); left-=n;
    }
    const QFileInfo after(original.absoluteFilePath());
    return file.atEnd() && after.size()==size && after.lastModified()==original.lastModified() &&
        !PackFiles::redirected(after)?sha.result().toHex():QByteArray{};
}
inline PackShareImport::Prepared read(const QString &root,const QString &path,const QString &rename,
                                      const QSet<QString> &existing,ContentTransfer &meter,int expectedKind,bool preview=false,
                                      const QByteArray &confirmed={},const ContentDownload::Source &source={},
                                      const LocalPackArchive::Selection &manual={}) {
    using PackShareImport::Prepared;
    const auto fail=[](const QString &problem){return Prepared{problem};};
    const auto invalid=QStringLiteral("Не удалось прочитать ZIP сборки: архив повреждён или содержит неподдерживаемые пути либо записи.");
    const auto metadataError=QStringLiteral("Манифест сборки не поддерживается или повреждён.");
    const auto io=QStringLiteral("Не удалось сохранить вложенные файлы сборки.");
    const auto cancelled=QStringLiteral("Импорт отменён. Сборка не добавлена.");
    if(meter.cancelled()) return fail(cancelled);
    const QFileInfo original(path);
    QFile file(path);
    if(!original.isAbsolute() || !original.isFile() || PackFiles::redirected(original) ||
       !PackFiles::plainDirectoryTree(original.absolutePath()) || !file.open(QIODevice::ReadOnly)) return fail(invalid);
    QByteArray fingerprint;
    if(preview || !confirmed.isEmpty()) {
        fingerprint=snapshot(file,original,meter);
        if(fingerprint.isEmpty() || (!confirmed.isEmpty() && confirmed!=fingerprint))
            return fail(meter.cancelled()?cancelled:QStringLiteral("Архив изменился после предпросмотра. Выбери его заново."));
    }
    WorldZip::Layout layout;
    if(!WorldZip::inspect(file,layout,meter,false)) return fail(meter.cancelled()?cancelled:invalid);
    const WorldZip::Entry *mr=nullptr,*cf=nullptr,*wither=nullptr;
    for(const auto &row:layout.entries) if(!row.directory) {
        if(row.path=="modrinth.index.json") mr=&row;
        if(row.path=="manifest.json") cf=&row;
        if(row.path=="wither-share.json") wither=&row;
    }
    const int recognized=int(bool(mr))+int(bool(cf))+int(bool(wither));
    if(recognized==0 && expectedKind==0)
        return LocalPackArchive::read(root,file,original,layout,rename,existing,meter,preview,fingerprint,manual);
    if(recognized!=1 || (expectedKind==1 && !mr) || (expectedKind==2 && !cf) ||
       !manual.game.isEmpty() || !manual.loader.isEmpty() || !manual.build.isEmpty()) return fail(invalid);
    if(wither) {
        file.close();
        auto result=PackShareImport::read(root,path,rename,existing,meter,preview);
        const QFileInfo after(path);
        if(after.size()!=original.size() || after.lastModified()!=original.lastModified() || PackFiles::redirected(after))
            return fail(QStringLiteral("Архив изменился во время чтения. Выбери его заново."));
        result.fingerprint=fingerprint;
        return result;
    }
    const auto *entry=mr?mr:cf;
    QBuffer json;
    qint64 count=0;
    if(entry->size>8*1024*1024 || !json.open(QIODevice::WriteOnly) || !WorldZip::extract(file,json,*entry,meter,count))
        return fail(meter.cancelled()?cancelled:metadataError);
    const auto m=QJsonDocument::fromJson(json.data()).object();
    const auto name=m["name"].toString();
    QString game,loader="Vanilla",build,version;
    const auto declared=m["files"];
    if(!declared.isArray() || declared.toArray().size()>15000) return fail(metadataError);
    const auto files=declared.toArray();
    QStringList layers;
    int missing=0;
    QSet<QString> filesSeen;
    QJsonArray pending;
    QVector<QList<QUrl>> mirrors;
    qint64 downloadBytes=0;
    if(mr) {
        if(files.size()>5000) return fail(QStringLiteral("Манифест Modrinth содержит больше 5000 файлов."));
        if(m["formatVersion"].toInt()!=1 || m["game"].toString()!="minecraft" || !m["dependencies"].isObject()) return fail(metadataError);
        const auto dep=m["dependencies"].toObject();
        game=dep["minecraft"].toString();
        version=m["versionId"].toString();
        const QPair<QString,QString> loaders[]={{"fabric-loader","Fabric"},{"neoforge","NeoForge"},{"forge","Forge"},{"quilt-loader","Quilt"}};
        for(auto it=dep.constBegin();it!=dep.constEnd();++it) {
            if(it.key()!="minecraft" && std::none_of(std::begin(loaders),std::end(loaders),[&](const auto &row){return row.first==it.key();})) return fail(metadataError);
        }
        for(const auto &[prefix,label]:loaders) if(dep.contains(prefix)) {
            if(loader!="Vanilla") return fail(metadataError);
            loader=label; build=dep[prefix].toString();
        }
        layers={"overrides","client-overrides"};
        static const QRegularExpression hex(QStringLiteral("\\A[0-9a-fA-F]{128}\\z"));
        for(const auto &f:files) {
            if(meter.cancelled()) return fail(cancelled);
            const auto o=f.toObject();
            if(o.contains("env") && !o["env"].isObject()) return fail(metadataError);
            const auto env=o["env"].toObject();
            const auto policy=env.contains("client")?env["client"].toString():QString("required");
            if(policy!="required" && policy!="optional" && policy!="unsupported") return fail(metadataError);
            if(policy!="required") continue;
            const auto local=o["path"].toString(), key=WorldZip::portableKey(local);
            const auto hash=o["hashes"].toObject()["sha512"].toString();
            const auto bytes=o["fileSize"].toInteger(-1);
            if(!hex.match(hash).hasMatch()) return fail(QStringLiteral("В манифесте нет корректной SHA-512 для %1.").arg(local.left(120)));
            if(local.size()>800 || !allowed(local,false) || filesSeen.contains(key) ||
               bytes<0 || bytes>WorldZip::ByteLimit || !o["downloads"].isArray() || o["downloads"].toArray().isEmpty()) return fail(metadataError);
            if(source) {
                QList<QUrl> urls;
                const auto candidates=o["downloads"].toArray();
                for(const auto &candidate:candidates) {
                    const QUrl url(candidate.toString(),QUrl::StrictMode);
                    if(MrpackFiles::allowedUrl(url) && !urls.contains(url)) urls.append(url);
                    if(urls.size()==16) break;
                }
                if(urls.isEmpty()) return fail(QStringLiteral("Нет разрешённого адреса загрузки для %1.").arg(local));
                mirrors.append(urls);
                downloadBytes+=bytes;
            }
            filesSeen.insert(key); ++missing;
            pending.append(QJsonObject{{"Path",local},{"Sha512",hash.toLower()},{"Bytes",bytes}});
        }
    } else {
        if(m["manifestType"].toString()!="minecraftModpack" || m["manifestVersion"].toInt()!=1) return fail(metadataError);
        const auto minecraft=m["minecraft"].toObject();
        game=minecraft["version"].toString(); version=m["version"].toString();
        if(!minecraft["modLoaders"].isArray()) return fail(metadataError);
        const auto items=minecraft["modLoaders"].toArray();
        if(items.size()>16) return fail(metadataError);
        if(!items.isEmpty()) {
            auto picked=items.at(0).toObject();
            for(const auto &v:items) if(v.toObject()["primary"].toBool()) {picked=v.toObject(); break;}
            const auto key=picked["id"].toString();
            const QPair<QString,QString> cfLoaders[]={{"fabric-","Fabric"},{"neoforge-","NeoForge"},{"forge-","Forge"},{"quilt-","Quilt"}};
            for(const auto &[prefix,label]:cfLoaders) if(key.startsWith(prefix)) {loader=label; build=key.mid(prefix.size()); break;}
            if(loader=="Vanilla") return fail(metadataError);
        }
        const auto prefix=m["overrides"].toString("overrides");
        if(!prefix.isEmpty() && !WorldZip::safeName(prefix)) return fail(metadataError);
        if(!prefix.isEmpty()) layers={prefix};
        for(const auto &f:files) {
            if(meter.cancelled()) return fail(cancelled);
            const auto o=f.toObject();
            if(!o["required"].isBool()) return fail(metadataError);
            if(!o["required"].toBool()) continue;
            const auto project=o["projectID"].toInteger(-1), id=o["fileID"].toInteger(-1);
            const auto key=QString::number(project)+"/"+QString::number(id);
            if(project<=0 || project>2147483647 || id<=0 || id>2147483647 || filesSeen.contains(key)) return fail(metadataError);
            filesSeen.insert(key); ++missing;
            pending.append(QJsonObject{{"Project",project},{"File",id}});
        }
    }
    if(name.simplified().isEmpty() || name.simplified().size()>84 || !PackFiles::plain(name))
        return fail(metadataError);
    const auto versionError=PackShareZip::validateVersions(game,loader,build);
    if(!versionError.isEmpty()) return fail(versionError);
    const auto title=rename.isEmpty()?name.simplified():rename;
    if(existing.contains(WorldZip::portableKey(title))) return fail(QStringLiteral("Сборка с таким названием уже есть."));
    if(version.size()>160 || !PackFiles::plain(version)) version.clear();
    struct Item { const WorldZip::Entry *row; QString rel; int layer; };
    QMap<QString,Item> payload;
    for(const auto &row:layout.entries) {
        const auto layer=layers.indexOf(row.path.section('/',0,0));
        if(layer<0 || !row.path.contains('/')) continue;
        const auto rel=row.path.section('/',1);
        if(!allowed(rel,row.directory)) continue;
        const auto key=WorldZip::portableKey(rel);
        const auto prior=payload.constFind(key);
        if(prior!=payload.cend() && (prior->rel!=rel || prior->row->directory!=row.directory))
            return fail(QStringLiteral("Слои настроек содержат конфликт имён."));
        if(prior==payload.cend() || layer>prior->layer) payload.insert(key,{&row,rel,int(layer)});
    }
    qint64 bytes=downloadBytes;
    QHash<QString,QString> spelling;
    QSet<QString> directories;
    if(mr) for(const auto &record:pending) {
        auto path=record.toObject()["Path"].toString();
        const auto key=WorldZip::portableKey(path);
        if(payload.contains(key) && payload.value(key).row->directory) return fail(metadataError);
        spelling.insert(key,path);
        while(path.contains('/')) {
            path.truncate(path.lastIndexOf('/'));
            const auto dir=WorldZip::portableKey(path);
            if(filesSeen.contains(dir) || (spelling.contains(dir) && spelling.value(dir)!=path))
                return fail(metadataError);
            directories.insert(dir);
            spelling.insert(dir,path);
        }
    }
    for(auto it=payload.cbegin();it!=payload.cend();++it) {
        if(directories.contains(it.key()) && !it->row->directory) return fail(metadataError);
        auto actual=it->rel;
        while(!actual.isEmpty()) {
            const auto key=WorldZip::portableKey(actual);
            if(spelling.contains(key) && spelling.value(key)!=actual) return fail(metadataError);
            spelling.insert(key,actual);
            actual=actual.contains('/')?actual.left(actual.lastIndexOf('/')):QString{};
        }
        bytes+=it->row->size;
        auto parent=it.key();
        while(parent.contains('/')) {
            parent.truncate(parent.lastIndexOf('/'));
            if((mr && filesSeen.contains(parent)) || (payload.contains(parent) && !payload.value(parent).row->directory)) return fail(metadataError);
        }
    }
    const QString provider=mr?"Modrinth":"CurseForge";
    if(bytes>WorldZip::ByteLimit) return fail(QStringLiteral("Для импорта требуется больше 8 ГиБ."));
    const int embedded=int(std::count_if(payload.cbegin(),payload.cend(),[](const auto &row){return !row.row->directory;}));
    if((loader=="Forge" || (loader=="NeoForge" && game=="1.20.1")) && !build.startsWith(game+"-")) build=game+"-"+build;
    if(preview) return {{},{},name.simplified(),game,loader,build,provider,missing,embedded,fingerprint};
    const auto instances=QDir(root).filePath("instances");
    if(!PackFiles::plainDirectoryTree(root) || PackFiles::redirected(QFileInfo(instances)) ||
       !QDir().mkpath(instances) || !PackFiles::plainDirectoryTree(instances)) return fail(io);
    const QStorageInfo disk(instances);
    if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<bytes+16*1024*1024)
        return fail(QStringLiteral("Недостаточно места для импорта сборки."));
    auto stage=std::make_shared<QTemporaryDir>(QDir(instances).filePath(".withercc-import-XXXXXX"));
    const auto gameRoot=stage->filePath("instance/game");
    if(!stage->isValid() || !QDir().mkpath(gameRoot)) return fail(io);
    meter.expected=bytes; meter.copied=0; count=0;
    if(mr && source) {
        QJsonArray installed;
        QJsonObject receipts;
        for(int i=0;i<pending.size();++i) {
            const auto row=pending.at(i).toObject();
            const auto rel=row["Path"].toString();
            const auto target=payload.contains(WorldZip::portableKey(rel))?QString{}:QDir(gameRoot).filePath(rel);
            const auto problem=MrpackFiles::fetch(row,mirrors.at(i),stage->path(),target,source,meter,root);
            if(!problem.isEmpty()) return fail(problem);
            if(target.isEmpty()) continue;
            installed.append(row);
            receipts[rel]=QJsonObject{{"Sha512",row["Sha512"]},
                {"Stamp",QFileInfo(target).lastModified().toUTC().toString(Qt::ISODateWithMs)}};
        }
        pending=installed;
        missing=0;
        count=downloadBytes;
        const auto saved=QJsonDocument(QJsonObject{{"Format",1},{"Files",receipts}}).toJson(QJsonDocument::Compact);
        QFile record(stage->filePath("instance/import-verified.json"));
        if(saved.size()>8*1024*1024 || !record.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
           record.write(saved)!=saved.size() || !record.flush()) return fail(io);
    }
    for(const auto &item:payload) {
        if(meter.cancelled()) return fail(cancelled);
        const auto out=QDir(gameRoot).filePath(item.rel);
        if(item.row->directory) { if(!QDir().mkpath(out)) return fail(io); continue; }
        QFile dest(out);
        if(!QDir().mkpath(QFileInfo(out).absolutePath()) || !dest.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
           !WorldZip::extractFile(file,dest,*item.row,meter,count)) return fail(meter.cancelled()?cancelled:io);
    }
    const auto notes=QJsonDocument(QJsonObject{{"Format",1},{"Provider",provider},{"Version",version},{"Required",pending}})
        .toJson(QJsonDocument::Compact);
    {
        QFile note(stage->filePath("instance/import-pending.json"));
        if(!note.open(QIODevice::WriteOnly|QIODevice::NewOnly) || note.write(notes)!=notes.size() || !note.flush()) return fail(io);
    }
    const QFileInfo after(path);
    if(after.size()!=original.size() || after.lastModified()!=original.lastModified() || PackFiles::redirected(after))
        return fail(QStringLiteral("Архив изменился во время чтения. Выбери его заново."));
    return {{},stage,name.simplified(),game,loader,build,provider,missing,embedded,fingerprint};
}
}
