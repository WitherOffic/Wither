#include <QEventLoop>
#include <QTimer>
#include "../src/packrestore.h"
#include "../src/library.h"
#include "../src/packfiles.h"
#include "importchecks.h"
#include "catalogchecks.h"
#include <QCoreApplication>
#include <QTemporaryFile>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

static int namedWpfEvidence() {
    QTemporaryDir lab;
    if(!lab.isValid()) return 1;
    const auto root=lab.filePath("local"), home=lab.filePath("legacy");
    const auto index=QDir(root).filePath("library.json");
    const QString imported="52195f80-60dc-416c-a2e4-92ae7aa3458a";
    const QString native="34f5f026-a0f6-4003-bb41-20a226cae296";
    const QString ordinary="24e65745-24f3-466c-abc2-aadad1e6957c";
    const auto row=[](const QString &id,const QString &name) {
        return QJsonObject{{"Id",id},{"Name",name},{"Minecraft","1.20.1"},
            {"Loader","Forge"},{"LoaderVersion","1.20.1-47.4.13"}};
    };
    const auto write=[](const QString &file,const QByteArray &data) {
        QFile out(file);
        return QDir().mkpath(QFileInfo(file).absolutePath()) &&
            out.open(QIODevice::WriteOnly|QIODevice::NewOnly) && out.write(data)==data.size() && out.flush();
    };
    const auto read=[](const QString &file) {
        QFile input(file); return input.open(QIODevice::ReadOnly)?input.readAll():QByteArray{};
    };
    const auto named=[&](const QString &id,const QString &name) {
        const auto path=PackFiles::newInstancePath(root,id,name);
        return !path.isEmpty() && QFileInfo(path).fileName()!=id && QDir().mkdir(path)
            && PackFiles::bindInstanceOwner(path,id) && PackFiles::instancePath(root,id)==path?path:QString{};
    };
    const auto a=named(imported,"Existing pack"), b=named(native,"Native runtime"), c=named(ordinary,"Own pack");
    if(a.isEmpty() || b.isEmpty() || c.isEmpty()) return 2;
    const QString save="game/saves/Kept World/level.dat";
    const auto versions=QDir(b).filePath("game/versions/test/test.json");
    if(!write(QDir(a).filePath(save),"existing worlds") || !write(QDir(b).filePath(save),"native worlds")
       || !write(QDir(c).filePath(save),"own worlds") || !write(versions,"native runtime data")) return 3;
    const auto sourceGame=QDir(home).filePath("data/game/instances/Old Pack");
    auto old=row(imported,"Existing pack"), oldNative=row(native,"Native runtime");
    old["Folder"]="Old Pack"; oldNative["Folder"]="Native Pack";
    if(!write(QDir(sourceGame).filePath(save),"legacy source world")
       || !write(QDir(home).filePath("data/game/instances/Native Pack/"+save),"legacy native world")
       || !write(QDir(home).filePath("data/game/instances.json"),QJsonDocument(QJsonArray{old,oldNative}).toJson()))
        return 4;
    OwnedPackCatalog record(index);
    QJsonArray initial;
    if(!record.load(initial) || !record.save(QJsonArray{row(imported,"Existing pack"),row(native,"Native runtime"),row(ordinary,"Existing pack (own)")}))
        return 5;
    Library library;
    if(!library.setOwnedPath(index) || library.previewPack(imported).value("archiveFormat").toString()!="") return 6;
    library.startWpfUpgradeImport(home);
    if(library.cloneBusy() || library.total()!=3 ||
       library.previewPack(imported).value("archiveFormat").toString()!="WpfContent") return 7;
    if(!library.previewPack(native).value("archiveFormat").toString().isEmpty() ||
       !library.previewPack(ordinary).value("archiveFormat").toString().isEmpty()) return 8;
    if(read(QDir(a).filePath(save))!="existing worlds" || read(QDir(b).filePath(save))!="native worlds" ||
       read(QDir(c).filePath(save))!="own worlds" || read(QDir(sourceGame).filePath(save))!="legacy source world" ||
       read(versions)!="native runtime data" || QFileInfo::exists(QDir(root).filePath("instances/"+imported))) return 9;
    const auto catalog=read(index);
    library.startWpfUpgradeImport(home);
    return !catalog.isEmpty() && read(index)==catalog && !library.cloneBusy()?0:10;
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if(app.arguments().contains("--mrpack-parallel")) return ImportChecks::parallel();
    if(app.arguments().contains("--catalog-dependency-plan")) return ImportChecks::dependencyPlan();
    if(app.arguments().contains("--mrpack")) return ImportChecks::run();
    if(app.arguments().contains("--mods")) return CatalogChecks::run();
    const auto args=app.arguments();
    if(args.contains("--wpf-named-evidence")) return namedWpfEvidence();
    if(args.size()==3 && args[1]=="--wpf-migration-fixture") {
        const QDir root(args[2]);
        QDir parent=root;
        if(root.dirName()!="WitherCCData" || !parent.cdUp() || !parent.dirName().startsWith("case-") ||
           !parent.cdUp() || parent.dirName()!="WpfLibraryMigration-163") return 251;
        const QString forge="52195f80-31f2-4c00-8726-5a5f5b2ceec9";
        const QString vanilla="09fbb610-4809-4edd-a3c8-6ab1ba3c72f0";
        Library m;
        if(!m.setOwnedPath(root.filePath("pack-catalog.json")) || m.readOnly() || m.total()!=3 ||
           m.previewPack(forge).value("loader").toString()!="Forge" ||
           m.previewPack(forge).value("build").toString()!="47.3.0" ||
           m.previewPack(forge).value("memory").toInt()!=4608 ||
           m.previewPack(vanilla).value("loader").toString()!="Vanilla") return 252;
        const auto worlds=m.scanPackContent(forge,4).value("rows").toList();
        const auto mods=m.scanPackContent(forge,1).value("rows").toList();
        if(worlds.size()!=1 || worlds[0].toMap().value("file").toString()!=QString::fromUtf8("Зимний мир") ||
           mods.size()!=1 || mods[0].toMap().value("enabled").toBool() ||
           mods[0].toMap().value("file").toString()!="fixture.jar.disabled") return 253;
        std::puts("Qt Library opened the migrated catalogue, listed the copied world and kept the mod disabled.");
        return 0;
    }
    QTemporaryFile input;
    if (!input.open()) return 1;
    const auto path = input.fileName();
    const QByteArray valid = R"([{"Id":"04af5ff0-0d33-4bbb-bdf8-a430846b1d81","Name":"Zeta","Minecraft":"1.21","Loader":"Fabric"},{"Id":"43b6b218-facd-4e16-b9f0-67687a05ec89","Name":"Alpha","Minecraft":"1.20","Loader":"Forge","MemoryMiB":4096}])";
    if (input.write(valid) != valid.size()) return 2;
    input.close();
    Library model;
    if (!model.load(path) || model.count() != 2 || model.data(model.index(0), Library::Name).toString() != "Alpha") return 3;
    model.search(" FABRIC ");
    if (model.count() != 1 || model.data(model.index(0), Library::Memory).toInt() != 2048) return 4;
    model.search("unknown");
    if (model.count() != 0) return 5;
    model.search("");
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.readAll() != valid) return 6;
    file.close();
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return 7;
    file.write("[{}]");
    file.close();
    if (model.load(path) || model.count() != 2 || model.error().isEmpty()) return 8;
    QTemporaryDir root;
    if(!root.isValid()) return 9;
    const auto saved=root.filePath("withercatalog/library.json");
    Library local;
    if(!local.setOwnedPath(saved) || local.fixtureMode() || local.readOnly()) return 10;
    const auto original=local.addPreviewPack("Первый","1.21","Fabric","0.16","",false);
    if(original.isEmpty() || !local.savePackSettings(original,"Настроенная сборка",6656) ||
       !local.coverPreview(original,"coast") || local.preparePreview(original)) return 11;
    const auto clone=local.clonePreview(original,"Копия");
    if(clone.isEmpty() || clone==original || local.clonePreview(original,"Копия")!="") return 12;
    Library fresh;
    if(!fresh.setOwnedPath(saved) || fresh.total()!=2 ||
       fresh.previewPack(original).value("name").toString()!="Настроенная сборка" ||
       fresh.previewPack(clone).value("memory").toInt()!=6656 ||
       fresh.previewPack(clone).value("cover").toString()!="coast" || fresh.previewPack(clone).value("prepared").toBool()) return 13;
    if(!fresh.coverPreview(clone,"pines") || local.savePackSettings(original,"Stale",512) ||
       local.previewPack(original).value("name").toString()!="Настроенная сборка") return 14;
    const auto ext=root.filePath("import-copy.json");
    QFile external(ext);
    if(!external.open(QIODevice::WriteOnly) || external.write(valid)!=valid.size()) return 15;
    external.close();
    if(!fresh.openFile(QUrl::fromLocalFile(ext)) || !fresh.readOnly() ||
       fresh.savePackSettings("04af5ff0-0d33-4bbb-bdf8-a430846b1d81","Side effect",1024) ||
       !fresh.openLocalLibrary() || fresh.readOnly() ||
       fresh.previewPack(clone).value("cover").toString()!="pines") return 16;
    if(!external.open(QIODevice::ReadOnly) || external.readAll()!=valid) return 17;
    external.close();
    const auto write=[](const QString &filePath,const QByteArray &bytes) {
        QFile f(filePath);
        return f.open(QIODevice::WriteOnly|QIODevice::Truncate) && f.write(bytes)==bytes.size() && f.flush();
    };
    const auto manifest=root.filePath("fixture.with");
    const QByteArray format1=R"({"Format":1,"Name":"Example Pack","Minecraft":"1.21.1","Loader":"Fabric","LoaderVersion":"0.16.9","Source":null})";
    auto manifestUrl=QUrl::fromLocalFile(manifest);
    if(!write(manifest,format1)) return 21;
    const auto one=fresh.inspectManifest(manifestUrl);
    const auto proof=one.value("fingerprint").toString();
    if(proof.size()!=64 || one.value("game")!="1.21.1" || one.value("build")!="0.16.9" || fresh.total()!=2) return 22;
    if(!write(manifest,format1+" ") || !fresh.importManifest(manifestUrl,proof,"Example Pack").isEmpty() ||
        fresh.total()!=2 || !write(manifest,format1)) return 23;
    const auto imported=fresh.importManifest(manifestUrl,proof,"Example Pack");
    if(imported.isEmpty() || fresh.total()!=3 || !fresh.importManifest(manifestUrl,proof,"example pack").isEmpty()) return 24;
    auto folder=fresh.ensurePackFolder(imported);
    if(folder.isEmpty() || !QFileInfo(folder).isDir() ||
        folder!=QFileInfo(saved).absolutePath()+"/instances/Example Pack" ||
        !fresh.ensurePackFolder("../external").isEmpty() || !fresh.ensurePackFolder("04af5ff0-0d33-4bbb-bdf8-a430846b1d81").isEmpty()) return 25;
    if(!write(folder+"/untouched.txt","marker") || !fresh.savePackSettings(imported,"Example Renamed",2048) ||
        fresh.ensurePackFolder(imported)!=folder) return 26;
    Library afterImport;
    if(!afterImport.setOwnedPath(saved) || afterImport.total()!=3 ||
        afterImport.ensurePackFolder(imported)!=folder || afterImport.previewPack(imported).value("prepared").toBool()) return 27;
    {
        const auto game=folder+"/game";
        if(!QDir().mkpath(game+"/saves/test") || !write(game+"/saves/test/level.dat","original")) return 45;
        ContentTransfer backup;
        const QJsonObject pack={{"Name","Example Pack"},{"Minecraft","1.21.1"},{"Loader","Fabric"},{"LoaderVersion","0.16.9"},{"MemoryMiB",4096}};
        if(!PackBackup::create(QFileInfo(saved).absolutePath(), imported,pack,backup).isEmpty()) return 46;
        const auto home=PackBackup::location(QFileInfo(saved).absolutePath(),imported);
        const auto points=QDir(home).entryList(QDir::Dirs|QDir::NoDotAndDotDot);
        if(points.size()!=1 || !write(game+"/saves/test/level.dat","changed")) return 47;
        const auto displaced=folder+"-displaced";
        if(!QDir().rename(folder,displaced) || PackFiles::instancePath(QFileInfo(saved).absolutePath(),imported)!=folder ||
            !QDir().rename(displaced,folder)) return 48;
        ContentTransfer restore;
        const auto restored=PackRestore::run(QFileInfo(saved).absolutePath(),imported,points.front(),restore);
        QFile world(game+"/saves/test/level.dat");
        if(!restored.error.isEmpty() || !world.open(QIODevice::ReadOnly) || world.readAll()!="original" ||
           QFileInfo::exists(QDir(QFileInfo(saved).absolutePath()).filePath("instances/"+imported))) return 49;
        QEventLoop wait;
        QString cloneId;
        auto hookup=QObject::connect(&afterImport,&Library::cloneFinished,&wait,[&](const QString &,const QString &result,const QString &){
            cloneId=result; wait.quit();
        });
        if(!afterImport.clonePack(imported,"Named copy",true)) return 50;
        QTimer::singleShot(10000,&wait,&QEventLoop::quit);
        wait.exec();
        QObject::disconnect(hookup);
        const auto copy=afterImport.ensurePackFolder(cloneId);
        if(cloneId.isEmpty() || QFileInfo(copy).fileName()!="Named copy" ||
           !QFileInfo::exists(copy+"/game/saves/test/level.dat") || !afterImport.removePreview(cloneId)) return 51;
        std::puts("OK stable named path across catalogue rename, absent slot, backup, restore, named clone");
    }
    // Reopen an owned catalogue as main.cpp does on startup. The old writer
    // recorded a compact array and numbered the staged files from zero.
    {
        const QString mods=folder+"/game/mods", stage=folder+"/.withercc-mod-install-Old123";
        const QByteArray first(80,'a'), next(91,'b');
        const auto row=[](const QString &file,const QByteArray &bytes) {
            return QJsonObject{{"file",file},{"sha512",QString::fromLatin1(
                QCryptographicHash::hash(bytes,QCryptographicHash::Sha512).toHex())}};
        };
        const auto log=QJsonDocument(QJsonArray{row("test.jar",first),row("next.jar",next)}).toJson(QJsonDocument::Compact);
        if(!QDir().mkpath(mods) || !QDir().mkdir(stage) || !write(mods+"/test.jar",first) ||
           !write(mods+"/untouched.jar","my file") || !write(stage+"/1.part",next) ||
           !write(stage+"/commit.json",log)) return 35;
        Library startup;
        if(!startup.setOwnedPath(saved) || startup.readOnly() || startup.jobNotice().isEmpty() ||
           QFileInfo::exists(stage) || QFileInfo::exists(mods+"/test.jar") || QFileInfo::exists(mods+"/next.jar") ||
           startup.scanPackContent(imported,1).value("rows").toList().size()!=1) return 36;
        const auto archives=QDir(folder).entryList({".withercc-mod-recovered-*"},QDir::Dirs|QDir::Hidden);
        if(archives.size()!=1) return 37;
        QFile archived(folder+"/"+archives.first()+"/0.part"),kept(mods+"/untouched.jar");
        if(!archived.open(QIODevice::ReadOnly) || archived.readAll()!=first ||
           !kept.open(QIODevice::ReadOnly) || kept.readAll()!="my file" ||
           !startup.openLocalLibrary() || !startup.jobNotice().isEmpty()) return 38;
        if(!QDir().mkdir(stage) || !write(stage+"/commit.json",log) || !write(mods+"/test.jar",first) ||
           !write(mods+"/next.jar",next) || !startup.openLocalLibrary() || QFileInfo::exists(stage) ||
           startup.scanPackContent(imported,1).value("rows").toList().size()!=3) return 39;
        const auto broken=QJsonDocument(QJsonArray{row("../untouched.txt",first)}).toJson(QJsonDocument::Compact);
        if(!QDir().mkdir(stage) || !write(stage+"/commit.json",broken) || !startup.openLocalLibrary() ||
           startup.jobNotice().isEmpty() || !QFileInfo::exists(stage+"/commit.json") ||
           !QFileInfo::exists(folder+"/untouched.txt")) return 40;
        std::puts("OK owned library startup: legacy partial rollback, repeat, complete set, unrelated file and malformed path");
    }
    {
        const auto deleting=afterImport.importManifest(manifestUrl,proof,"Disposable permanent fixture");
        const auto target=afterImport.ensurePackFolder(deleting);
        const auto bystander=afterImport.importManifest(manifestUrl,proof,"Another permanent fixture");
        const auto other=afterImport.ensurePackFolder(bystander);
        const auto external=root.filePath("external-original.mrpack");
        if(deleting.isEmpty() || target.isEmpty() || bystander.isEmpty() || other.isEmpty() ||
           !QDir().mkpath(target+"/game/saves/test") || !QDir().mkdir(target+"/fabric-runtime-fixture") ||
           !write(target+"/game/saves/test/level.dat","owned-world") || !write(target+"/fabric-runtime-fixture/owned","runtime") ||
           !write(other+"/sentinel","other") || !write(external,"external-original")) return 70;
        const QJsonObject manifest{{"Name","Disposable permanent fixture"},{"Minecraft","1.21.1"},{"Loader","Fabric"},{"LoaderVersion","0.16.9"},{"MemoryMiB",4096}};
        ContentTransfer transfer;
        const auto catalogPath=QFileInfo(saved).absolutePath();
        if(!PackBackup::create(catalogPath,deleting,manifest,transfer).isEmpty()) return 71;
        const auto backups=PackBackup::location(catalogPath,deleting);
        const auto history=QDir(catalogPath).filePath("pack-history/"+deleting+".json");
        if(backups.isEmpty() || !QFileInfo::exists(history)) return 72;
        const QStringList expected{target,backups,history};
        // Merely opening the scope/confirming a stale selection must never delete anything.
        if(afterImport.packRemovalPaths(deleting)!=expected ||
           afterImport.removePackPermanently(deleting,QStringList{other,backups,history}) ||
           !QFileInfo::exists(target+"/game/saves/test/level.dat") || !QFileInfo::exists(history)) return 73;
        const auto unknown=QDir(backups).filePath("external-drop.txt");
        if(!write(unknown,"unsealed") || !afterImport.packRemovalPaths(deleting).isEmpty() ||
           afterImport.removePackPermanently(deleting,expected) || !QFileInfo::exists(unknown) ||
           afterImport.previewPack(deleting).isEmpty() || !QFile::remove(unknown)) return 74;
        // True means the operation was queued, not that any files were removed.
        const auto waitRemoval=[&] {
            if(!afterImport.packRemovalBusy()) return false;
            QEventLoop loop;
            QTimer deadline;
            deadline.setSingleShot(true);
            QObject::connect(&deadline,&QTimer::timeout,&loop,&QEventLoop::quit);
            QObject::connect(&afterImport,&Library::jobsChanged,&loop,[&]{
                if(!afterImport.packRemovalBusy()) loop.quit();
            });
            deadline.start(10000);
            if(afterImport.packRemovalBusy()) loop.exec();
            return !afterImport.packRemovalBusy();
        };
        const auto runRemoval=[&](const QString &id,const QStringList &paths) {
            return afterImport.removePackPermanently(id,paths) && waitRemoval();
        };
        const auto lock=PackRestore::lockPath(target);
        if(!write(lock,"interrupted") || !runRemoval(deleting,expected) ||
           !QFileInfo::exists(target+"/game/saves/test/level.dat") || !QFile::remove(lock)) return 75;
#ifdef Q_OS_WIN
        const auto attributes=[](const QString &path,bool makeReadOnly) {
            const auto native=QDir::toNativeSeparators(path).toStdWString();
            const auto old=GetFileAttributesW(native.c_str());
            return old!=INVALID_FILE_ATTRIBUTES &&
                SetFileAttributesW(native.c_str(),makeReadOnly?(old|FILE_ATTRIBUTE_READONLY):(old&~FILE_ATTRIBUTE_READONLY));
        };
        // The per-pack history file is the first staged item visited by the
        // reverse eraser. A read-only file exercises rollback before any deletion.
        const auto probe=root.filePath("read-only-permission-probe");
        if(!write(probe,"test") || !attributes(probe,true)) return 78;
        const bool enforcesReadOnly=!QFile::remove(probe);
        if(enforcesReadOnly) {
            if(!attributes(probe,false) || !QFile::remove(probe) || !attributes(history,true) ||
               !runRemoval(deleting,expected) || !QFileInfo::exists(history) ||
               !QFileInfo::exists(target+"/game/saves/test/level.dat") || !QFileInfo::exists(backups) ||
               afterImport.previewPack(deleting).isEmpty() || afterImport.stagedPackDeletionPending() ||
               !attributes(history,false)) return 79;
            std::puts("OK first irreversible boundary: write-protected history leaves owned paths and original catalogue intact");
        }
#endif
        if(!runRemoval(deleting,expected)) {
            std::fprintf(stderr,"Permanent owned removal failed: %s\n",qUtf8Printable(afterImport.jobNotice()));
            return 76;
        }
        if(!afterImport.previewPack(deleting).isEmpty() || !afterImport.packRemovalPaths(deleting).isEmpty() ||
           QFileInfo::exists(target) || QFileInfo::exists(backups) || QFileInfo::exists(history) ||
           !QFileInfo::exists(other+"/sentinel") || afterImport.previewPack(bystander).isEmpty() ||
           !QFileInfo::exists(external) || !QFileInfo::exists(folder+"/untouched.txt")) return 77;
#ifdef Q_OS_WIN
        if(enforcesReadOnly) {
            const auto partial=afterImport.importManifest(manifestUrl,proof,"Disposable partial deletion fixture");
            const auto partialRoot=afterImport.ensurePackFolder(partial);
            const auto protectedFile=QDir(partialRoot).filePath("protected.txt");
            const auto partialScope=afterImport.packRemovalPaths(partial);
            if(partial.isEmpty() || partialRoot.isEmpty() || partialScope.size()!=2 || !write(protectedFile,"keep") ||
               !attributes(protectedFile,true)) return 80;
            const auto parent=QFileInfo(partialRoot).absolutePath();
            const auto staging=[&]{return QDir(parent).entryList({".wither-delete-*"},QDir::Dirs|QDir::Hidden);};
            const auto old=staging();
            if(!runRemoval(partial,partialScope) || !afterImport.previewPack(partial).isEmpty() ||
               QFileInfo::exists(partialRoot) || QFileInfo::exists(partialScope.last())) return 81;
            auto current=staging();
            for(const auto &prior:old) current.removeAll(prior);
            if(current.size()!=1) return 82;
            const auto kept=QDir(parent).filePath(current.first()+"/item-0/protected.txt");
            const auto receipt=QDir(parent).filePath(current.first()+"/delete-receipt.json");
            if(!QFileInfo::exists(kept) || !QFileInfo::exists(receipt) || !attributes(kept,false) ||
               !QFileInfo::exists(external) || !QFileInfo::exists(other+"/sentinel")) return 83;
            {
                Library restarted;
                if(!restarted.setOwnedPath(saved) || restarted.stagedPackDeletionPending() ||
                   restarted.interruptedPackDeletionFolders()!=QStringList{QDir::toNativeSeparators(QFileInfo(receipt).absolutePath())} ||
                   restarted.retryStagedPackDeletion() || !QFileInfo::exists(kept) ||
                   !QFileInfo::exists(external) || !QFileInfo::exists(other+"/sentinel")) return 85;
                const auto separate=root.filePath("restart-separate/packs.json");
                if(!restarted.setOwnedPath(separate) || !restarted.interruptedPackDeletionFolders().isEmpty()) return 86;
            }
            if(!afterImport.stagedPackDeletionPending() ||
               !afterImport.retryStagedPackDeletion() || !waitRemoval() ||
               afterImport.stagedPackDeletionPending() || QFileInfo::exists(kept) || QFileInfo::exists(receipt) ||
               staging()!=old || !QFileInfo::exists(external) || !QFileInfo::exists(other+"/sentinel")) return 84;
            std::puts("OK partial irreversible failure: preserved receipt; retry finished exact remainder without touching other data");
        }
#endif
        if(!afterImport.removePreview(bystander) || !QFileInfo::exists(other+"/sentinel")) return 78;
        std::puts("OK permanent pack removal: confirmed scope removed, unknown backup and interrupted operation refused, external and other packs retained");
    }

    if(!afterImport.removePreview(imported) || !QFileInfo::exists(folder+"/untouched.txt") ||
        !afterImport.ensurePackFolder(imported).isEmpty()) return 28;
    {
        const auto trashed=afterImport.importManifest(manifestUrl,proof,"Disposable trash fixture");
        if(trashed.isEmpty()) return 41;
        const auto target=afterImport.ensurePackFolder(trashed);
        const auto sentinel=root.filePath("not-a-pack.txt");
        if(target.isEmpty() || !write(target+"/world.marker","disposable") || !write(sentinel,"keep") ||
           !afterImport.canTrashPackFiles(trashed) || afterImport.trashPackPath(trashed)!=target ||
           !afterImport.trashPackPath("../external").isEmpty() || afterImport.canTrashPackFiles("../external") ||
           afterImport.removePreview("../external",true) || !QFileInfo::exists(sentinel)) return 42;
        if(!afterImport.removePreview(trashed,true)) {
            if(!QFileInfo::exists(target+"/world.marker") || !QFileInfo::exists(sentinel) ||
               afterImport.previewPack(trashed).value("id").toString()!=trashed) return 43;
            std::puts("OK recycle unavailable: preserved owned fixture and its catalogue row");
            if(!afterImport.removePreview(trashed) || !QFileInfo::exists(target+"/world.marker")) return 43;
        } else {
            if(QFileInfo::exists(target) || !QFileInfo::exists(sentinel) ||
               !afterImport.previewPack(trashed).isEmpty() || !afterImport.trashPackPath(trashed).isEmpty() || !QFileInfo::exists(folder+"/untouched.txt")) return 44;
            std::puts("OK scoped recycle: owned instance only; unrelated paths and unregister-only instance retained");
        }
    }
    const auto legacy=root.filePath("format2.withmine.json");
    const auto legacyUrl=QUrl::fromLocalFile(legacy);
    const QByteArray format2=QByteArray(R"({"Format":2,"Name":"Second","Minecraft":"1.20.1","Loader":"Forge","LoaderVersion":"47.3.0","Source":{"Project":"aBcDEFG1","Version":"23456789","Sha512":")")+QByteArray(128,'a')+R"("}})";
    if(!write(legacy,format2)) return 29;
    const auto two=afterImport.inspectManifest(legacyUrl);
    if(two.value("source").toMap().value("Project")!="aBcDEFG1" || two.value("build")!="47.3.0" ||
        afterImport.importManifest(legacyUrl,two.value("fingerprint").toString(),"Second").isEmpty()) return 30;
    QFile sourceFile(legacy);
    if(!sourceFile.open(QIODevice::ReadOnly) || sourceFile.readAll()!=format2) return 31;
    sourceFile.close();
    if(!write(legacy,format2.chopped(20)+R"("}})") || !afterImport.inspectManifest(legacyUrl).isEmpty() ||
        !write(legacy,QByteArray(16385,' ')) || !afterImport.inspectManifest(legacyUrl).isEmpty() ||
        !write(legacy,R"({"Format":3,"Name":"Third","Minecraft":"1.21","Loader":"Fabric"})") ||
        !afterImport.inspectManifest(legacyUrl).isEmpty() || afterImport.total()!=3) return 32;
    if(!afterImport.openFile(QUrl::fromLocalFile(ext)) || !afterImport.inspectManifest(manifestUrl).isEmpty() ||
        !afterImport.ensurePackFolder(original).isEmpty()) return 33;
    const auto blockedPath=QFileInfo(saved).absolutePath()+"/instances/"+original;
    if(!write(blockedPath,"not a folder") || !fresh.ensurePackFolder(original).isEmpty()) return 34;
    QFile broken(saved);
    if(!broken.open(QIODevice::WriteOnly|QIODevice::Truncate) || broken.write("{broken")!=7) return 18;
    broken.close();
    if(fresh.openLocalLibrary() || !fresh.readOnly() || !fresh.addPreviewPack("No","1.21","Fabric","","",false).isEmpty()) return 19;
    if(!broken.open(QIODevice::ReadOnly) || broken.readAll()!="{broken") return 20;
    return 0;
}
