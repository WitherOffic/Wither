#pragma once
#include <QCoreApplication>
#include <QEventLoop>
#include <QJSValue>
#include <QQuickWindow>
#include <QTimer>
#include <QSemaphore>
#include <QThreadPool>
#include <QtConcurrentRun>
#include <cstdio>
#include "library.h"
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QImage>
#include <QBuffer>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QSysInfo>
#include <QClipboard>
#include <QDesktopServices>
#include <QQmlComponent>
#include <QQmlEngine>
#include "packmodaudit.h"

inline int checkPackContent(QQuickWindow *window, Library &lib) {
    // Qt may expose a QML var as either a script value or a native QVariant.
    const auto scriptProperty=[](QObject *object,const char *name) {
        const auto value=object->property(name);
        if(value.typeId()==qMetaTypeId<QJSValue>()) return value.value<QJSValue>();
        auto *engine=qmlEngine(object);
        return engine ? engine->toScriptValue(value) : QJSValue{};
    };
    auto *pack=window->findChild<QObject *>("packDialog");
    const auto call = [](QObject *o,const char *name) { return o && QMetaObject::invokeMethod(o,name); };
    const auto wait=[](int ms){ QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec(); };
    if (!pack) return 160;
    pack->setProperty("packId",QStringLiteral("content-test-one"));
    pack->setProperty("mode",QStringLiteral("settings"));
    pack->setProperty("section",1);
    if (!call(pack,"open")) return 161;
    wait(60);
    auto *panel=pack->findChild<QObject *>("packContentPanel");
    auto *catalogue=window->findChild<QObject *>("packContentCatalogue");
    auto *confirmation=window->findChild<QObject *>("packContentConfirmRemove");
    if (!panel || !catalogue || !confirmation || panel->property("total").toInt()!=3) return 162;
    auto size=[&](QObject *o,const char *property){return scriptProperty(o,property).property("length").toInt();};
    auto first=[&](QObject *o,const char *property){return scriptProperty(o,property).property(0).property("id").toString();};
    auto select = [](QObject *o,const char *method,const QString &id){ return QMetaObject::invokeMethod(o,method,Q_ARG(QString,id)); };
    pack->setProperty("query",QStringLiteral("IRIS-FABRIC"));
    if (size(panel,"visibleRows")!=1 || first(panel,"visibleRows")!="iris") return 163;
    pack->setProperty("query",QString{});
    panel->setProperty("sortMode",1);
    if (first(panel,"visibleRows")!="jade") return 164;
    if (!select(panel,"toggle","sodium") || panel->property("enabledCount").toInt()!=1) return 165;
    panel->setProperty("sortMode",2);
    if (first(panel,"visibleRows")!="iris") return 166;
    pack->setProperty("running",true);
    if (!select(panel,"toggle","sodium") || panel->property("enabledCount").toInt()!=1 ||
        !call(panel,"openCatalogue") || catalogue->property("visible").toBool()) return 167;
    pack->setProperty("running",false);
    if (!call(panel,"openCatalogue") || !catalogue->property("visible").toBool() || size(catalogue,"matches")!=2) return 168;
    catalogue->setProperty("compatibleOnly",false);
    if (size(catalogue,"matches")!=3 || !select(catalogue,"choose","ferrite") || catalogue->property("canInstall").toBool()) return 169;
    catalogue->setProperty("compatibleOnly",true);
    if (!select(catalogue,"choose","sodium") || !catalogue->property("installed").toBool() ||
        catalogue->property("canInstall").toBool()) return 170;
    if (!select(catalogue,"choose","lithium") || !call(catalogue,"advance") ||
        !catalogue->property("reviewing").toBool() || !call(catalogue,"close") || panel->property("total").toInt()!=3) return 171;
    if (!call(panel,"openCatalogue") || !select(catalogue,"choose","lithium") || !call(catalogue,"advance") ||
        !call(catalogue,"advance") || panel->property("total").toInt()!=4 ||
        catalogue->property("visible").toBool()) return 172;
    pack->setProperty("section",2);
    if (panel->property("total").toInt()!=1 || first(panel,"visibleRows")!="faithful") return 173;
    pack->setProperty("section",3);
    if (panel->property("total").toInt()!=1 || first(panel,"visibleRows")!="complementary") return 174;
    pack->setProperty("section",4);
    if (!select(panel,"askRemove","local-world") || !confirmation->property("visible").toBool() ||
        !call(confirmation,"close") || panel->property("total").toInt()!=1) return 175;
    if (!select(panel,"askRemove","local-world") || !call(panel,"removeSelected") ||
        size(panel,"archived")!=1 || panel->property("total").toInt()!=0) return 176;
    if (!select(panel,"restoreWorld","local-world") || panel->property("total").toInt()!=1 ||
        size(panel,"archived")!=0) return 177;
    pack->setProperty("section",1);
    if (panel->property("total").toInt()!=4) return 178;
    pack->setProperty("packId",QStringLiteral("content-test-two"));
    if (panel->property("total").toInt()!=3) return 179;
    QTemporaryDir tmp;
    if(!tmp.isValid() || !lib.setOwnedPath(tmp.filePath("catalog.json"))) return 180;
    const auto id=lib.addPreviewPack("Vanilla 1.21.1","1.21.1","Vanilla","","",false);
    const auto dir=lib.ensurePackFolder(id);
    if(dir.isEmpty() || !QDir(dir).mkpath("game/mods") || !QDir(dir).mkpath("game/resourcepacks") ||
       !QDir(dir).mkpath("game/shaderpacks") || !QDir(dir).mkpath("game/saves/fixture") ||
       !QDir(dir).mkpath("game/saves/not-a-world")) return 181;
    const auto write=[&](const QString &path,const QByteArray &bytes=QByteArrayLiteral("fixture")) {
        QFile f(QDir(dir).filePath("game/"+path));
        return f.open(QIODevice::WriteOnly) && f.write(bytes)==bytes.size() && f.flush();
    };
    const auto sodium=QByteArray::fromHex("504B03041400000008000000215AD631653126000000240000000F0000006661627269632E6D6F642E6A736F6EAB56CA4BCC4D55B2520ACE4FC92CCD55D2512A4B2D2ACECCCF53B25232D033D3333450AA0500504B010214001400000008000000215AD631653126000000240000000F00000000000000000000000000000000006661627269632E6D6F642E6A736F6E504B050600000000010001003D000000530000000000");
    const auto iris=QByteArray::fromHex("504B03041400000000000000215A1E59EE5347000000470000000E0000007175696C742E6D6F642E6A736F6E7B227175696C745F6C6F61646572223A7B2276657273696F6E223A22312E382E38222C226D65746164617461223A7B226E616D65223A22497269732053686164657273227D7D7D504B010214001400000000000000215A1E59EE5347000000470000000E00000000000000000000000000000000007175696C742E6D6F642E6A736F6E504B050600000000010001003C000000730000000000");
    const auto jade=QByteArray::fromHex("504B03041400000008000000215ACE7D7CDB24000000220000000A0000006D636D6F642E696E666F8BAE56CA4BCC4D55B252F24A4C4955D2512A4B2D2ACECCCF53B2523234D5B354AA8D0500504B010214001400000008000000215ACE7D7CDB24000000220000000A00000000000000000000000000000000006D636D6F642E696E666F504B05060000000001000100380000004C0000000000");
    if(!write("mods/sodium-fabric-0.6.10.jar",sodium) || !write("mods/iris-fabric-1.8.8.jar",iris) ||
       !write("mods/jade-15.9.jar.disabled",jade) || !write("mods/ignore.txt") ||
       !write("resourcepacks/demo.zip") || !write("shaderpacks/demo.zip") || !write("saves/fixture/level.dat")) return 182;
    pack->setProperty("packId",id);
    pack->setProperty("packName","Vanilla 1.21.1");
    pack->setProperty("loader","Vanilla");
    pack->setProperty("section",1);
    if(!call(panel,"refresh") || panel->property("total").toInt()!=3 || panel->property("enabledCount").toInt()!=2) return 183;
    const auto labelMatches=[&](const QString &file,const QString &name,const QString &version) {
        const auto rows=scriptProperty(panel,"visibleRows");
        for(int i=0;i<rows.property("length").toInt();++i) {
            const auto row=rows.property(i);
            if(row.property("file").toString()==file)
                return row.property("name").toString()==name && row.property("version").toString()==version;
        }
        return false;
    };
    const auto expectedLabels=[&]{
        return labelMatches("sodium-fabric-0.6.10.jar","Sodium","0.6.10") &&
            labelMatches("iris-fabric-1.8.8.jar","Iris Shaders","1.8.8") &&
            labelMatches("jade-15.9.jar.disabled","Jade","15.9");
    };
    const auto waitLabels=[&]{
        for(int retry=0;retry<60 && !expectedLabels();++retry) wait(15);
        return expectedLabels();
    };
    if(!waitLabels()) return 206;
    pack->setProperty("query",QStringLiteral("Iris Shaders"));
    if(size(panel,"visibleRows")!=1 || !labelMatches("iris-fabric-1.8.8.jar","Iris Shaders","1.8.8")) return 207;
    pack->setProperty("query",QString{});
    const auto evidence=qEnvironmentVariable("WITHERCC_CONTENT_EVIDENCE");
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        for(int section=1;section<=4;++section) {
            pack->setProperty("section",section);
            if(panel->property("total").toInt()!=(section==1?3:1)) return 184;
            if(section==1 && !waitLabels()) return 208;
            if(!evidence.isEmpty() && (section==1 || section==4)) {
                wait(90);
                if(!window->grabWindow().save(QDir(evidence).filePath(QString("qt-%1-%2.png").arg(section).arg(theme)))) return 185;
            }
        }
    }
    pack->setProperty("section",1);
    if(!select(panel,"toggle","sodium-fabric-0.6.10.jar") || panel->property("enabledCount").toInt()!=1 ||
       !QFileInfo::exists(QDir(dir).filePath("game/mods/sodium-fabric-0.6.10.jar.disabled"))) return 186;
    Library fresh;
    if(!fresh.setOwnedPath(tmp.filePath("catalog.json")) ||
       fresh.scanPackContent(id,1).value("rows").toList().size()!=3 ||
       !fresh.togglePackMod(id,"sodium-fabric-0.6.10.jar.disabled") ||
       !write("mods/sodium-fabric-0.6.10.jar.disabled",sodium.chopped(12)) ||
       fresh.togglePackMod(id,"sodium-fabric-0.6.10.jar") ||
       fresh.togglePackMod(id,"../sodium-fabric-0.6.10.jar")) return 187;
    if(!call(panel,"refresh") || panel->property("total").toInt()!=4 ||
       !call(panel,"openCatalogue") || catalogue->property("visible").toBool()) return 188;
    if(!waitLabels() || !labelMatches("sodium-fabric-0.6.10.jar.disabled","sodium",QStringLiteral("—"))) return 209;
    const auto zip=QByteArray::fromHex("504B0304140000000800B6558B5DEE40E50509000000070000000B0000007061636B2E6D636D6574614BCBAC28292D4A0500504B01021400140000000800B6558B5DEE40E50509000000070000000B00000000000000000000000000000000007061636B2E6D636D657461504B0506000000000100010039000000320000000000");
    const auto make=[&](const QString &name,const QByteArray &bytes) {
        QFile f(tmp.filePath(name));
        return f.open(QIODevice::WriteOnly) && f.write(bytes)==bytes.size() && f.flush();
    };
    if(!make("example.jar",zip) || !make("example.zip",zip) || !make("broken.zip",zip.chopped(10))) return 189;
    const auto url=[&](const QString &name){return QUrl::fromLocalFile(tmp.filePath(name));};
    int finished=0;
    bool ok=false;
    QObject::connect(&lib,&Library::contentImportFinished,window,[&](const QString &pid,int,bool result,const QString &){
        if(pid==id){++finished;ok=result;}
    });
    const auto settled=[&](int count,bool success){
        for(int i=0;i<60 && lib.contentImportBusy();++i) wait(30);
        return !lib.contentImportBusy() && finished==count && ok==success;
    };
    panel->setProperty("pickerPack",id);
    panel->setProperty("pickerKind",1);
    if(!QMetaObject::invokeMethod(panel,"attachChosen",Q_ARG(QUrl,url("example.jar")),Q_ARG(bool,false)) ||
       !lib.contentImportBusy() || !settled(1,true) || panel->property("total").toInt()!=5) return 190;
    if(!lib.importPackContent(id,1,url("example.jar")) || !settled(2,false) || panel->property("total").toInt()!=5) return 191;
    if(!lib.togglePackMod(id,"example.jar") || !lib.importPackContent(id,1,url("example.jar")) ||
        !settled(3,false) || QFileInfo::exists(QDir(dir).filePath("game/mods/example.jar"))) return 192;
    if(!lib.importPackContent(id,2,url("example.zip")) || !settled(4,true) ||
       !lib.importPackContent(id,3,url("example.zip")) || !settled(5,true) ||
       !lib.importPackContent(id,2,url("broken.zip")) || !settled(6,false) ||
       !lib.importPackContent(id,4,url("example.zip")) || !settled(7,false)) return 193;
    for(const auto &name:{"game/mods/example.jar.disabled","game/resourcepacks/example.zip","game/shaderpacks/example.zip"}) {
        QFile copied(QDir(dir).filePath(name));
        if(!copied.open(QIODevice::ReadOnly) || copied.readAll()!=zip) return 194;
    }
    const QDir resources(QDir(dir).filePath("game/resourcepacks"));
    if(resources.exists("broken.zip") ||
        !resources.entryList({"*.withercc-import*"},QDir::Files|QDir::Hidden).isEmpty()) return 195;
    const auto bytesAt=[&](const QString &path,const QByteArray &expected) {
        QFile f(QDir(dir).filePath(path));
        return f.open(QIODevice::ReadOnly) && f.readAll()==expected;
    };
    pack->setProperty("section",1);
    panel->setProperty("selectedKey",QStringLiteral("example.jar.disabled"));
    auto *removeButton=panel->findChild<QObject *>("packContentRemove");
    if(!removeButton || !removeButton->property("enabled").toBool() ||
       !call(removeButton,"clicked") || !confirmation->property("visible").toBool()) return 210;
    pack->setProperty("section",2);
    if(!call(panel,"removeSelected") || size(panel,"archived")!=0 ||
       !bytesAt("game/mods/example.jar.disabled",zip)) return 211;
    pack->setProperty("section",1);
    if(!select(panel,"askRemove","example.jar.disabled") || !call(confirmation,"close") ||
       !call(panel,"removeSelected") || !bytesAt("game/mods/example.jar.disabled",zip)) return 212;
    if(!select(panel,"askRemove","example.jar.disabled") || !call(panel,"removeSelected") ||
       panel->property("total").toInt()!=4 || size(panel,"archived")!=1 ||
       QFileInfo::exists(QDir(dir).filePath("game/mods/example.jar.disabled")) ||
       !bytesAt("removed-content/mods/example.jar.disabled",zip)) return 213;
    if(fresh.scanContentArchive(id,1).size()!=1 || fresh.movePackContent(id,1,"../example.jar.disabled",true) ||
       fresh.movePackContent(id,9,"example.jar.disabled",true) ||
       !write("mods/EXAMPLE.JAR") || fresh.movePackContent(id,1,"example.jar.disabled",true) ||
       !bytesAt("game/mods/EXAMPLE.JAR","fixture") || !bytesAt("removed-content/mods/example.jar.disabled",zip)) return 214;
    if(!QDir(dir).rename("game/mods/EXAMPLE.JAR","game/mods/unrelated.jar") ||
       !select(panel,"restoreItem","example.jar.disabled") || size(panel,"archived")!=0 ||
       !bytesAt("game/mods/example.jar.disabled",zip)) return 215;
    const auto roundTrip=[&](int section,const QString &name,const QString &relative,const QByteArray &bytes) {
        pack->setProperty("section",section);
        const auto count=panel->property("total").toInt();
        const auto prefix=section==2?QStringLiteral("resourcepacks/"):QStringLiteral("shaderpacks/");
        if(!select(panel,"askRemove",name) || !call(panel,"removeSelected") ||
           panel->property("total").toInt()!=count-1 || size(panel,"archived")!=1 ||
           QFileInfo::exists(QDir(dir).filePath("game/"+prefix+relative)) ||
           !bytesAt("removed-content/"+prefix+relative,bytes)) return false;
        if(!evidence.isEmpty() && name=="example.zip" && section==2) {
            panel->setProperty("listingArchive",true);
            wait(70);
            if(!window->grabWindow().save(QDir(evidence).filePath("qt-content-archive.png"))) return false;
        }
        return select(panel,"restoreItem",name) && size(panel,"archived")==0 &&
               panel->property("total").toInt()==count && bytesAt("game/"+prefix+relative,bytes);
    };
    if(!roundTrip(2,"example.zip","example.zip",zip) || !roundTrip(3,"example.zip","example.zip",zip)) return 216;
    if(!QDir(dir).mkpath("game/resourcepacks/fixture-pack") || !write("resourcepacks/fixture-pack/pack.mcmeta") ||
       !QDir(dir).mkpath("game/shaderpacks/fixture-shader/shaders") ||
       !write("shaderpacks/fixture-shader/shaders/example.glsl") ||
       !roundTrip(2,"fixture-pack","fixture-pack/pack.mcmeta","fixture") ||
       !roundTrip(3,"fixture-shader","fixture-shader/shaders/example.glsl","fixture")) return 217;
    std::fprintf(stderr,"Content archive: three tabs, scope changes, cancellation, collision, restore and bytes verified.\n");
    pack->setProperty("section",4);
    if(panel->property("total").toInt()!=1 ||
       !select(panel,"askRemove","fixture") || !confirmation->property("visible").toBool() ||
       !call(confirmation,"close") || panel->property("total").toInt()!=1) return 196;
    if(!select(panel,"askRemove","fixture") || !call(panel,"removeSelected") ||
       panel->property("total").toInt()!=0 || size(panel,"archived")!=1) {
        std::fprintf(stderr,"Archive: active=%d display=%d backend=%lld pending=%s notice=%s\n",panel->property("total").toInt(),
            size(panel,"archived"),static_cast<long long>(lib.scanWorldArchive(id).size()),
            qPrintable(panel->property("pendingDelete").toString()),qPrintable(panel->property("notice").toString()));
        return 197;
    }
    panel->setProperty("listingArchive",true);
    wait(25);
    auto *archivedRows=panel->findChild<QObject *>("packContentArchivedRows");
    if(!archivedRows || archivedRows->property("count").toInt()!=1) return 203;
    if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-world-archive.png"))) return 204;
    QQmlComponent archiveSink(qmlEngine(window));
    archiveSink.setData("import QtQml\nQtObject { property url received; function capture(target: url) { received=target } }",QUrl{});
    std::unique_ptr<QObject> isolatedFolderSink(archiveSink.create());
    if(!isolatedFolderSink) return 411;
    QDesktopServices::setUrlHandler("file",isolatedFolderSink.get(),"capture");
    const auto releaseFolderSink=qScopeGuard([&]{QDesktopServices::unsetUrlHandler("file");});
    const auto captured83=[&]{return QDir::cleanPath(isolatedFolderSink->property("received").toUrl().toLocalFile());};
    auto *archiveFolderButton=panel->findChild<QObject *>("packContentOpenArchiveFolder");
    auto *archiveSearch=panel->findChild<QObject *>("packContentArchiveSearch");
    if(!archiveFolderButton || !archiveSearch || !archiveFolderButton->property("visible").toBool() ||
       !call(archiveFolderButton,"clicked") ||
       captured83()!=QDir(dir).filePath("removed-worlds") ||
       lib.openPackContentArchive("not-an-instance",4) ||
       lib.openPackWorldFolder(id,"../fixture") || lib.openPackWorldFolder(id,"fixture") ||
       captured83()!=QDir(dir).filePath("removed-worlds")) return 412;
    panel->setProperty("archiveQuery",QStringLiteral("nomatch"));
    if(archivedRows->property("count").toInt()!=0) return 413;
    panel->setProperty("archiveQuery",QStringLiteral("FIXTURE"));
    if(archivedRows->property("count").toInt()!=1) return 414;
    const auto archived83=lib.scanWorldArchive(id);
    if(archived83.size()!=1 || archived83.first().toMap().value("modified").toLongLong()<=0) return 415;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-world-archive-tools-"+QString::number(theme)+".png"))) return 416;
    }
    QFile archive(QDir(dir).filePath("removed-worlds/fixture/level.dat"));
    if(!archive.open(QIODevice::ReadOnly) || archive.readAll()!="fixture") return 198;
    archive.close();
    if(fresh.scanWorldArchive(id).size()!=1 || fresh.movePackWorld(id,"../fixture",true) ||
       fresh.movePackWorld("04af5ff0-0d33-4bbb-bdf8-a430846b1d81","fixture",true)) return 199;
    if(!QDir(dir).mkpath("game/saves/FIXTURE") || !write("saves/FIXTURE/level.dat") ||
       fresh.movePackWorld(id,"fixture",true) || fresh.scanWorldArchive(id).size()!=1) return 200;
    if(!QDir(dir).rename("game/saves/FIXTURE","game/saves/independent") ||
       !select(panel,"restoreWorld","fixture") || panel->property("total").toInt()!=2 ||
       size(panel,"archived")!=0 || QFileInfo::exists(archive.fileName())) return 201;
    QFile restored(QDir(dir).filePath("game/saves/fixture/level.dat"));
    if(!restored.open(QIODevice::ReadOnly) || restored.readAll()!="fixture") return 202;
    auto *worldFolderButton=panel->findChild<QObject *>("packContentOpenWorldFolder");
    if(panel->property("selectedKey").toString()!="fixture" || !worldFolderButton ||
       !worldFolderButton->property("visible").toBool() || !call(worldFolderButton,"clicked") ||
       captured83()!=QDir(dir).filePath("game/saves/fixture")) return 417;
    QDesktopServices::unsetUrlHandler("file");
    std::fprintf(stderr,"World archives: local desktop folder dispatch captured, guarded paths, archive search/mtime, no overwrite, restored selection and five themes.\n");

    const auto fileData=[](const QString &path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
    };
    const auto sources=tmp.filePath("sources");
    if(!QDir().mkpath(sources+"/sample-world/region") ||
       !QDir().mkpath(sources+"/sample-resource/assets") ||
       !QDir().mkpath(sources+"/sample-shader/shaders") ||
       !QDir().mkpath(sources+"/bad-world") ||
       !make("sources/sample-world/level.dat","world descriptor") ||
       !make("sources/sample-world/region/r.0.0.mca","world chunk bytes") ||
       !make("sources/sample-resource/pack.mcmeta","resource descriptor") ||
       !make("sources/sample-resource/assets/example.txt","resource payload") ||
       !make("sources/sample-shader/shaders/first.glsl","shader payload")) return 218;
    const auto folderUrl=[&](const QString &name){return QUrl::fromLocalFile(sources+"/"+name+"/");};
    int operation=finished;
    if(!make("cancelled.jar",zip) || !QDir().mkpath(sources+"/cancelled-world") ||
       !make("sources/cancelled-world/level.dat","untouched")) return 227;
    const auto cancelBeforeWorker=[&](int section,auto start) {
        pack->setProperty("section",section);
        auto *pool=QThreadPool::globalInstance();
        const int threads=pool->maxThreadCount();
        pool->setMaxThreadCount(1);
        QSemaphore gate;
        auto blocker=QtConcurrent::run([&gate]{gate.acquire();});
        const bool started=start();
        wait(220);
        const auto running=lib.contentTransferStatus(id,section);
        const bool scoped=running.value("active").toBool() &&
            lib.contentTransferStatus(id,section==4?1:4).isEmpty() &&
            !lib.cancelContentImport(id,section==4?1:4);
        auto *cancel=panel->findChild<QObject *>("packCancelContentImport");
        const bool canClick=cancel && cancel->property("enabled").toBool();
        const bool action=canClick && call(cancel,"clicked") &&
            lib.contentTransferStatus(id,section).value("cancelling").toBool();
        gate.release();
        blocker.waitForFinished();
        pool->setMaxThreadCount(threads);
        const bool complete=started && settled(++operation,false);
        const auto msg=panel->property("notice").toString();
        if(!started || !scoped || !action || !complete || !msg.contains(QStringLiteral("отменён"))) {
            std::fprintf(stderr,"Cancel %d: started=%d scoped=%d button=%d enabled=%d action=%d complete=%d msg=%s\n",
                         section,started,scoped,cancel!=nullptr,canClick,action,complete,qPrintable(msg));
            return false;
        }
        return lib.contentTransferStatus(id,section).isEmpty();
    };
    if(!cancelBeforeWorker(1,[&]{return lib.importPackContent(id,1,url("cancelled.jar"));}) ||
       QFileInfo::exists(QDir(dir).filePath("game/mods/cancelled.jar")) ||
       !cancelBeforeWorker(4,[&]{return lib.importPackFolder(id,4,folderUrl("cancelled-world"));}) ||
       QFileInfo::exists(QDir(dir).filePath("game/saves/cancelled-world")) ||
       fileData(sources+"/cancelled-world/level.dat")!="untouched") return 228;
    auto commit=ContentTransfer{};
    if(!commit.beginCommit() || commit.cancel() || commit.cancelled()) return 229;
    std::fprintf(stderr,"Import cancellation: QML action for file and folder, outside scope refused, no commit after cancellation.\n");
    panel->setProperty("pickerPack",QStringLiteral("incorrect-pack"));
    panel->setProperty("pickerKind",4);
    if(!QMetaObject::invokeMethod(panel,"attachChosen",Q_ARG(QUrl,folderUrl("sample-world")),Q_ARG(bool,true)) ||
       lib.contentImportBusy() || finished!=operation) return 219;
    panel->setProperty("pickerPack",id);
    if(!QMetaObject::invokeMethod(panel,"attachChosen",Q_ARG(QUrl,folderUrl("sample-world")),Q_ARG(bool,true)) ||
       !lib.contentImportBusy() || !settled(++operation,true) ||
       panel->property("total").toInt()!=3 || !bytesAt("game/saves/sample-world/region/r.0.0.mca","world chunk bytes") ||
       fileData(sources+"/sample-world/region/r.0.0.mca")!="world chunk bytes") return 220;
    if(!lib.importPackFolder(id,4,folderUrl("sample-world")) || !settled(++operation,false) ||
       !lib.importPackFolder(id,4,folderUrl("bad-world")) || !settled(++operation,false) ||
       lib.importPackFolder(id,1,folderUrl("sample-world")) || lib.importPackFolder(id,4,QUrl("https://example.invalid/")) ||
       !bytesAt("game/saves/sample-world/level.dat","world descriptor")) return 221;
    if(!lib.importPackFolder(id,2,folderUrl("sample-resource")) || !settled(++operation,true) ||
       !lib.importPackFolder(id,3,folderUrl("sample-shader")) || !settled(++operation,true) ||
       !bytesAt("game/resourcepacks/sample-resource/assets/example.txt","resource payload") ||
       !bytesAt("game/shaderpacks/sample-shader/shaders/first.glsl","shader payload") ||
       fresh.scanPackContent(id,4).value("rows").toList().size()!=3) return 222;
    // A folder containing the destination must not recursively import itself.
    if(!make("level.dat","synthetic parent marker") ||
       !lib.importPackFolder(id,4,QUrl::fromLocalFile(tmp.path())) || !settled(++operation,false)) return 223;
    // Fail after creating the temporary directory without committing an incomplete copy.
    QString deep;
    for(int i=0;i<34;++i) deep+="/x";
    if(!QDir().mkpath(sources+"/too-deep"+deep) ||
       !make("sources/too-deep/level.dat","later rejected") ||
       !lib.importPackFolder(id,4,folderUrl("too-deep")) || !settled(++operation,false) ||
       QFileInfo::exists(QDir(dir).filePath("game/saves/too-deep"))) return 224;
    for(const auto &section:{"resourcepacks","shaderpacks","saves"}) {
        const QDir output(QDir(dir).filePath(QStringLiteral("game/")+section));
        if(!output.entryList({".withercc-folder-*"},QDir::Dirs|QDir::Hidden|QDir::NoDotAndDotDot).isEmpty()) return 225;
    }
    if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-imported-world.png"))) return 226;
    const auto rootZip=QByteArray::fromHex("504B03041400000008000000215AE1D6F9780C0000000A000000090000006C6576656C2E6461742BCACF2F5128CF2FCA490100504B03041400000008000000215A75BDF8370D0000000B00000010000000726567696F6E2F722E302E302E6D63612BCACF2F51284A4DCFCCCF0300504B010214001400000008000000215AE1D6F9780C0000000A0000000900000000000000000000000000000000006C6576656C2E646174504B010214001400000008000000215A75BDF8370D0000000B000000100000000000000000000000000033000000726567696F6E2F722E302E302E6D6361504B05060000000002000200750000006E0000000000");
    const auto wrappedZip=QByteArray::fromHex("504B03041400000000000000215AC109398B0D0000000D0000001C0000007061636B2F6578616D706C652D776F726C642F6C6576656C2E6461747772617070656420776F726C64504B03041400000000000000215A625D650C0E0000000E000000230000007061636B2F6578616D706C652D776F726C642F726567696F6E2F722E312E312E6D63617772617070656420726567696F6E504B03041400000000000000215ADF0CCEEE0E0000000E0000000A000000526561646D652E747874646F206E6F7420696E636C756465504B010214001400000000000000215AC109398B0D0000000D0000001C00000000000000000000000000000000007061636B2F6578616D706C652D776F726C642F6C6576656C2E646174504B010214001400000000000000215A625D650C0E0000000E0000002300000000000000000000000000470000007061636B2F6578616D706C652D776F726C642F726567696F6E2F722E312E312E6D6361504B010214001400000000000000215ADF0CCEEE0E0000000E0000000A0000000000000000000000000096000000526561646D652E747874504B05060000000003000300D3000000CC0000000000");
    const auto twoWorlds=QByteArray::fromHex("504B03041400000008000000215A5DA840E10D0000000B00000011000000776F726C642D412F6C6576656C2E6461744BCB2C2A2E5128CF2FCA490100504B03041400000008000000215A0067E9F10E0000000C00000011000000776F726C642D422F6C6576656C2E6461742B4E4DCECF4B5128CF2FCA490100504B010214001400000008000000215A5DA840E10D0000000B000000110000000000000000000000000000000000776F726C642D412F6C6576656C2E646174504B010214001400000008000000215A0067E9F10E0000000C00000011000000000000000000000000003C000000776F726C642D422F6C6576656C2E646174504B050600000000020002007E000000790000000000");
    auto damaged=wrappedZip;
    const auto damagedAt=damaged.indexOf("wrapped world");
    if(damagedAt<0) return 230;
    damaged[damagedAt]='W';
    if(!make("root-world.zip",rootZip) || !make("archive-name.zip",wrappedZip) ||
       !make("multiple-worlds.zip",twoWorlds) || !make("damaged.zip",damaged)) return 231;
    if(!cancelBeforeWorker(4,[&]{return lib.importPackContent(id,4,url("root-world.zip"));}) ||
       QFileInfo::exists(QDir(dir).filePath("game/saves/root-world")) ||
       !lib.importPackContent(id,4,url("damaged.zip")) || !settled(++operation,false) ||
       QFileInfo::exists(QDir(dir).filePath("game/saves/example-world"))) return 232;
    panel->setProperty("pickerPack",id);
    panel->setProperty("pickerKind",4);
    auto *githubForm=panel->findChild<QObject *>("packContentGitHubWorldDialog");
    auto *githubMenu=panel->findChild<QObject *>("packContentGitHubWorldAction");
    if(!githubForm || !githubMenu || !call(githubMenu,"triggered")) return 432;
    wait(100);
    auto *githubInput=githubForm->findChild<QObject *>("packContentGitHubWorldLink");
    auto *githubSubmit=githubForm->findChild<QObject *>("packContentGitHubWorldSubmit");
    auto *githubError=githubForm->findChild<QObject *>("packContentGitHubWorldError");
    if(!githubForm->property("visible").toBool() || !githubInput || !githubSubmit || !githubError ||
       githubSubmit->property("enabled").toBool()) return 433;
    githubInput->setProperty("text",QStringLiteral("https://github.com/Test/Worlds"));
    if(!githubSubmit->property("enabled").toBool() || !call(githubSubmit,"clicked") ||
       !githubError->property("text").toString().contains(QStringLiteral("прямую")) ||
       lib.contentImportBusy() || finished!=operation) return 434;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-world-github-"+QString::number(theme)+".png"))) return 435;
    }
    if(!call(githubForm,"close")) return 436;
    auto *preview84=panel->findChild<QObject *>("packContentWorldZipPreview");
    auto *confirm84=preview84?preview84->findChild<QObject *>("packContentWorldZipConfirm"):nullptr;
    const auto pick84=[&](const QString &file) {
        return QMetaObject::invokeMethod(panel,"attachChosen",Q_ARG(QUrl,url(file)),Q_ARG(bool,false)) &&
            preview84 && preview84->property("visible").toBool();
    };
    const auto wait84=[&] {
        for(int i=0;i<100 && panel->property("worldZipBusy").toBool();++i) wait(15);
        return !panel->property("worldZipBusy").toBool();
    };
    if(!pick84("multiple-worlds.zip") || !wait84() || !confirm84 || confirm84->property("enabled").toBool() ||
       !call(preview84,"close") || lib.installPreviewedWorldZip(id)) return 418;
    if(!pick84("damaged.zip") || !wait84() || confirm84->property("enabled").toBool()) return 428;
    auto *damageNotice=preview84->findChild<QObject *>("packContentWorldZipNotice");
    if(!damageNotice || !damageNotice->property("text").toString().contains(QStringLiteral("повреждены")) ||
       lib.installPreviewedWorldZip(id) || finished!=operation || lib.contentImportBusy() ||
       QFileInfo::exists(QDir(dir).filePath("game/saves/example-world"))) return 429;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-world-damaged-zip-"+QString::number(theme)+".png"))) return 430;
    }
    if(!call(preview84,"close") || !pick84("archive-name.zip") || !wait84() ||
       !confirm84->property("enabled").toBool() || finished!=operation ||
       QFileInfo::exists(QDir(dir).filePath("game/saves/example-world")) || !call(preview84,"close")) return 431;
    if(!pick84("root-world.zip") || !wait84() || !confirm84->property("enabled").toBool() ||
       lib.contentImportBusy() || finished!=operation || QFileInfo::exists(QDir(dir).filePath("game/saves/root-world"))) return 419;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-world-zip-preview-"+QString::number(theme)+".png"))) return 420;
    }
    auto changed84=rootZip;
    const auto marker84=changed84.indexOf("PK\x01\x02");
    if(marker84<0) return 421;
    changed84[marker84+12]=char(changed84[marker84+12]^1); // only ZIP directory modification time; archive remains valid
    {
        QFile sameSize(tmp.filePath("root-world.zip"));
        if(!sameSize.open(QIODevice::ReadWrite) || sameSize.write(changed84)!=changed84.size() || !sameSize.flush() ||
           !call(confirm84,"clicked") || !settled(++operation,false) ||
           QFileInfo::exists(QDir(dir).filePath("game/saves/root-world")) ||
           !lib.jobNotice().contains(QStringLiteral("после предпросмотра")) ||
           !sameSize.seek(0) || sameSize.write(rootZip)!=rootZip.size()) return 422;
    }
    if(!pick84("root-world.zip") || !wait84() || !confirm84->property("enabled").toBool() ||
       !call(confirm84,"clicked") || !lib.contentImportBusy() || !settled(++operation,true) ||
       !bytesAt("game/saves/root-world/region/r.0.0.mca","root region") ||
       !bytesAt("game/saves/root-world/level.dat","root world") ||
       fileData(tmp.filePath("root-world.zip"))!=rootZip) return 233;
    if(!lib.importPackContent(id,4,url("archive-name.zip")) || !settled(++operation,true) ||
       !bytesAt("game/saves/example-world/region/r.1.1.mca","wrapped region") ||
       !bytesAt("game/saves/example-world/level.dat","wrapped world") ||
       QFileInfo::exists(QDir(dir).filePath("game/saves/example-world/Readme.txt"))) return 234;
    if(!lib.importPackContent(id,4,url("multiple-worlds.zip")) || !settled(++operation,false) ||
       !lib.importPackContent(id,4,url("root-world.zip")) || !settled(++operation,false) ||
       !bytesAt("game/saves/root-world/level.dat","root world") ||
       fresh.scanPackContent(id,4).value("rows").toList().size()!=5 ||
       !QDir(QDir(dir).filePath("game/saves")).entryList({".withercc-folder-*"},QDir::Dirs|QDir::Hidden).isEmpty()) return 235;
    if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-world-zip.png"))) return 236;
    std::fprintf(stderr,"World ZIP preview: scope, no import before confirmation, malformed rejection, same-size mutation refusal, import and unchanged source, five themes.\n");

    {
        QLockFile busyWorlds(QDir(dir).filePath(".withercc-worlds.lock"));
        if(!busyWorlds.tryLock(0)) return 423;
        if(!lib.importPackFolder(id,4,folderUrl("cancelled-world")) || !settled(++operation,false) ||
           !lib.jobNotice().contains(QStringLiteral("сейчас используется")) ||
           !make("new-lock-world.zip",rootZip) ||
           !lib.importPackContent(id,4,url("new-lock-world.zip")) || !settled(++operation,false) ||
           !lib.jobNotice().contains(QStringLiteral("сейчас используется")) ||
           fresh.movePackWorld(id,"fixture",false) ||
           !bytesAt("game/saves/fixture/level.dat","fixture") ||
           QFileInfo::exists(QDir(dir).filePath("game/saves/new-lock-world")) ||
           QFileInfo::exists(QDir(dir).filePath("game/saves/cancelled-world")) ||
           !QDir(QDir(dir).filePath("game/saves")).entryList({".withercc-folder-*"},QDir::Dirs|QDir::Hidden).isEmpty()) return 424;
    }
    if(!pick84("archive-name.zip") || !wait84() || confirm84->property("enabled").toBool() ||
       !panel->property("worldZipInfo").toMap().value("occupied").toBool() ||
       lib.installPreviewedWorldZip(id) || finished!=operation) return 425;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-world-name-conflict-"+QString::number(theme)+".png"))) return 426;
    }
    if(!call(preview84,"close") ||
       !lib.importPackContent(id,4,url("new-lock-world.zip")) || !settled(++operation,true) ||
       !bytesAt("game/saves/new-lock-world/level.dat","root world") ||
       !bytesAt("game/saves/example-world/level.dat","wrapped world")) return 427;
    std::fprintf(stderr,"World operation coordination: busy refusal, no staging, retry, duplicate preview in five themes.\n");

    const auto forgeJar=QByteArray::fromBase64("UEsDBBQAAAAIALOVi13vf5Ma8AAAAJgBAAASAAAATUVUQS1JTkYvbW9kcy50b21sbY5NS8NAEIbv+yuGjRAEKYinHHIQvAi2Bw96SEOYZCZxy+5O2F2rRfzvssRWWrwN77wfjxN6EiQOtd7hHkdntSogmWQZeh4lMCTsLYOJ4CVBemNwQotDkYmzxcMGHdflaxA/wWSlR1uqpnFCsW2hgEGcY5+UE3qkWjucO0wWoz7L6zXOsNX3+bPVUMAD2/dPzpeXxIo4DsHMyYivy/Jv4Fj7kec74z2Hi+IF7Pez5xBzha6qSqtcdFKuvkZjebXD8LJI31o1DfHMntgPhuPqxN62x9wz+olr3dze3F1n/zlV5EE8YTh0TuhfrsVxCfYDUEsDBBQAAAAIALOVi12WStkaUgAAAHQAAAAUAAAATUVUQS1JTkYvTUFOSUZFU1QuTUbzTczLTEstLtENSy0qzszPs1Iw1DPg5fLMLchJzU3NK0ksyczPQ0ga6xnp8XIpmOsmpZYk8nLxcvkl5qZaKZQX5eel6xenJoNU49ZtaWkJ0gMAUEsDBBQAAAAIALOVi111WE39LAAAACoAAAAPAAAAZmFicmljLm1vZC5qc29uq1bKS8xNVbJScktMKspMVkhLzMlJSkzOVtJRKkstKs7Mz1OyUjLRM1CqBQBQSwECFAAUAAAACACzlYtd73+TGvAAAACYAQAAEgAAAAAAAAAAAAAAAAAAAAAATUVUQS1JTkYvbW9kcy50b21sUEsBAhQAFAAAAAgAs5WLXZZK2RpSAAAAdAAAABQAAAAAAAAAAAAAAAAAIAEAAE1FVEEtSU5GL01BTklGRVNULk1GUEsBAhQAFAAAAAgAs5WLXXVYTf0sAAAAKgAAAA8AAAAAAAAAAAAAAAAApAEAAGZhYnJpYy5tb2QuanNvblBLBQYAAAAAAwADAL8AAAD9AQAAAAA=");
    const auto neoJar=QByteArray::fromBase64("UEsDBBQAAAAIALOVi10Jg8+AdwAAAIwAAAAbAAAATUVUQS1JTkYvbmVvZm9yZ2UubW9kcy50b21sRcyxCgIxDIDhvU8hXYogpSc4ZnAUxEHcSpFgolSa5mi9A9/+EBHn/+cTpaMicQP7xBnvUqyJUZR6SkaUDgQOp4bXl2rpzlDuY8H3CYXB7aeGq8s3zNx61gp25wcfPgjxyJW43jJ3/zdS+r1nrA8GG7fBh83amgVQSwMEFAAAAAgAs5WLXZo7XJVCAAAAQgAAABIAAABNRVRBLUlORi9tb2RzLnRvbWyLjs7NTymOjeXKzU/xTLFVSssvSk+NTywtSlTiSsksLshJrPRLzE21VXIsLUpUcAPJKnGVpRYVZ+bn2SoZ6hkoAQBQSwECFAAUAAAACACzlYtdCYPPgHcAAACMAAAAGwAAAAAAAAAAAAAAAAAAAAAATUVUQS1JTkYvbmVvZm9yZ2UubW9kcy50b21sUEsBAhQAFAAAAAgAs5WLXZo7XJVCAAAAQgAAABIAAAAAAAAAAAAAAAAAsAAAAE1FVEEtSU5GL21vZHMudG9tbFBLBQYAAAAAAgACAIkAAAAiAQAAAAA=");
    const auto unresolvedJar=QByteArray::fromBase64("UEsDBBQAAAAIALOVi134pdi8OQAAAD4AAAASAAAATUVUQS1JTkYvbW9kcy50b21si47OzU8pjo3lys1P8UxRsFVQKizNTC2JLy7Jz0tV4ipLLSrOzM8DiatUp2XmpOplJRaFQQRrlbgAUEsDBBQAAAAIALOVi13B8UR5OwAAAEMAAAAUAAAATUVUQS1JTkYvTUFOSUZFU1QuTUbzTczLTEstLtENSy0qzszPs1Iw1DPg5eLl8kvMTbVSSExK5uXyzC3ISc1NzStJLMnMz0OotLS0BKkEAFBLAQIUABQAAAAIALOVi134pdi8OQAAAD4AAAASAAAAAAAAAAAAAAAAAAAAAABNRVRBLUlORi9tb2RzLnRvbWxQSwECFAAUAAAACACzlYtdwfFEeTsAAABDAAAAFAAAAAAAAAAAAAAAAABpAAAATUVUQS1JTkYvTUFOSUZFU1QuTUZQSwUGAAAAAAIAAgCCAAAA1gAAAAAA");
    const auto invalidJar=QByteArray::fromBase64("UEsDBBQAAAAIALOVi13o3ClvOgAAAD4AAAASAAAATUVUQS1JTkYvbW9kcy50b21sS0ktTi7KLCjJzM+zVVdX54qOzs1PKY6N5crNT/FMUbBVUErKTy8tVuJKySwuyEms9EvMTQWJOoFFAVBLAQIUABQAAAAIALOVi13o3ClvOgAAAD4AAAASAAAAAAAAAAAAAAAAAAAAAABNRVRBLUlORi9tb2RzLnRvbWxQSwUGAAAAAAEAAQBAAAAAagAAAAAA");
    const auto mockPack=[&](const QString &loader,const QHash<QString,QByteArray> &mods,const QString &suffix=QStringLiteral(" metadata")) {
        const auto packId=lib.addPreviewPack(loader+suffix,"1.21.1",loader,"","",false);
        const auto home=lib.ensurePackFolder(packId);
        if(home.isEmpty() || !QDir(home).mkpath("game/mods")) return QString{};
        for(auto it=mods.cbegin();it!=mods.cend();++it) {
            QFile f(QDir(home).filePath("game/mods/"+it.key()));
            if(!f.open(QIODevice::WriteOnly|QIODevice::NewOnly) || f.write(it.value())!=it.value().size()) return QString{};
        }
        return packId;
    };
    const auto forgeId=mockPack("Forge",{{"irrelevant-filename.jar",forgeJar},{"aura-both.jar",neoJar},
        {"missing-version.jar.disabled",unresolvedJar},{"malformed-0.1.0.jar",invalidJar}});
    const auto neoId=mockPack("NeoForge",{{"aura-both.jar",neoJar}});
    const auto fabricId=mockPack("Fabric",{{"irrelevant-filename.jar",forgeJar}});
    if(forgeId.isEmpty() || neoId.isEmpty() || fabricId.isEmpty()) return 237;
    const auto switchMods=[&](const QString &key,const QString &loader) {
        pack->setProperty("packId",key);
        pack->setProperty("packName",loader+" metadata");
        pack->setProperty("loader",loader);
        pack->setProperty("section",1);
        return call(panel,"refresh");
    };
    const auto waitOne=[&](const QString &filename,const QString &name,const QString &version) {
        for(int i=0;i<80 && !labelMatches(filename,name,version);++i) wait(15);
        return labelMatches(filename,name,version);
    };
    if(!switchMods(forgeId,"Forge") || !waitOne("irrelevant-filename.jar",QStringLiteral("Map \"Atlas\" # Deluxe"),"3.2.7-beta") ||
       !labelMatches("aura-both.jar","Aura Forge","1.0") ||
       !labelMatches("missing-version.jar.disabled","quiet_stone",QStringLiteral("—")) ||
       !labelMatches("malformed-0.1.0.jar","malformed",QStringLiteral("—"))) return 238;
    pack->setProperty("query",QStringLiteral("Atlas"));
    if(size(panel,"visibleRows")!=1 || !labelMatches("irrelevant-filename.jar",QStringLiteral("Map \"Atlas\" # Deluxe"),"3.2.7-beta")) return 239;
    pack->setProperty("query",QString{});
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(80);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-forge-mod-metadata-"+QString::number(theme)+".png"))) return 240;
    }
    if(!switchMods(fabricId,"Fabric") || !switchMods(neoId,"NeoForge") ||
       !waitOne("aura-both.jar","Aura Tools","5.1.0") || size(panel,"visibleRows")!=1 ||
       !switchMods(fabricId,"Fabric") || !waitOne("irrelevant-filename.jar","Fabric fallback","4.0")) return 241;

    const auto worldMetadata=QByteArray::fromBase64("H4sIAAAAAAAACuNiYOBiYHFJLEnkZGDzSy0uSU3hYmBgYGRm4AYJhqUWFWfm5zEwMD9nQBfiL2ZgAAAmR52wPwAAAA==");
    const auto duplicateMetadata=QByteArray::fromBase64("H4sIAAAAAAAACuNiYOBiYHFJLEnkZGDzSy0uSU3hYmBgYGRm4AYJhqUWFWfm5zEwMD9nQBfiL0YXYWBlYAAAofVJiFEAAAA=");
    const auto resourceZip=QByteArray::fromBase64("UEsDBBQAAAAIAFyWi12j7PdEMQAAADMAAAALAAAAcGFjay5tY21ldGGrVipITM5WsqoG0/Fp+UW5iSVKVsYmOkopqcXJRZkFJZn5eUpWSm6ZFSWlRalKtbUAUEsBAhQAFAAAAAgAXJaLXaPs90QxAAAAMwAAAAsAAAAAAAAAAAAAAAAAAAAAAHBhY2subWNtZXRhUEsFBgAAAAABAAEAOQAAAFoAAAAAAA==");
    const auto assetId=lib.addPreviewPack("Resource and world metadata","1.21.1","Vanilla","","",false);
    const auto assetHome=QDir(lib.ensurePackFolder(assetId));
    const auto asset=[&](const QString &relative,const QByteArray &bytes) {
        const auto dest=assetHome.filePath("game/"+relative);
        if(!QDir().mkpath(QFileInfo(dest).absolutePath())) return false;
        QFile file(dest);
        return file.open(QIODevice::WriteOnly|QIODevice::NewOnly) && file.write(bytes)==bytes.size();
    };
    if(assetId.isEmpty() || !asset("resourcepacks/archive.zip",resourceZip) ||
       !asset("resourcepacks/folder/pack.mcmeta",QByteArray::fromHex("efbbbf")+
            QByteArrayLiteral("{\"pack\":{\"pack_format\":32}}")) ||
       !asset("resourcepacks/bad.zip",resourceZip.chopped(10)) ||
       !asset("saves/fixture/level.dat",worldMetadata) || !asset("saves/duplicate/level.dat",duplicateMetadata) ||
       !asset("saves/truncated/level.dat",worldMetadata.chopped(9))) return 242;
    if(!switchMods(assetId,"Vanilla")) return 243;
    pack->setProperty("packName","Resource and world metadata");
    const auto openAssets=[&](int section) {
        pack->setProperty("section",section);
        return call(panel,"refresh") && size(panel,"visibleRows")==3;
    };
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        if(!openAssets(2) || !waitOne("archive.zip","archive",QStringLiteral("Формат пакета 34")) ||
           !labelMatches("folder","folder",QStringLiteral("Формат пакета 32")) ||
           !labelMatches("bad.zip","bad",QStringLiteral("—"))) return 244;
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-content-format-2-"+QString::number(theme)+".png"))) return 245;
        if(!openAssets(4) || !waitOne("fixture","fixture","DataVersion 3955") ||
           !labelMatches("duplicate","duplicate",QStringLiteral("—")) ||
           !labelMatches("truncated","truncated",QStringLiteral("—"))) return 246;
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-content-format-4-"+QString::number(theme)+".png"))) return 247;
    }
    if(!openAssets(2) || !openAssets(4) || !openAssets(2) ||
       !waitOne("archive.zip","archive",QStringLiteral("Формат пакета 34"))) return 248;

    const auto optionsPath=assetHome.filePath("game/options.txt");
    const QByteArray oldOptions=QByteArray::fromHex("efbbbf")+
        QByteArray("renderDistance:10\r\nenableVsync:false\r\nkey_key.forward:key.keyboard.w\r\nresourcePacks:[\"vanilla\"]\r\ncustom:keep:colons\ninvertY:true\r\n");
    if(!asset("options.txt",oldOptions) || !call(pack,"openGameOptions") ||
       pack->property("mode").toString()!="game-options" ||
       !lib.packGameOptions(assetId).value("values").toMap().value("invertY").toBool()) return 249;
    const auto initial=lib.packGameOptions(assetId).value("revision").toString();
    pack->setProperty("optionSection",QStringLiteral("video"));
    const auto saveOptions=[&](const QVariantMap &changes) {
        pack->setProperty("optionDraft",changes);
        bool ok=false;
        return QMetaObject::invokeMethod(pack,"commitGameOptions",Q_RETURN_ARG(bool,ok)) && ok;
    };
    if(saveOptions({{"maxFps","290"}}) || fileData(optionsPath)!=oldOptions ||
       lib.savePackGameOptions(assetId,initial,{{"unknown","true"}}) ||
       lib.savePackGameOptions(assetId,initial,{{"enableVsync","true\nextra:false"}})) return 250;
    if(!saveOptions({{"renderDistance","16"},{"enableVsync",true},{"soundCategory_music","0,25"}})) return 251;
    auto expected=oldOptions;
    expected.replace("renderDistance:10","renderDistance:16").replace("enableVsync:false","enableVsync:true");
    expected+="soundCategory_music:0.25\r\n";
    if(fileData(optionsPath)!=expected || lib.savePackGameOptions(assetId,initial,{{"maxFps","144"}}) ||
       fileData(optionsPath)!=expected) return 252;
    Library afterOptions;
    if(!afterOptions.setOwnedPath(tmp.filePath("catalog.json")) ||
       afterOptions.packGameOptions(assetId).value("values").toMap().value("renderDistance")!="16" ||
       afterOptions.packGameOptions(forgeId).value("revision")!="missing") return 253;
    const auto external=expected+QByteArray("thirdParty:value\r\n");
    {
        QFile file(optionsPath);
        if(!file.open(QIODevice::WriteOnly|QIODevice::Truncate) || file.write(external)!=external.size()) return 254;
    }
    if(saveOptions({{"maxFps","144"}}) || fileData(optionsPath)!=external ||
       !pack->property("status").toString().contains(QStringLiteral("изменился"))) return 255;
    if(!call(pack,"openGameOptions")) return 256;
    pack->setProperty("optionSection",QStringLiteral("video"));
    pack->setProperty("running",true);
    if(saveOptions({{"renderDistance","20"}}) || fileData(optionsPath)!=external) return 257;
    pack->setProperty("running",false);
    pack->setProperty("optionDraft",QVariantMap{});
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(100);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-game-options-"+QString::number(theme)+".png"))) return 258;
    }
    if(!lib.savePackGameOptions(forgeId,"missing",{{"maxFps","90"}}) ||
       afterOptions.packGameOptions(forgeId).value("values").toMap().value("maxFps")!="90" ||
       fileData(optionsPath)!=external) return 259;

    auto resourceOptions=external;
    resourceOptions.replace("resourcePacks:[\"vanilla\"]",
        "resourcePacks:[\"vanilla\",\"file/archive.zip\",\"mod:style\",\"file/missing.zip\"]");
    const auto writeResourceOptions=[&](const QByteArray &bytes) {
        QFile f(optionsPath);
        return f.open(QIODevice::WriteOnly|QIODevice::Truncate) && f.write(bytes)==bytes.size();
    };
    if(!writeResourceOptions(resourceOptions) || !call(pack,"openGameOptions")) return 260;
    pack->setProperty("optionSection",QStringLiteral("resources"));
    auto *form=window->findChild<QObject *>("gameOptionsForm");
    auto *picker=window->findChild<QObject *>("installedResourceChoice");
    if(!form || !picker || !pack->property("resourceOptionsAvailable").toBool() ||
       pack->property("resourceDraftChanged").toBool() || !picker->setProperty("currentIndex",2) ||
       !call(window->findChild<QObject *>("addActiveResource"),"clicked") ||
       !pack->property("resourceDraftChanged").toBool() || fileData(optionsPath)!=resourceOptions) return 261;
    if(!QMetaObject::invokeMethod(form,"movePack",Q_ARG(int,-1))) return 262;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-active-resources-"+QString::number(theme)+".png"))) return 263;
    }
    const auto baseRes=lib.packGameOptions(assetId);
    const auto filesRev=baseRes.value("resources").toMap().value("fileRevision").toString();
    const auto optionsRev=baseRes.value("revision").toString();
    if(lib.savePackResourceOptions(assetId,optionsRev,filesRev,{"archive.zip","archive.zip"}) ||
       lib.savePackResourceOptions(assetId,optionsRev,filesRev,{"not-installed.zip"}) ||
       !call(window->findChild<QObject *>("saveGameOptions"),"clicked")) return 264;
    auto resExpected=resourceOptions;
    resExpected.replace("resourcePacks:[\"vanilla\",\"file/archive.zip\",\"mod:style\",\"file/missing.zip\"]",
        "resourcePacks:[\"vanilla\",\"file/folder\",\"mod:style\",\"file/missing.zip\",\"file/archive.zip\"]");
    if(fileData(optionsPath)!=resExpected || pack->property("resourceDraftChanged").toBool()) return 265;
    Library resReload;
    if(!resReload.setOwnedPath(tmp.filePath("catalog.json")) ||
       resReload.packGameOptions(assetId).value("resources").toMap().value("active").toStringList()!=QStringList{"folder","archive.zip"}) return 266;
    const auto latestRes=lib.packGameOptions(assetId);
    if(!QFile::remove(assetHome.filePath("game/resourcepacks/archive.zip")) ||
       lib.savePackResourceOptions(assetId,latestRes.value("revision").toString(),filesRev,{"folder"}) ||
       fileData(optionsPath)!=resExpected) return 267;
    if(!call(pack,"openGameOptions")) return 268;
    pack->setProperty("optionSection",QStringLiteral("resources"));
    form=window->findChild<QObject *>("gameOptionsForm");
    if(!form || !form->setProperty("currentPack",0) ||
       !call(window->findChild<QObject *>("removeActiveResource"),"clicked") ||
       !call(window->findChild<QObject *>("saveGameOptions"),"clicked")) return 269;
    resExpected.replace("resourcePacks:[\"vanilla\",\"file/folder\",\"mod:style\",\"file/missing.zip\",\"file/archive.zip\"]",
        "resourcePacks:[\"vanilla\",\"mod:style\",\"file/missing.zip\",\"file/archive.zip\"]");
    if(fileData(optionsPath)!=resExpected) return 270;
    auto broken=QByteArray(resExpected).replace("resourcePacks:[\"vanilla\",\"mod:style\",\"file/missing.zip\",\"file/archive.zip\"]","resourcePacks:[3]");
    if(!writeResourceOptions(broken)) return 271;
    const auto badRes=lib.packGameOptions(assetId);
    if(badRes.value("resources").toMap().value("supported").toBool() ||
       lib.savePackResourceOptions(assetId,badRes.value("revision").toString(),
          badRes.value("resources").toMap().value("fileRevision").toString(),{"folder"}) || fileData(optionsPath)!=broken) return 272;

    const auto irisPath=assetHome.filePath("game/config/iris.properties");
    const auto finePath=assetHome.filePath("game/optionsshaders.txt");
    const auto newShader=QStringLiteral("Сияние.zip");
    const QByteArray irisBefore="# Iris fixture\r\nenableShaders = true\r\nshaderPack=Demo\\ shader\r\nshadowDistance=32\r\n";
    const QByteArray fineBefore="# OptiFine fixture\nshaderPack=(internal)\nantialiasingLevel=0\n";
    if(!asset("config/iris.properties",irisBefore) || !asset("optionsshaders.txt",fineBefore) ||
       !asset("shaderpacks/Demo shader/shaders/readme.txt","fixture") || !asset("shaderpacks/"+newShader,resourceZip) ||
       !call(pack,"openGameOptions")) return 273;
    pack->setProperty("optionSection",QStringLiteral("iris"));
    const auto irisState=lib.packShaderOptions(assetId,"iris");
    const auto shaderChoice=[&](int index) {
        bool ok=false;
        return QMetaObject::invokeMethod(window->findChild<QObject *>("gameOptionsForm"),"chooseShader",Q_RETURN_ARG(bool,ok),Q_ARG(int,index)) && ok;
    };
    if(irisState.value("current")!="Demo shader") {
        qWarning() << "Unexpected Iris fixture state" << irisState; return 274;
    }
    if(!shaderChoice(2)) { qWarning() << "Iris selection unavailable" << pack->property("shaderData"); return 286; }
    if(!call(window->findChild<QObject *>("saveGameOptions"),"clicked")) return 287;
    auto irisExpected=irisBefore;
    irisExpected.replace("shaderPack=Demo\\ shader","shaderPack=\\u0421\\u0438\\u044F\\u043D\\u0438\\u0435.zip");
    if(fileData(irisPath)!=irisExpected || fileData(finePath)!=fineBefore ||
       lib.packShaderOptions(assetId,"iris").value("current")!=newShader) return 275;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-shader-iris-"+QString::number(theme)+".png"))) return 276;
    }
    if(!shaderChoice(0) || !call(window->findChild<QObject *>("saveGameOptions"),"clicked")) return 277;
    irisExpected.replace("enableShaders = true","enableShaders = false");
    if(fileData(irisPath)!=irisExpected || !lib.packShaderOptions(assetId,"iris").value("current").toString().isEmpty()) return 278;
    pack->setProperty("optionSection",QStringLiteral("optifine"));
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-shader-optifine-"+QString::number(theme)+".png"))) return 285;
    }
    if(lib.packShaderOptions(assetId,"optifine").value("current")!="(internal)" || !shaderChoice(1) ||
       !call(window->findChild<QObject *>("saveGameOptions"),"clicked")) return 279;
    auto fineExpected=fineBefore;
    fineExpected.replace("shaderPack=(internal)","shaderPack=Demo\\ shader");
    if(fileData(finePath)!=fineExpected || fileData(irisPath)!=irisExpected ||
       !shaderChoice(3) || !call(window->findChild<QObject *>("saveGameOptions"),"clicked") ||
       fileData(finePath)!=fineBefore) return 280;
    const auto fineRevision=lib.packShaderOptions(assetId,"optifine").value("revision").toString();
    if(lib.savePackShaderOptions(assetId,"optifine",fineRevision,"nonexistent.zip") ||
       lib.savePackShaderOptions(assetId,"optifine",fineRevision,"../Demo shader") ||
       lib.savePackShaderOptions(forgeId,"iris",{},newShader) ||
       fileData(finePath)!=fineBefore || !shaderChoice(0)) return 281;
    {
        QFile f(finePath);
        if(!f.open(QIODevice::Append) || f.write("# changed")==-1) return 282;
    }
    if(!call(window->findChild<QObject *>("saveGameOptions"),"clicked") ||
       fileData(finePath)!=fineBefore+"# changed" ||
       !pack->property("status").toString().contains(QStringLiteral("изменились"))) return 283;
    Library afterShaders;
    if(!afterShaders.setOwnedPath(tmp.filePath("catalog.json")) ||
       afterShaders.packShaderOptions(assetId,"optifine").value("current")!="(internal)" ||
       !afterShaders.packShaderOptions(assetId,"iris").value("current").toString().isEmpty()) return 284;

    const QByteArray rawBefore=QByteArray::fromHex("efbbbf")+
        QByteArray("renderDistance:16\r# preserve this:comment\rkey_key.forward:key.keyboard.w\rnote:old:legacy\rnote:  before  \rquiet:true\r");
    if(!writeResourceOptions(rawBefore) || !call(pack,"openGameOptions")) return 286;
    pack->setProperty("optionSection",QStringLiteral("advanced"));
    const auto rawSnapshot=lib.packGameOptions(assetId);
    if(rawSnapshot.value("rawValues").toMap().value("note")!="  before  " ||
       rawSnapshot.value("rawValues").toMap().contains("# preserve this")) return 287;
    const auto stageRaw=[&](const QString &key,const QString &value) {
        bool ok=false;
        return QMetaObject::invokeMethod(window->findChild<QObject *>("gameOptionsForm"),"stageAdvanced",Q_RETURN_ARG(bool,ok),
                                         Q_ARG(QString,key),Q_ARG(QString,value)) && ok;
    };
    if(stageRaw("unknown","value") || stageRaw("note","line\ninjection") ||
       !stageRaw("note","  edited: new  ") || !stageRaw("quiet","") ||
       fileData(optionsPath)!=rawBefore) return 288;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-advanced-options-"+QString::number(theme)+".png"))) return 289;
    }
    const auto revBefore=rawSnapshot.value("revision").toString();
    if(lib.savePackAdvancedOptions(assetId,revBefore,{{"note","value\r\nadd:true"}}) ||
       lib.savePackAdvancedOptions(assetId,revBefore,{{"unknown","value"}}) ||
       !call(window->findChild<QObject *>("saveGameOptions"),"clicked")) return 290;
    auto rawExpected=rawBefore;
    rawExpected.replace("note:  before  ","note:  edited: new  ").replace("quiet:true","quiet:");
    if(fileData(optionsPath)!=rawExpected ||
       fileData(assetHome.filePath(".wither-options-backup/Minecraft.bak"))!=rawBefore ||
       lib.savePackAdvancedOptions(assetId,revBefore,{{"note","stale"}})) return 291;
    Library advancedReload;
    if(!advancedReload.setOwnedPath(tmp.filePath("catalog.json")) ||
       advancedReload.packGameOptions(assetId).value("rawValues").toMap().value("note")!="  edited: new  " ||
       !stageRaw("note","unsaved") || !stageRaw("note","  edited: new  ") ||
       fileData(optionsPath)!=rawExpected || !scriptProperty(pack,"advancedDraft").toVariant().toMap().isEmpty()) return 292;

    const auto priorPath=assetHome.filePath(".wither-options-backup/Minecraft.bak");
    const auto rescues=[&]{return QDir(assetHome.filePath(".wither-options-backup")).entryList({"before-restore-*.bak"},QDir::Files);};
    if(!call(pack,"openGameOptions")) return 293;
    pack->setProperty("optionSection",QStringLiteral("advanced"));
    const auto restoreClick=[&](const char *name){return call(window->findChild<QObject *>(name),"clicked");};
    const auto beforeRestore=lib.packGameOptions(assetId);
    const auto backupRev=beforeRestore.value("backup").toMap().value("revision").toString();
    if(backupRev.isEmpty() || !beforeRestore.value("backup").toMap().value("available").toBool() ||
       !restoreClick("requestOptionsRestore") || !pack->property("confirmOptionsRestore").toBool() ||
       fileData(optionsPath)!=rawExpected) return 294;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-options-restore-"+QString::number(theme)+".png"))) return 295;
    }
    if(!restoreClick("cancelOptionsRestore") || pack->property("confirmOptionsRestore").toBool() ||
       fileData(optionsPath)!=rawExpected || !rescues().isEmpty()) return 296;
    const auto putBackup=[&](const QByteArray &bytes) {
        QFile f(priorPath);
        return f.open(QIODevice::WriteOnly|QIODevice::Truncate) && f.write(bytes)==bytes.size();
    };
    auto changedBackup=rawBefore;
    changedBackup.replace("quiet:true","quiet:none");
    if(!restoreClick("requestOptionsRestore") || !putBackup(changedBackup) ||
       !restoreClick("acceptOptionsRestore") || fileData(optionsPath)!=rawExpected ||
       !rescues().isEmpty() || !putBackup(rawBefore)) return 297;
    if(!restoreClick("requestOptionsRestore") || !writeResourceOptions(rawExpected+"new_external:true\r") ||
       !restoreClick("acceptOptionsRestore") || fileData(optionsPath)!=rawExpected+"new_external:true\r" ||
       !rescues().isEmpty() || !call(pack,"openGameOptions")) return 298;
    pack->setProperty("optionSection",QStringLiteral("advanced"));
    if(!stageRaw("note","unsaved") || !restoreClick("requestOptionsRestore") ||
       !restoreClick("acceptOptionsRestore") || fileData(optionsPath)!=rawBefore ||
       fileData(priorPath)!=rawBefore || rescues().size()!=1 ||
       fileData(assetHome.filePath(".wither-options-backup/"+rescues().first()))!=rawExpected+"new_external:true\r" ||
       lib.packGameOptions(assetId).value("backup").toMap().value("available").toBool()) return 299;
    if(lib.restorePackGameOptions(forgeId,"missing",backupRev) || !QFile::remove(optionsPath) ||
       !lib.restorePackGameOptions(assetId,"missing",backupRev) || fileData(optionsPath)!=rawBefore ||
       rescues().size()!=1) return 300;

    auto *readinessDialog=window->findChild<QObject *>("packActions");
    if(!readinessDialog || !call(pack,"close")) return 301;
    const auto sha=[](const QByteArray &v){return QString::fromLatin1(QCryptographicHash::hash(v,QCryptographicHash::Sha1).toHex());};
    const QByteArray jarContent="synthetic client data", libContent="local library data", assetContent="test image bytes", missingAsset="absent asset";
    const auto specOf=[&](const QByteArray &v){return QJsonObject{{"size",v.size()},{"sha1",sha(v)}};};
    const auto artObject=[&](const QByteArray &v){return QJsonObject{{"size",v.size()},{"hash",sha(v)}};};
    const auto indexBytes=QJsonDocument(QJsonObject{{"objects",QJsonObject{
        {"image.png",artObject(assetContent)},{"absent.png",artObject(missingAsset)}}}}).toJson(QJsonDocument::Compact);
    auto indexSpec=specOf(indexBytes);indexSpec["id"]="fixture";
    auto libSpec=specOf(libContent);libSpec["path"]="test/lib.jar";
    const QByteArray nativeContent="synthetic native archive";
    auto nativeSpec=specOf(nativeContent);nativeSpec["path"]="test/natives.jar";
