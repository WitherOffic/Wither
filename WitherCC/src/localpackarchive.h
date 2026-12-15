#pragma once
#include "packshareimport.h"
#include <QHash>

namespace LocalPackArchive {
struct Selection { QString game,loader,build; };

inline bool minecraftFolder(const QString &part) {
    return part.compare("minecraft",Qt::CaseInsensitive)==0 || part.compare(".minecraft",Qt::CaseInsensitive)==0;
}
inline bool allowed(const QString &path,bool directory) {
    const auto parts=path.split('/');
    const auto first=parts.first().toCaseFolded();
    static const QSet<QString> extraDirs{"saves","screenshots","fancymenu_data","skyrecipes","data","journeymap","xaero",
        "xaeroworldmap","xaerominimap","icon","replay_recordings","essential","configured_defaults"};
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

inline PackShareImport::Prepared read(const QString &root,QFile &file,const QFileInfo &original,
        const WorldZip::Layout &layout,const QString &rename,const QSet<QString> &existing,ContentTransfer &meter,
        bool preview,const QByteArray &fingerprint,const Selection &manual) {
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
    if(mmc) {
        if(!manual.game.isEmpty() || !manual.loader.isEmpty() || !manual.build.isEmpty()) return fail(damaged);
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
        for(const auto &line:QString::fromUtf8(config.data()).split('\n')) if(line.startsWith("name=")) {
            const auto label=line.sliced(5).simplified();
            if(!label.isEmpty() && label.size()<=84 && PackFiles::plain(label)) name=label;
            break;
        }
        for(const auto &row:layout.entries) if(!row.directory && row.path.startsWith(profileRoot)) {
            const auto inner=row.path.sliced(profileRoot.size());
            const auto slash=inner.indexOf('/');
            if(slash>0 && minecraftFolder(inner.left(slash)) && allowed(inner.sliced(slash+1),false))
                prefixes.insert(row.path.left(profileRoot.size()+slash+1));
        }
    } else {
        for(const auto &row:layout.entries) if(!row.directory) {
            const auto parts=row.path.split('/');
            if(allowed(row.path,false)) { prefixes.insert(QString{}); continue; }
            if(parts.size()>=2 && allowed(parts.sliced(1).join('/'),false))
                prefixes.insert(parts.first()+"/");
            else if(parts.size()>=3 && minecraftFolder(parts.at(1)) && allowed(parts.sliced(2).join('/'),false))
                prefixes.insert(parts.first()+"/"+parts.at(1)+"/");
        }
        // Reject multiple game roots rather than combining unrelated instances.
        if(!preview && !checked(selection))
            return fail(QStringLiteral("Выбери совместимые версии Minecraft и загрузчика для ZIP без манифеста."));
    }
    if(prefixes.size()!=1) return fail(prefixes.isEmpty() ?
        QStringLiteral("В ZIP не найдены файлы сборки Minecraft. Нужна папка игрового экземпляра с модами, настройками или мирами.") :
        QStringLiteral("В ZIP найдено несколько игровых папок. Выбери архив одной сборки."));
    if(name.isEmpty() || !PackFiles::plain(name)) return fail(QStringLiteral("Не удалось определить название сборки."));
    const auto title=rename.isEmpty()?name:rename;
    if(existing.contains(WorldZip::portableKey(title))) return fail(QStringLiteral("Сборка с таким названием уже есть."));
    const auto prefix=*prefixes.cbegin();
    qint64 bytes=0;
    int count=0;
    for(const auto &row:layout.entries) if(!row.directory && row.path.startsWith(prefix) &&
                                         allowed(row.path.sliced(prefix.size()),false)) { bytes+=row.size; ++count; }
    if(!count || bytes>WorldZip::ByteLimit) return fail(io);
    const QString format=mmc?QStringLiteral("Prism"):QStringLiteral("LocalZip");
    if(preview) return {{},{},name,selection.game,selection.loader,selection.build,format,0,count,fingerprint};
    const auto instances=QDir(root).filePath("instances");
    if(!PackFiles::plainDirectoryTree(root) || PackFiles::redirected(QFileInfo(instances)) ||
       !QDir().mkpath(instances) || !PackFiles::plainDirectoryTree(instances)) return fail(io);
    const QStorageInfo disk(instances);
    if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<bytes+16*1024*1024)
        return fail(QStringLiteral("Недостаточно места для импорта сборки."));
    auto stage=std::make_shared<QTemporaryDir>(QDir(instances).filePath(".withercc-import-XXXXXX"));
    const auto gameRoot=stage->filePath("instance/game");
    if(!stage->isValid() || !QDir().mkpath(gameRoot)) return fail(io);
    meter.expected=bytes; meter.copied=0;
    qint64 written=0;
    for(const auto &row:layout.entries) if(!row.directory && row.path.startsWith(prefix)) {
        if(meter.cancelled()) return fail(cancelled);
        const auto rel=row.path.sliced(prefix.size());
        if(!allowed(rel,false)) continue;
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
