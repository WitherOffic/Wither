#pragma once
#include "packshareimport.h"
#include "mrpackfiles.h"
#include "localpackarchive.h"
#include "mrpackclientdependencies.h"
#include "modrinthcontent.h"
#include "witherhttp.h"
#include <QTemporaryDir>
#include <QMap>

namespace PackExternalImport {
using DependencyConsent=std::function<bool(const QString &,const QStringList &)>;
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
                                      const LocalPackArchive::Selection &manual={},
                                      const ArchiveVersionResolver &resolver={},bool officialDrop=false,
                                      const DependencyConsent &consent={}) {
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
    if(expectedKind==0 && ServerArchiveType::inspect(file,layout,meter,{}).server)
        return fail(QStringLiteral("Это серверный архив. Открой «Серверы» → «Импорт».") );
    const WorldZip::Entry *mr=nullptr,*cf=nullptr,*wither=nullptr;
    for(const auto &row:layout.entries) if(!row.directory) {
        if(row.path=="modrinth.index.json") mr=&row;
        if(row.path=="manifest.json") cf=&row;
        if(row.path=="wither-share.json") wither=&row;
    }
    const int recognized=int(bool(mr))+int(bool(cf))+int(bool(wither));
    if(officialDrop && (!mr || preview || confirmed.isEmpty() || !source)) return fail(invalid);
    if(recognized==0 && expectedKind==0)
        return LocalPackArchive::read(root,file,original,layout,rename,existing,meter,preview,fingerprint,manual,resolver);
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
    struct Optional { QJsonObject row; QList<QUrl> urls; };
    QList<Optional> optional;
    QHash<QString,int> optionalSpellings;
    qint64 downloadBytes=0;
    bool officialModrinthDownloads=bool(mr);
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
            const auto local=MrpackFiles::canonicalClientPath(o["path"].toString()), key=WorldZip::portableKey(local);
            const auto hash=o["hashes"].toObject()["sha512"].toString();
            const auto bytes=o["fileSize"].toInteger(-1);
            if(policy!="required") {
                if(officialDrop && loader=="Fabric" && MrpackClientDependencies::directJar(local)) {
                    ++optionalSpellings[key];
                    // Inspect only author-pinned official candidates in the normal
                    // local auto-import; preserve unsupported and ordinary optional files.
                    if(policy=="optional" && bytes>0 && bytes<=32*1024*1024 &&
                       hex.match(hash).hasMatch() && o["downloads"].toArray().size()<=16) {
                        QList<QUrl> urls;
                        for(const auto &candidate:o["downloads"].toArray()) {
                            const QUrl url(candidate.toString(),QUrl::StrictMode);
                            if(MrpackFiles::officialArtifact(url) && !urls.contains(url)) urls.append(url);
                        }
                        if(!urls.isEmpty()) optional.append({QJsonObject{{"Path",local},{"Sha512",hash.toLower()},{"Bytes",bytes}},urls});
                    }
                }
                continue;
            }
            if(!hex.match(hash).hasMatch()) return fail(QStringLiteral("В манифесте нет корректной SHA-512 для %1.").arg(local.left(120)));
            if(local.size()>800 || !allowed(local,false) || filesSeen.contains(key) ||
               bytes<0 || bytes>WorldZip::ByteLimit || !o["downloads"].isArray() || o["downloads"].toArray().isEmpty()) return fail(metadataError);
            bool hasOfficial=false;
            QList<QUrl> urls;
            for(const auto &candidate:o["downloads"].toArray()) {
                const QUrl url(candidate.toString(),QUrl::StrictMode);
                const bool official=MrpackFiles::officialArtifact(url);
                hasOfficial|=official;
                if(source && urls.size()<16 && (officialDrop?official:MrpackFiles::allowedUrl(url)) && !urls.contains(url))
                    urls.append(url);
                if(hasOfficial && (!source || urls.size()>=16)) break;
            }
            officialModrinthDownloads&=hasOfficial;
            if(source) {
                if(urls.isEmpty()) return fail(QStringLiteral("Нет разрешённого источника скачивания для %1.").arg(local));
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
    if(preview) return {{},{},name.simplified(),game,loader,build,provider,missing,embedded,fingerprint,officialModrinthDownloads};
    const auto instances=QDir(root).filePath("instances");
    if(!PackFiles::plainDirectoryTree(root) || PackFiles::redirected(QFileInfo(instances)) ||
       !QDir().mkpath(instances) || !PackFiles::plainDirectoryTree(instances)) return fail(io);
    const QStorageInfo disk(instances);
    if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<bytes+16*1024*1024)
        return fail(QStringLiteral("Недостаточно места для импорта сборки."));
    auto stage=std::make_shared<ImportStage::Directory>(QDir(instances).filePath(".withercc-import-XXXXXX"));
    const auto gameRoot=stage->filePath("instance/game");
    if(!stage->isValid() || !QDir().mkpath(gameRoot)) return fail(io);
    meter.expected=bytes; meter.copied=0; count=0;
    QJsonArray installed;
    QJsonObject receipts;
    const auto receipt=[&](const QJsonObject &row,const QString &target) {
        installed.append(row);
        receipts[row["Path"].toString()]=QJsonObject{{"Sha512",row["Sha512"]},
            {"Stamp",QFileInfo(target).lastModified().toUTC().toString(Qt::ISODateWithMs)}};
    };
    if(mr && source) {
        for(int i=0;i<pending.size();++i) {
            const auto row=pending.at(i).toObject();
            const auto rel=row["Path"].toString();
            const auto target=payload.contains(WorldZip::portableKey(rel))?QString{}:QDir(gameRoot).filePath(rel);
            const auto problem=MrpackFiles::fetch(row,mirrors.at(i),stage->path(),target,source,meter,root);
            if(!problem.isEmpty()) return fail(problem);
            if(target.isEmpty()) continue;
            receipt(row,target);
        }
        missing=0;
        count=downloadBytes;
    }
    for(const auto &item:payload) {
        if(meter.cancelled()) return fail(cancelled);
        const auto out=QDir(gameRoot).filePath(item.rel);
        if(item.row->directory) { if(!QDir().mkpath(out)) return fail(io); continue; }
        QFile dest(out);
        if(!QDir().mkpath(QFileInfo(out).absolutePath()) || !dest.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
           !WorldZip::extractFile(file,dest,*item.row,meter,count)) return fail(meter.cancelled()?cancelled:io);
    }
    // The archive can be imported without extra mods. No optional or discovered
    // dependency download is allowed before a decision by the player.
    bool repairApproved=false;
    QStringList versionConflicts;
    if(officialDrop && loader=="Fabric" && consent) {
        using namespace MrpackClientDependencies;
        QList<Mod> base;
        const auto modsRoot=QDir(gameRoot).filePath("mods");
        const auto jars=QDir(modsRoot).entryInfoList({QStringLiteral("*.jar")},QDir::Files|QDir::NoSymLinks);
        if(jars.size()<=256) for(const auto &jar:jars) {
            if(meter.cancelled()) return fail(cancelled);
            if(const auto mod=MrpackClientDependencies::read(jar.absoluteFilePath(),true)) base.append(*mod);
        }
        const auto providers=MrpackClientDependencies::installed(base,runtime(game,build));
        versionConflicts=conflictingIds(base,providers);
        const auto missing=missingIds(base,providers);
        if(!missing.isEmpty()) repairApproved=consent(name.simplified(),missing);
        if(meter.cancelled()) return fail(cancelled);
    }
    if(repairApproved && !optional.isEmpty() && optional.size()<=24 && mr && source) {
        using namespace MrpackClientDependencies;
        const auto modsRoot=QDir(gameRoot).filePath("mods");
        QList<Mod> base;
        const auto active=QDir(modsRoot).entryInfoList({QStringLiteral("*.jar")},QDir::Files|QDir::NoSymLinks);
        if(active.size()<=256 && !active.isEmpty()) {
            for(const auto &jar:active) {
                if(meter.cancelled()) return fail(cancelled);
                if(const auto desc=MrpackClientDependencies::read(jar.absoluteFilePath(),true)) base.append(*desc);
            }
            const auto builtins=runtime(game,build);
            if(hasMissing(base,MrpackClientDependencies::installed(base,builtins))) {
                QList<Optional> eligible;
                qint64 inspectBytes=0;
                for(const auto &entry:optional) {
                    const auto rel=entry.row["Path"].toString(), key=WorldZip::portableKey(rel);
                    if(optionalSpellings.value(key)!=1 || spelling.contains(key) ||
                       spelling.value(WorldZip::portableKey("mods"),"mods")!="mods" ||
                       spelling.contains(WorldZip::portableKey(rel+".disabled"))) continue;
                    inspectBytes+=entry.row["Bytes"].toInteger();
                    eligible.append(entry);
                }
                static constexpr qint64 Limit=96*1024*1024;
                if(!eligible.isEmpty() && inspectBytes<=Limit && bytes+inspectBytes<=WorldZip::ByteLimit &&
                   (!disk.isValid() || !disk.isReady() || disk.bytesAvailable()<0 ||
                    disk.bytesAvailable()>=bytes+inspectBytes+16*1024*1024)) {
                    QTemporaryDir scratch(stage->filePath("dependency-probes-XXXXXX"));
                    if(!scratch.isValid()) return fail(io);
                    meter.expected=bytes+inspectBytes;
                    QList<Mod> descriptors;
                    QList<QPair<Optional,QString>> probed;
                    for(const auto &option:eligible) {
                        if(meter.cancelled()) return fail(cancelled);
                        const auto staging=scratch.filePath(QString::number(probed.size())+".jar");
                        const auto why=MrpackFiles::fetch(option.row,option.urls,scratch.path(),staging,source,meter,root);
                        if(meter.cancelled()) return fail(cancelled);
                        if(!why.isEmpty()) continue;
                        const auto mod=MrpackClientDependencies::read(staging);
                        if(!mod) {
                            if(!QFile::remove(staging)) return fail(io);
                            continue;
                        }
                        descriptors.append(*mod);
                        probed.append({option,staging});
                    }
                    for(const auto n:select(base,descriptors,builtins)) {
                        if(meter.cancelled()) return fail(cancelled);
                        const auto &probe=probed.at(n);
                        const auto target=QDir(gameRoot).filePath(probe.first.row["Path"].toString());
                        if(!PackFiles::plainDirectoryTree(QFileInfo(target).absolutePath()) ||
                           QFileInfo::exists(target) || !QFile::rename(probe.second,target)) return fail(io);
                        receipt(probe.first.row,target);
                    }
                }
            }
        }
    }

    // Consult Modrinth only for required, explicitly linked dependencies of
    // already verified artifacts. Never infer a project from a mod name.
    if(repairApproved && officialDrop && loader=="Fabric" && !installed.isEmpty()) {
        using namespace MrpackClientDependencies;
        const auto modsRoot=QDir(gameRoot).filePath("mods");
        const auto jars=QDir(modsRoot).entryInfoList({QStringLiteral("*.jar")},QDir::Files|QDir::NoSymLinks);
        const auto builtins=runtime(game,build);
        QList<Mod> base;
        if(jars.size()<=256) for(const auto &jar:jars) {
            if(meter.cancelled()) return fail(cancelled);
            if(const auto mod=MrpackClientDependencies::read(jar.absoluteFilePath(),true)) base.append(*mod);
        }
        const auto providers=MrpackClientDependencies::installed(base,builtins);
        if(hasMissing(base,providers)) {
            QStringList hashes;
            for(const auto &entry:installed) {
                const auto row=entry.toObject();
                const auto rel=row.value("Path").toString(), hash=row.value("Sha512").toString();
                if(!directJar(rel)) continue;
                const auto mod=MrpackClientDependencies::read(QDir(gameRoot).filePath(rel));
                if(mod && hasMissing(QList<Mod>{*mod},providers) && !hashes.contains(hash)) hashes.append(hash);
                if(hashes.size()>=24) break;
            }
            if(!hashes.isEmpty() && !meter.cancelled()) {
                QDeadlineTimer deadline(20000);
                const auto linked=WitherHttp::lookupPublicModrinthHashes(hashes,meter).object();
                QMap<QString,QString> pins;
                QSet<QString> conflicts;
                const auto collect=[&](const QJsonObject &v,const QString &hash) {
                    const auto files=v.value("files").toArray(), deps=v.value("dependencies").toArray();
                    if(!ModrinthContent::id(v.value("id").toString()) ||
                       !ModrinthContent::id(v.value("project_id").toString()) ||
                       !v.value("game_versions").toArray().contains(game) ||
                       !v.value("loaders").toArray().contains(QStringLiteral("fabric")) ||
                       files.size()>32 || deps.size()>48 ||
                       std::none_of(files.begin(),files.end(),[&](const auto &f){
                          return f.toObject().value("hashes").toObject().value("sha512").toString().toLower()==hash;
                       })) return;
                    for(const auto &value:deps) {
                        const auto dep=value.toObject();
                        auto id=dep.value("version_id").toString(); const auto project=dep.value("project_id").toString();
                        if(dep.value("dependency_type").toString()!="required" || (!id.isEmpty() && !ModrinthContent::id(id)) ||
                           (!project.isEmpty() && !ModrinthContent::id(project)) || (id.isEmpty() && project.isEmpty())) continue;
                        if(id.isEmpty()) id="project:"+project;
                        if(!pins.value(id).isEmpty() && !project.isEmpty() && pins.value(id)!=project) conflicts.insert(id);
                        else if(!pins.contains(id) || pins.value(id).isEmpty()) pins.insert(id,project);
                    }
                };
                for(const auto &hash:hashes) collect(linked.value(hash).toObject(),hash);
                if(!pins.isEmpty() && pins.size()<=12 && !deadline.hasExpired()) {
                    QNetworkAccessManager net;
                    QTemporaryDir scratch(stage->filePath("catalog-dependencies-XXXXXX"));
                    if(!scratch.isValid()) return fail(io);
                    QList<Mod> candidates;
                    QSet<QString> disabledIds;
                    const auto disabled=QDir(modsRoot).entryInfoList({QStringLiteral("*.jar.disabled")},QDir::Files|QDir::NoSymLinks);
                    if(disabled.size()>64) pins.clear();
                    if(disabled.size()<=64) for(const auto &jar:disabled)
                        if(const auto mod=MrpackClientDependencies::read(jar.absoluteFilePath()))
                            for(auto id=mod->provides.cbegin();id!=mod->provides.cend();++id) disabledIds.insert(id.key());
                    QList<QPair<QJsonObject,QString>> staged;
                    QSet<QString> paths;
                    qint64 download=0, added=0;
                    const auto expected=meter.expected.load(), copied=meter.copied.load();
                    QSet<QString> processed;
                    while(processed.size()<12 && pins.size()<=12 && !deadline.hasExpired()) {
                        if(meter.cancelled()) return fail(cancelled);
                        auto it=pins.constBegin();
                        while(it!=pins.constEnd() && processed.contains(it.key())) ++it;
                        if(it==pins.constEnd()) break;
                        const auto request=it.key(), projectHint=it.value();
                        processed.insert(request);
                        if(conflicts.contains(request)) continue;
                        const bool projectOnly=request.startsWith("project:");
                        const auto pinned=projectOnly?QString{}:request;
                        const auto url=projectOnly?ModrinthContent::api(projectHint,{},game,"fabric"):
                            QUrl("https://api.modrinth.com/v2/version/"+pinned);
                        QByteArray body;
                        if(!ModrinthContent::metadata(net,url,body,deadline,meter,nullptr).ok) continue;
                        const auto doc=QJsonDocument::fromJson(body);
                        const auto version=doc.object();
                        const auto project=projectOnly?projectHint:version.value("project_id").toString();
                        if(!ModrinthContent::id(project) || (!projectOnly && version.value("id").toString()!=pinned) ||
                           (!projectHint.isEmpty() && projectHint!=project)) continue;
                        const auto asset=ModrinthContent::resolve(doc,{"mod",project,pinned,{}},project,game,"fabric");
                        if(!asset || !MrpackFiles::officialArtifact(asset->url) ||
                           asset->size>32LL*1024*1024 || download+asset->size>64LL*1024*1024 ||
                           bytes+download+asset->size>WorldZip::ByteLimit ||
                           (disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 &&
                            disk.bytesAvailable()<asset->size+16LL*1024*1024)) continue;
                        const auto rel="mods/"+asset->name, key=WorldZip::portableKey(rel);
                        const auto target=QDir(gameRoot).filePath(rel);
                        if(!directJar(rel) || paths.contains(key) || filesSeen.contains(key) ||
                           spelling.contains(key) || optionalSpellings.contains(key) ||
                           spelling.contains(WorldZip::portableKey(rel+".disabled")) ||
                           spelling.value(WorldZip::portableKey("mods"),"mods")!="mods" ||
                           QFileInfo::exists(target) || QFileInfo::exists(target+".disabled")) continue;
                        const QJsonObject row{{"Path",rel},{"Sha512",QString::fromLatin1(asset->hash.toHex())},{"Bytes",asset->size}};
                        const auto path=scratch.filePath(QString::number(paths.size())+"-"+QString::number(download)+".jar");
                        download+=asset->size;
                        meter.expected=expected+download;
                        if(!MrpackFiles::fetch(row,{asset->url},scratch.path(),path,source,meter,root).isEmpty()) continue;
                        if(const auto mod=MrpackClientDependencies::read(path);mod &&
                           std::none_of(mod->provides.keyBegin(),mod->provides.keyEnd(),
                                        [&](const auto &id){return disabledIds.contains(id);})) {
                            // For project-level queries, the asset resolver selected
                            // one release. Resolve its exact version from the checked
                            // artifact path before following any of its links.
                            const auto versionId=asset->url.path().section('/',4,4);
                            const auto digest=row.value("Sha512").toString();
                            if(hasMissing(QList<Mod>{*mod},providers)) {
                                if(!projectOnly) collect(version,digest);
                                else if(doc.array().size()<=100) for(const auto &value:doc.array()) {
                                    const auto info=value.toObject();
                                    if(info.value("id").toString()==versionId &&
                                       info.value("project_id").toString()==project) {
                                        collect(info,digest);break;
                                    }
                                }
                            }
                            candidates.append(*mod);
                            staged.append({row,path});
                            paths.insert(key);
                        }
                    }
                    for(const auto chosen:selectCatalog(base,candidates,builtins)) {
                        if(meter.cancelled()) return fail(cancelled);
                        const auto &probe=staged.at(chosen);
                        const auto target=QDir(gameRoot).filePath(probe.first.value("Path").toString());
                        if(!PackFiles::plainDirectoryTree(QFileInfo(target).absolutePath()) ||
                           QFileInfo::exists(target) || !QFile::rename(probe.second,target)) return fail(io);
                        receipt(probe.first,target);
                        added+=probe.first.value("Bytes").toInteger();
                    }
                    meter.expected=expected+added;
                    meter.copied=copied+added;
                }
            }
        }
    }
    if(mr && source) {
        pending=installed;
        const auto saved=QJsonDocument(QJsonObject{{"Format",1},{"Files",receipts}}).toJson(QJsonDocument::Compact);
        QFile record(stage->filePath("instance/import-verified.json"));
        if(saved.size()>8*1024*1024 || !record.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
           record.write(saved)!=saved.size() || !record.flush()) return fail(io);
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
    Prepared result{{},stage,name.simplified(),game,loader,build,provider,missing,embedded,fingerprint};
    result.versionConflicts=versionConflicts;
    if(repairApproved) {
        using namespace MrpackClientDependencies;
        QList<Mod> active;
        const auto mods=QDir(QDir(gameRoot).filePath("mods")).entryInfoList({QStringLiteral("*.jar")},QDir::Files|QDir::NoSymLinks);
        if(mods.size()<=264) for(const auto &jar:mods) {
            if(meter.cancelled()) return fail(cancelled);
            if(const auto mod=MrpackClientDependencies::read(jar.absoluteFilePath(),true)) active.append(*mod);
        }
        const auto verified=MrpackClientDependencies::installed(active,runtime(game,build));
        result.unresolvedMods=missingIds(active,verified);
        result.versionConflicts=conflictingIds(active,verified);
    }
    return result;
}
}