#if defined(Q_OS_WIN)
    const QString nativeOs="windows";
#elif defined(Q_OS_MACOS)
    const QString nativeOs="osx";
#else
    const QString nativeOs="linux";
#endif
    const auto windowsRule=QJsonObject{{"action","allow"},{"os",QJsonObject{{"name",nativeOs}}}};
    const auto otherRule=QJsonObject{{"action","allow"},{"os",QJsonObject{{"name","different-os"}}}};
    const auto unsupportedRule=QJsonObject{{"action","allow"},{"os",QJsonObject{{"name",nativeOs},{"version","^10"}}}};
    const auto manifest=QJsonDocument(QJsonObject{{"id","1.21.1"},{"javaVersion",QJsonObject{{"majorVersion",21}}},
        {"downloads",QJsonObject{{"client",specOf(jarContent)}}},{"assetIndex",indexSpec},
        {"libraries",QJsonArray{
          QJsonObject{{"rules",QJsonArray{windowsRule}},{"downloads",QJsonObject{{"artifact",libSpec}}}},
          QJsonObject{{"rules",QJsonArray{otherRule}},{"downloads",QJsonObject{{"artifact",specOf(libContent)}}}},
          QJsonObject{{"rules",QJsonArray{unsupportedRule}},{"downloads",QJsonObject{{"artifact",libSpec}}}},
          QJsonObject{{"rules",QJsonArray{windowsRule}},{"natives",QJsonObject{{nativeOs,"natives-test"}}},
              {"downloads",QJsonObject{{"classifiers",QJsonObject{{"natives-test",nativeSpec}}}}}}}}}).toJson(QJsonDocument::Compact);
    const auto assetHash=sha(assetContent);
    if(!asset("versions/1.21.1/1.21.1.json",manifest) || !asset("versions/1.21.1/1.21.1.jar",jarContent) ||
       !asset("assets/indexes/fixture.json",indexBytes) ||
       !asset("assets/objects/"+assetHash.left(2)+"/"+assetHash,assetContent) ||
       !asset("libraries/test/natives.jar",nativeContent) ||
       !asset("libraries/test/lib.jar",QByteArray(libContent.size(),'x'))) return 302;
    const auto openScan=[&](const QString &key) {
        return QMetaObject::invokeMethod(window,"openPackAction",Q_ARG(QString,QStringLiteral("readiness")),Q_ARG(QString,key)) &&
               readinessDialog->property("visible").toBool();
    };
    const auto scanWait=[&] {
        for(int i=0;i<100 && readinessDialog->property("checkingReadiness").toBool();++i) wait(15);
        return !readinessDialog->property("checkingReadiness").toBool() &&
            !scriptProperty(readinessDialog,"readiness").property("notice").toString().isEmpty();
    };
    const auto lookup=[&](int index,const QString &key) {
        return scriptProperty(readinessDialog,"readiness").property("rows").property(index).property(key).toInt();
    };
    if(!openScan(assetId) || !scanWait() || lookup(0,"matched")!=1 || lookup(1,"bad")!=1 || lookup(1,"skipped")!=1 ||
       lookup(2,"matched")!=1 || lookup(3,"matched")!=1 || lookup(3,"missing")!=1 || lookup(4,"matched")!=1 ||
       scriptProperty(readinessDialog,"readiness").property("java").toInt()!=21 ||
       lib.previewPack(assetId).value("prepared").toBool()) return 303;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-game-readiness-"+QString::number(theme)+".png"))) return 304;
    }

    const auto javaArch=PackReadiness::gameArchitecture();
    const bool isArm=javaArch=="arm64" || javaArch=="aarch64";
    const bool is32=javaArch=="i386" || javaArch=="x86" || javaArch=="i686";
    QByteArray header;
