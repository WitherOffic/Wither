#pragma once
#include "packshareimport.h"
#include <QHash>
#include "rawclientmetadata.h"
#include "archiveversionresolver.h"
#include "serverarchivetype.h"
#include <QMutex>

namespace LocalPackArchive {
struct Selection { QString game,loader,build; };

inline bool minecraftFolder(const QString &part) {
    return part.compare("minecraft",Qt::CaseInsensitive)==0 || part.compare(".minecraft",Qt::CaseInsensitive)==0;
}
inline bool allowed(const QString &path,bool directory) {
    const auto parts=path.split('/');
    const auto first=parts.first().toCaseFolded();
    static const QSet<QString> extraDirs{"saves","screenshots","fancymenu_data","skyrecipes","data","journeymap","xaero",
        "xaeroworldmap","xaerominimap","icon","replay_recordings","essential","configured_defaults","ftbteambases"};
    static const QSet<QString> standalone{"options.txt","servers.dat","optionsof.txt","optionsshaders.txt"};
    if(!PackShareZip::folders().contains(first) && !extraDirs.contains(first) &&
       !(!directory && parts.size()==1 && standalone.contains(first))) return false;
    if(!directory && parts.size()==1 && !standalone.contains(first)) return false;
    for(int i=0;i<parts.size();++i) if(PackShareZip::snapshotExcluded(parts.at(i),i)) return false;
    // Do not import platform executables or launch scripts from someone else's launcher.
    static const QSet<QString> hostExecutables{"exe","dll","com","msi","scr","bat","cmd","ps1","vbs","lnk","desktop","sh","so","dylib"};
    return directory || !hostExecutables.contains(QFileInfo(parts.last()).suffix().toCaseFolded());
}

inline bool checked(Selection &selection) {
    static const QSet<QString> loaders{"Vanilla","Fabric","Quilt","Forge","NeoForge"};
    if(!loaders.contains(selection.loader) || !WorldZip::safeName(selection.game) ||
       (selection.loader=="Vanilla" && !selection.build.isEmpty()) ||
       (selection.loader!="Vanilla" && !WorldZip::safeName(selection.build)) ||
       !PackShareZip::validateVersions(selection.game,selection.loader,selection.build).isEmpty()) return false;
    if((selection.loader=="Forge" || (selection.loader=="NeoForge" && selection.game=="1.20.1")) &&
       !selection.build.startsWith(selection.game+"-")) selection.build.prepend(selection.game+"-");
    return true;
}

// Read only the pinned game/loader versions. Do not copy launch arguments, URLs,
// libraries or bundled clients from third-party version profiles.
inline Selection fromVersionProfiles(QFile &file,const WorldZip::Layout &layout,
                                     const QString &prefix,ContentTransfer &meter) {
    static const QMap<QString,QString> families{{"net.fabricmc:fabric-loader","Fabric"},
        {"org.quiltmc:quilt-loader","Quilt"},{"net.minecraftforge:forge","Forge"},{"net.neoforged:neoforge","NeoForge"}};
    Selection selected;
    int seen=0;
    const auto base=prefix+QStringLiteral("versions/");
    for(const auto &row:layout.entries) {
        if(meter.cancelled()) return {};
        if(row.directory || !row.path.startsWith(base)) continue;
        const auto parts=row.path.sliced(base.size()).split('/');
        if(parts.size()!=2 || parts.last()!=parts.first()+".json") continue;
        if(++seen>64) return {};
        if(row.size>256*1024) continue;
        QBuffer json;
        qint64 written=0;
        if(!json.open(QIODevice::WriteOnly) || !WorldZip::extract(file,json,row,meter,written)) continue;
        const auto obj=QJsonDocument::fromJson(json.data()).object();
        if(obj["id"].toString()!=parts.first()) continue;
        const auto game=obj["inheritsFrom"].toString();
        if(game.isEmpty()) continue;
        Selection candidate;
        for(const auto &entry:obj["libraries"].toArray()) {
            const auto coordinate=entry.toObject()["name"].toString().split(':');
            if(coordinate.size()!=3 || !families.contains(coordinate[0]+":"+coordinate[1])) continue;
            Selection found{game,families.value(coordinate[0]+":"+coordinate[1]),coordinate[2]};
            if(!checked(found)) continue;
            if(!candidate.loader.isEmpty() && (candidate.loader!=found.loader || candidate.build!=found.build)) return {};
            candidate=found;
        }
        if(candidate.loader.isEmpty()) continue;
        if(!selected.loader.isEmpty() && (selected.game!=candidate.game || selected.loader!=candidate.loader ||
                                          selected.build!=candidate.build)) return {};
        selected=candidate;
    }
    return selected;
}


inline Selection fromSiblingForgeInstaller(const WorldZip::Layout &layout,const QString &prefix) {
    // An included, explicitly named installer is a version declaration only.
    // Preparation downloads the official runtime; it never opens or executes this JAR.
    if(!prefix.endsWith('/') || prefix.count('/')<2) return {};
    const auto parent=prefix.section('/',0,-3)+"/";
    static const QRegularExpression installer(
        QStringLiteral(R"(\Aforge-(1\.\d{1,2}(?:\.\d{1,2})?)-(\d+(?:\.\d+){2,3})-installer\.jar\z)"));
    Selection found;
    for(const auto &row:layout.entries) {
        if(row.directory || !row.size || !row.path.startsWith(parent) || row.path.startsWith(prefix)) continue;
        const auto sibling=row.path.sliced(parent.size());
        if(sibling.count('/')!=1) continue;
        const auto m=installer.match(sibling.section('/',-1));
        if(!m.hasMatch()) continue;
        Selection candidate{m.captured(1),"Forge",m.captured(2)};
        if(!checked(candidate)) continue;
        if(!found.loader.isEmpty() && (candidate.game!=found.game || candidate.build!=found.build)) return {};
        found=candidate;
    }
    return found;
}

inline Selection detectMods(QFile &file,const WorldZip::Layout &layout,const QString &prefix,
                            bool jarsOnly,ContentTransfer &meter,const QByteArray &fingerprint,const ArchiveVersionResolver &resolver) {
    // The preview and commit already stream a digest of the complete archive.
    // Reuse only bounded decisions keyed by those exact bytes, never by name.
    static QMutex mutex;
    static QHash<QByteArray,Selection> readings;
    if(!fingerprint.isEmpty()) {
        QMutexLocker lock(&mutex);
        const auto it=readings.constFind((resolver?"live:":"fixture:")+fingerprint);
        if(it!=readings.cend()) return it.value();
    }
    Selection result;
    bool retryCatalogue=false;
    if(const auto inferred=RawClientMetadata::infer(file,layout,prefix,jarsOnly,meter)) {
        const auto candidate=RawClientMetadata::candidateBuild(*inferred);
        const auto approved=resolver?resolver(inferred->game,inferred->loader,candidate,[&](const QString &build){
            return RawClientMetadata::acceptsBuild(*inferred,build);
        },meter):candidate;
        result={inferred->game,inferred->loader,approved};
        retryCatalogue=resolver && approved.isEmpty();
        if(!checked(result)) result={};
    }
    if(!meter.cancelled() && !fingerprint.isEmpty() && !retryCatalogue) {
        QMutexLocker lock(&mutex);
        const auto key=(resolver?"live:":"fixture:")+fingerprint;
        if(readings.size()>=32 && !readings.contains(key)) readings.erase(readings.begin());
        readings.insert(key,result);
    }
    return result;
}

inline PackShareImport::Prepared read(const QString &root,QFile &file,const QFileInfo &original,
        const WorldZip::Layout &layout,const QString &rename,const QSet<QString> &existing,ContentTransfer &meter,
        bool preview,const QByteArray &fingerprint,const Selection &manual,const ArchiveVersionResolver &resolver) {
    using PackShareImport::Prepared;
    const auto fail=[](const QString &problem){return Prepared{problem};};
    const auto cancelled=QStringLiteral("Импорт отменён. Сборка не добавлена.");
    const auto io=QStringLiteral("Не удалось сохранить файлы сборки в отдельную папку.");
    const auto damaged=QStringLiteral("Метаданные Prism/MultiMC повреждены или используют нестандартные компоненты.");
    const WorldZip::Entry *mmc=nullptr,*cfg=nullptr;
    QString profileRoot;
    QHash<QString,const WorldZip::Entry *> configs;
    for(const auto &row:layout.entries)
        if(!row.directory && row.path.section('/',-1)=="instance.cfg") configs.insert(row.path,&row);
    for(const auto &row:layout.entries) {
        if(meter.cancelled()) return fail(cancelled);
        if(row.directory || row.path.section('/',-1)!="mmc-pack.json") continue;
        const auto candidate=row.path.left(row.path.size()-QStringLiteral("mmc-pack.json").size());
        const auto *companion=configs.value(candidate+"instance.cfg",nullptr);
        // Keep shallow incomplete exports as Prism errors, but a deeper backup
        // wrapper qualifies only when both Prism markers are in the same folder.
        if(!companion && row.path.count('/')>1) continue;
        if(mmc) return fail(QStringLiteral("В ZIP найдено несколько сборок Prism. Выбери архив одной сборки."));
        mmc=&row;
        cfg=companion;
        profileRoot=candidate;
    }
    QString name=original.completeBaseName().simplified().left(84);
    Selection selection=manual;
    QSet<QString> prefixes;
    bool jarsOnly=false;
    if(mmc) {
        if(!manual.game.isEmpty() || !manual.loader.isEmpty() || !manual.build.isEmpty())
            return fail(damaged);
        QBuffer metadata;
        qint64 written=0;
        if(!cfg || mmc->size>64*1024 || cfg->size>64*1024 || !metadata.open(QIODevice::WriteOnly) ||
           !WorldZip::extract(file,metadata,*mmc,meter,written)) return fail(meter.cancelled()?cancelled:damaged);
        const auto m=QJsonDocument::fromJson(metadata.data()).object();
        if(m["formatVersion"].toInt(-1)!=1 || !m["components"].isArray()) return fail(damaged);
        const auto parts=m["components"].toArray();
        if(parts.isEmpty() || parts.size()>32) return fail(damaged);
        static const QMap<QString,QString> families{{"net.fabricmc.fabric-loader","Fabric"},{"org.quiltmc.quilt-loader","Quilt"},
            {"net.minecraftforge","Forge"},{"net.neoforged","NeoForge"}};
        static const QSet<QString> common{"org.lwjgl","org.lwjgl3","net.fabricmc.intermediary","org.quiltmc.hashed",
            "net.minecraftforge.fml","org.apache.logging.log4j"};
        selection.loader="Vanilla";
        QSet<QString> seen;
        for(const auto &part:parts) {
            const auto o=part.toObject();
            const auto uid=o["uid"].toString(), version=o["version"].toString();
            if(uid.isEmpty() || version.isEmpty() || seen.contains(uid) || (o["dependencyOnly"].toBool() && families.contains(uid))) return fail(damaged);
            seen.insert(uid);
            if(uid=="net.minecraft") selection.game=version;
            else if(families.contains(uid)) {
                if(selection.loader!="Vanilla") return fail(damaged);
                selection.loader=families.value(uid); selection.build=version;
            } else if(!common.contains(uid)) return fail(damaged);
        }
        if(!checked(selection)) return fail(damaged);
        QBuffer config; written=0;
        if(!config.open(QIODevice::WriteOnly) || !WorldZip::extract(file,config,*cfg,meter,written))
            return fail(meter.cancelled()?cancelled:damaged);
        const auto lines=QString::fromUtf8(config.data()).split('\n');
        for(const auto &line:lines) if(line.startsWith("name=")) {
            const auto label=line.sliced(5).simplified();
            if(!label.isEmpty() && label.size()<=84 && PackFiles::plain(label)) name=label;
            break;
        }
        // Never run an external Packwiz hook or treat a configuration-only
        // snapshot as if the mods fetched by that hook were already bundled.
        bool packwizHook=false, packwizBootstrap=false, bundledMods=false;
        for(const auto &raw:lines) {
            const auto line=raw.trimmed();
            if(line.startsWith("PreLaunchCommand=",Qt::CaseInsensitive) &&
               line.contains("packwiz-installer-bootstrap.jar",Qt::CaseInsensitive)) packwizHook=true;
        }
        for(const auto &row:layout.entries) if(!row.directory && row.path.startsWith(profileRoot)) {
            const auto inner=row.path.sliced(profileRoot.size());
            const auto slash=inner.indexOf('/');
            if(slash<=0 || !minecraftFolder(inner.left(slash))) continue;
            const auto rel=inner.sliced(slash+1);
            if(rel.compare("packwiz-installer-bootstrap.jar",Qt::CaseInsensitive)==0) packwizBootstrap=true;
            if(allowed(rel,false)) {
                if(rel.startsWith("mods/",Qt::CaseInsensitive) && rel.endsWith(".jar",Qt::CaseInsensitive))
                    bundledMods=true;
                prefixes.insert(row.path.left(profileRoot.size()+slash+1));
            }
        }
        if(packwizHook && packwizBootstrap && !bundledMods)
            return fail(QStringLiteral("Этот архив Prism/MultiMC содержит Packwiz, но не установленные моды. Импортируйте .mrpack или ZIP с уже установленными модами."));
    } else {
        for(const auto &row:layout.entries) if(!row.directory) {
            const auto parts=row.path.split('/');
            if(allowed(row.path,false)) { prefixes.insert(QString{}); continue; }
            if(parts.size()>=2 && allowed(parts.sliced(1).join('/'),false))
                prefixes.insert(parts.first()+"/");
            else if(parts.size()>=3 && minecraftFolder(parts.at(1)) && allowed(parts.sliced(2).join('/'),false))
                prefixes.insert(parts.first()+"/"+parts.at(1)+"/");
        }
        // A distribution ZIP can contain a wrapper and a separately named
        // game directory. Scan only when there is no shallower recognized
        // instance. Never infer a root from mods/config nested inside content.
        if(prefixes.isEmpty()) {
            static const QSet<QString> anchors{"mods","config","defaultconfigs","saves",
                "resourcepacks","shaderpacks","kubejs","scripts","datapacks"};
            for(const auto &row:layout.entries) if(!row.directory) {
                if(meter.cancelled()) return fail(cancelled);
                const auto parts=row.path.split('/');
                for(qsizetype depth=0;depth<=4 && depth+1<parts.size();++depth) {
                    const auto component=parts.at(depth).toCaseFolded();
                    if(allowed(parts.at(depth),true)) {
                        if(depth>=2 && anchors.contains(component) && allowed(parts.sliced(depth).join('/'),false))
                            prefixes.insert(parts.first(depth).join('/')+"/");
                        break;
                    }
                }
            }
        }
        // Some archives are an export of just the mods directory. Do not
        // mistake shared libraries in a complete tree for root-level mods.
        if(prefixes.isEmpty()) {
            int jars=0;
            bool other=false;
            for(const auto &row:layout.entries) if(!row.directory) {
                if(!row.path.contains('/') && row.path.endsWith(".jar",Qt::CaseInsensitive)) ++jars;
                else if(!row.path.contains('/') &&
                        (row.path.endsWith(".txt",Qt::CaseInsensitive) || row.path.endsWith(".md",Qt::CaseInsensitive))) continue;
                else if(row.path.startsWith("__MACOSX/") || row.path==".DS_Store") continue;
                else other=true;
            }
            if(jars && !other) { jarsOnly=true; prefixes.insert(QString{}); }
        }
    }
    if(prefixes.size()!=1) return fail(prefixes.isEmpty() ?
        QStringLiteral("В ZIP не найдены файлы сборки Minecraft. Нужна папка игрового экземпляра с модами, настройками или мирами.") :
        QStringLiteral("В ZIP найдено несколько игровых папок. Выбери архив одной сборки."));
    if(name.isEmpty() || !PackFiles::plain(name)) return fail(QStringLiteral("Не удалось определить название сборки."));
    const auto title=rename.isEmpty()?name:rename;
    if(existing.contains(WorldZip::portableKey(title))) return fail(QStringLiteral("Сборка с таким названием уже есть."));
    const auto prefix=*prefixes.cbegin();
    bool detected=false,detectedMods=false;
    const bool manualSelected=!manual.game.isEmpty() || !manual.loader.isEmpty() || !manual.build.isEmpty();
    if(!mmc) {
        if(ServerArchiveType::inspect(file,layout,meter,prefix).server)
            return fail(QStringLiteral("Это серверный архив. Открой «Серверы» → «Импорт».") );
        auto pinned=fromVersionProfiles(file,layout,prefix,meter);
        if(pinned.loader.isEmpty()) pinned=fromSiblingForgeInstaller(layout,prefix);
        if(pinned.loader.isEmpty() && !manualSelected) {
            pinned=detectMods(file,layout,prefix,jarsOnly,meter,fingerprint,resolver);
            detectedMods=!pinned.loader.isEmpty();
        }
        if(meter.cancelled()) return fail(cancelled);
        detected=!pinned.loader.isEmpty();
        if(detected) {
            if(manualSelected)
                return fail(QStringLiteral("Версии уже заданы профилем внутри ZIP. Проверь архив заново."));
            selection=pinned;
        } else if(!preview && (!checked(selection) || (jarsOnly && selection.loader=="Vanilla"))) {
            return fail(QStringLiteral("Укажи точные версии Minecraft и загрузчика для ZIP без профиля."));
        }
    }
    const auto payloadRelative=[&](const WorldZip::Entry &row) -> QString {
        if(row.directory || !row.path.startsWith(prefix)) return {};
        const auto rel=row.path.sliced(prefix.size());
        if(jarsOnly)
            return !rel.contains('/') && rel.endsWith(".jar",Qt::CaseInsensitive) &&
                   allowed("mods/"+rel,false) ? "mods/"+rel : QString{};
        return allowed(rel,false)?rel:QString{};
    };
    qint64 bytes=0;
    int count=0;
    for(const auto &row:layout.entries) if(!payloadRelative(row).isEmpty()) { bytes+=row.size; ++count; }
    if(!count || bytes>WorldZip::ByteLimit) return fail(io);
    const QString format=mmc?"Prism":detectedMods?"DetectedMods":detected?"VersionProfile":jarsOnly?"ModsZip":"LocalZip";
    if(preview) return {{},{},name,selection.game,selection.loader,selection.build,format,0,count,fingerprint};
    const auto instances=QDir(root).filePath("instances");
    if(!PackFiles::plainDirectoryTree(root) || PackFiles::redirected(QFileInfo(instances)) ||
       !QDir().mkpath(instances) || !PackFiles::plainDirectoryTree(instances)) return fail(io);
    const QStorageInfo disk(instances);
    if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<bytes+16*1024*1024)
        return fail(QStringLiteral("Недостаточно места для импорта сборки."));
    auto stage=std::make_shared<ImportStage::Directory>(QDir(instances).filePath(".withercc-import-XXXXXX"));
    const auto gameRoot=stage->filePath("instance/game");
    if(!stage->isValid() || !QDir().mkpath(gameRoot)) return fail(io);
    meter.expected=bytes; meter.copied=0;
    qint64 written=0;
    for(const auto &row:layout.entries) {
        if(meter.cancelled()) return fail(cancelled);
        const auto rel=payloadRelative(row);
        if(rel.isEmpty()) continue;
        const auto out=QDir(gameRoot).filePath(rel);
        QFile dest(out);
        if(!QDir().mkpath(QFileInfo(out).absolutePath()) || !dest.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
           !WorldZip::extractFile(file,dest,row,meter,written)) return fail(meter.cancelled()?cancelled:io);
    }
    const QFileInfo after(original.absoluteFilePath());
    if(written!=bytes || after.size()!=original.size() || after.lastModified()!=original.lastModified() || PackFiles::redirected(after))
        return fail(QStringLiteral("Архив изменился во время чтения. Выбери его заново."));
    return {{},stage,name,selection.game,selection.loader,selection.build,format,0,count,fingerprint};
}
}
