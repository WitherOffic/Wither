#include "../src/library.h"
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

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if(app.arguments().contains("--mrpack")) return ImportChecks::run();
    if(app.arguments().contains("--mods")) return CatalogChecks::run();
    const auto args=app.arguments();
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
        folder!=QFileInfo(saved).absolutePath()+"/instances/"+imported ||
        !fresh.ensurePackFolder("../external").isEmpty() || !fresh.ensurePackFolder("04af5ff0-0d33-4bbb-bdf8-a430846b1d81").isEmpty()) return 25;
    if(!write(folder+"/untouched.txt","marker") || !fresh.savePackSettings(imported,"Example Renamed",2048) ||
        fresh.ensurePackFolder(imported)!=folder) return 26;
    Library afterImport;
    if(!afterImport.setOwnedPath(saved) || afterImport.total()!=3 ||
        afterImport.ensurePackFolder(imported)!=folder || afterImport.previewPack(imported).value("prepared").toBool()) return 27;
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
    if(!afterImport.removePreview(imported) || !QFileInfo::exists(folder+"/untouched.txt") ||
        !afterImport.ensurePackFolder(imported).isEmpty()) return 28;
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