#if defined(Q_OS_WIN)
    header=QByteArray(88,'\0');
    header[0]='M';header[1]='Z';header[0x3c]=64;
    header.replace(64,4,QByteArray("PE\0\0",4));
    const auto cpu=isArm?0xaa64:is32?0x014c:0x8664;
    header[68]=char(cpu & 255);header[69]=char(cpu >> 8);
    const QString binName="java.exe";
#elif defined(Q_OS_MACOS)
    header=QByteArray::fromHex(isArm?"cffaedfe0c000001":is32?"cefaedfe07000000":"cffaedfe07000001");
    const QString binName="java";
#elif defined(Q_OS_LINUX)
    header=QByteArray(20,'\0');
    header.replace(0,4,QByteArray("\x7f" "ELF",4));header[5]=1;
    header[18]=char(isArm?183:is32?3:62);
    const QString binName="java";
#else
    const QString binName="java";
#endif
    const auto fixtureJava=[&](const QString &fixture,const QByteArray &v,const QByteArray &bin) {
        const auto root="java-fixtures/"+fixture;
        if(!asset(root+"/release","JAVA_VERSION=\""+v+"\"\n") || !asset(root+"/bin/"+binName,bin)) return QUrl{};
        const auto home=assetHome.filePath("game/"+root);
#if defined(Q_OS_LINUX)
        // The inspector checks Linux's executable bit without launching the fixture.
        if(!QFile::setPermissions(QDir(home).filePath("bin/"+binName),
            QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner)) return QUrl{};
#endif
        return QUrl::fromLocalFile(home);
    };
    const auto java21=fixtureJava("expected","21.0.4+7",header);
    const auto java8=fixtureJava("older","1.8.0_412",header);
    const auto java22=fixtureJava("newer","22.0.2",header);
    const auto notJava=fixtureJava("unreadable","21","not an executable header");
    const auto javaState=[&](const QUrl &path,int required){return lib.inspectLocalJava(path,required).value("state").toString();};
    if(java21.isEmpty() || java8.isEmpty() || java22.isEmpty() || notJava.isEmpty() ||
       javaState(java21,21)!="match" || javaState(java8,21)!="older" || javaState(java22,21)!="newer" ||
       javaState(java21,0)!="unknown" || javaState(notJava,21)!="unavailable" ||
       javaState(QUrl("https://example.invalid/java"),21)!="unavailable") return 310;
    bool okJava=false;
    if(!QMetaObject::invokeMethod(readinessDialog,"inspectJavaHome",Q_RETURN_ARG(bool,okJava),Q_ARG(QUrl,java21)) || !okJava ||
       scriptProperty(readinessDialog,"inspectedJava").property("state").toString()!="match" ||
       scriptProperty(readinessDialog,"inspectedJava").property("message").toString().contains(assetHome.absolutePath())) return 311;
    auto wrongArch=header;
