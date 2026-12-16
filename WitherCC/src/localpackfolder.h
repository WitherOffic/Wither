#pragma once
#include "localpackarchive.h"
#include <QDirIterator>

namespace LocalPackFolder {
struct File {QString relative; QFileInfo info;};
inline bool contains(const QString &outer,const QString &path) {
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    constexpr auto compare=Qt::CaseInsensitive;
#else
    constexpr auto compare=Qt::CaseSensitive;
#endif
    return path.compare(outer,compare)==0 || path.startsWith(outer+"/",compare);
}
inline bool allowedUrl(const QUrl &url) {
    const auto path=url.toLocalFile();
    const QFileInfo f(path);
    return url.isLocalFile() && url.host().isEmpty() && !url.hasFragment() && !url.hasQuery() &&
        QDir::isAbsolutePath(path) && !path.startsWith("//") && f.isDir() &&
        !PackFiles::redirected(f) && PackFiles::plainDirectoryTree(path);
}
struct Preview {bool valid=false; QString name; LocalPackArchive::Selection pinned; QByteArray token;};
inline Preview preview(const QUrl &url) {
    if(!allowedUrl(url)) return {};
    const auto path=QFileInfo(url.toLocalFile()).canonicalFilePath();
    if(path.isEmpty()) return {};
    Preview result;result.name=QFileInfo(path).fileName().simplified().left(84);
    if(result.name.isEmpty() || !PackFiles::plain(result.name)) return {};
    QFile marker(QDir(path).filePath("mmc-pack.json"));
    const QFileInfo info(marker);
    QByteArray manifest;
    if(PackFiles::redirected(info)) return {};
    if(info.exists()) {
        if(!info.isFile() || !marker.open(QIODevice::ReadOnly) || marker.size()>1024*1024) return {};
        manifest=marker.read(1024*1024+1);
        if(manifest.size()!=marker.size()) return {};
        const auto doc=QJsonDocument::fromJson(manifest).object();
        const auto components=doc["components"].toArray();
        const QMap<QString,QString> families{{"net.minecraftforge","Forge"},{"net.neoforged","NeoForge"},
          {"net.fabricmc.fabric-loader","Fabric"},{"org.quiltmc.quilt-loader","Quilt"}};
        const QSet<QString> passive{"org.lwjgl","org.lwjgl3","net.fabricmc.intermediary","org.quiltmc.hashed",
          "net.minecraft.java","net.adoptium.java","com.azul.java","com.ibm.java","net.minecraftforge.fml","org.apache.logging.log4j"};
        if(doc["formatVersion"].toInt(-1)==1 && !components.isEmpty() && components.size()<=256) {
            LocalPackArchive::Selection v{{},"Vanilla",{}}; QSet<QString> seen; bool ambiguous=false;
            for(const auto &part:components) {
                const auto o=part.toObject();const auto uid=o["uid"].toString(), version=o["version"].toString();
                if(uid.isEmpty() || uid.size()>128 || seen.contains(uid)) {ambiguous=true;break;}
                seen.insert(uid);
                if(uid=="net.minecraft") v.game=version;
                else if(families.contains(uid)) {
                    if(v.loader!="Vanilla" || o["dependencyOnly"].toBool()){ambiguous=true;break;}
                    v.loader=families.value(uid);v.build=version;
                } else if(!passive.contains(uid)){ambiguous=true;break;}
            }
            if(!ambiguous && LocalPackArchive::checked(v)) result.pinned=v;
        }
    }
    result.token=QCryptographicHash::hash(path.toUtf8()+'\0'+manifest,QCryptographicHash::Sha256).toHex();
    result.valid=true;return result;
}
inline PackShareImport::Prepared read(const QString &root,const QUrl &source,
        LocalPackArchive::Selection selection,ContentTransfer &meter,const QByteArray &token) {
    using PackShareImport::Prepared;
    const auto fail=[](const QString &problem){return Prepared{problem};};
    const auto unsafe=QStringLiteral("Import stopped: the folder contains redirected, conflicting, or changed files.");
    if(!allowedUrl(source) || !LocalPackArchive::checked(selection))
        return fail(QStringLiteral("Choose a local Minecraft folder and confirm the exact game and loader versions."));
    const auto original=preview(source);
    if(!original.valid || original.token!=token ||
       (!original.pinned.loader.isEmpty() && (selection.game!=original.pinned.game ||
         selection.loader!=original.pinned.loader || selection.build!=original.pinned.build)))
        return fail(QStringLiteral("Folder metadata changed. Select the folder again."));
    const auto scope=QFileInfo(root).canonicalFilePath();
    const auto supplied=QFileInfo(source.toLocalFile()).canonicalFilePath();
    if(scope.isEmpty() || supplied.isEmpty() || contains(scope,supplied) || contains(supplied,scope))
        return fail(unsafe);
    QString game=supplied;
    for(const auto &candidate:QStringList{"minecraft",".minecraft"}) {
        const QFileInfo child(QDir(supplied).filePath(candidate));
        if(PackFiles::redirected(child)) return fail(unsafe);
        if(child.isDir()) {
            if(game!=supplied) return fail(QStringLiteral("The selected folder has more than one Minecraft directory."));
            game=child.absoluteFilePath();
        }
    }
    const QDir origin(game);
    if(!PackFiles::plainDirectoryTree(game)) return fail(unsafe);
    // A folder containing server-specific markers must be reviewed separately.
    // Never infer its role from a filename or launch files copied from it.
    if(QFileInfo::exists(origin.filePath("server.properties")) || QFileInfo::exists(origin.filePath("eula.txt")))
        return fail(QStringLiteral("This appears to be a server folder. Use server import, not client folder import."));
    QList<File> files;QSet<QString> keys;
    qint64 bytes=0; qsizetype visited=0;
    QStringList pending{QString{}};
    while(!pending.isEmpty()) {
        const auto relative=pending.takeLast();
        const auto directory=relative.isEmpty()?game:origin.filePath(relative);
        if(meter.cancelled()) return fail(ContentTransfer::cancelMessage());
        if(!PackFiles::plainDirectoryTree(directory)) return fail(unsafe);
        QDirIterator entries(directory,QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System);
        while(entries.hasNext()) {
            entries.next();const auto item=entries.fileInfo();
            if(meter.cancelled()) return fail(ContentTransfer::cancelMessage());
            if(++visited>WorldZip::EntryLimit || PackFiles::redirected(item)) return fail(unsafe);
            const auto leaf=item.fileName();
            if(!WorldZip::safeName(leaf) || relative.count('/')>=40) return fail(unsafe);
            const auto path=relative.isEmpty()?leaf:relative+"/"+leaf;
            if(!LocalPackArchive::allowed(path,item.isDir())) continue;
            const auto key=WorldZip::portableKey(path);
            if(keys.contains(key)) return fail(unsafe);
            keys.insert(key);
            if(item.isDir()) {pending.append(path);continue;}
            if(!item.isFile() || item.size()<0 || item.size()>WorldZip::ByteLimit-bytes) return fail(unsafe);
            bytes+=item.size();files.append({path,item});
        }
    }
    if(files.isEmpty()) return fail(QStringLiteral("No Minecraft files to import were found in this folder."));
    const auto instances=QDir(scope).filePath("instances");
    if(PackFiles::redirected(QFileInfo(instances)) || !QDir().mkpath(instances) ||
       !PackFiles::plainDirectoryTree(instances)) return fail(unsafe);
    const QStorageInfo disk(instances);
    if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<bytes+16*1024*1024)
        return fail(QStringLiteral("Not enough disk space for a separate copy of the pack."));
    auto stage=std::make_shared<ImportStage::Directory>(QDir(instances).filePath(".withercc-import-XXXXXX"));
    const auto target=stage->filePath("instance/game");
    if(!stage->isValid() || !QDir().mkpath(target)) return fail(unsafe);
    meter.expected=bytes;meter.copied=0;
    for(const auto &row:files) {
        const auto &info=row.info;
        const QFileInfo before(info.absoluteFilePath());
        if(PackFiles::redirected(before) || !before.isFile() ||
           !PackFiles::plainDirectoryTree(before.absolutePath()) || before.size()!=info.size() ||
           before.lastModified()!=info.lastModified()) return fail(unsafe);
        QFile input(before.absoluteFilePath());
        QFile output(QDir(target).filePath(row.relative));
        if(!QDir().mkpath(QFileInfo(output).absolutePath()) || !input.open(QIODevice::ReadOnly) ||
           !output.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return fail(unsafe);
        for(qint64 left=before.size();left>0;) {
            if(meter.cancelled()) return fail(ContentTransfer::cancelMessage());
            const auto chunk=input.read(qMin<qint64>(left,256*1024));
            if(chunk.isEmpty() || output.write(chunk)!=chunk.size()) return fail(unsafe);
            left-=chunk.size();meter.copied.fetch_add(chunk.size());
        }
        const QFileInfo after(info.absoluteFilePath());
        if(!output.flush() || input.size()!=info.size() || after.size()!=info.size() ||
           after.lastModified()!=info.lastModified() || PackFiles::redirected(after)) return fail(unsafe);
    }
    if(preview(source).token!=token) return fail(unsafe);
    const auto title=QFileInfo(supplied).fileName().simplified().left(84);
    if(title.isEmpty() || !PackFiles::plain(title)) return fail(unsafe);
    return {{},stage,title,selection.game,selection.loader,selection.build,"LocalFolder",0,int(files.size())};
}
}