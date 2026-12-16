#pragma once
#include "library.h"
#include <QCoreApplication>
#include <QEventLoop>
#include <QQuickWindow>
#include <QTimer>
#include <QTemporaryDir>
#include <QJSValue>
#include <QFile>
#include <QBuffer>
#include "worldzip.h"
#include "packrestore.h"
#include "packhistory.h"
#include <QFileInfo>
#include <QJsonDocument>
#include <QImage>
#include <QDir>
#include <QSemaphore>
#include <QScopeGuard>
#include <QThreadPool>
#include <QtConcurrentRun>
#include <cstdio>

inline int checkPackActions(QQuickWindow *window, Library &lib) {
    auto *actions = window->findChild<QObject *>("packActions");
    auto *page = window->findChild<QObject *>("libraryPage");
    auto *menu = window->findChild<QObject *>("clientPackMenu");
    auto *more = window->findChild<QObject *>("libraryPackMore");
    auto *restore = window->findChild<QObject *>("libraryRestorePack");
    auto *submit = window->findChild<QObject *>("packActionsSubmit");
    auto *result = window->findChild<QObject *>("packSnapshotResult");
    const auto call = [](QObject *o,const char *name) { return o && QMetaObject::invokeMethod(o,name); };
    const auto visible = [](QObject *o) { return o && o->property("visible").toBool(); };
    const auto wait = [](int ms) { QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit); loop.exec(); };
    if (!actions || !page || !menu || !more || !restore || !submit || !result) return 130;
    const auto vanilla = QStringLiteral("1585d14c-6351-4f13-a919-5abe61a9ee87");
    const auto fabric = QStringLiteral("267aa26e-0057-43cb-bce1-56e7bc6c429b");
    const auto forge = QStringLiteral("471cfec6-dafd-46f8-b1e6-36920b836cf8");
    const auto open = [&](const char *kind,const QString &id) {
        return QMetaObject::invokeMethod(window,"openPackAction",Q_ARG(QString,QString::fromUtf8(kind)),Q_ARG(QString,id));
    };
    const auto mode = [&] { return actions->property("mode").toString(); };
    page->setProperty("selectedKey",vanilla);
    wait(90);
    if (!call(more,"clicked") || !visible(menu) || !call(menu,"close")) return 131;
    if (!call(restore,"clicked") || !visible(actions) || mode()!="restore" || !visible(submit) ||
        !result->property("text").toString().contains(QStringLiteral("без ошибки"))) return 132;
    actions->setProperty("snapshotIndex",1);
    if (!result->property("text").toString().contains(QStringLiteral("кодом 1"))) return 133;
    actions->setProperty("snapshotIndex",2);
    if (!result->property("text").toString().contains(QStringLiteral("нет данных"))) return 134;
    actions->setProperty("fixtureRunning",true);
    if (visible(submit) || !call(actions,"submit") || mode()!="restore") return 135;
    actions->setProperty("fixtureRunning",false);
    if (!call(submit,"clicked") || mode()!="restored" || !call(submit,"clicked") || visible(actions) || lib.total()!=3) return 136;
    if (!open("restore",fabric) || visible(submit) ||
        !result->property("text").toString().contains(QStringLiteral("Копий пока нет"))) return 137;
    call(actions,"close");
    if (!open("cover",vanilla)) return 138;
    auto *picker = window->findChild<QObject *>("clientCoverDialog");
    if (!visible(picker)) return 139;
    const auto originalCover = lib.previewPack(vanilla).value("cover");
    picker->setProperty("selected",0);
    if (!call(picker,"close") || lib.previewPack(vanilla).value("cover")!=originalCover ||
        !open("cover",vanilla) || !picker->setProperty("selected",0) || !call(picker,"applyChoice") ||
        lib.previewPack(vanilla).value("cover").toString()!="mountains") return 140;
    if (!open("clone",vanilla)) return 141;
    actions->setProperty("copyName",QStringLiteral("Vanilla 1.21.1"));
    if (!call(submit,"clicked") || !visible(actions) || actions->property("status").toString().isEmpty() || lib.total()!=3) return 142;
    actions->setProperty("copyName",QStringLiteral("Vanilla preview copy"));
    if (!call(submit,"clicked") || visible(actions) || lib.total()!=4) return 143;
    const auto copy = page->property("selectedKey").toString();
    if (copy==vanilla || lib.previewPack(copy).value("name").toString()!="Vanilla preview copy" ||
        lib.previewPack(copy).value("cover").toString()!="mountains" || lib.previewPack(copy).value("played").toLongLong()) return 144;
    if (!open("compare",vanilla) || !call(submit,"clicked") || mode()!="report") return 145;
    actions->setProperty("diffFilter",1);
    wait(50);
    if (!visible(actions) || actions->property("visibleDifferences").value<QJSValue>().property("length").toInt()!=2 ||
        !call(submit,"clicked") || visible(actions)) return 146;
    if (!open("remove",copy) || !call(actions,"close") || lib.previewPack(copy).isEmpty()) return 147;
    if (!open("remove",copy) || visible(submit) || !call(actions,"submit") || lib.previewPack(copy).isEmpty() ||
        lib.total()!=4 || lib.previewPack(vanilla).isEmpty() || !call(actions,"close")) return 148;
    if (!lib.preparePreview(forge) || !open("remove",forge) || visible(actions) || lib.removePreview(forge)) return 149;
    page->setProperty("filter",1);
    if (!open("restore",vanilla) || !visible(actions)) return 150;
    call(actions,"close");
    QTemporaryDir directory;
    if(!directory.isValid() || !lib.setOwnedPath(directory.filePath("pack-catalog.json"))) return 151;
    page->setProperty("filter",0);
    const auto destroy=lib.addPreviewPack("Disposable confirmation","1.21.1","Fabric","0.16","",false);
    const auto destroyRoot=lib.ensurePackFolder(destroy);
    QFile world(QDir(destroyRoot).filePath("game/saves/test/level.dat"));
    if(destroy.isEmpty() || destroyRoot.isEmpty() || !QDir().mkpath(QFileInfo(world).absolutePath()) ||
       !world.open(QIODevice::WriteOnly|QIODevice::NewOnly) || world.write("dummy")!=5) return 148;
    world.close();
    if(!open("remove",destroy) || !visible(submit) || !world.exists() || !call(actions,"close") ||
       !world.exists() || lib.previewPack(destroy).isEmpty()) {
        std::fputs("Delete cancellation removed files or the catalogue row.\n",stderr);
        return 148;
    }
    if(!open("remove",destroy) || !visible(submit) || !call(submit,"clicked") || !lib.packRemovalBusy()) {
        std::fprintf(stderr,"Delete did not start: %s\n",qPrintable(lib.jobNotice()));
        return 148;
    }
    for(int i=0;i<200 && (lib.packRemovalBusy() || visible(actions));++i) wait(15);
    if(lib.packRemovalBusy() || visible(actions) || QFileInfo::exists(destroyRoot) ||
       !lib.previewPack(destroy).isEmpty() ||
       !QDir(QFileInfo(destroyRoot).absolutePath()).entryList({".wither-delete-*"},QDir::Dirs|QDir::Hidden).isEmpty()) {
        std::fprintf(stderr,"Delete did not complete and remove staging: %s\n",qPrintable(lib.jobNotice()));
        return 148;
    }
    {
        Library afterRemoval;
        if(!afterRemoval.setOwnedPath(directory.filePath("pack-catalog.json")) ||
           !afterRemoval.previewPack(destroy).isEmpty()) {
            std::fputs("Deleted pack reappeared after reopening its owned catalogue.\n",stderr);
            return 148;
        }
    }
    const auto real=lib.addPreviewPack("Local first","1.21.1","Fabric","0.16","",false);
    auto *dialog=window->findChild<QObject *>("packDialog");
    if(real.isEmpty() || !dialog || !QMetaObject::invokeMethod(page,"packSettings",Q_ARG(QString,QStringLiteral("Local first")),
         Q_ARG(QString,QStringLiteral("1.21.1")),Q_ARG(QString,QStringLiteral("Fabric")),Q_ARG(int,4096),Q_ARG(QString,real))) return 152;
    wait(60);
    auto *save=dialog->findChild<QObject *>("savePackSettingsButton");
    if(!save || save->property("enabled").toBool() || !dialog->setProperty("draftName",QStringLiteral("Local edited")) ||
       !dialog->setProperty("memoryEntry",QStringLiteral("6,5")) || !save->property("enabled").toBool() ||
       !call(save,"clicked") || dialog->property("visible").toBool()) return 153;
    if(!open("cover",real) || !picker->setProperty("selected",0) || !call(picker,"applyChoice") ||
       !open("clone",real) || !actions->setProperty("copyName",QStringLiteral("Local copy")) || !call(submit,"clicked")) return 154;
    for(int i=0;i<100 && lib.cloneBusy();++i) wait(15);
    if(lib.cloneBusy() || visible(actions)) { std::fprintf(stderr,"Clone: %s\n",qPrintable(lib.jobNotice())); return 154; }
    Library reopened;
    if(!reopened.setOwnedPath(directory.filePath("pack-catalog.json")) || reopened.total()!=2 ||
       reopened.previewPack(real).value("name").toString()!="Local edited" ||
       reopened.previewPack(real).value("memory").toInt()!=6656 ||
       reopened.previewPack(real).value("cover").toString()!="mountains") return 155;
    const auto cloneId=page->property("selectedKey").toString();
    if(cloneId==real || reopened.previewPack(cloneId).value("name").toString()!="Local copy" ||
       reopened.previewPack(cloneId).value("memory").toInt()!=6656) return 156;
    const auto evidence=qEnvironmentVariable("WITHERCC_SHARE_EVIDENCE");
    const auto sample=lib.addPreviewPack("Vanilla 1.21.1","1.21.1","Vanilla","","",false);
    auto *share=window->findChild<QObject *>("clientSharePack");
    auto *manifestButton=window->findChild<QObject *>("WitherShareSaveManifest");
    if(sample.isEmpty() || !share || !manifestButton) return 157;
    const auto chosen=[&](const QUrl &file,bool expect) {
        bool ok=false;
        return QMetaObject::invokeMethod(actions,"saveChosenManifest",Q_RETURN_ARG(bool,ok),Q_ARG(QUrl,file)) && ok==expect;
    };
    const auto plain=directory.filePath("export.with");
    const auto plainUrl=QUrl::fromLocalFile(plain);
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        page->setProperty("selectedKey",sample);
        if(!call(share,"triggered") || mode()!="share" || !visible(actions)) return 158;
        wait(80);
        if(!manifestButton->property("enabled").toBool() ||
           (!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-share-theme-"+QString::number(theme)+".png")))) return 159;
        if(!call(actions,"close") || !chosen(plainUrl,false) || QFileInfo::exists(plain)) return 160;
    }
    const auto read=[](const QString &path) {
        QFile f(path); return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
    };
    if(!open("share",sample) || !chosen(plainUrl,true) || visible(actions)) {
        std::fprintf(stderr,"Export failed: %s\n",qPrintable(lib.jobNotice())); return 161;
    }
    const auto plainBytes=read(plain);
    const auto raw=QJsonDocument::fromJson(plainBytes).object();
    if(raw.size()!=6 || raw.value("Format").toInt()!=1 || !raw.value("Source").isNull() ||
       !raw.value("LoaderVersion").isNull() || raw.value("Name").toString()!="Vanilla 1.21.1") return 162;
    if(!open("share",real) || !chosen(plainUrl,false) || !visible(actions) ||
       read(plain)!=plainBytes || !chosen(QUrl::fromLocalFile(directory.filePath("test.json")),false) ||
       !chosen(QUrl::fromLocalFile(directory.filePath("test:stream.with")),false) ||
       !chosen(QUrl::fromLocalFile(directory.filePath("missing/test.with")),false) ||
       !chosen(QUrl("https://example.invalid/test.with"),false) || !call(actions,"close")) return 163;
    const QByteArray hash(128,'a');
    const auto inboundPath=directory.filePath("inbound.with");
    QFile inboundFile(inboundPath);
    const auto serialized=QByteArray(R"({"Format":2,"Name":"Imported source","Minecraft":"1.21.1","Loader":"Fabric","LoaderVersion":"0.16.9","Source":{"Project":"Test123","Version":"Build42","Sha512":")")+hash+R"(","Extra":"do not export"}})";
    if(!inboundFile.open(QIODevice::WriteOnly) || inboundFile.write(serialized)!=serialized.size()) return 164;
    inboundFile.close();
    const auto inbound=QUrl::fromLocalFile(inboundPath);
    auto data=lib.inspectManifest(inbound);
    const auto sourceId=lib.importManifest(inbound,data.value("fingerprint").toString(),"Imported source");
    const auto outbound=directory.filePath("outbound.with");
    if(sourceId.isEmpty() || !open("share",sourceId) || !chosen(QUrl::fromLocalFile(outbound),true)) return 165;
    const auto v2=QJsonDocument::fromJson(read(outbound)).object();
    if(v2.size()!=6 || v2.value("Format").toInt()!=2 || v2.value("Source").toObject().size()!=3 ||
       v2.value("Source").toObject().value("Sha512").toString().toLatin1()!=hash || v2.value("LoaderVersion")!="0.16.9") return 166;
    QTemporaryDir otherDir;
    Library consumer;
    if(!otherDir.isValid() || !consumer.setOwnedPath(otherDir.filePath("catalog.json"))) return 167;
    for(const auto &input:{plain,outbound}) {
        const auto url=QUrl::fromLocalFile(input);
        data=consumer.inspectManifest(url);
        if(data.isEmpty() || consumer.importManifest(url,data.value("fingerprint").toString(),data.value("name").toString()).isEmpty()) return 168;
    }
    if(!evidence.isEmpty()) {
        if(!QFile::copy(plain,QDir(evidence).filePath("qt-vanilla.with")) ||
           !QFile::copy(outbound,QDir(evidence).filePath("qt-source.with"))) return 169;
    }
    const auto instance=lib.ensurePackFolder(sample);
    if(instance.isEmpty()) return 171;
    const auto game=QDir(instance).filePath("game");
    const auto put=[&](const QString &part,const QByteArray &bytes) {
        const auto path=QDir(game).filePath(part);
        QFile f(path);
        return QDir().mkpath(QFileInfo(path).absolutePath()) && f.open(QIODevice::WriteOnly) && f.write(bytes)==bytes.size();
    };
    if(!QDir().mkpath(QDir(game).filePath("resourcepacks/empty-fixture")) || !put("mods/sample.jar",QByteArray("\x00\x01marker",8)) || !put(QStringLiteral("config/настройки.toml"),"enabled = true\n") ||
       !put("config/empty.txt",{}) || !put("saves/fixture/level.dat","ignored") ||
       !put("config/tokens.json","ignored") || !put("config/api.key","ignored") ||
       !put("screenshots/fixture.png","ignored") || !put("mods/.index/sample.toml","ignored")) return 172;
    const auto zip=directory.filePath("share.zip"), cancelled=directory.filePath("cancelled.zip");
    auto *zipButton=window->findChild<QObject *>("WitherShareSaveZip");
    auto *cancelZip=window->findChild<QObject *>("packShareCancel");
    if(!zipButton || !cancelZip || !open("share",sample) || !zipButton->property("enabled").toBool()) return 173;
    const auto acceptZip=[&](const QString &path,bool expect) {
        bool ok=false;
        return QMetaObject::invokeMethod(actions,"saveChosenZip",Q_RETURN_ARG(bool,ok),
                   Q_ARG(QUrl,QUrl::fromLocalFile(path))) && ok==expect;
    };
    bool done=false, zipOk=false;
    const auto conn=QObject::connect(&lib,&Library::packExportFinished,window,[&](const QString &id,bool ok,const QString &message){
        if(id==sample) {done=!message.isEmpty(); zipOk=ok;}
    });
    const auto disconnect=qScopeGuard([&]{QObject::disconnect(conn);});
    const auto finish=[&](bool want) {
        for(int i=0;i<80 && !done;++i) wait(25);
        return done && zipOk==want && !lib.packExportBusy();
    };
    auto *pool=QThreadPool::globalInstance();
    const int threads=pool->maxThreadCount();
    pool->setMaxThreadCount(1);
    QSemaphore entered,release;
    auto blocker=QtConcurrent::run([&]{entered.release();release.acquire();});
    entered.acquire();
    const auto queued=acceptZip(cancelled,true) && actions->property("savingZip").toBool() &&
        !zipButton->property("enabled").toBool() && !lib.cancelPackExport(real) &&
        call(cancelZip,"clicked") && lib.packExportStatus(sample).value("cancelling").toBool();
    release.release(); blocker.waitForFinished(); pool->setMaxThreadCount(threads);
    if(!queued || !finish(false) || QFileInfo::exists(cancelled)) return 174;
    done=false;
    if(!acceptZip(zip,true) || !finish(true) || !QFileInfo::exists(zip)) return 175;
    const auto first=read(zip);
    if(first.size()<200 || !first.startsWith("PK")) return 176;
    done=false;
    if(!acceptZip(zip,true) || !finish(false) || read(zip)!=first) return 177;
    done=false;
    const auto inside=QDir(game).filePath("should-not-exist.zip");
    if(!acceptZip(inside,true) || !finish(false) || QFileInfo::exists(inside) ||
       !QDir(directory.path()).entryList({".withercc-share-*"},QDir::Files|QDir::Hidden).isEmpty()) return 178;
    if(!evidence.isEmpty() && !QFile::copy(zip,QDir(evidence).filePath("qt-share.zip"))) return 179;
    const auto bad=lib.addPreviewPack("Missing loader build","1.21.1","Forge","","",false);
    const auto incomplete=directory.filePath("incomplete.zip");
    if(bad.isEmpty() || lib.exportPackZip(bad,QUrl::fromLocalFile(incomplete)) ||
       lib.packExportBusy() || QFileInfo::exists(incomplete)) return 180;
    std::fprintf(stderr,"Local ZIP action, queued cancellation, no overwrite and inside-instance denial passed.\n");
    const auto otherGame=QDir(lib.ensurePackFolder(real)).filePath("game");
    const auto putOther=[&](const QString &part,const QByteArray &bytes) {
        const auto path=QDir(otherGame).filePath(part);
        QFile f(path);
        return QDir().mkpath(QFileInfo(path).absolutePath()) && f.open(QIODevice::WriteOnly) && f.write(bytes)==bytes.size();
    };
    if(!putOther("mods/friend.jar","new") || !putOther(QStringLiteral("config/настройки.toml"),"enabled = fals\n") ||
       !putOther("config/empty.txt",{}) || !putOther("defaultconfigs/added.toml","new") ||
       !putOther("saves/fixture/level.dat","different") || !putOther("config/tokens.json","private")) return 201;
    auto *menuCompare=window->findChild<QObject *>("clientComparePacks");
    auto *target=window->findChild<QObject *>("packCompareTarget");
    auto *rows=window->findChild<QObject *>("ComparisonRows");
    auto choices=lib.previewPacksExcept(sample);
    const auto match=std::find_if(choices.cbegin(),choices.cend(),[&](const QVariant &p){return p.toMap().value("id")==real;});
    if(match==choices.cend() || !menuCompare || !target || !rows) return 202;
    const auto openLocal=[&] {
        page->setProperty("selectedKey",sample);
        return call(menuCompare,"triggered") && mode()=="compare" &&
            QMetaObject::invokeMethod(target,"activated",Q_ARG(int,int(match-choices.cbegin())));
    };
    QVariantMap diff;
    bool compared=false;
    const auto cmpConnection=QObject::connect(&lib,&Library::comparisonFinished,window,[&](const QString &id,const QVariantMap &result){
        if(id==sample || id==real) {diff=result;compared=true;}
    });
    const auto releaseCmp=qScopeGuard([&]{QObject::disconnect(cmpConnection);});
    const auto comparedOk=[&](bool ok) {
        for(int i=0;i<100 && !compared;++i) wait(30);
        return compared && !lib.comparisonBusy() && (diff.value("error").toString().isEmpty()==ok);
    };
    if(!openLocal()) return 203;
    pool->setMaxThreadCount(1);
    auto cmpBlocker=QtConcurrent::run([&]{entered.release();release.acquire();});
    entered.acquire();
    const auto stopped=call(submit,"clicked") && actions->property("comparing").toBool() &&
        !lib.cancelComparison(real) && !submit->property("enabled").toBool() &&
        call(cancelZip,"clicked") && lib.comparisonStatus(sample).value("cancelling").toBool();
    release.release(); cmpBlocker.waitForFinished(); pool->setMaxThreadCount(threads);
    if(!stopped || !comparedOk(false) || mode()!="compare" || !visible(actions)) return 204;
    compared=false;
    if(!call(submit,"clicked") || !comparedOk(true) || mode()!="report" ||
       diff.value("all").toInt()!=4 || diff.value("mods").toInt()!=2 || diff.value("configs").toInt()!=2) return 205;
    const auto text=[&]{return rows->property("text").toString();};
    if(!text().contains(QStringLiteral("−  mods/sample.jar")) || !text().contains("+  mods/friend.jar") ||
       !text().contains(QStringLiteral("≠  config/настройки.toml")) || !text().contains("+  defaultconfigs/added.toml") ||
       text().contains("tokens") || text().contains("level.dat") || text().contains("enabled")) return 206;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        actions->setProperty("diffFilter",0);
        wait(80);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-compare-theme-"+QString::number(theme)+".png"))) return 207;
    }
    actions->setProperty("diffFilter",1);
    if(text().contains("defaultconfigs") || !text().contains("friend.jar")) return 208;
    actions->setProperty("diffFilter",2);
    if(text().contains("mods/") || !text().contains("defaultconfigs")) return 209;
    if(!call(submit,"clicked") || !open("compare",real)) return 210;
    compared=false;
    bool accepted=false;
    if(!QMetaObject::invokeMethod(actions,"pickComparisonArchive",Q_RETURN_ARG(bool,accepted),Q_ARG(QUrl,QUrl::fromLocalFile(zip))) ||
       !accepted || !call(submit,"clicked") || !comparedOk(true) || mode()!="report" ||
       diff.value("all").toInt()!=4 || !text().contains("+  mods/sample.jar") ||
       !text().contains(QStringLiteral("−  mods/friend.jar")) || read(zip)!=first || !call(submit,"clicked")) return 211;
    compared=false;
    accepted=false;
    if(!open("compare",sample) ||
       !QMetaObject::invokeMethod(actions,"pickComparisonArchive",Q_RETURN_ARG(bool,accepted),Q_ARG(QUrl,QUrl::fromLocalFile(zip))) ||
       !accepted || !call(submit,"clicked") || !comparedOk(true) || diff.value("all").toInt()!=0 ||
       !text().contains(QStringLiteral("различий нет")) || !call(submit,"clicked")) return 212;
    const auto badZip=directory.filePath("malformed.zip");
    QFile malformed(badZip);
    if(!malformed.open(QIODevice::WriteOnly) || malformed.write(first.left(75))!=75) return 213;
    malformed.close();
    compared=false;
    if(!lib.comparePacks(sample,{},QUrl::fromLocalFile(badZip)) || !comparedOk(false) ||
       !QDir(directory.filePath("instances")).entryList({".withercc-import-*"},QDir::Dirs|QDir::Hidden).isEmpty()) return 213;
    std::fprintf(stderr,"Pack comparison: same-size changes, both directions, filters, empty results, cancel, malformed ZIP and no leaked private contents across all five themes.\n");
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        if(!open("clone",sample) || !visible(actions) ||
           actions->property("copyName").toString()!=QStringLiteral("Vanilla 1.21.1 (тестовая копия)") ||
           actions->property("copyWorlds").toBool()) return 214;
        wait(100);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-clone-theme-"+QString::number(theme)+".png"))) return 215;
        if(!call(actions,"close")) return 215;
    }
    const auto putClone=[&](const QString &root,const QString &part,const QByteArray &bytes) {
        const auto path=QDir(root).filePath(part);
        QFile f(path);
        return QDir().mkpath(QFileInfo(path).absolutePath()) && f.open(QIODevice::WriteOnly|QIODevice::Truncate) &&
            f.write(bytes)==bytes.size() && f.flush();
    };
    if(!putClone(otherGame,"mods/optional.jar.disabled","disabled") ||
       !putClone(otherGame,"options.txt","guiScale:2") ||
       !putClone(otherGame,"saves/fixture/session.lock","lock") ||
       !putClone(otherGame,"backups/example.zip","backup") ||
       !putClone(otherGame,"logs/latest.log","local log") ||
       !putClone(otherGame,"launcher_accounts.json","private")) return 216;
    const auto empty=QDir(otherGame).filePath("config/empty-dir");
    if(!QDir().mkpath(empty)) return 216;
    QString created, cloneMessage;
    bool cloningFinished=false;
    const auto subscription=QObject::connect(&lib,&Library::cloneFinished,window,[&](const QString &,const QString &newId,const QString &msg){
        cloningFinished=true; created=newId; cloneMessage=msg;
    });
    const auto disconnectClone=qScopeGuard([&]{QObject::disconnect(subscription);});
    const auto finishClone=[&](bool ok) {
        for(int i=0;i<180&&!cloningFinished;++i) wait(15);
        if(!cloningFinished || lib.cloneBusy() || created.isEmpty()==ok) {
            std::fprintf(stderr,"Clone outcome: %s\n",qPrintable(cloneMessage)); return false;
        }
        return true;
    };
    const auto startClone=[&](const QString &name,bool worlds) {
        cloningFinished=false; created.clear(); cloneMessage.clear();
        return open("clone",real) && actions->setProperty("copyName",name) &&
            actions->setProperty("copyWorlds",worlds) && call(submit,"clicked") && lib.cloneBusy();
    };
    auto *cancelCopy=actions->findChild<QObject *>("packShareCancel");
    auto *poolForClone=QThreadPool::globalInstance();
    const auto oldMax=poolForClone->maxThreadCount();
    QSemaphore inWorker, releaseWorker;
    poolForClone->setMaxThreadCount(1);
    auto cloneBlocker=QtConcurrent::run([&]{inWorker.release(); releaseWorker.acquire();});
    inWorker.acquire();
    const auto prior=lib.total();
    const bool cloneCancelled=startClone("Cancelled files",true) && !lib.cancelClone(sample) &&
        !lib.togglePackMod(real,"friend.jar") && call(cancelCopy,"clicked");
    releaseWorker.release(); cloneBlocker.waitForFinished(); poolForClone->setMaxThreadCount(oldMax);
    const auto cleanStages=[&]{return QDir(directory.filePath("instances")).entryList({".withercc-clone-*"},QDir::Dirs|QDir::Hidden).isEmpty();};
    if(!cloneCancelled || !finishClone(false) || !cloneMessage.contains(QStringLiteral("отменено")) ||
       lib.total()!=prior || !call(actions,"close")) return 217;
    wait(30);
    if(!cleanStages()) return 218;
    if(!startClone("Without save data",false) || !finishClone(true) || visible(actions) ||
       page->property("selectedKey").toString()!=created || lib.total()!=prior+1) return 219;
    const auto without=QDir(lib.ensurePackFolder(created)).filePath("game");
    if(read(QDir(without).filePath("mods/friend.jar"))!="new" || read(QDir(without).filePath("mods/optional.jar.disabled"))!="disabled" ||
       read(QDir(without).filePath("options.txt"))!="guiScale:2" ||
       !QFileInfo(QDir(without).filePath("config/empty-dir")).isDir() ||
       QFileInfo::exists(QDir(without).filePath("saves")) || QFileInfo::exists(QDir(without).filePath("backups")) ||
       QFileInfo::exists(QDir(without).filePath("logs")) || QFileInfo::exists(QDir(without).filePath("config/tokens.json")) ||
       QFileInfo::exists(QDir(without).filePath("launcher_accounts.json")) ||
       !putClone(without,"mods/friend.jar","changed clone") || read(QDir(otherGame).filePath("mods/friend.jar"))!="new") return 220;
    if(lib.clonePack(real,"WITHOUT SAVE DATA",true) || !startClone("With save data",true) ||
       !finishClone(true) || lib.total()!=prior+2) return 221;
    const auto with=QDir(lib.ensurePackFolder(created)).filePath("game");
    Library cloneReopen;
    if(read(QDir(with).filePath("saves/fixture/level.dat"))!="different" ||
       read(QDir(with).filePath("backups/example.zip"))!="backup" ||
       QFileInfo::exists(QDir(with).filePath("saves/fixture/session.lock")) ||
       !cloneReopen.setOwnedPath(directory.filePath("pack-catalog.json")) ||
       cloneReopen.previewPack(created).value("name").toString()!="With save data" ||
       cloneReopen.previewPack(created).value("played").toLongLong()!=0 ||
       cloneReopen.previewPack(created).value("prepared").toBool()) return 222;
    wait(30);
    if(!cleanStages()) return 223;
    const auto instanceDirs=[&]{return QDir(directory.filePath("instances")).entryList(QDir::Dirs|QDir::NoDotAndDotDot);};
    const auto beforeConflict=instanceDirs();
    const auto reservations=[&]{return QDir(directory.filePath(".withercc-instance-paths")).entryList(QDir::Files|QDir::Hidden|QDir::System);};
    const auto beforeReservations=reservations();
    QSemaphore inConflict, releaseConflict;
    poolForClone->setMaxThreadCount(1);
    auto conflictWorker=QtConcurrent::run([&]{inConflict.release(); releaseConflict.acquire();});
    inConflict.acquire();
    const bool conflictQueued=startClone("Conflicting clone",true);
    const auto concurrentRow=cloneReopen.addPreviewPack("Concurrent entry","1.21.1","Vanilla","","",false);
    const auto expectedDirs=instanceDirs(), expectedReservations=reservations();
    const auto concurrentDir=QFileInfo(cloneReopen.ensurePackFolder(concurrentRow)).fileName();
    releaseConflict.release(); conflictWorker.waitForFinished(); poolForClone->setMaxThreadCount(oldMax);
    if(!conflictQueued || concurrentRow.isEmpty() || !finishClone(false) || !call(actions,"close")) return 224;
    wait(30);
    auto priorDirs=expectedDirs, priorReservations=expectedReservations;
    if(concurrentDir.isEmpty() || priorDirs.removeAll(concurrentDir)!=1 || priorDirs!=beforeConflict ||
       priorReservations.removeAll(concurrentRow)!=1 || priorReservations!=beforeReservations ||
       instanceDirs()!=expectedDirs || reservations()!=expectedReservations || !cleanStages() || !lib.openLocalLibrary() ||
       lib.previewPack(concurrentRow).isEmpty()) {
        std::fprintf(stderr,"Clone conflict: independent row or owned path cleanup mismatch.\n"); return 225;
    }
    std::fprintf(stderr,"Pack clone: independent files, settings, optional worlds and backups, cancellation, duplicate protection, five themes and catalog reload passed.\n");
    if(!putClone(otherGame,"saves/fixture/region/r.test",QByteArray(512*1024,'z'))) return 226;
    auto *verifyBackup=actions->findChild<QObject *>("verifyBackupButton");
    bool backupDone=false,backupOk=false;
    const auto observeBackup=QObject::connect(&lib,&Library::backupFinished,window,[&](const QString &,bool ok,const QString &why){
        backupDone=true; backupOk=ok;
        if(!ok) std::fprintf(stderr,"Backup result: %s\n",qPrintable(why));
    });
    const auto dropBackup=qScopeGuard([&]{QObject::disconnect(observeBackup);});
    const auto finishBackup=[&](bool ok) {
        for(int i=0;i<200 && !backupDone;++i) wait(15);
        return backupDone && backupOk==ok && !lib.backupBusy();
    };
    if(!verifyBackup || !open("restore",real) || !visible(actions) || !submit->property("enabled").toBool() ||
       !lib.backupList(real).isEmpty()) return 227;
    QSemaphore inBackup, releaseBackup;
    poolForClone->setMaxThreadCount(1);
    auto backupBlocker=QtConcurrent::run([&]{inBackup.release(); releaseBackup.acquire();});
    inBackup.acquire();
    const bool backupStopped=call(submit,"clicked") && lib.backupBusy() && !lib.cancelBackup(sample) &&
        !lib.clonePack(real,"Should not clone",true) && call(cancelCopy,"clicked");
    releaseBackup.release(); backupBlocker.waitForFinished(); poolForClone->setMaxThreadCount(oldMax);
    if(!backupStopped || !finishBackup(false) || !lib.backupList(real).isEmpty()) return 228;
    backupDone=false;
    if(!call(submit,"clicked") || !finishBackup(true) || !visible(actions) ||
       !verifyBackup->property("enabled").toBool()) return 229;
    const auto saved=lib.backupList(real);
    if(saved.size()!=1) return 230;
    const auto point=saved.first().toMap().value("key").toString();
    const auto home=directory.filePath("instance-backups/"+real);
    const auto backupFile=QDir(home).filePath(point+"/backup.zip");
    if(QFileInfo(backupFile).size()>=16000 ||
       !QDir(home).entryList({".withercc-backup-*"},QDir::Dirs|QDir::Hidden).isEmpty()) return 231;
    {
        QFile f(backupFile);
        ContentTransfer meter;
        WorldZip::Layout archive;
        if(!f.open(QIODevice::ReadOnly) || !WorldZip::inspect(f,archive,meter,false)) return 232;
        const auto find=[&](const QString &name){
            return std::find_if(archive.entries.cbegin(),archive.entries.cend(),[&](const auto &entry){return entry.path==name;});
        };
        const auto region=find("instance/game/saves/fixture/region/r.test");
        const auto config=find("instance/game/options.txt");
        if(region==archive.entries.cend() || region->method!=8 || config==archive.entries.cend() ||
           find("instance/game/logs/latest.log")!=archive.entries.cend() ||
           find("instance/game/launcher_accounts.json")!=archive.entries.cend() ||
           find("instance/game/saves/fixture/session.lock")!=archive.entries.cend()) return 233;
        QBuffer bytes;
        qint64 written=0;
        if(!bytes.open(QIODevice::WriteOnly) || !WorldZip::extract(f,bytes,*region,meter,written) ||
           bytes.data()!=QByteArray(512*1024,'z')) return 234;
    }
    Library backupReload;
    if(!backupReload.setOwnedPath(directory.filePath("pack-catalog.json")) ||
       backupReload.backupList(real).size()!=1 || !backupReload.backupList(sample).isEmpty() ||
       read(QDir(otherGame).filePath("saves/fixture/level.dat"))!="different") return 235;
    backupDone=false;
    if(!call(verifyBackup,"clicked") || !finishBackup(true)) return 236;
    actions->setProperty("status",QString{});
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        wait(80);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-backup-theme-"+QString::number(theme)+".png"))) return 237;
    }
    auto *restoreZip=actions->findChild<QObject *>("restoreBackupButton");
    if(!restoreZip || !restoreZip->property("enabled").toBool() ||
       !putClone(otherGame,"saves/fixture/level.dat","changed after backup") ||
       !putClone(otherGame,"config/after-only.toml","new configuration") ||
       !call(restoreZip,"clicked") || actions->property("pendingRestoreKey").toString()!=point ||
       !call(cancelCopy,"clicked") || !actions->property("pendingRestoreKey").toString().isEmpty() ||
       lib.backupBusy() || read(QDir(otherGame).filePath("saves/fixture/level.dat"))!="changed after backup") return 240;
    QSemaphore inRestore, releaseRestore;
    poolForClone->setMaxThreadCount(1);
    auto restoreBlocker=QtConcurrent::run([&]{inRestore.release(); releaseRestore.acquire();});
    inRestore.acquire();
    backupDone=false;
    const bool restoreCancelled=call(restoreZip,"clicked") && call(submit,"clicked") && lib.backupBusy() && call(cancelCopy,"clicked");
    releaseRestore.release(); restoreBlocker.waitForFinished(); poolForClone->setMaxThreadCount(oldMax);
    if(!restoreCancelled || !finishBackup(false) ||
       read(QDir(otherGame).filePath("saves/fixture/level.dat"))!="changed after backup") return 241;
    backupDone=false;
    if(!call(restoreZip,"clicked") || !call(submit,"clicked") || !finishBackup(true) ||
       !lib.recoveryAvailable(real) || read(QDir(otherGame).filePath("saves/fixture/level.dat"))!="different" ||
       QFileInfo::exists(QDir(otherGame).filePath("config/after-only.toml")) ||
       read(QDir(otherGame).filePath("saves/fixture/region/r.test"))!=QByteArray(512*1024,'z')) return 242;
    const auto restoredInstance=lib.ensurePackFolder(real);
    const auto rescues=QDir(restoredInstance).entryList({"before-restore-*"},QDir::Dirs);
    if(rescues.size()!=1 || read(QDir(restoredInstance).filePath(rescues.first()+"/config/after-only.toml"))!="new configuration" ||
       read(QDir(restoredInstance).filePath(rescues.first()+"/saves/fixture/level.dat"))!="changed after backup" ||
       QFileInfo::exists(PackRestore::markerPath(restoredInstance))) return 243;

    // Model a stopped process after the original moved but before installation of the staged tree.
    const auto interrupted=QStringLiteral("f607a312-6b13-45da-8a1b-7cae783a5bfd");
    const auto interruption=PackRestore::rescueName(interrupted);
    if(!QDir(restoredInstance).rename("game",interruption) ||
       !putClone(restoredInstance,".withercc-restore.json",QJsonDocument(QJsonObject{{"Transaction",interrupted}}).toJson())) return 244;
    lib.scanPackContent(real,4);
    if(read(QDir(otherGame).filePath("saves/fixture/level.dat"))!="different" ||
       QFileInfo::exists(PackRestore::markerPath(restoredInstance))) return 246;
    actions->setProperty("status",QString{});
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        if(!call(restoreZip,"clicked")) return 247;
        wait(80);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-restore-theme-"+QString::number(theme)+".png"))) return 247;
        if(!call(cancelCopy,"clicked")) return 247;
    }
    if(!evidence.isEmpty() && !QFile::copy(backupFile,QDir(evidence).filePath("qt-restoredInstance-backup.zip"))) return 238;
    {
        QFile f(backupFile);
        if(!f.open(QIODevice::ReadWrite) || !f.seek(12) || f.write("X",1)!=1 || !f.flush()) return 238;
    }
    backupDone=false;
    if(!call(verifyBackup,"clicked") || !finishBackup(false) ||
       !actions->property("status").toString().contains(QStringLiteral("контрольная сумма"))) return 239;
    backupDone=false;
    if(!call(restoreZip,"clicked") || !call(submit,"clicked") || !finishBackup(false) ||
       QDir(restoredInstance).entryList({"before-restore-*"},QDir::Dirs)!=rescues ||
       read(QDir(otherGame).filePath("saves/fixture/level.dat"))!="different" ||
       !call(actions,"close")) return 248;
    std::fprintf(stderr,"Restore: scoped confirmation, cancellation, intact previous tree, interrupted swap recovery, and damaged ZIP rejection passed.\n");
    std::fprintf(stderr,"Local backup: compressed world byte-for-byte, private files omitted, cancel, reload, and same-length ZIP corruption caught.\n");
    if(!QMetaObject::invokeMethod(page,"packSettings",Q_ARG(QString,QStringLiteral("Local edited")),
         Q_ARG(QString,QStringLiteral("1.21.1")),Q_ARG(QString,QStringLiteral("Fabric")),Q_ARG(int,6656),Q_ARG(QString,real))) return 8;
    wait(60);
    auto *retention=dialog->findChild<QObject *>("WitherInstanceBackupRetention");
    save=dialog->findChild<QObject *>("savePackSettingsButton");
    if(!retention) retention=window->findChild<QObject *>("WitherInstanceBackupRetention");
    if(!retention || !save || retention->property("currentIndex").toInt()!=0) {
        std::fprintf(stderr,"Retention control: combo=%d save=%d visible=%d current=%d\n",bool(retention),bool(save),visible(dialog),
          retention?retention->property("currentIndex").toInt():-1);
        return 9;
    }
    if(!QMetaObject::invokeMethod(retention,"chooseRetention",Q_ARG(int,2))) return 17;
    wait(20);
    if(!save->property("enabled").toBool()) {
        std::fprintf(stderr,"Retention draft=%d memory=%d\n",dialog->property("draftBackupDays").toInt(),dialog->property("proposedMiB").toInt());
        return 18;
    }
    if(!call(save,"clicked") || lib.previewPack(real).value("backupDays").toInt()!=2 ||
       lib.previewPack(sample).value("backupDays").toInt()!=0) {
        std::fprintf(stderr,"Saving retention: %s\n",qPrintable(lib.jobNotice()));
        return 19;
    }
    Library dailyReopen;
    if(!dailyReopen.setOwnedPath(directory.filePath("pack-catalog.json")) ||
       dailyReopen.previewPack(real).value("backupDays").toInt()!=2) return 10;
    const auto now=QDateTime::currentDateTime();
    const auto timeOn=[&](int ago){return QDateTime(now.date().addDays(-ago),QTime(12,0));};
    const auto dayKey=[&](int ago){return QStringLiteral("daily-")+timeOn(ago).date().toString(Qt::ISODate);};
    const QJsonObject basic{{"Name","Local edited"}};
    ContentTransfer older, duplicate, yesterday;
    const auto past=PackBackup::captureDaily(directory.path(),real,basic,7,timeOn(4),older);
    const auto repeat=PackBackup::captureDaily(directory.path(),real,basic,7,timeOn(4),duplicate);
    const auto recent=PackBackup::captureDaily(directory.path(),real,basic,7,timeOn(1),yesterday);
    if(!past.taken || !past.error.isEmpty() || repeat.taken || !repeat.error.isEmpty() || !recent.taken ||
       !QFileInfo::exists(backupFile) || lib.backupList(real).size()!=3) return 11;
    backupDone=false;
    lib.runDailyBackups();
    if(!finishBackup(true) || lib.backupList(real).size()!=3 ||
       !QFileInfo::exists(QDir(home).filePath(dayKey(0)+"/backup.zip")) ||
       !QFileInfo::exists(QDir(home).filePath(dayKey(1)+"/backup.zip")) ||
       QFileInfo::exists(QDir(home).filePath(dayKey(2))) ||
       QFileInfo::exists(QDir(home).filePath(dayKey(4))) || !QFileInfo::exists(backupFile) ||
       QDir(restoredInstance).entryList({"before-restore-*"},QDir::Dirs)!=rescues ||
       !lib.backupList(sample).isEmpty()) return 12;
    ContentTransfer verifyDaily;
    if(!PackBackup::verify(directory.path(),real,dayKey(0),verifyDaily).isEmpty()) return 13;
    lib.runDailyBackups();
    if(lib.backupBusy() || !lib.savePackSettingsWithBackups(real,"Local edited",6656,0)) return 14;
    lib.runDailyBackups();
    if(lib.backupBusy() || lib.backupList(real).size()!=3) return 15;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        if(!QMetaObject::invokeMethod(page,"packSettings",Q_ARG(QString,QStringLiteral("Local edited")),
           Q_ARG(QString,QStringLiteral("1.21.1")),Q_ARG(QString,QStringLiteral("Fabric")),Q_ARG(int,6656),Q_ARG(QString,real))) return 16;
        wait(80);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-retention-theme-"+QString::number(theme)+".png"))) return 16;
        if(!call(dialog,"close")) return 16;
    }
    std::fprintf(stderr,"Daily backups: persisted per pack via UI, no duplicate date or backfill, expired auto pruned, manual and rescue preserved, disabled respected.\n");
    const auto history=lib.localPackHistory(real);
    const auto events=history.value("rows").toList();
    const auto countEvent=[&](const QString &key) {
        return std::count_if(events.cbegin(),events.cend(),[&](const QVariant &entry){
            return entry.toMap().value("key")==key;
        });
    };
    if(!history.value("available").toBool() || !countEvent("created") || !countEvent("settings") ||
       !countEvent("clone-source") || countEvent("backup-manual")!=1 || countEvent("backup-daily")!=1 ||
       countEvent("backup-restore")!=1 || countEvent("backup-verified")!=1 ||
       lib.localPackHistory("invalid").value("available").toBool()) return 24;
    auto *historyMenu=window->findChild<QObject *>("localPackHistory");
    page->setProperty("selectedKey",real);
    if(!call(historyMenu,"triggered") || mode()!="localHistory" || !visible(actions)) return 25;
    auto *historyFilter=actions->findChild<QObject *>("packHistoryFilter");
    const auto historySize=[&]{
        return actions->property("historyRows").value<QJSValue>().property("length").toInt();
    };
    if(!QMetaObject::invokeMethod(historyFilter,"selectHistoryFilter",Q_ARG(int,3)) || historySize()!=4 ||
       !QMetaObject::invokeMethod(historyFilter,"selectHistoryFilter",Q_ARG(int,2)) || historySize()!=0 ||
       !QMetaObject::invokeMethod(historyFilter,"selectHistoryFilter",Q_ARG(int,0)) || historySize()!=events.size()) return 26;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        wait(80);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-local-history-theme-"+QString::number(theme)+".png"))) return 27;
    }
    const auto newPack=lib.addPreviewPack("Unchanged history sample","1.21.1","Vanilla","","",false);
    if(newPack.isEmpty() || historySize()!=events.size() ||
       !lib.savePackSettings(real,"Local renamed for log",6656) || historySize()!=events.size()+1 ||
       !call(submit,"clicked") || visible(actions) ||
       !open("localHistory",newPack) || historySize()!=1 || !call(actions,"close")) return 28;
    Library historyReload;
    if(!historyReload.setOwnedPath(directory.filePath("pack-catalog.json")) ||
       historyReload.localPackHistory(real).value("rows").toList().size()!=events.size()+1) return 29;
    const auto journal=directory.filePath("pack-history/"+real+".json");
    const auto dataBytes=read(journal);
    if(dataBytes.contains("changed after backup") || dataBytes.contains("Local renamed") ||
       dataBytes.contains("tokens.json") || dataBytes.contains(".zip") || dataBytes.contains("C:/")) return 30;
    const auto corrupt=directory.filePath("pack-history/"+newPack+".json");
    if(!putClone(directory.path(),"pack-history/"+newPack+".json","incomplete-json") ||
       historyReload.localPackHistory(newPack).value("available").toBool() ||
       !lib.savePackSettings(newPack,"Settings still editable",4096) || read(corrupt)!="incomplete-json") return 31;
    const auto capped=QStringLiteral("f607a312-6b13-45da-8a1b-7cae783a5bfd");
    for(int i=0;i<122;++i) {
        if(!PackHistory::append(directory.path(),capped,i==0?"created":"settings",QDateTime::currentDateTimeUtc().addSecs(i))) return 32;
    }
    const auto capRows=PackHistory::display(directory.path(),capped).value("rows").toList();
    if(capRows.size()!=120 || capRows.last().toMap().value("key")!="settings") return 33;
    std::fprintf(stderr,"Local pack history: persisted and live, pack-scoped, filters, no cancelled entries, corrupt journal preserved, 120 row cap.\n");
    QFile external(directory.filePath("detached.json"));
    const auto index=QJsonDocument(QJsonArray{QJsonObject{{"Id",sample},{"Name","Vanilla 1.21.1"},
        {"Minecraft","1.21.1"},{"Loader","Vanilla"}}}).toJson();
    if(!external.open(QIODevice::WriteOnly) || external.write(index)!=index.size()) return 170;
    external.close();
    if(lib.exportManifest(vanilla,QUrl::fromLocalFile(directory.filePath("unknown.with"))) ||
       !lib.openFile(QUrl::fromLocalFile(external.fileName())) || !lib.readOnly() || lib.previewPack(sample).isEmpty() ||
       lib.exportManifest(sample,QUrl::fromLocalFile(directory.filePath("external.with"))) ||
       lib.clonePack(sample,"Detached clone",true) || lib.localPackHistory(sample).value("available").toBool() ||
       !QDir(directory.path()).entryList({".withercc-manifest-*"},QDir::Files|QDir::Hidden).isEmpty()) return 170;
    std::fprintf(stderr,"Manifest v1/v2, all five themes, cancel, no overwrite, private-field filtering and validated reimport passed.\n");
    std::fprintf(stderr,"Preview menus plus real local settings, cover and clone; reloaded catalog in a disposable directory.\n");
    return 0;
}