#if defined(Q_OS_WIN)
    wrongArch[68]=char(isArm?0x64:0x64);wrongArch[69]=char(isArm?0x86:0xaa);
#elif defined(Q_OS_MACOS)
    wrongArch=QByteArray::fromHex(isArm?"cffaedfe07000001":"cffaedfe0c000001");
#elif defined(Q_OS_LINUX)
    wrongArch[18]=char(isArm?62:183);
#endif
    const auto differentArch=fixtureJava("archive-other-arch","21",wrongArch);
    if(differentArch.isEmpty() || javaState(differentArch,21)!="architecture") return 312;
    auto *saveJava=window->findChild<QObject *>("readinessSaveJava");
    auto *forgetJava=window->findChild<QObject *>("readinessForgetJava");
    if(!readinessDialog->property("canSaveJava").toBool() ||
       !lib.packJavaSelection(assetId).isEmpty() ||
       lib.setPackJavaSelection(assetId,java22) || lib.setPackJavaSelection(assetId,differentArch) ||
       lib.setPackJavaSelection(forgeId,java21) ||
       !call(saveJava,"clicked") || lib.packJavaSelection(assetId).value("folder").toUrl()!=java21) return 314;
    Library javaReload;
    if(!javaReload.setOwnedPath(tmp.filePath("catalog.json"))) {qWarning("315: catalog reopen");return 315;}
    if(javaReload.packJavaSelection(assetId).value("folder").toUrl()!=java21 ||
       !javaReload.packJavaSelection(forgeId).isEmpty()) {qWarning("315: saved java reopen");return 315;}
    if(!call(readinessDialog,"close") || !openScan(assetId) || !scanWait()) {qWarning("315: readiness popup reopen");return 315;}
    if(!forgetJava || !forgetJava->property("visible").toBool()) {qWarning("315: missing reset action");return 315;}
    if(readinessDialog->property("canSaveJava").toBool()) {qWarning("315: same java reported as changed");return 315;}
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-java-readiness-"+QString::number(theme)+".png"))) return 313;
    }
    const auto replaceRelease=[&] {
        QFile file(assetHome.filePath("game/java-fixtures/expected/release"));
        const QByteArray bytes="JAVA_VERSION=\"22\"\n";
        return file.open(QIODevice::WriteOnly|QIODevice::Truncate) && file.write(bytes)==bytes.size();
    };
    if(!replaceRelease() ||
       !call(readinessDialog,"close") || !openScan(assetId) || !scanWait() ||
       scriptProperty(readinessDialog,"inspectedJava").property("state").toString()!="newer" ||
       lib.packJavaSelection(assetId).value("folder").toUrl()!=java21 ||
       !call(forgetJava,"clicked") || !javaReload.packJavaSelection(assetId).isEmpty() ||
       forgetJava->property("visible").toBool()) return 316;
    std::fprintf(stderr,"Per-pack Java: save, reject mismatch and unsupported loader, persisted reopen, isolation, recheck after replacement, reset and five themes.\n");
    std::fprintf(stderr,"Java diagnostics: explicitly selected folder, exact/older/newer or unknown requirement, architecture mismatch and invalid binary/header or remote input; no execution.\n");
    if(!call(window->findChild<QObject *>("readinessIssuesButton"),"clicked") ||
       !readinessDialog->property("showReadinessIssues").toBool()) return 307;
    const auto *issueText=window->findChild<QObject *>("readinessIssueText");
    if(!issueText || !issueText->property("text").toString().contains("libraries/test/lib.jar") ||
       !issueText->property("text").toString().contains(sha(missingAsset)) ||
       issueText->property("text").toString().contains(assetHome.absolutePath()) ||
       issueText->property("text").toString().contains("natives.jar")) return 308;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-game-issues-"+QString::number(theme)+".png"))) return 309;
    }
    const auto poolLimit=QThreadPool::globalInstance()->maxThreadCount();
    QThreadPool::globalInstance()->setMaxThreadCount(1);
    QSemaphore inReadiness, releaseReadiness;
    auto readinessBlocker=QtConcurrent::run([&]{inReadiness.release();releaseReadiness.acquire();});
    inReadiness.acquire();
    const auto checkButton=window->findChild<QObject *>("checkReadinessAgain");
    const auto cancelled=call(checkButton,"clicked") && readinessDialog->property("checkingReadiness").toBool() &&
        call(checkButton,"clicked");
    releaseReadiness.release(); readinessBlocker.waitForFinished();
    QThreadPool::globalInstance()->setMaxThreadCount(poolLimit);
    if(!cancelled || !scanWait() ||
       !scriptProperty(readinessDialog,"readiness").property("notice").toString().contains(QStringLiteral("отменена"))) return 305;
    if(!call(readinessDialog,"close") || !openScan(forgeId) || !scanWait() ||
       scriptProperty(readinessDialog,"readiness").property("java").toInt()!=0 ||
       !call(readinessDialog,"close")) return 306;
    const auto extraPack=[&](const QString &loader,const QString &build) {
        return lib.addPreviewPack(loader+" readiness","1.21.1",loader,build,"",false);
    };
    const auto fabricReady=extraPack("Fabric","0.16.10");
    const auto quiltReady=extraPack("Quilt","0.28.1");
    const auto put=[&](const QString &id,const QString &relative,const QByteArray &bytes) {
        const auto gameRoot=lib.ensurePackFolder(id);
        if(gameRoot.isEmpty()) return false;
        const auto path=QDir(gameRoot).filePath("game/"+relative);
        if(!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
        QFile file(path);
        return file.open(QIODevice::WriteOnly|QIODevice::Truncate) && file.write(bytes)==bytes.size();
    };
    const auto demoLib=QByteArrayLiteral("fixture bytes");
    const auto profileJson=[&](const QString &kind,const QString &build,const QString &entry,const QString &own,const QString &parent) {
        const auto profileID=kind+"-loader-"+build+"-1.21.1";
        return QJsonDocument(QJsonObject{{"id",profileID},{"inheritsFrom",parent},{"mainClass",entry},{"libraries",QJsonArray{
            QJsonObject{{"name",own+":"+build},{"url","https://example.invalid/ignored"}},
            QJsonObject{{"name","demo:missing:1"}},
            QJsonObject{{"name","bad:../unsafe:1"}},
            QJsonObject{{"name","demo:checksum:1"},{"downloads",QJsonObject{{"artifact",specOf(demoLib)}}}}
        }}}).toJson(QJsonDocument::Compact);
    };
    const auto fabricProfilePath=QStringLiteral("versions/fabric-loader-0.16.10-1.21.1/fabric-loader-0.16.10-1.21.1.json");
    const auto quiltProfilePath=QStringLiteral("versions/quilt-loader-0.28.1-1.21.1/quilt-loader-0.28.1-1.21.1.json");
    const auto basePath=QStringLiteral("versions/1.21.1/1.21.1.json");
    const auto fabricProfile=profileJson("fabric","0.16.10","net.fabricmc.loader.impl.launch.knot.KnotClient","net.fabricmc:fabric-loader","1.21.1");
    const auto quiltProfile=[&](const QString &parent){return profileJson("quilt","0.28.1","org.quiltmc.loader.impl.launch.knot.KnotClient",
        "org.quiltmc:quilt-loader",parent);};
    if(fabricReady.isEmpty() || quiltReady.isEmpty() || !put(fabricReady,basePath,manifest) || !put(quiltReady,basePath,manifest) ||
       !put(fabricReady,fabricProfilePath,fabricProfile) ||
       !put(fabricReady,"libraries/net/fabricmc/fabric-loader/0.16.10/fabric-loader-0.16.10.jar",demoLib) ||
       !put(fabricReady,"libraries/demo/checksum/1/checksum-1.jar",demoLib) ||
       !call(readinessDialog,"close") || !openScan(fabricReady) || !scanWait() ||
       lookup(0,"matched")!=1 || lookup(1,"matched")!=1 || lookup(1,"bad")!=1 ||
       lookup(2,"matched")!=1 || lookup(2,"missing")!=1 ||
       scriptProperty(readinessDialog,"readiness").property("java").toInt()!=21 ||
       lib.setPackJavaSelection(fabricReady,java22)) return 317;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-fabric-readiness-"+QString::number(theme)+".png"))) return 318;
    }
    const auto report=[&](const QString &key){return scriptProperty(readinessDialog,"readiness").property(key);};
    if(!call(readinessDialog,"close") || !openScan(quiltReady) || !scanWait() || lookup(0,"missing")!=1 ||
       report("java").toInt()!=0 || report("loaderNotice").toString().isEmpty() ||
       !put(quiltReady,quiltProfilePath,quiltProfile("1.20.1")) || !call(readinessDialog,"close") ||
       !openScan(quiltReady) || !scanWait() || lookup(0,"bad")!=1 ||
       !put(quiltReady,quiltProfilePath,quiltProfile("1.21.1")) ||
       !put(quiltReady,"libraries/org/quiltmc/quilt-loader/0.28.1/quilt-loader-0.28.1.jar",demoLib) ||
       !put(quiltReady,"libraries/demo/checksum/1/checksum-1.jar",QByteArray(demoLib.size(),'x')) ||
       !call(readinessDialog,"close") || !openScan(quiltReady) || !scanWait() ||
       lookup(0,"matched")!=1 || lookup(1,"bad")!=2 || lookup(2,"matched")!=1 || report("java").toInt()!=21) return 319;
    const auto newJava21=fixtureJava("fresh-21","21.0.4",header);
    if(newJava21.isEmpty() || !lib.setPackJavaSelection(quiltReady,newJava21) ||
       lib.packJavaSelection(quiltReady).value("folder").toUrl()!=newJava21 ||
       !lib.packJavaSelection(fabricReady).isEmpty()) return 320;
    std::fprintf(stderr,"Fabric/Quilt readiness: matched, missing and wrong parent profiles, exact loader, presence-only counts, SHA-1 and unsafe coordinate refusal, Java inheritance and five themes.\n");
    const auto modernForge=lib.addPreviewPack("Forge readiness","1.20.1","Forge","1.20.1-47.3.0","",false);
    const auto modernNeo=extraPack("NeoForge","21.1.172");
    const auto modernProfile=[&](bool neo,const QString &argVersion,bool duplicate) {
        const auto id=neo?QStringLiteral("neoforge-21.1.172"):QStringLiteral("1.20.1-forge-47.3.0");
        const auto mc=neo?QStringLiteral("1.21.1"):QStringLiteral("1.20.1");
        const auto flag=neo?QStringLiteral("--fml.neoForgeVersion"):QStringLiteral("--fml.forgeVersion");
        QJsonArray args{"--launchTarget","forgeclient",flag,argVersion,"--fml.mcVersion",mc};
        if(duplicate) {args.append(flag);args.append(argVersion);}
        return QJsonDocument(QJsonObject{{"id",id},{"inheritsFrom",mc},{"mainClass","cpw.mods.bootstraplauncher.BootstrapLauncher"},
            {"arguments",QJsonObject{{"game",args}}},
            {"libraries",QJsonArray{QJsonObject{{"name","demo:checksum:1"},
                {"downloads",QJsonObject{{"artifact",specOf(demoLib)}}}}}}}).toJson(QJsonDocument::Compact);
    };
    auto forgeBase=QJsonDocument::fromJson(manifest).object();
    forgeBase["id"]="1.20.1";
    const auto forgeProfilePath=QStringLiteral("versions/1.20.1-forge-47.3.0/1.20.1-forge-47.3.0.json");
    const auto neoProfilePath=QStringLiteral("versions/neoforge-21.1.172/neoforge-21.1.172.json");
    const auto forgeJarPath=QStringLiteral("libraries/net/minecraftforge/forge/1.20.1-47.3.0/forge-1.20.1-47.3.0-client.jar");
    const auto neoJarPath=QStringLiteral("libraries/net/neoforged/neoforge/21.1.172/neoforge-21.1.172-client.jar");
    if(modernForge.isEmpty() || modernNeo.isEmpty() ||
       !put(modernForge,"versions/1.20.1/1.20.1.json",QJsonDocument(forgeBase).toJson(QJsonDocument::Compact)) ||
       !put(modernForge,forgeProfilePath,modernProfile(false,"47.3.0",false)) ||
       !call(readinessDialog,"close") || !openScan(modernForge) || !scanWait() ||
       lookup(0,"matched")!=1 || lookup(1,"missing")!=1 ||
       !call(window->findChild<QObject *>("readinessIssuesButton"),"clicked") ||
       !issueText->property("text").toString().contains(forgeJarPath) ||
       !put(modernForge,forgeJarPath,demoLib) || !put(modernForge,"libraries/demo/checksum/1/checksum-1.jar",demoLib) ||
       !call(readinessDialog,"close") || !openScan(modernForge) || !scanWait() ||
       lookup(1,"matched")!=1 || lookup(2,"matched")!=1) return 321;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-forge-readiness-"+QString::number(theme)+".png"))) return 322;
    }
    if(!put(modernNeo,basePath,manifest) || !put(modernNeo,neoProfilePath,modernProfile(true,"21.1.999",false)) ||
       !call(readinessDialog,"close") || !openScan(modernNeo) || !scanWait() || lookup(0,"bad")!=1 || report("java").toInt()!=0 ||
       !put(modernNeo,neoProfilePath,modernProfile(true,"21.1.172",true)) ||
       !call(readinessDialog,"close") || !openScan(modernNeo) || !scanWait() || lookup(0,"bad")!=1 ||
       !put(modernNeo,neoProfilePath,modernProfile(true,"21.1.172",false)) ||
       !put(modernNeo,neoJarPath,demoLib) || !call(readinessDialog,"close") || !openScan(modernNeo) || !scanWait() ||
       lookup(0,"matched")!=1 || lookup(1,"matched")!=1 || lookup(2,"missing")!=1 ||
       !lib.setPackJavaSelection(modernNeo,newJava21)) return 323;
    std::fprintf(stderr,"Forge/NeoForge readiness: installer profile shape, exact metadata, wrong and repeated version selectors, generated client, missing JAR path and five themes.\n");
    const auto repairId=lib.addPreviewPack("Local repair","1.21.1","Vanilla","","",false);
    if(repairId.isEmpty() || !put(repairId,basePath,manifest) || !call(readinessDialog,"close") ||
       !openScan(repairId) || !scanWait() || !report("copyClient").toBool() || !report("copyIndex").toBool() ||
       !call(window->findChild<QObject *>("readinessIssuesButton"),"clicked")) return 324;
    const auto javaFile=QStringLiteral("versions/1.21.1/1.21.1.jar");
    const auto repairRoot=QDir(lib.ensurePackFolder(repairId));
    const auto clientDest=repairRoot.filePath("game/"+javaFile);
    const auto indexDest=repairRoot.filePath("game/assets/indexes/fixture.json");
    const auto localFixture=[&](const QString &name,const QByteArray &bytes) {
        QFile f(tmp.filePath(name));
        return f.open(QIODevice::WriteOnly|QIODevice::NewOnly) && f.write(bytes)==bytes.size() ?
            QUrl::fromLocalFile(f.fileName()) : QUrl{};
    };
    const auto goodJar=localFixture("copy-fixture.jar",jarContent);
    const auto wrongJar=localFixture("wrong-copy.jar",QByteArray(jarContent.size(),'x'));
    const auto goodIndex=localFixture("copy-fixture.json",indexBytes);
    const auto restore=[&](const QString &key,const QUrl &file) {
        bool ok=false;
        return QMetaObject::invokeMethod(readinessDialog,"restoreReadinessFile",Q_RETURN_ARG(bool,ok),
                                         Q_ARG(QString,key),Q_ARG(QUrl,file)) && ok;
    };
    const auto restoreNote=[&]{return readinessDialog->property("readinessFileNote").toString();};
    if(goodJar.isEmpty() || wrongJar.isEmpty() || goodIndex.isEmpty() || restore("assets/never",goodJar) ||
       !restore("client",wrongJar) || !scanWait() || QFileInfo::exists(clientDest) ||
       !restoreNote().contains(QStringLiteral("сумма не совпала"))) return 325;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-game-file-repair-"+QString::number(theme)+".png"))) return 326;
    }
    QThreadPool::globalInstance()->setMaxThreadCount(1);
    QSemaphore inCopy, releaseCopy;
    auto copyBlocker=QtConcurrent::run([&]{inCopy.release();releaseCopy.acquire();});
    inCopy.acquire();
    const auto cancelCopy=restore("client",goodJar) && call(checkButton,"clicked");
    releaseCopy.release(); copyBlocker.waitForFinished();
    QThreadPool::globalInstance()->setMaxThreadCount(poolLimit);
    if(!cancelCopy || !scanWait() || QFileInfo::exists(clientDest) ||
       !restoreNote().contains(QStringLiteral("отмен"))) return 327;
    if(!restore("client",goodJar) || !scanWait() || fileData(clientDest)!=jarContent ||
       fileData(goodJar.toLocalFile())!=jarContent || report("copyClient").toBool() ||
       !report("copyIndex").toBool()) return 328;
    if(!restore("assetIndex",goodIndex) || !scanWait() || fileData(indexDest)!=indexBytes ||
       report("copyIndex").toBool() || !restoreNote().contains(QStringLiteral("восстановлен"))) return 329;
    QString refused;
    const auto reply=QObject::connect(&lib,&Library::packReadinessFileFinished,[&](const QString &id,bool ok,const QString &message) {
        if(id==repairId && !ok) refused=message;
    });
    const auto submitted=lib.copyMissingGameFile(repairId,"client",goodJar);
    for(int i=0;i<100 && refused.isEmpty() && submitted;++i) wait(15);
    QObject::disconnect(reply);
    if(!submitted || !refused.contains(QStringLiteral("уже есть")) || fileData(clientDest)!=jarContent ||
       !repairRoot.entryList({".withercc-game-file-*"},QDir::Files|QDir::Hidden).isEmpty()) return 330;
    const auto copyChoices=[&] {
        QStringList result;
        const auto array=scriptProperty(readinessDialog,"readinessCopyPaths");
        for(int i=0;i<array.property("length").toInt();++i) result.append(array.property(i).toString());
        return result;
    };
    const auto resPath="assets/objects/"+assetHash.left(2)+"/"+assetHash;
    const auto libPath=QStringLiteral("libraries/test/lib.jar");
    const auto nativePath=QStringLiteral("libraries/test/natives.jar");
    const auto libraryCopy=localFixture("library-copy.jar",libContent);
    const auto nativeCopy=localFixture("native-copy.jar",nativeContent);
    const auto assetCopy=localFixture("asset-copy.bin",assetContent);
    const auto choices=copyChoices();
    if(libraryCopy.isEmpty() || nativeCopy.isEmpty() || assetCopy.isEmpty() || !choices.contains(resPath) ||
       !choices.contains(libPath) || !choices.contains(nativePath) ||
       restore("libraries/unlisted.jar",libraryCopy) ||
       !call(window->findChild<QObject *>("readinessIssuesButton"),"clicked")) return 331;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-game-dependency-repair-"+QString::number(theme)+".png"))) return 332;
    }
    const auto restoreDependencyChecked=[&](const QString &key,const QUrl &copy,const QByteArray &bytes) {
        return restore(key,copy) && scanWait() && fileData(repairRoot.filePath("game/"+key))==bytes &&
            !copyChoices().contains(key) && fileData(copy.toLocalFile())==bytes;
    };
    if(!put(repairId,"assets/indexes/fixture.json",QByteArray(indexBytes.size(),'x')) ||
       !restore(resPath,assetCopy) || !scanWait() ||
       QFileInfo::exists(repairRoot.filePath("game/"+resPath)) ||
       !put(repairId,"assets/indexes/fixture.json",indexBytes) ||
       !restoreDependencyChecked(resPath,assetCopy,assetContent) || !restoreDependencyChecked(libPath,libraryCopy,libContent) ||
       !restoreDependencyChecked(nativePath,nativeCopy,nativeContent)) return 333;
    const auto extensionCopy=localFixture("loader-copy.jar",demoLib);
    const auto extraPath=QStringLiteral("libraries/demo/checksum/1/checksum-1.jar");
    if(extensionCopy.isEmpty() || !call(readinessDialog,"close") || !openScan(modernNeo) || !scanWait() ||
       !copyChoices().contains(extraPath) || !restore(extraPath,extensionCopy) || !scanWait() ||
       fileData(QDir(lib.ensurePackFolder(modernNeo)).filePath("game/"+extraPath))!=demoLib ||
       copyChoices().contains(extraPath)) return 334;
    const auto batchTarget=lib.addPreviewPack("Restore from folder","1.21.1","Vanilla","","",false);
    const auto batchSource=lib.addPreviewPack("Folder with copies","1.21.1","Vanilla","","",false);
    if(batchTarget.isEmpty() || batchSource.isEmpty() ||
       !put(batchTarget,basePath,manifest) || !put(batchSource,javaFile,jarContent) ||
       !put(batchSource,libPath,libContent) || !put(batchSource,nativePath,QByteArray(nativeContent.size(),'x')) ||
       !put(batchSource,"mods/must-not-copy.jar",demoLib) ||
       !call(readinessDialog,"close") || !openScan(batchTarget) || !scanWait() ||
       !call(window->findChild<QObject *>("readinessIssuesButton"),"clicked")) return 335;
    const auto batchDst=QDir(QDir(lib.ensurePackFolder(batchTarget)).filePath("game"));
    const auto batchSrc=QDir(QDir(lib.ensurePackFolder(batchSource)).filePath("game"));
    const auto folderBatch=[&](const QDir &folder){
        bool ok=false;
        return QMetaObject::invokeMethod(readinessDialog,"restoreReadinessFolder",Q_RETURN_ARG(bool,ok),
                                         Q_ARG(QUrl,QUrl::fromLocalFile(folder.absolutePath()))) && ok;
    };
    if(!folderBatch(batchDst) || !scanWait() || !restoreNote().contains(QStringLiteral("этой же сборки"))) return 336;
    QThreadPool::globalInstance()->setMaxThreadCount(1);
    QSemaphore inBatch, releaseBatch;
    auto batchBlocker=QtConcurrent::run([&]{inBatch.release();releaseBatch.acquire();});
    inBatch.acquire();
    const auto cancelBatch=folderBatch(batchSrc) && call(checkButton,"clicked");
    releaseBatch.release(); batchBlocker.waitForFinished();
    QThreadPool::globalInstance()->setMaxThreadCount(poolLimit);
    if(!cancelBatch || !scanWait() || !restoreNote().contains(QStringLiteral("остановлено")) ||
       QFileInfo::exists(batchDst.filePath(javaFile))) return 337;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-game-folder-repair-"+QString::number(theme)+".png"))) return 338;
    }
    if(!folderBatch(batchSrc) || !scanWait() || !restoreNote().contains(QStringLiteral("Восстановлено: 2")) ||
       !restoreNote().contains(QStringLiteral("Нет в папке: 1")) ||
       !restoreNote().contains(QStringLiteral("Не подошло или уже есть: 1")) ||
       fileData(batchDst.filePath(javaFile))!=jarContent || fileData(batchDst.filePath(libPath))!=libContent ||
       QFileInfo::exists(batchDst.filePath(nativePath)) || QFileInfo::exists(batchDst.filePath("mods/must-not-copy.jar")) ||
       fileData(batchSrc.filePath(javaFile))!=jarContent || report("copyClient").toBool()) return 339;
    if(!put(batchSource,"assets/indexes/fixture.json",indexBytes) || !put(batchSource,nativePath,nativeContent) ||
       !folderBatch(batchSrc) || !scanWait() || !restoreNote().contains(QStringLiteral("Восстановлено: 2")) ||
       fileData(batchDst.filePath("assets/indexes/fixture.json"))!=indexBytes ||
       fileData(batchDst.filePath(nativePath))!=nativeContent || !copyChoices().contains(resPath)) return 340;
    const auto corruptLib=QByteArray(libContent.size(),'L');
    const auto corruptClient=QByteArray(jarContent.size(),'C');
    if(!put(repairId,libPath,corruptLib) || !put(repairId,javaFile,corruptClient) ||
       !call(readinessDialog,"close") || !openScan(repairId) || !scanWait() ||
       !call(window->findChild<QObject *>("readinessIssuesButton"),"clicked")) return 341;
    const auto stageReplacement=[&](const QString &path,const QUrl &file) {
        bool ok=false;
        return QMetaObject::invokeMethod(readinessDialog,"stageDamagedCopy",Q_RETURN_ARG(bool,ok),
                                         Q_ARG(QString,path),Q_ARG(QUrl,file)) && ok;
    };
    auto *replaceButton=window->findChild<QObject *>("readinessConfirmReplace");
    if(stageReplacement("mods/other.jar",libraryCopy) || !stageReplacement(javaFile,wrongJar) ||
       !call(replaceButton,"clicked") || !scanWait() || fileData(clientDest)!=corruptClient ||
       !restoreNote().contains(QStringLiteral("сумма не совпала"))) return 342;
    if(!stageReplacement(libPath,libraryCopy) || fileData(repairRoot.filePath("game/"+libPath))!=corruptLib) return 343;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-game-damaged-repair-"+QString::number(theme)+".png"))) return 344;
    }
    if(!call(replaceButton,"clicked") || !scanWait() || fileData(repairRoot.filePath("game/"+libPath))!=libContent ||
       !restoreNote().contains("game-file-rescues") ||
       !stageReplacement(javaFile,goodJar) || !call(replaceButton,"clicked") || !scanWait() ||
       fileData(clientDest)!=jarContent || fileData(goodJar.toLocalFile())!=jarContent) return 345;
    const auto rescueCopies=QDir(repairRoot.filePath("game-file-rescues"));
    const auto rescueEntries=rescueCopies.entryList({"repair-*"},QDir::Dirs|QDir::NoDotAndDotDot);
    QMap<QString,QByteArray> previous;
    for(const auto &name:rescueEntries) {
        const auto location=QDir(rescueCopies.filePath(name));
        const auto bytes=fileData(location.filePath("previous.bin"));
        const auto meta=QJsonDocument::fromJson(fileData(location.filePath("receipt.json"))).object();
        if(meta["sha256"].toString().toLatin1()!=QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()) return 346;
        previous.insert(meta["path"].toString(),bytes);
    }
    if(rescueEntries.size()!=2 || previous.value(javaFile)!=corruptClient || previous.value(libPath)!=corruptLib ||
       stageReplacement(javaFile,goodJar)) return 347;
    const auto rescueKeyFor=[&](const QString &relative) {
        for(const auto &name:rescueEntries) {
            const auto entry=QDir(rescueCopies.filePath(name));
            const auto info=QJsonDocument::fromJson(fileData(entry.filePath("receipt.json"))).object();
            if(info["path"].toString()==relative) return name;
        }
        return QString{};
    };
    const auto clientPoint=rescueKeyFor(javaFile), libraryPoint=rescueKeyFor(libPath);
    const auto chooseUndo=[&](const QString &point) {
        bool ok=false;
        return QMetaObject::invokeMethod(readinessDialog,"selectGameUndo",Q_RETURN_ARG(bool,ok),Q_ARG(QString,point)) && ok;
    };
    auto *rescuesButton=window->findChild<QObject *>("readinessGameRescues");
    auto *undoButton=window->findChild<QObject *>("readinessConfirmGameUndo");
    if(clientPoint.isEmpty() || libraryPoint.isEmpty() || !call(rescuesButton,"clicked") ||
       chooseUndo("../elsewhere") || !chooseUndo(clientPoint) || fileData(clientDest)!=jarContent) return 348;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-game-file-undo-"+QString::number(theme)+".png"))) return 349;
    }
    const auto changedAgain=QByteArray(jarContent.size(),'D');
    if(!put(repairId,javaFile,changedAgain) || !call(undoButton,"clicked") || !scanWait() ||
       !restoreNote().contains(QStringLiteral("изменились")) || fileData(clientDest)!=changedAgain ||
       !put(repairId,javaFile,jarContent) || !chooseUndo(clientPoint)) return 350;
    const auto originalPath=QDir(rescueCopies.filePath(clientPoint)).filePath("previous.bin");
    const auto writeOriginal=[&](const QByteArray &v) {
        QFile f(originalPath);
        return f.open(QIODevice::WriteOnly|QIODevice::Truncate) && f.write(v)==v.size();
    };
    if(!writeOriginal(QByteArray(corruptClient.size(),'E')) || !call(undoButton,"clicked") || !scanWait() ||
       fileData(clientDest)!=jarContent || !restoreNote().contains(QStringLiteral("копия повреждена")) ||
       !writeOriginal(corruptClient) || !chooseUndo(clientPoint)) {
        std::fprintf(stderr,"Undo backup refusal: %s\n",qPrintable(restoreNote()));
        return 351;
    }
    if(!call(undoButton,"clicked") || !scanWait() || fileData(clientDest)!=corruptClient ||
       fileData(QDir(rescueCopies.filePath(clientPoint)).filePath("before-undo.bin"))!=jarContent ||
       fileData(originalPath)!=corruptClient || chooseUndo(clientPoint) ||
       fileData(repairRoot.filePath("game/"+libPath))!=libContent) {
        std::fprintf(stderr,"Undo commit: %s\n",qPrintable(restoreNote()));
        return 351;
    }
    Library undoReload;
    if(!undoReload.setOwnedPath(tmp.filePath("catalog.json")) || undoReload.gameFileRescues(repairId).size()!=2 ||
       !std::any_of(rescueEntries.cbegin(),rescueEntries.cend(),[&](const QString &entry){
           for(const auto &value:undoReload.gameFileRescues(repairId)) {
              if(entry==clientPoint && value.toMap().value("id")==clientPoint && value.toMap().value("used").toBool()) return true;
           }
           return false;
       })) return 352;
    auto *reportButton=window->findChild<QObject *>("readinessReportButton");
    if(!call(reportButton,"clicked") || !readinessDialog->property("showReadinessReport").toBool()) return 353;
    const auto reportText=readinessDialog->property("readinessReportText").toString();
    if(reportText.isEmpty() || !reportText.contains(javaFile) || !reportText.contains("1.21.1") ||
       reportText.contains(tmp.path()) || reportText.contains("Local repair") ||
       reportText.contains(repairId) || reportText.contains("example.invalid") ||
       !lib.packReadinessReport(modernNeo).isEmpty()) return 354;
    const auto saveReport=[&](const QUrl &file) {
        bool ok=false;
        return QMetaObject::invokeMethod(readinessDialog,"saveReadinessReport",Q_RETURN_ARG(bool,ok),Q_ARG(QUrl,file)) && ok;
    };
    const auto reportOutput=tmp.filePath("readiness-check.txt");
    const auto outputUrl=QUrl::fromLocalFile(reportOutput);
    if(saveReport(QUrl("https://example.invalid/report.txt")) ||
       !saveReport(outputUrl) || fileData(reportOutput)!=reportText.toUtf8() ||
       saveReport(outputUrl) || fileData(reportOutput)!=reportText.toUtf8()) return 355;
    if(QGuiApplication::platformName()=="offscreen" &&
       (!call(window->findChild<QObject *>("readinessCopyReport"),"clicked") ||
       QGuiApplication::clipboard()->text()!=reportText)) return 356;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-game-report-"+QString::number(theme)+".png"))) return 357;
    }
    if(PackModAudit::fromMetadata(R"({"id":"fabric-demo","provides":["fake-alias"]})",0)!=QStringList{"fabric-demo"} ||
       PackModAudit::fromMetadata(R"({"quilt_loader":{"id":"quilt-demo"}})",1)!=QStringList{"quilt-demo"} ||
       PackModAudit::fromMetadata(R"([{"modid":"legacy_demo"}])",2)!=QStringList{"legacy_demo"} ||
       PackModAudit::fromMetadata("[[mods]]\nmodId='one_mod'\n[[mods]]\nmodId='two_mod'\n[[dependencies.one_mod]]\nmodId='not_ours'\n",4)
           !=QStringList{"one_mod","two_mod"}) return 363;
    if(!put(forgeId,"mods/copy-atlas.jar",forgeJar) ||
       !put(forgeId,"mods/disabled-atlas.jar.disabled",forgeJar) || !call(readinessDialog,"close")) return 358;
    pack->setProperty("packId",forgeId);
    pack->setProperty("packName",QStringLiteral("Forge metadata"));
    pack->setProperty("loader",QStringLiteral("Forge"));
    pack->setProperty("minecraft",QStringLiteral("1.21.1"));
    pack->setProperty("mode",QStringLiteral("settings"));
    pack->setProperty("section",1);
    if(!call(pack,"open")) return 358;
    wait(120);
    QObject *auditPanel=nullptr;
    for(auto *candidate:window->findChildren<QObject *>("packContentPanel"))
        if(candidate->property("visible").toBool()) {auditPanel=candidate;break;}
    if(!auditPanel) return 358;
    auto *auditButton=auditPanel->findChild<QObject *>("packContentAuditMods");
    auto *auditPopup=auditPanel->findChild<QObject *>("packContentModAudit");
    auto *auditRetry=auditPanel->findChild<QObject *>("packContentModAuditRetry");
    const auto auditWait=[&] {
        for(int i=0;i<100 && auditPanel->property("modAuditBusy").toBool();++i) wait(15);
        return !auditPanel->property("modAuditBusy").toBool();
    };
    const auto auditResult=[&] {return scriptProperty(auditPanel,"modAuditResult");};
    if(!call(auditButton,"clicked") || !auditWait() || !auditPopup ||
       !auditPopup->property("visible").toBool() || auditResult().property("groups").toInt()!=2 ||
       auditResult().property("disabled").toInt()!=2 || auditResult().property("unknown").toInt()!=1 ||
       auditResult().property("duplicates").property(0).property("count").toInt()!=2) {
        std::fprintf(stderr,"Mod audit result: %s mode=%s can=%d visible=%d\n",
            qPrintable(auditResult().isObject()?QString::fromUtf8(QJsonDocument::fromVariant(auditResult().toVariant()).toJson(QJsonDocument::Compact)):QString{}),
            qPrintable(pack->property("mode").toString()),auditPanel->property("canAuditMods").toBool(),auditPanel->property("visible").toBool());
        return 359;
    }
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-mod-audit-"+QString::number(theme)+".png"))) return 360;
    }
    const auto duplicateFiles=auditResult().property("duplicates").property(0).property("files");
    if(duplicateFiles.property(0).toString()!="copy-atlas.jar" ||
       duplicateFiles.property(1).toString()!="irrelevant-filename.jar" ||
       !call(auditPopup,"close") ||
       !lib.togglePackMod(forgeId,"copy-atlas.jar") ||
       !call(auditButton,"clicked") || !auditWait() ||
       auditResult().property("groups").toInt()!=0 || auditResult().property("disabled").toInt()!=3) return 361;
    QThreadPool::globalInstance()->setMaxThreadCount(1);
    QSemaphore inModAudit, releaseModAudit;
    auto auditBlocker=QtConcurrent::run([&]{inModAudit.release();releaseModAudit.acquire();});
    inModAudit.acquire();
    const auto stoppedAudit=call(auditRetry,"clicked") && auditPanel->property("modAuditBusy").toBool() &&
        call(auditRetry,"clicked");
    releaseModAudit.release(); auditBlocker.waitForFinished();
    QThreadPool::globalInstance()->setMaxThreadCount(poolLimit);
    if(!stoppedAudit || !auditWait() || !auditResult().property("notice").toString().contains(QStringLiteral("отменена")) ||
       fileData(QDir(lib.ensurePackFolder(forgeId)).filePath("game/mods/irrelevant-filename.jar"))!=forgeJar) return 362;
    const auto jar75_0=QByteArray::fromBase64("UEsDBBQAAAAIAAAAIVz4ncHtzQAAAC8BAAAPAAAAZmFicmljLm1vZC5qc29uPU67asNAEPyXKcMlximvc5FAiqQyaYwRq7s968y92JWVQujfjYycbl7MzAx1A2f6ZdFYC+zeIHpYZGpdSzeFwfT0sIcBlylKLZnLCAuX4goMPDcuXmFnuJobjR2lSAqLFxjoQMK+89xgT4+ad5wNlGVi6VLst1wNodO/OLphE3Is7ITCurXyK020wUC9RJcqeZZnmlKoktnDBkrKi4HeLhfW8XGstjHWQul/cFkLRWFPM0JMDIvvj+Ph9evnc7caO849e8/+7UqC5bzcAVBLAQIUABQAAAAIAAAAIVz4ncHtzQAAAC8BAAAPAAAAAAAAAAAAAAAAAAAAAABmYWJyaWMubW9kLmpzb25QSwUGAAAAAAEAAQA9AAAA+gAAAAAA");
    const auto jar75_1=QByteArray::fromBase64("UEsDBBQAAAAIAAAAIVym+k+pWQAAAGsAAAAPAAAAZmFicmljLm1vZC5qc29uNckxCsMwDEDRu/yxeMnqg3QpxYhIEEMcCStkCbl7p7713eS62ZC3zex+UJdCVypDop3ue1K4/slCIaZfXS2pH1YfIWeTvUvyLaiFHZrUm9xkmja1oPLieX5QSwECFAAUAAAACAAAACFcpvpPqVkAAABrAAAADwAAAAAAAAAAAAAAAAAAAAAAZmFicmljLm1vZC5qc29uUEsFBgAAAAABAAEAPQAAAIYAAAAAAA==");
    const auto jar75_2=QByteArray::fromBase64("UEsDBBQAAAAIAAAAIVyNdHAzUAAAAGgAAAAPAAAAZmFicmljLm1vZC5qc29uPcsxCoAwDEbhu/yjZOmag7iK2oCBNpVGClJ6d6c6v+91+HlJ3leprsXAgaARDJfapG5JDxDarAggiDWtxbLY80MQotxi0cF9zsXSC8aCMT5QSwECFAAUAAAACAAAACFcjXRwM1AAAABoAAAADwAAAAAAAAAAAAAAAAAAAAAAZmFicmljLm1vZC5qc29uUEsFBgAAAAABAAEAPQAAAH0AAAAAAA==");
    const auto jar75_3=QByteArray::fromBase64("UEsDBBQAAAAIAAAAIVxDeX46LwAAADMAAAAPAAAAZmFicmljLm1vZC5qc29uq1YqTs5IzU0MSy0qzszPU7Iy1FHKTFGyUspPS4svLs8sSc5Q0lEqg8kqGSrVAgBQSwECFAAUAAAACAAAACFcQ3l+Oi8AAAAzAAAADwAAAAAAAAAAAAAAAAAAAAAAZmFicmljLm1vZC5qc29uUEsFBgAAAAABAAEAPQAAAFwAAAAAAA==");

    if(!put(fabricId,"mods/map-tools-shelved.jar.disabled",jar75_1) ||
       !put(fabricId,"mods/map-plus.jar",jar75_0) ||
       !put(fabricId,"mods/map-tools.jar",jar75_1) ||
       !put(fabricId,"mods/server-only.jar",jar75_2) ||
       !put(fabricId,"mods/off-switch.jar.disabled",jar75_3) ||
       !call(auditPopup,"close")) return 364;
    pack->setProperty("loader",QStringLiteral("Fabric"));
    pack->setProperty("packId",fabricId);
    pack->setProperty("packName",QStringLiteral("Fabric metadata"));
    if(!call(auditButton,"clicked") || !auditWait()) return 365;
    const auto fabricResult=auditResult();
    const auto dep=fabricResult.property("missingDependencies");
    if(!fabricResult.property("checkDependencies").toBool() || !fabricResult.property("nested").toBool() ||
       fabricResult.property("clientDescriptors").toInt()!=2 ||
       fabricResult.property("missingCount").toInt()!=3 || dep.property(0).property("id").toString()!="off_switch" ||
       fabricResult.property("disabledMatches").toInt()!=1 ||
       dep.property(0).property("disabledCount").toInt()!=1 ||
       dep.property(0).property("disabledFiles").property(0).toString()!="off-switch.jar.disabled" ||
       dep.property(1).property("disabledCount").toInt()!=0 ||
       dep.property(1).property("id").toString()!="server_lib" ||
       dep.property(2).property("id").toString()!="shared_dep" || dep.property(2).property("count").toInt()!=2 ||
       dep.property(2).property("files").property(0).toString()!="map-plus.jar") return 366;
    auto *dependencySummary=auditPopup->findChild<QObject *>("packContentDependencySummary");
    if(!dependencySummary || !dependencySummary->property("visible").toBool() ||
       !dependencySummary->property("text").toString().endsWith("3")) return 367;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-fabric-dependencies-"+QString::number(theme)+".png"))) return 368;
    }
    std::function<QQuickItem *(QQuickItem *)> action77=[&](QQuickItem *item)->QQuickItem * {
        if(!item) return nullptr;
        if(item->objectName()=="packContentFindDisabledDependency" && item->isVisible()) return item;
        for(auto *child:item->childItems()) if(auto *match=action77(child)) return match;
        return nullptr;
    };
    if(!call(action77(window->contentItem()),"clicked") || auditPopup->property("visible").toBool() ||
       pack->property("query").toString()!="off-switch.jar.disabled" ||
       size(auditPanel,"visibleRows")!=1 ||
       scriptProperty(auditPanel,"visibleRows").property(0).property("enabled").toBool()) return 373;
    const auto path77=QDir(lib.ensurePackFolder(fabricId)).filePath("game/mods/off-switch.jar.disabled");
    if(fileData(path77)!=jar75_3 || !call(auditButton,"clicked") || !auditWait() ||
       !lib.togglePackMod(fabricId,"off-switch.jar.disabled") ||
       !call(action77(window->contentItem()),"clicked") || !auditPopup->property("visible").toBool() ||
       auditPanel->property("modAuditNavigationNotice").toString().isEmpty() ||
       !call(auditRetry,"clicked") || !auditWait() || auditResult().property("missingCount").toInt()!=2 ||
       auditResult().property("disabledMatches").toInt()!=0 ||
       fileData(QDir(lib.ensurePackFolder(fabricId)).filePath("game/mods/map-plus.jar"))!=jar75_0) return 369;
    if(!lib.togglePackMod(fabricId,"map-tools.jar") || !call(auditRetry,"clicked") || !auditWait() ||
       auditResult().property("disabledMatches").toInt()!=1 ||
       auditResult().property("missingDependencies").property(0).property("id").toString()!="compat_alias" ||
       auditResult().property("missingDependencies").property(0).property("disabledCount").toInt()!=2) return 374;
    pack->setProperty("query",QString{});
    std::fprintf(stderr,"Disabled providers: exact local JAR and alias hints, no automatic changes, navigation, stale result and rerun, multiple candidates, and five themes.\n");
    const auto jar76_0=QByteArray::fromBase64("UEsDBBQAAAAIAAAAIVxACm1J6gAAAH0CAAASAAAATUVUQS1JTkYvbW9kcy50b21sjZBNa8JAEIbv+yvCeJBCESx43FPJIaA92OIliEwzE127H3Z2Dfjvi7GtQQ16HeZ55p3XBZoGJBYNW2ywdhaUbQcLlmiC11BOXp6fQFlTsY+sYVZ8gCpLFygul8oFKkhDHWTNK7S7DYJq/tBx3+Inp6s94h17Yl8ZjqOO7zbr0BOmIAedZM+P43fIbJQNO/DwTFfWsE+rL5NAwb8DWkk2yIS/90aYVDTEGl6nRf7W9nQ/V2RpWE7mi3An2Xs+X+TzHtmxjo4r1L8Zz6YabbxqyPPxJnFlUZg6giTo1z1xHvnG+AatoZv8RaYfUEsBAhQAFAAAAAgAAAAhXEAKbUnqAAAAfQIAABIAAAAAAAAAAAAAAAAAAAAAAE1FVEEtSU5GL21vZHMudG9tbFBLBQYAAAAAAQABAEAAAAAaAQAAAAA=");
    const auto jar76_1=QByteArray::fromBase64("UEsDBBQAAAAIAAAAIVwvFrPf3QAAAE8CAAAbAAAATUVUQS1JTkYvbmVvZm9yZ2UubW9kcy50b21sjZBNSwMxEIbv+Rm5CSIIXnOSPSxUD7X0UkoZM7N1dDKzJtmF/nupX7iIkuvwPC/vO8lwZYCUg3+GGYYk3sn7YUu5sGnwu5vLC++EI2mh4O/6jXe7XTIs+71Lhj0Gr2QHkPEJvJu/vOszhjSSImlkKlff1EIcLB+phUUaYJJ6eOHagkdh0k+6nkYKPtPrxJnQu8JIwd+u+u5+05JVKM+U/8t66Nbbbt2UZcOilY2VTUGaNpkOwnHhs0ZLI1R+lKY3muCHnkARquVTqHmi3+Z5MVIUyIQ/6tcMevzjGW9QSwMEFAAAAAgAe6eLXawpvrsNAAAACwAAAB0AAABNRVRBLUlORi9qYXJqYXIvbWV0YWRhdGEuanNvbqtWykosKlayio6tBQBQSwECFAAUAAAACAAAACFcLxaz390AAABPAgAAGwAAAAAAAAAAAAAAAAAAAAAATUVUQS1JTkYvbmVvZm9yZ2UubW9kcy50b21sUEsBAhQAFAAAAAgAe6eLXawpvrsNAAAACwAAAB0AAAAAAAAAAAAAAAAAFgEAAE1FVEEtSU5GL2phcmphci9tZXRhZGF0YS5qc29uUEsFBgAAAAACAAIAlAAAAF4BAAAAAA==");

    const auto offForge77=QByteArray::fromBase64("UEsDBBQAAAAIAAAAIVwqVT5NKgAAACgAAAASAAAATUVUQS1JTkYvbW9kcy50b21si47OzU8pjo3lys1P8UyxVU/OyUzNK4nPzixR5ypLLSrOzM+zVTdU5wIAUEsBAhQAFAAAAAgAAAAhXCpVPk0qAAAAKAAAABIAAAAAAAAAAAAAAAAAAAAAAE1FVEEtSU5GL21vZHMudG9tbFBLBQYAAAAAAQABAEAAAABaAAAAAAA=");
    const auto forgeDependenciesId=mockPack("Forge",{{"forge-deps.jar",jar76_0},{"client-kit-forge.jar.disabled",offForge77}}," dependencies");
    const auto offNeo77=QByteArray::fromBase64("UEsDBBQAAAAIAAAAIVwqVT5NKgAAACgAAAAbAAAATUVUQS1JTkYvbmVvZm9yZ2UubW9kcy50b21si47OzU8pjo3lys1P8UyxVU/OyUzNK4nPzixR5ypLLSrOzM+zVTdU5wIAUEsBAhQAFAAAAAgAAAAhXCpVPk0qAAAAKAAAABsAAAAAAAAAAAAAAAAAAAAAAE1FVEEtSU5GL25lb2ZvcmdlLm1vZHMudG9tbFBLBQYAAAAAAQABAEkAAABjAAAAAAA=");
    const auto neoDependenciesId=mockPack("NeoForge",{{"neo-deps.jar",jar76_1},{"client-kit-neo.jar.disabled",offNeo77}}," dependencies");
    if(forgeDependenciesId.isEmpty() || neoDependenciesId.isEmpty()) return 370;
    const auto verifyLoaderDeps=[&](const QString &testId,const QString &loader,const QStringList &unresolved,bool nested) {
        if(!call(auditPopup,"close")) return false;
        pack->setProperty("loader",loader);
        pack->setProperty("packId",testId);
        pack->setProperty("packName",loader+" dependencies");
        if(!call(auditButton,"clicked") || !auditWait()) return false;
        const auto report=auditResult();
        const auto entries=report.property("missingDependencies");
        if(!report.property("checkDependencies").toBool() ||
           report.property("clientDescriptors").toInt()!=1 ||
           report.property("missingCount").toInt()!=unresolved.size() ||
           report.property("nested").toBool()!=nested || report.property("disabledMatches").toInt()!=1 ||
           entries.property(0).property("disabledCount").toInt()!=1) {
            std::fprintf(stderr,"Dependency report %s: %s\n",qPrintable(loader),
                QJsonDocument::fromVariant(report.toVariant()).toJson(QJsonDocument::Compact).constData());
            return false;
        }
        for(int i=0;i<unresolved.size();++i)
            if(entries.property(i).property("id").toString()!=unresolved[i] ||
               entries.property(i).property("count").toInt()!=1) return false;
        for(int theme=0;theme<5;++theme) {
            window->setProperty("currentTheme",theme); wait(90);
            if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-dependencies-"+loader.toLower()+"-"+QString::number(theme)+".png"))) return false;
        }
        return true;
    };
    if(!verifyLoaderDeps(forgeDependenciesId,"Forge",{"client_kit"},false)) return 371;
    if(!verifyLoaderDeps(neoDependenciesId,"NeoForge",{"client_kit","default_kit"},true)) return 372;
    const auto jar78_0=QByteArray::fromBase64("UEsDBBQAAAAIAAAAIVz5MUDJAgEAAPgBAAAOAAAAcXVpbHQubW9kLmpzb251kc1uAjEMhN9lzhEV17wKQpE3MWCUn8XJrkBo371aCFC16i2TfOOxnTuqP3EiN7NWKRl2a3CZJDYXCwVW2DskwPbLwKnA4KhlGmHBV0pj5E0qocLgXQRbGJxJK+wOmWvj8BVlUNLb5kyKvUHgkXN4AElqlXx0UQYY+JJGao6i0FqzRubx9pGsM2tHk2T2SoeGX00bDKuUbM80E0yfwUfh3LqZ8yxacuLc3k9YXmjP4WtT+gMHDuKpcXBP7GMrY5OSKfaMl4RtOvFidvCnUiq7tWY/Dti/3IluAzvlyyTKAQZTjlzr2t6T9VjMe+mPT7CXiaIchMMjcr/83Iq9/zPl8g1QSwECFAAUAAAACAAAACFc+TFAyQIBAAD4AQAADgAAAAAAAAAAAAAAAAAAAAAAcXVpbHQubW9kLmpzb25QSwUGAAAAAAEAAQA8AAAALgEAAAAA");
    const auto jar78_1=QByteArray::fromBase64("UEsDBBQAAAAIAAAAIVyyU+voZQAAAI8AAAAOAAAAcXVpbHQubW9kLmpzb25djLEKwzAMBf/lzaaQVb9SihGxaAVy5VpJaAn+9w4JHboed7cj5odUzpv0UH+CpoTXqrZkcy7SQTu0gE4YJtI+SLh3XxsI8ubaTC7VSyDht8GEhNZ90yIBup6Xo89syv/6uI3xBVBLAQIUABQAAAAIAAAAIVyyU+voZQAAAI8AAAAOAAAAAAAAAAAAAAAAAAAAAABxdWlsdC5tb2QuanNvblBLBQYAAAAAAQABADwAAACRAAAAAAA=");
    const auto jar78_2=QByteArray::fromBase64("UEsDBBQAAAAIAAAAIVwvpNAWewAAAKkAAAAOAAAAcXVpbHQubW9kLmpzb249zVEKwjAQRdG9vO8g9DdbEQmx87SBZBInaVFK9y4iuoBz744+LywxbLSeqsJPDo815RFyjUKD35EEHp220UJOVzjcra4NHnzG0jJPpUqHwz+CCQ7CRpUOf/7hqvkVhA2Xw6Ek5WzxNj4L6pasaqEOeAglzXFQwhfiON5QSwECFAAUAAAACAAAACFcL6TQFnsAAACpAAAADgAAAAAAAAAAAAAAAAAAAAAAcXVpbHQubW9kLmpzb25QSwUGAAAAAAEAAQA8AAAApwAAAAAA");
    const auto jar78_3=QByteArray::fromBase64("UEsDBBQAAAAIAAAAIVxA1s1nSwAAAFIAAAAPAAAAZmFicmljLm1vZC5qc29uNcoxDoAgDAXQu/yZhZWDuBhDClRpIkJaw2K8u5Nvfg8sV260sJr0C8E7SEHATkklx6RSDobD/AM8HIb2KYUNYUXubdAd6RQybO8HUEsBAhQAFAAAAAgAAAAhXEDWzWdLAAAAUgAAAA8AAAAAAAAAAAAAAAAAAAAAAGZhYnJpYy5tb2QuanNvblBLBQYAAAAAAQABAD0AAAB4AAAAAAA=");

    const auto quiltDependenciesId=mockPack("Quilt",{{"quilt-main.jar",jar78_0},{"quilt-sleepy.jar.disabled",jar78_1},
        {"quilt-server.jar",jar78_2},{"fabric-bridge.jar",jar78_3}}," dependencies");
    if(quiltDependenciesId.isEmpty() || !call(auditPopup,"close")) return 375;
    pack->setProperty("loader",QStringLiteral("Quilt"));
    pack->setProperty("packId",quiltDependenciesId);
    pack->setProperty("packName",QStringLiteral("Quilt dependencies"));
    if(!call(auditButton,"clicked") || !auditWait()) return 376;
    const auto quiltReport=auditResult();
    const auto quiltDeps=quiltReport.property("missingDependencies");
    if(!quiltReport.property("checkDependencies").toBool() ||
       !quiltReport.property("nested").toBool() ||
       quiltReport.property("clientDescriptors").toInt()!=2 ||
       quiltReport.property("skippedRequirements").toInt()!=3 ||
       quiltReport.property("missingCount").toInt()!=4 ||
       quiltReport.property("disabledMatches").toInt()!=1 ||
       quiltDeps.property(0).property("id").toString()!="client_lib" ||
       quiltDeps.property(1).property("id").toString()!="missing_lib" ||
       quiltDeps.property(2).property("id").toString()!="server_lib" ||
       quiltDeps.property(3).property("id").toString()!="sleepy_alias" ||
       quiltDeps.property(3).property("disabledFiles").property(0).toString()!="quilt-sleepy.jar.disabled") {
        std::fprintf(stderr,"Quilt report: %s\n",QJsonDocument::fromVariant(quiltReport.toVariant()).toJson(QJsonDocument::Compact).constData());
        return 377;
    }
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-dependencies-quilt-"+QString::number(theme)+".png"))) return 378;
    }
    if(!call(action77(window->contentItem()),"clicked") || auditPopup->property("visible").toBool() ||
       pack->property("query").toString()!="quilt-sleepy.jar.disabled" ||
       !lib.togglePackMod(quiltDependenciesId,"quilt-sleepy.jar.disabled") ||
       !call(auditButton,"clicked") || !auditWait() ||
       auditResult().property("missingCount").toInt()!=3 ||
       auditResult().property("disabledMatches").toInt()!=0) return 379;

    auto *modReportButton=auditPopup->findChild<QObject *>("packContentModAuditReportButton");
    if(!call(modReportButton,"clicked")) return 380;
    auto *modReport=auditPanel->findChild<QObject *>("packContentModReport");
    if(!modReport || !modReport->property("visible").toBool()) return 381;
    auto *reportInclude=modReport->findChild<QObject *>("packContentModReportIncludeFiles");
    auto *reportCopy=modReport->findChild<QObject *>("packContentModReportCopy");
    auto *reportTextItem=modReport->findChild<QObject *>("packContentModReportText");
    if(!reportInclude || !reportCopy || !reportTextItem) return 382;
    const auto shortModReport=reportTextItem->property("text").toString();
    if(shortModReport.isEmpty() || !shortModReport.contains("client_lib") || shortModReport.contains("quilt-main.jar") ||
       shortModReport.contains("Quilt dependencies") || shortModReport.contains(quiltDependenciesId) ||
       !lib.packModAuditReport(forgeDependenciesId,false).isEmpty()) return 383;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-mod-export-"+QString::number(theme)+".png"))) return 384;
    }
    const auto destination79=tmp.filePath("mods-report-79.txt");
    bool saved79=false;
    if(!QMetaObject::invokeMethod(auditPanel,"saveModReport",Q_RETURN_ARG(bool,saved79),
                                  Q_ARG(QUrl,QUrl::fromLocalFile(destination79))) || !saved79 ||
       fileData(destination79)!=shortModReport.toUtf8() ||
       lib.savePackModAuditReport(quiltDependenciesId,true,QUrl::fromLocalFile(destination79)) ||
       fileData(destination79)!=shortModReport.toUtf8()) return 385;
    reportInclude->setProperty("checked",true);
    if(!call(reportInclude,"toggled")) return 386;
    const auto longModReport=reportTextItem->property("text").toString();
    if(!longModReport.contains("quilt-main.jar") || longModReport.contains("Quilt dependencies") ||
       longModReport.contains(quiltDependenciesId) || longModReport.contains(tmp.path())) return 387;
    if(QGuiApplication::platformName()=="offscreen" &&
       (!call(reportCopy,"clicked") || QGuiApplication::clipboard()->text()!=longModReport)) return 388;
    if(!call(modReport,"close") || !call(modReportButton,"clicked") ||
       reportInclude->property("checked").toBool() || reportTextItem->property("text").toString()!=shortModReport ||
       !call(modReport,"close") || !call(auditRetry,"clicked") ||
       !lib.packModAuditReport(quiltDependenciesId,false).isEmpty() || !auditWait()) return 389;
    const auto sample80_0=QByteArray::fromBase64("iVBORw0KGgoAAAANSUhEUgAAAEgAAAAwCAYAAACynDzrAAAAAXNSR0IArs4c6QAAAARnQU1BAACxjwv8YQUAAAAJcEhZcwAADsMAAA7DAcdvqGQAAACLSURBVGhD7dChDYBAAATB74UmaYiaKAc0n5AVIAgZMebUZceybgf3xjxwJVAQKAgUBAoCBYGCQEGg8GqgYx+fMP96QqAgUBAoCBQECgIFgYJAQaAgUBAoCBQECgIFgYJAQaAgUBAoCBQECgIFgYJAQaAgUHg10B8JFAQKAgWBgkBBoCBQECgIFAQKJ/CrbkV9Yyr4AAAAAElFTkSuQmCC");
    const auto sample80_1=QByteArray::fromBase64("UEsDBBQAAAAIAAAAIVxgmHmwNQAAADcAAAALAAAAcGFjay5tY21ldGGrVipITM5WsqoG0/Fp+UW5iSVKVsYmOkopqcXJRZkFJZn5eUpWSp7J+XkKxYm5BTmpSrW1AFBLAwQUAAAACAAAACFchG2peMAAAAD2AAAACAAAAHBhY2sucG5n6wzwc+flkuJiYGDg9fRwCWJgYPBgYGAw4GBjYGDYNMfmNQMDA2NxkLsTw7pzMi8ZGBhY0h19HRkYNvZz/0lkZWBg4CzwiCxmYOA7DMKMx/NXpDAwMHR7ujiGZDi/vbCQt8GBgeXg+1a1zI5ZGuwm8yeIKnBIGj67knp8Ux7792M2BaoBAhocIixcTKyNTQ6OCz5kLUiWn2/wv8ppgQKqDCFuhekFeU5MefUPq/Nca5O1fjAwMDB4uvq5rHNKaAIAUEsBAhQAFAAAAAgAAAAhXGCYebA1AAAANwAAAAsAAAAAAAAAAAAAAAAAAAAAAHBhY2subWNtZXRhUEsBAhQAFAAAAAgAAAAhXIRtqXjAAAAA9gAAAAgAAAAAAAAAAAAAAAAAXgAAAHBhY2sucG5nUEsFBgAAAAACAAIAbwAAAEQBAAAAAA==");
    const auto sample80_2=QByteArray::fromBase64("UEsDBBQAAAAIAAAAIVyEbal4wAAAAPYAAAAQAAAAc2hhZGVycy9pY29uLnBuZ+sM8HPn5ZLiYmBg4PX0cAliYGDwYGBgMOBgY2Bg2DTH5jUDAwNjcZC7E8O6czIvGRgYWNIdfR0ZGDb2c/9JZGVgYOAs8IgsZmDgOwzCjMfzV6QwMDB0e7o4hmQ4v72wkLfBgYHl4PtWtcyOWRrsJvMniCpwSBo+u5J6fFMe+/djNgWqAQIaHCIsXEysjU0Ojgs+ZC1Ilp9v8L/KaYECqgwhboXpBXlOTHn1D6vzXGuTtX4wMDAweLr6uaxzSmgCAFBLAwQUAAAACAAAACFcDH5/2AYAAAAEAAAAEgAAAHNoYWRlcnMvcmVhZG1lLnR4dCtJLS4BAFBLAQIUABQAAAAIAAAAIVyEbal4wAAAAPYAAAAQAAAAAAAAAAAAAAAAAAAAAABzaGFkZXJzL2ljb24ucG5nUEsBAhQAFAAAAAgAAAAhXAx+f9gGAAAABAAAABIAAAAAAAAAAAAAAAAA7gAAAHNoYWRlcnMvcmVhZG1lLnR4dFBLBQYAAAAAAgACAH4AAAAkAQAAAAA=");
    const auto sample80_3=QByteArray::fromBase64("UEsDBBQAAAAIAAAAIVxxfOWQaAAAAH8AAAAPAAAAZmFicmljLm1vZC5qc29uNYxBCsIwFAWvIrMOLQGRkju4E7fy03zagEnFX92U3l0acDfM8N6GjbMWuevb8lIJ3pETgXX+lPgoS8JRpSiB26Gq5Ofp2vT3v8HjyOOBG/5CIErqXnXCcR4IiJmu1rfPPkqatNV9/wFQSwMEFAAAAAgAAAAhXIRtqXjAAAAA9gAAABYAAABhc3NldHMvdGh1bWIvYmFkZ2UucG5n6wzwc+flkuJiYGDg9fRwCWJgYPBgYGAw4GBjYGDYNMfmNQMDA2NxkLsTw7pzMi8ZGBhY0h19HRkYNvZz/0lkZWBg4CzwiCxmYOA7DMKMx/NXpDAwMHR7ujiGZDi/vbCQt8GBgeXg+1a1zI5ZGuwm8yeIKnBIGj67knp8Ux7792M2BaoBAhocIixcTKyNTQ6OCz5kLUiWn2/wv8ppgQKqDCFuhekFeU5MefUPq/Nca5O1fjAwMDB4uvq5rHNKaAIAUEsBAhQAFAAAAAgAAAAhXHF85ZBoAAAAfwAAAA8AAAAAAAAAAAAAAAAAAAAAAGZhYnJpYy5tb2QuanNvblBLAQIUABQAAAAIAAAAIVyEbal4wAAAAPYAAAAWAAAAAAAAAAAAAAAAAJUAAABhc3NldHMvdGh1bWIvYmFkZ2UucG5nUEsFBgAAAAACAAIAgQAAAIkBAAAAAA==");
    const auto sample80_4=QByteArray::fromBase64("UEsDBBQAAAAIAAAAIVw0x5bCPwAAAEAAAAASAAAATUVUQS1JTkYvbW9kcy50b21si47OzU8pjo3lys1P8UyxVS/JKM1Nik/LL0pPVecqSy0qzszPs1U3VOfKyU/Pd8vMSbVVTywq0Qfx9Ary0tUBUEsDBBQAAAAIAAAAIVyEbal4wAAAAPYAAAAMAAAAYXJ0L2xvZ28ucG5n6wzwc+flkuJiYGDg9fRwCWJgYPBgYGAw4GBjYGDYNMfmNQMDA2NxkLsTw7pzMi8ZGBhY0h19HRkYNvZz/0lkZWBg4CzwiCxmYOA7DMKMx/NXpDAwMHR7ujiGZDi/vbCQt8GBgeXg+1a1zI5ZGuwm8yeIKnBIGj67knp8Ux7792M2BaoBAhocIixcTKyNTQ6OCz5kLUiWn2/wv8ppgQKqDCFuhekFeU5MefUPq/Nca5O1fjAwMDB4uvq5rHNKaAIAUEsBAhQAFAAAAAgAAAAhXDTHlsI/AAAAQAAAABIAAAAAAAAAAAAAAAAAAAAAAE1FVEEtSU5GL21vZHMudG9tbFBLAQIUABQAAAAIAAAAIVyEbal4wAAAAPYAAAAMAAAAAAAAAAAAAAAAAG8AAABhcnQvbG9nby5wbmdQSwUGAAAAAAIAAgB6AAAAWQEAAAAA");

    const auto thumbId=lib.addPreviewPack("Local thumbnails","1.21.1","Forge","","",false);
    auto oversizedPng=sample80_0;
    oversizedPng[16]=char(0x7f);
    if(thumbId.isEmpty() || !call(auditPopup,"close") ||
       !put(thumbId,"mods/fabric-art.jar",sample80_3) ||
       !put(thumbId,"mods/forge-art.jar.disabled",sample80_4) ||
       !put(thumbId,"resourcepacks/pack.zip",sample80_1) ||
       !put(thumbId,"shaderpacks/shader.zip",sample80_2) ||
       !put(thumbId,"shaderpacks/shader-folder/shaders/icon.png",sample80_0) ||
       !put(thumbId,"saves/fixture/level.dat",worldMetadata) ||
       !put(thumbId,"saves/fixture/icon.png",sample80_0) ||
       !put(thumbId,"saves/invalid/level.dat",worldMetadata) ||
       !put(thumbId,"saves/invalid/icon.png",oversizedPng) ||
       ContentThumbnails::iconPath("../bad.png") || ContentThumbnails::iconPath("https://image.test/a.png") ||
       !ContentThumbnails::image(oversizedPng).isEmpty()) return 390;
    pack->setProperty("loader",QStringLiteral("Forge"));
    pack->setProperty("packId",thumbId);
    pack->setProperty("packName",QStringLiteral("Local thumbnails"));
    const auto thumbnailRows=[&](const QStringList &present,const QString &absent) {
        const auto rows=scriptProperty(auditPanel,"visibleRows");
        int count=0;
        for(int i=0;i<rows.property("length").toInt();++i) {
            const auto row=rows.property(i);
            const auto file=row.property("file").toString();
            const auto thumbnail=row.property("thumbnail").toString();
            if(file==absent && !thumbnail.isEmpty() && thumbnail!="undefined") return false;
            if(present.contains(file) && thumbnail.startsWith("data:image/png;base64,")) {
                const auto pixels=QImage::fromData(QByteArray::fromBase64(thumbnail.sliced(22).toLatin1()),"PNG");
                if(pixels.width()!=48 || pixels.height()!=32 ||
                   pixels.pixelColor(24,16)!=QColor::fromRgb(255,215,0)) return false;
                ++count;
            }
        }
        return count==present.size();
    };
    std::function<QQuickItem *(QQuickItem *,const QString &)> visible81=
        [&](QQuickItem *item,const QString &name)->QQuickItem * {
            if(!item) return nullptr;
            if(item->objectName()==name && item->isVisible()) return item;
            for(auto *child:item->childItems()) if(auto *match=visible81(child,name)) return match;
            return nullptr;
        };
    const auto pick81=[&](const QString &name){return visible81(window->contentItem(),name);};
    for(int kind=1;kind<=4;++kind) {
        pack->setProperty("section",kind);
        pack->setProperty("query",QString{});
        const QStringList expected=kind==1?QStringList{"fabric-art.jar","forge-art.jar.disabled"}:
            kind==2?QStringList{"pack.zip"}:kind==3?QStringList{"shader.zip","shader-folder"}:QStringList{"fixture"};
        const auto absent=kind==4?QString("invalid"):QString{};
        for(int i=0;i<160 && !thumbnailRows(expected,absent);++i) wait(15);
        if(!thumbnailRows(expected,absent)) {
            std::fprintf(stderr,"Thumbnail stage %d: %s\n",kind,
                QJsonDocument::fromVariant(scriptProperty(auditPanel,"visibleRows").toVariant()).toJson(QJsonDocument::Compact).left(1500).constData());
            return 391+kind;
        }
        for(int theme=0;theme<5;++theme) {
            window->setProperty("currentTheme",theme); wait(90);
            if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-thumbnails-"+QString::number(kind)+"-"+QString::number(theme)+".png"))) return 396;
        }
    }
    for(int kind=1;kind<=4;++kind) {
        pack->setProperty("section",kind);
        pack->setProperty("query",QString{});
        wait(100);
        auditPanel->setProperty("sortMode",1);
        wait(50);
        const auto *meta81=pick81("packContentRowMetadata");
        const auto *sorter81=pick81("packContentSort");
        const auto text81=meta81?meta81->property("text").toString():QString{};
        const auto sort81=sorter81?sorter81->property("currentText").toString():QString{};
        if(!QRegularExpression("[0-9]{2}\\.[0-9]{2}\\.[0-9]{4} [0-9]{2}:[0-9]{2}").match(text81).hasMatch() ||
           sort81!=QStringLiteral("Сначала новые")) {
            std::fprintf(stderr,"Content tab %d: metadata=%s sort=%s\n",kind,qPrintable(text81),qPrintable(sort81));
            return 397;
        }
        if(kind>1) {
            const auto *add81=pick81(kind==4?"packContentAddWorld":"packContentAddOther");
            auto *refresh81=pick81("packContentRefresh");
            if(!add81 || !refresh81 || !pick81("packContentKindHint") || !pick81("packContentFolderButton")) return 398;
            if(kind==2) {
                if(!put(thumbId,"resourcepacks/late-refresh.zip",sample80_1) ||
                   !call(refresh81,"clicked") ||
                   size(auditPanel,"visibleRows")!=2) return 399;
                // The exact WPF fixture has only pack.zip, so filter the extra refresh fixture out.
                pack->setProperty("query",QStringLiteral("pack.zip"));
                if(size(auditPanel,"visibleRows")!=1) return 400;
                pack->setProperty("query",QString{});
            }
        }
    }

    for(int kind=2;kind<=3;++kind) {
        pack->setProperty("section",kind);
        pack->setProperty("query",QString{});
        wait(100);
        auto *action89=auditPanel->findChild<QObject *>("packContentModrinthZipAction");
        auto *form89=auditPanel->findChild<QObject *>("packContentModrinthZipDialog");
        auto *button89=pick81("packContentAddOther");
        if(!button89 || !action89 || !form89 || !call(button89,"clicked") ||
           !action89->property("enabled").toBool() || !call(action89,"triggered")) return 444;
        wait(100);
        auto *input89=form89->findChild<QObject *>("packContentModrinthZipLink");
        auto *submit89=form89->findChild<QObject *>("packContentModrinthZipSubmit");
        auto *error89=form89->findChild<QObject *>("packContentModrinthZipError");
        if(!input89 || !submit89 || !error89 || !form89->property("visible").toBool() ||
           submit89->property("enabled").toBool()) return 445;
        for(int theme=0;theme<5;++theme) {
            window->setProperty("currentTheme",theme); wait(90);
            if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-modrinth-"+
               QString::number(kind)+"-"+QString::number(theme)+".png"))) return 446;
        }
        input89->setProperty("text",QStringLiteral("https://modrinth.com/datapack/fixture"));
        if(!submit89->property("enabled").toBool() || !call(submit89,"clicked") ||
           !error89->property("text").toString().contains(QStringLiteral("нужного типа")) ||
           lib.contentTransferStatus(thumbId,kind).value("active").toBool()) return 447;
        const QVariantMap data90{{"title",QStringLiteral("Fixture project")},
            {"summary",QStringLiteral("Fixture ZIP versions for Minecraft 1.21.1.")},{"project","Abc12345"},
            {"captions",QStringList{"Main view","Side view"}},
            {"versions",QVariantList{
                QVariantMap{{"id","Ver12345"},{"label",QStringLiteral("1.2 · MC 1.21.1 · Релиз")},{"channel",QStringLiteral("Релиз")},
                    {"file","stable.zip"},{"size",QStringLiteral("1 КиБ")},{"loaders","iris"}},
                QVariantMap{{"id","Ver54321"},{"label",QStringLiteral("1.3 · MC 1.21.1 · Бета")},{"channel",QStringLiteral("Бета")},
                    {"file","beta.zip"},{"size",QStringLiteral("2 КиБ")},{"loaders","optifine"}}}}};
        if(!form89->setProperty("projectPage",true) || !form89->setProperty("pending",true) ||
           !QMetaObject::invokeMethod(form89,"projectResult",Q_ARG(QVariant,QVariant(data90)))) return 448;
        wait(80);
        auto *select90=form89->findChild<QObject *>("packContentModrinthVersions");
        auto *file90=form89->findChild<QObject *>("packContentModrinthSelectedFile");
        if(!select90 || !file90 || select90->property("count").toInt()!=2 ||
           !file90->property("text").toString().contains("stable.zip") ||
           !select90->setProperty("currentIndex",1) || !file90->property("text").toString().contains("beta.zip") ||
           !select90->setProperty("currentIndex",0) || !submit89->property("enabled").toBool()) return 449;
        auto *prev91=form89->findChild<QObject *>("packContentModrinthPreviousImage");
        auto *next91=form89->findChild<QObject *>("packContentModrinthNextImage");
        auto *caption91=form89->findChild<QObject *>("packContentModrinthImageCaption");
        auto *zoom91=form89->findChild<QObject *>("packContentModrinthEnlargeImage");
        auto *large91=auditPanel->findChild<QObject *>("packContentModrinthEnlargedDialog");
        auto ok91=[](QObject *o){return o && o->property("enabled").toBool();};
        if(!prev91 || !next91 || !caption91 || !zoom91 || !large91 || ok91(prev91) || ok91(zoom91) || !ok91(next91) ||
           !caption91->property("text").toString().startsWith("1 / 2") || !call(next91,"clicked") ||
           !caption91->property("text").toString().startsWith("2 / 2") || ok91(next91) || !ok91(prev91)) return 452;
        QImage example(480,240,QImage::Format_RGB32);
        example.fill(0xff335061);
        for(int y=62;y<180;++y) for(int x=36;x<240;++x) example.setPixel(x,y,0xff508fba);
        for(int y=32;y<206;++y) for(int x=272;x<444;++x) example.setPixel(x,y,0xffdba36a);
        QByteArray bytes91;
        QBuffer image91(&bytes91);
        if(!image91.open(QIODevice::WriteOnly) || !example.save(&image91,"PNG")) return 453;
        if(!evidence.isEmpty() && !example.save(QDir(evidence).filePath("gallery-fixture.png"))) return 454;
        const QString source91="data:image/png;base64,"+QString::fromLatin1(bytes91.toBase64());
        const auto result91=[&](int index){
            return QMetaObject::invokeMethod(form89,"photoResult",Q_ARG(QVariant,QVariant(index)),Q_ARG(QVariant,QVariant(source91)));
        };
        if(!result91(0) || ok91(zoom91) || !call(prev91,"clicked") || !result91(0)) return 455;
        wait(80);
        if(!ok91(zoom91) || !call(zoom91,"clicked")) return 456;
        wait(100);
        if(!large91->property("visible").toBool() || !call(large91,"close")) return 457;
        wait(100);
        const auto initial91=window->size();
        window->resize(800,530); wait(120);
        const auto modalHeight91=form89->property("height").toReal();
        const auto modalY91=form89->property("y").toReal();
        if(modalHeight91<=0 || modalY91<0 || modalY91+modalHeight91>window->height()+1 ||
           !submit89->property("visible").toBool()) return 458;
        window->resize(initial91); wait(120);
        for(int theme=0;theme<5;++theme) {
            window->setProperty("currentTheme",theme); wait(90);
            if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-modrinth-versions-"+
               QString::number(kind)+"-"+QString::number(theme)+".png"))) return 450;
        }
        // A simulated screen result is not an authoritative C++ selection.
        if(!call(submit89,"clicked") || !error89->property("text").toString().contains(QStringLiteral("больше не выбрана")) ||
           lib.contentTransferStatus(thumbId,kind).value("active").toBool() ||
           !call(form89,"goBack") || form89->property("projectPage").toBool() || form89->property("photoIndex").toInt()!=-1 ||
           !form89->property("photoSource").toString().isEmpty() ||
           input89->property("text").toString().isEmpty() || !call(form89,"close")) return 451;

        if(auto *menu89=auditPanel->findChild<QObject *>("packContentOtherMenu")) call(menu89,"close");
        wait(50);
        auto *search92=auditPanel->findChild<QObject *>("packContentModrinthSearch");
        auto *button92=pick81("packContentModrinthSearchAction");
        if(!search92 || !button92 || !button92->property("enabled").toBool() || !call(search92,"open")) return 459;
        wait(110);
        auto *rows92=search92->findChild<QObject *>("packContentModrinthSearchResults");
        auto *next92=search92->findChild<QObject *>("packContentModrinthSearchNext");
        auto *open92=search92->findChild<QObject *>("packContentModrinthSearchProject");
        auto *title92=search92->findChild<QObject *>("packContentModrinthSearchTitle");
        auto *status92=search92->findChild<QObject *>("packContentModrinthSearchStatus");
        if(!rows92 || !next92 || !open92 || !title92 || !status92 || ok91(open92)) return 460;
        const auto searchResult92=[&](QVariantMap results) {
            return search92->setProperty("pending",true) &&
                QMetaObject::invokeMethod(search92,"searchResult",Q_ARG(QVariant,QVariant(results)));
        };
        if(!searchResult92({{"error",QStringLiteral("Ошибка тестового поиска")}}) ||
           !status92->property("text").toString().contains(QStringLiteral("ошибка"),Qt::CaseInsensitive) || ok91(next92)) return 461;
        const QVariantList data92{
            QVariantMap{{"id","Abc12345"},{"title","Fixture project"},{"author","Artist"},{"summary","Example listing."}},
            QVariantMap{{"id","Def67890"},{"title","Second project"},{"author","Author"},{"summary","Second example."}}
        };
        if(!search92->setProperty("kindSnapshot",kind) || !searchResult92({{"rows",data92},{"hasNext",true}})) return 462;
        wait(90);
        if(rows92->property("count").toInt()!=2 || ok91(open92) || ok91(next92) ||
           title92->property("text")!="Fixture project" || !rows92->setProperty("currentIndex",1) ||
           title92->property("text")!="Second project" || !rows92->setProperty("currentIndex",0)) return 463;
        auto *versions93=search92->findChild<QObject *>("packContentModrinthVersions");
        auto *file93=search92->findChild<QObject *>("packContentModrinthSelectedFile");
        auto *details93=search92->findChild<QObject *>("packContentModrinthDetailsTitle");
        auto *error93=search92->findChild<QObject *>("packContentModrinthSearchProjectError");
        if(!versions93 || !file93 || !details93 || !error93 || !search92->setProperty("projectKey","Abc12345") ||
           !search92->setProperty("projectPending",true)) return 467;
        const auto read93=[&](QVariantMap info) {
            return QMetaObject::invokeMethod(search92,"projectResult",Q_ARG(QVariant,QVariant(info)));
        };
        auto card93=data90;
        card93.remove("captions");
        auto stale93=card93; stale93.insert("project","Def67890");
        if(!read93(stale93) || !search92->property("projectPending").toBool() || ok91(open92) ||
           !read93({{"error",QStringLiteral("Карточка недоступна")}}) ||
           !error93->property("text").toString().contains(QStringLiteral("недоступна")) || ok91(open92) ||
           !search92->setProperty("projectPending",true) || !read93(card93)) return 468;
        wait(80);
        if(!ok91(open92) || details93->property("text")!="Fixture project" ||
           !file93->property("text").toString().contains("stable.zip") || !versions93->setProperty("currentIndex",1) ||
           !file93->property("text").toString().contains("beta.zip") || !versions93->setProperty("currentIndex",0) ||
           !call(open92,"clicked") || lib.contentTransferStatus(thumbId,kind).value("active").toBool()) return 469;
        if(!search92->setProperty("requestedPage",1) || !search92->setProperty("pending",true) ||
           !versions93->setProperty("currentIndex",1) || !ok91(open92)) return 470;
        if(!QMetaObject::invokeMethod(search92,"searchResult",Q_ARG(QVariant,QVariant(QVariantMap{{"page",0},{"rows",data92}}))) ||
           !search92->property("pending").toBool()) return 471;
        if(!searchResult92({{"error",QStringLiteral("Ошибка следующей страницы")}}) ||
           rows92->property("count").toInt()!=2 || !ok91(open92) ||
           search92->property("failedPage").toInt()!=1) return 472;
        if(!searchResult92({{"page",1},{"rows",data92},{"hasNext",true}})) return 473;
        wait(30);
        if(!ok91(next92) || rows92->property("count").toInt()!=2) return 474;
        auto nextPage94=data92;
        nextPage94.append(QVariantMap{{"id","Xyz13579"},{"title","Third project"},{"author","Author"}});
        if(!search92->setProperty("requestedPage",2) || !searchResult92({{"page",2},{"rows",nextPage94},{"hasNext",false}}))
            return 475;
        wait(70);
        if(rows92->property("count").toInt()!=3 || rows92->property("currentIndex").toInt()!=0 ||
           search92->property("projectKey")!="Abc12345" || versions93->property("currentIndex").toInt()!=1 ||
           status92->property("text").toString()!=QStringLiteral("Показано: 3") ||
           !versions93->setProperty("currentIndex",0)) return 476;
        QImage icon95(32,32,QImage::Format_ARGB32);
        icon95.fill(QColor("#267f90"));
        QByteArray packedIcon95;
        QBuffer iconBuffer95(&packedIcon95);
        if(!iconBuffer95.open(QIODevice::WriteOnly) || !icon95.save(&iconBuffer95,"PNG")) return 479;
        const QString art95=QStringLiteral("data:image/png;base64,")+QString::fromLatin1(packedIcon95.toBase64());
        const QVariantMap thumbnails95{{"Abc12345",art95},{"Def67890","https://example.invalid/image.png"},{"Xyz13579",art95},{"Unknown1",art95}};
        if(!QMetaObject::invokeMethod(search92,"thumbnailResults",Q_ARG(QVariant,QVariant(thumbnails95)))) return 480;
        wait(80);
        auto *rowsWindow95=qobject_cast<QQuickItem *>(rows92);
        const auto findImage95=[rowsWindow95](const QString &name) -> QQuickItem * {
            const auto children=rowsWindow95->property("contentItem").value<QQuickItem *>()->childItems();
            for(auto *child:children) if(auto *image=child->findChild<QQuickItem *>(name)) return image;
            return nullptr;
        };
        auto *valid95=findImage95("packContentModrinthThumbnail-0");
        auto *fallback95=findImage95("packContentModrinthThumbnail-1");
        if(!valid95 || !fallback95 || valid95->property("status").toInt()!=1 ||
           !fallback95->property("source").toUrl().isEmpty() || rows92->property("currentIndex").toInt()!=0) return 481;
        if(!evidence.isEmpty()) for(int theme=0;theme<5;++theme) {
            window->setProperty("currentTheme",theme); wait(90);
            if(!window->grabWindow().save(QDir(evidence).filePath("qt-modrinth-catalogue-pages-" +
                QString::number(kind)+"-"+QString::number(theme)+".png"))) return 477;
        }
        if(!call(search92,"resetResults") || !searchResult92({{"page",0},{"rows",data92},{"hasNext",false}}) ||
           !search92->setProperty("projectKey","Abc12345") || !search92->setProperty("projectPending",true) || !read93(card93))
            return 478;
        if(!evidence.isEmpty()) for(int theme=0;theme<5;++theme) {
            window->setProperty("currentTheme",theme); wait(90);
            if(!window->grabWindow().save(QDir(evidence).filePath("qt-modrinth-catalogue-"+
                QString::number(kind)+"-"+QString::number(theme)+".png"))) return 464;
        }
        const auto wide95=search92->property("width");
        auto *left95=search92->findChild<QQuickItem *>("packContentModrinthSearchLeft");
        auto *right95=search92->findChild<QQuickItem *>("packContentModrinthSearchRight");
        if(!left95 || !right95 || right95->x()<=left95->x() || !search92->setProperty("width",640)) return 482;
        wait(110);
        if(qAbs(right95->x()-left95->x())>2 || right95->y()<=left95->y() ||
           rows92->property("currentIndex").toInt()!=0 || !ok91(open92) ||
           !search92->setProperty("width",wide95)) return 483;
        wait(100);
        if(right95->x()<=left95->x() || !call(search92,"close")) return 465;
        wait(70);
        if(search92->property("visible").toBool() || rows92->property("count").toInt()!=0 ||
           !search92->property("projectKey").toString().isEmpty() || versions93->property("count").toInt()!=0) return 466;
    }

    pack->setProperty("section",1);
    wait(100);
    auto *catalogue96=auditPanel->findChild<QObject *>("packContentModrinthSearch");
    auto *button96=pick81("packContentModrinthSearchAction");
    if(!catalogue96 || !button96 || button96->property("text")!=QStringLiteral("Добавить моды")) return 490;
    pack->setProperty("loader","Vanilla");
    if(!call(button96,"clicked") || catalogue96->property("visible").toBool() ||
       !auditPanel->property("notice").toString().contains("Forge")) return 491;
    pack->setProperty("loader","Forge");
    if(!call(catalogue96,"open") || !catalogue96->setProperty("kindSnapshot",1) ||
       !catalogue96->setProperty("pending",true)) return 492;
    wait(95);
    auto *cf96=catalogue96->findChild<QObject *>("packContentModSourceCurseForge");
    auto *submit96=catalogue96->findChild<QObject *>("packContentModrinthSearchProject");
    auto *review96=auditPanel->findChild<QObject *>("packContentModrinthModReview");
    if(!cf96 || cf96->property("enabled").toBool() || !submit96 || submit96->property("enabled").toBool() || !review96) return 493;
    const QVariantMap listing96{{"page",0},{"hasNext",false},{"rows",QVariantList{
        QVariantMap{{"id","Abc12345"},{"title","Fixture mod"},{"author","Artist"},{"summary","Local mod catalogue."}},
        QVariantMap{{"id","Def67890"},{"title","Second mod"},{"author","Author"}}}}};
    if(!QMetaObject::invokeMethod(catalogue96,"searchResult",Q_ARG(QVariant,QVariant(listing96))) ||
       !catalogue96->setProperty("projectKey","Abc12345") || !catalogue96->setProperty("projectPending",true)) return 494;
    const QVariantMap mod96{{"project","Abc12345"},{"title","Fixture mod"},{"summary","Client mod summary"},
        {"versions",QVariantList{QVariantMap{{"id","Ver12345"},{"label",QStringLiteral("1.2 · MC 1.21.1 · Релиз")},
            {"channel",QStringLiteral("Релиз")},{"loaders","Forge"},{"file","fixture.jar"},{"size","1 KiB"},{"required",2},{"optional",1}}}}};
    if(!QMetaObject::invokeMethod(catalogue96,"projectResult",Q_ARG(QVariant,QVariant(mod96))) ||
       !submit96->property("enabled").toBool()) return 495;
    if(!evidence.isEmpty()) for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!window->grabWindow().save(QDir(evidence).filePath("qt-modrinth-mod-catalogue-"+QString::number(theme)+".png"))) return 496;
    }
    if(!call(submit96,"clicked")) return 497;
    wait(130);
    auto *file96=review96->findChild<QObject *>("packContentModrinthModReviewFile");
    auto *deps96=review96->findChild<QObject *>("packContentModrinthModReviewDependencies");
    if(!review96->property("visible").toBool() || !file96 || !file96->property("text").toString().contains("fixture.jar") ||
       !deps96 || !deps96->property("text").toString().contains(QStringLiteral("зависимостей 2")) ||
       lib.installModrinthPreview(thumbId,1,"Ver12345") || lib.importModrinthContent(thumbId,1,"https://modrinth.com/mod/Abc12345") ||
       lib.contentTransferStatus(thumbId,1).value("active").toBool()) return 498;
    auto *reviewRows98=review96->findChild<QObject *>("packContentModrinthReviewRows");
    const QVariantMap review98{{"rows",QVariantList{
        QVariantMap{{"title","Fixture mod"},{"project","Abc12345"},{"type","selected"},{"state","present"},{"file","renamed.jar"}},
        QVariantMap{{"title","Required dependency"},{"project","Dep12345"},{"type","required"},{"state","disabled"},{"file","dependency.jar.disabled"}}}}};
    const auto deliver98=[&](const QString &version){return QMetaObject::invokeMethod(catalogue96,"reviewResult",
        Q_ARG(QVariant,QVariant(version)),Q_ARG(QVariant,QVariant(review98)));};
    if(!reviewRows98 || !catalogue96->property("reviewPending").toBool() ||
       !deliver98("NotRight") || reviewRows98->property("count").toInt()!=0 ||
       !deliver98("Ver12345")) return 500;
    wait(90);
    if(catalogue96->property("reviewPending").toBool() || reviewRows98->property("count").toInt()!=2) return 501;
    if(!evidence.isEmpty()) for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!window->grabWindow().save(QDir(evidence).filePath("qt-modrinth-mod-review-"+QString::number(theme)+".png"))) return 502;
    }
    if(!call(review96,"close")) return 499;
    wait(90);
    if(!deliver98("Ver12345") || reviewRows98->property("count").toInt()!=0 ||
       !submit96->property("enabled").toBool() || !call(catalogue96,"close")) return 503;
    wait(90);
    pack->setProperty("section",3);
    pack->setProperty("query",QString{});
    wait(120);
    const auto row82=[&](int i){return scriptProperty(auditPanel,"visibleRows").property(i);};
    if(row82(0).property("file").toString()!="shader-folder" || row82(1).property("file").toString()!="shader.zip") {
        std::fprintf(stderr,"Shader order: %s, %s\n",qPrintable(row82(0).property("file").toString()),
            qPrintable(row82(1).property("file").toString()));
        return 401;
    }
    auditPanel->setProperty("selectedKey",QStringLiteral("shader.zip"));
    if(!call(pick81("packContentRefresh"),"clicked") ||
       auditPanel->property("selectedKey").toString()!="shader.zip") return 402;
    auditPanel->setProperty("sortMode",1);
    if(auditPanel->property("selectedKey").toString()!="shader.zip") return 403;
    pack->setProperty("query",QStringLiteral("shader-folder"));
    for(int i=0;i<80 && !auditPanel->property("selectedKey").toString().isEmpty();++i) wait(15);
    if(size(auditPanel,"visibleRows")!=1 || !auditPanel->property("selectedKey").toString().isEmpty()) return 404;
    pack->setProperty("section",1);
    pack->setProperty("query",QStringLiteral("Thumbnail Mod"));
    for(int i=0;i<100 && size(auditPanel,"visibleRows")!=1;++i) wait(15);
    if(size(auditPanel,"visibleRows")!=1 || row82(0).property("file").toString()!="fabric-art.jar") return 405;
    auditPanel->setProperty("selectedKey",QStringLiteral("fabric-art.jar"));
    if(!call(pick81("packContentRefreshMods"),"clicked") || size(auditPanel,"visibleRows")!=1 ||
       auditPanel->property("selectedKey").toString()!="fabric-art.jar" ||
       !QMetaObject::invokeMethod(auditPanel,"toggle",Q_ARG(QString,QStringLiteral("fabric-art.jar")))) return 406;
    for(int i=0;i<100 && size(auditPanel,"visibleRows")!=1;++i) wait(15);
    if(row82(0).property("file").toString()!="fabric-art.jar.disabled" ||
       auditPanel->property("selectedKey").toString()!="fabric-art.jar.disabled" ||
       row82(0).property("enabled").toBool()) return 407;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(90);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-mod-selection-"+QString::number(theme)+".png"))) return 408;
    }
    auditPanel->setProperty("selectedKey",QString{});
    if(!QMetaObject::invokeMethod(auditPanel,"toggle",Q_ARG(QString,QStringLiteral("fabric-art.jar.disabled")))) return 409;
    for(int i=0;i<100 && size(auditPanel,"visibleRows")!=1;++i) wait(15);
    if(row82(0).property("file").toString()!="fabric-art.jar" ||
       auditPanel->property("selectedKey").toString()!="fabric-art.jar" ||
       !row82(0).property("enabled").toBool()) return 410;
    std::fprintf(stderr,"Content ordering: matching WPF punctuation/case order, selected file remains after refresh and sort, excluded selection clears, metadata-only query and selection survive rename.\n");
    std::fprintf(stderr,"Content tab controls: WPF metadata dates, newest-first option, shared top actions, click refresh to discover an external local file, and filter by exact archive name.\n");
    std::fprintf(stderr,"Installed thumbnails: Fabric metadata, Forge logo, disabled JAR, resource ZIP, shader ZIP and world PNG; bounded broken PNG and invalid path fallback; five themes across four tabs.\n");
    std::fprintf(stderr,"Mod report export: five themes, anonymous filenames by default, explicit include, exact local save, no overwrite, stale and cross-instance guards, offscreen clipboard.\n");
    std::fprintf(stderr,"Quilt dependencies: native metadata and Fabric fallback, client filtering, disabled alias and navigation, skip complex conditions without false claims, five themes.\n");
    std::fprintf(stderr,"Forge/NeoForge dependencies: owned tables, quoted keys, default required, client/server scope, built-ins and optional excluded, invalid tables, and five themes per loader.\n");
    std::fprintf(stderr,"Fabric dependencies: only required client IDs, aliases, server-only and disabled exclusions, nested caveat, grouped consumers and rerun after activation, five themes.\n");
    std::fprintf(stderr,"Mod audit: matching internal IDs with different names, disabled JARs excluded, unreadable descriptor counted, rerun and cancellation, source intact, five themes.\n");
    std::fprintf(stderr,"Readiness report: preview, relative paths and no user data, exact UTF-8 output, overwrite refusal, clipboard offscreen, five themes.\n");
    std::fprintf(stderr,"Game file undo: confirmation, current and backup tamper refusal, exact return and preservation of valid file, no repeat, reopen, five themes.\n");
    std::fprintf(stderr,"Damaged file repair: explicit confirmation, wrong content refused, client/library atomic replacement and byte-exact SHA-256 rescue, five themes.\n");
    std::fprintf(stderr,"Folder repair: partial match, correct file counts, bad and unrelated files refused, own folder not used, source intact, cancellation and five themes.\n");
    std::fprintf(stderr,"Dependency repair: ordinary, native and loader libraries, asset object, invalid local index refusal, unlisted file refusal, preserved sources, and five themes.\n");
    std::fprintf(stderr,"Missing game files: trusted content hash only, wrong copy refused, cancellation, JAR and index restored, source and occupied target preserved, five themes.\n");
    std::fprintf(stderr,"Vanilla readiness: local integrity, system-selected libraries and native archives, unsupported selectors skipped, relative issue paths, cancellation and five themes. \n");
    std::fprintf(stderr,"Options rollback: explicit confirm/cancel, changed backup/current refusal, exact restore and rescue, missing target recovery, and five themes.\n");
    std::fprintf(stderr,"Advanced options: existing-only keys, raw whitespace and colons, BOM and CR endings, last duplicate only, prior copy, stale conflict, undo draft, restart, and five themes.\n");
    std::fprintf(stderr,"Iris and OptiFine: actual configuration selection, Java property escaping, disabled state, internal pack, unknown/missing choices, concurrency, restart and five themes.\n");
    std::fprintf(stderr,"Active resource packs: select, priority, disable, preserve built-in/mod/missing IDs, stale folders, malformed state, reload and five themes.\n");
    std::fprintf(stderr,"Minecraft options: UI save, BOM/mixed newlines and untouched entries preserved, validation, instance isolation, stale revision, read-only running UI, reopen and five themes.\n");
    std::fprintf(stderr,"Resource packs and worlds: folder/ZIP formats, gzip NBT root version, duplicate or truncated rejection, rapid switching, and five themes.\n");
    std::fprintf(stderr,"Forge/NeoForge mod metadata: TOML, escaped string and comment, scoped tables and multiline text, folded JAR manifest, unresolved version, corrupt fallback, search, and loader priority.\n");
    std::fprintf(stderr,"World ZIP: root/wrapped, deflated/stored, cancel, bad CRC, ambiguous archive and duplicate verified.\n");
    std::fprintf(stderr,"Folder import: three content types, source retained, scope, duplicate, depth and staging verified.\n");
    std::fprintf(stderr,"World archive: cancel, restart, duplicate, restore and bytes verified.\n");
    std::fprintf(stderr,"Local import: bytes verified, duplicates and damaged ZIP rejected, no temporary files left.\n");
    std::fprintf(stderr,"Real content: four tabs, five themes, file refresh, one mod off/on across a reload, duplicate refusal.\n");
    std::fprintf(stderr,"Four content tabs, search by file, date/state sort, preview lock, catalogue compatibility and duplicates, confirm/cancel, archive and per-instance isolation.\n");
    return 0;
}
