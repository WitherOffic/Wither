#pragma once
#include "library.h"
#include "packloaderswitchchecks.h"
#include "creationversions.h"
#include "packsharezip.h"
#include "packshareimport.h"
#include "vanillaclientcontrol.h"
#include "packshareruntime.h"
#include "ownedpackcatalog.h"
#include <atomic>
#include <QSemaphore>
#include <QScopeGuard>
#include <QThreadPool>
#include <QtConcurrentRun>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QClipboard>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QKeyEvent>
#include <QMimeData>
QT_BEGIN_NAMESPACE
Q_GUI_EXPORT void qt_handleMouseEvent(QWindow *,const QPointF &,const QPointF &,
    Qt::MouseButtons,Qt::MouseButton,QEvent::Type,Qt::KeyboardModifiers,int);
QT_END_NAMESPACE
#include <QJSValue>
#include <QEventLoop>
#include <QElapsedTimer>
#include <QQuickWindow>
#include <QQuickItem>
#include <QTimer>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QImage>
#include <cstdio>

inline int checkPackPreview(QQuickWindow *window, Library &lib) {
    if(const int failure=PackLoaderSwitchChecks::run(window)) {
        std::fprintf(stderr,"loader-switch-gui failure=%d\n",failure);
        return failure;
    }
    std::puts("Loader-switch GUI: exact confirmed build persisted, old runtime blocked, data preserved.");
    auto *entry = window->findChild<QObject *>("packEntry");
    auto *footer = window->findChild<QObject *>("libraryInstallFooter");
    auto *submit = window->findChild<QObject *>("packEntrySubmit");
    const auto stage = [&] { return entry->property("stage").toString(); };
    const auto call = [](QObject *o,const char *name) { return o && QMetaObject::invokeMethod(o,name); };
    const auto click = [&](const char *name) { return call(window->findChild<QObject *>(name),"clicked"); };
    const auto wait = [](int ms) { QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit); loop.exec(); };
    if (!entry || !footer || !submit || !call(entry,"showEntry") || stage()!="source" ||
        !click("packEntryCreate") || stage()!="create" || submit->property("enabled").toBool()) return 110;
    if (!QMetaObject::invokeMethod(window->findChild<QObject *>("packEntryGame"),"activated",Q_ARG(int,2)) ||
        entry->property("loaderIndex").toInt() != 0 || entry->property("loaders").toStringList().contains("Fabric")) return 111;
    entry->setProperty("packName",QStringLiteral("Тестовая новая сборка"));
    entry->setProperty("autoPrepare",false);
    if (!submit->property("enabled").toBool() || !call(submit,"clicked") || lib.total()!=4 || lib.runningJobs()) return 112;
    auto *page = window->findChild<QObject *>("libraryPage");
    if (!page) return 113;
    const auto manual = page->property("selectedKey").toString();
    if (manual.isEmpty() || !lib.preparePreview(manual) || lib.preparePreview(manual) || lib.runningJobs()!=1) return 114;

    if (!call(entry,"showEntry") || !click("packEntryCurse") || stage()!="file" || !entry->property("curseOnly").toBool()) return 115;
    const auto archive = [&](QString file) {
        return QMetaObject::invokeMethod(entry,"pickArchive",Q_ARG(QUrl,QUrl::fromLocalFile(file)));
    };
    if (!archive("C:/WitherFixture/pack.mrpack") || !entry->property("archiveTitle").toString().isEmpty() ||
        !archive("C:/WitherFixture/Imported pack.ZIP") || entry->property("archiveTitle").toString()!="Imported pack" ||
        submit->property("enabled").toBool()) return 116;
    entry->setProperty("confirmed",true);
    if (!call(submit,"clicked") || lib.runningJobs()!=2) return 117;
    const auto imported = page->property("selectedKey").toString();
    if (!call(entry,"showEntry") || !click("packEntryLocal") || !archive("C:/WitherFixture/queued fixture.with") ||
        !call(entry,"goBack") || stage()!="source" || !click("packEntryModrinth") ||
        !click("packEntryCatalogue") || stage()!="catalogue") return 118;
    entry->setProperty("searchText",QStringLiteral("no-project"));
    const QVariant filteredValue=entry->property("filtered");
    if (!filteredValue.isValid() || !call(entry,"goBack")) return 119;
    entry->setProperty("linkText",QStringLiteral("http://modrinth.com/modpack/adrenaline"));
    if (!call(entry,"findLink") || stage()!="source" || entry->property("notice").toString().isEmpty()) return 120;
    entry->setProperty("linkText",QStringLiteral("https://modrinth.com/modpack/adrenaline"));
    if (!call(entry,"findLink") || stage()!="release" || submit->property("enabled").toBool()) return 121;
    entry->setProperty("confirmed",true);
    if (!call(submit,"clicked") || lib.runningJobs()!=3) return 122;
    const auto queued = lib.addPreviewPack("Queued", "1.21.1", "Fabric","0.16.14","",true);
    const auto removed = lib.addPreviewPack("Removed", "1.21.1", "Fabric","0.16.14","",true);
    if (queued.isEmpty() || removed.isEmpty() || lib.runningJobs()!=3 || lib.queuedJobs()!=2 ||
        !footer->property("text").toString().contains(QStringLiteral("в очереди 2"))) return 123;
    if (!lib.cancelPreview(removed) || lib.activePack(removed).size() || lib.queuedJobs()!=1) return 124;
    if (!lib.cancelPreview(imported) || lib.cancelPreview(imported)) return 125;
    lib.advancePreview();
    if (lib.cleaningJobs()!=1 || lib.activePack(imported).isEmpty()) return 126;
    lib.advancePreview();
    if (lib.cleaningJobs() || lib.activePack(imported).size() || lib.runningJobs()!=3 || lib.queuedJobs()) return 127;
    for (int i=0;i<8;i++) lib.advancePreview();
    if (lib.runningJobs() || lib.queuedJobs() || lib.cleaningJobs() || !lib.activePack(queued).value("prepared").toBool()) return 128;
    if (lib.total()!=6 || !lib.jobNotice().contains(QStringLiteral("Файлы не изменены"))) return 129;
    wait(60);
    QTemporaryDir tmp;
    if(!tmp.isValid() || !lib.setOwnedPath(tmp.filePath("catalog.json"))) return 130;
    const auto path=tmp.filePath("demo.with");
    QFile file(path);
    if(!file.open(QIODevice::WriteOnly) || file.write(R"({"Format":1,"Name":"QML Import","Minecraft":"1.21.1","Loader":"Fabric","LoaderVersion":"0.16.9"})")<=0) return 131;
    file.close();
    const auto evidence=qEnvironmentVariable("WITHERCC_MANIFEST_EVIDENCE");
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        if(!call(entry,"showEntry") || !click("packEntryLocal") || !archive(path) ||
            !submit->property("enabled").toBool()) return 132;
        wait(70);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("manifest-theme-"+QString::number(theme)+".png"))) return 135;
        if(!call(entry,"close") || lib.total()!=0) return 136;
    }
    const auto confirmImport=[&](int mib) {
        const auto before=lib.total();
        if(stage()!="file" || !submit->property("enabled").toBool() || !call(submit,"clicked") ||
           stage()!="memory" || lib.total()!=before || lib.sharedImportBusy() ||
           submit->property("text").toString()!=QStringLiteral("Подтвердить")) return false;
        auto *memory=window->findChild<QObject *>("packEntryMemoryCard");
        if(!memory || !memory->property("visible").toBool() ||
           !QMetaObject::invokeMethod(entry,"selectRam",Q_ARG(int,mib)) ||
           entry->property("selectedRamMiB").toInt()!=mib) return false;
        return call(submit,"clicked");
    };
    if(!call(entry,"showEntry") || !click("packEntryLocal") || !archive(path) ||
        !confirmImport(6144) || lib.total()!=1 || lib.runningJobs()) return 133;
    Library reopened;
    if(!reopened.setOwnedPath(tmp.filePath("catalog.json")) || reopened.total()!=1 ||
       reopened.data(reopened.index(0),Library::Name)!="QML Import" ||
       reopened.data(reopened.index(0),Library::LoaderVersion)!="0.16.9" ||
        reopened.data(reopened.index(0),Library::Memory).toInt()!=6144) return 134;
    {
        CreationVersions rawCatalogue(false,false);
        const auto previousCatalogue=entry->property("versionCatalog");
        const auto previousSize=window->size();
        const auto restore=qScopeGuard([&]{
            call(entry,"close");
            entry->setProperty("versionCatalog",previousCatalogue);
            window->resize(previousSize);
        });
        entry->setProperty("versionCatalog",QVariant::fromValue(static_cast<QObject *>(&rawCatalogue)));
        window->resize(800,580);
        if(!call(entry,"showEntry") || !click("packEntryLocal")) return 245;
        entry->setProperty("sharedZip",true);
        entry->setProperty("archiveTitle",QStringLiteral("Fixture without a manifest.zip"));
        entry->setProperty("archivePreview",QVariantMap{{"format","LocalZip"},{"fingerprint","fixture"},{"embedded",42}});
        const auto select=[&](const char *id,int index) {
            auto *choice=window->findChild<QObject *>(id);
            return choice && QMetaObject::invokeMethod(choice,"activated",Q_ARG(int,index));
        };
        wait(80);
        auto *warning=window->findChild<QObject *>("packEntryRawArchiveMetadataWarning");
        if(!warning || !warning->property("visible").toBool() || warning->property("text").toString().isEmpty()) return 246;
        if(submit->property("enabled").toBool() ||
           !select("packEntryRawLoader",3) || !select("packEntryRawGame",1) ||
           entry->property("rawGame").toString()!="1.12.2" || submit->property("enabled").toBool() ||
           !select("packEntryRawBuild",1) || entry->property("rawBuild").toString()!="14.23.5.2859" ||
           !submit->property("enabled").toBool()) return 246;
        wait(60);
        const auto scroll=entry->findChild<QObject *>("packEntryScroll");
        if(!scroll || scroll->property("contentHeight").toReal()>scroll->property("availableHeight").toReal()+2) {
            std::fprintf(stderr,"Raw ZIP form scrolls at normal size: content=%.1f available=%.1f\n",
                scroll?scroll->property("contentHeight").toReal():-1.,scroll?scroll->property("availableHeight").toReal():-1.);
            return 247;
        }
        if(!select("packEntryRawGame",0) || !entry->property("rawBuild").toString().isEmpty() ||
           submit->property("enabled").toBool() || !select("packEntryRawLoader",1) ||
           !entry->property("rawGame").toString().isEmpty() ||
           !entry->property("rawBuild").toString().isEmpty() || submit->property("enabled").toBool()) return 248;
        if(!call(entry,"close")) return 249;
        wait(120);
        if(!entry->property("rawLoader").toString().isEmpty() || rawCatalogue.busy()) return 249;
    }
    {
        auto *page=window->findChild<QObject *>("libraryPage");
        QVariantList urls;
        for(int i=0;i<40;++i) urls.append(QUrl::fromLocalFile(path));
        urls.append(QUrl::fromLocalFile(tmp.filePath("unsupported.rar")));
        bool accepted=false;
        if(!page || !QMetaObject::invokeMethod(page,"canDropPacks",Q_RETURN_ARG(bool,accepted),
                                             Q_ARG(QVariant,QVariant(urls))) || !accepted) return 250;
    }
    const auto sample=lib.addPreviewPack("ZIP sample","1.21.1","Vanilla","","",false);
    const auto instance=lib.ensurePackFolder(sample);
    const auto game=QDir(instance).filePath("game");
    if(sample.isEmpty() || instance.isEmpty() || !QDir().mkpath(QDir(game).filePath("config")) ||
       !QDir().mkpath(QDir(game).filePath("resourcepacks/empty"))) return 181;
    const QByteArray contents(16000,'x');
    if(!QDir(game).mkpath("libraries") || !QDir(game).mkpath("natives") || !QDir(game).mkpath("versions")) return 218;
    for(const auto &rel:QStringList{"libraries/windows.jar","natives/windows.dll","versions/windows.json"}) {
        QFile foreign(QDir(game).filePath(rel));
        if(!foreign.open(QIODevice::WriteOnly) || foreign.write("not portable")!=12) return 219;
    }
    QFile sampleFile(QDir(game).filePath(QStringLiteral("config/настройки.toml")));
    if(!sampleFile.open(QIODevice::WriteOnly) || sampleFile.write(contents)!=contents.size()) return 182;
    sampleFile.close();
    const auto zip=tmp.filePath("share.zip");
    ContentTransfer output;
    if(!PackShareZip::write(instance,QUrl::fromLocalFile(zip),{{"Format",3},{"Name","ZIP sample"},
        {"Minecraft","1.21.1"},{"Loader","Vanilla"},{"LoaderVersion",QJsonValue::Null},{"Source",QJsonValue::Null}},output).isEmpty()) return 183;
    const auto waitPreview=[&] {
        for(int i=0;i<180 && lib.archiveInspectBusy();++i) wait(15);
        return !lib.archiveInspectBusy();
    };
    const auto selectArchive=[&](const QString &file) {
        return call(entry,"showEntry") && click("packEntryLocal") && archive(file) &&
            entry->property("sharedZip").toBool() && waitPreview();
    };
    const auto begin=[&](const QString &file) {
        return selectArchive(file) && submit->property("enabled").toBool();
    };
    QString importedId, message;
    bool done=false;
    const auto conn=QObject::connect(&lib,&Library::sharedImportFinished,window,[&](const QString &id,const QString &note){
        importedId=id; message=note; done=true;
    });
    const auto disconnect=qScopeGuard([&]{QObject::disconnect(conn);});
    const auto finish=[&](bool success) {
        for(int i=0;i<100 && !done;++i) wait(30);
        return done && !lib.sharedImportBusy() && (success==!importedId.isEmpty()) && !message.isEmpty();
    };
    // Native Qt drop of recognized archives must keep the preview until an explicit click.
    const auto secondZip=tmp.filePath("second-share.zip");
    if(!QFile::copy(zip,secondZip)) return 251;
    window->setProperty("currentPage",QStringLiteral("library"));
    page->setProperty("edition",0);
    wait(170);
    const auto dropArchives=[&](const QList<QUrl> &files) {
        auto *area=window->findChild<QQuickItem *>("libraryArchiveDropArea");
        if(!area || !area->isVisible() || !area->isEnabled()) return false;
        QMimeData mime;
        mime.setUrls(files);
        const auto point=area->mapToScene(QPointF(area->width()/2,area->height()/2)).toPoint();
        QDragEnterEvent drag(point,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
        QCoreApplication::sendEvent(window,&drag);
        if(!drag.isAccepted()) return false;
        QDropEvent drop(point,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
        QCoreApplication::sendEvent(window,&drop);
        return drop.isAccepted();
    };
    const auto url=QUrl::fromLocalFile(zip);
    if(!dropArchives({url}) || !waitPreview()) return 251;
    wait(230);
    if(stage()!="file" || !submit->property("enabled").toBool() ||
       !entry->property("archivePreview").toMap().contains("fingerprint") ||
       lib.sharedImportBusy() || !lib.archiveImportRows().isEmpty() || lib.total()!=2 ||
       !call(entry,"submit") || lib.sharedImportBusy() || lib.total()!=2 ||
       !call(submit,"clicked") || stage()!="memory" || lib.sharedImportBusy()) return 252;
    if(!call(entry,"goBack") || stage()!="file") return 253;
    wait(180);
    if(stage()!="file" || !click("packEntryCancel")) return 253;
    wait(150);
    if(!dropArchives({url,QUrl::fromLocalFile(secondZip)}) || !waitPreview()) return 254;
    wait(170);
    if(stage()!="file" || !entry->property("visible").toBool() ||
       window->property("droppedArchiveQueue").value<QJSValue>().property("length").toInt()!=1) return 255;
    QKeyEvent escape(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
    QCoreApplication::sendEvent(window,&escape);
    wait(170);
    if(entry->property("visible").toBool() || lib.sharedImportBusy() || lib.total()!=2 ||
       !lib.archiveImportRows().isEmpty() || !window->property("droppedArchiveReportReady").toBool() ||
       window->property("droppedArchiveUnprocessed").toInt()!=2) return 256;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        if(!begin(zip)) return 184;
        wait(80);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-zip-import-theme-"+QString::number(theme)+".png"))) return 185;
        if(!call(entry,"close") || lib.total()!=2) return 186;
    }
    const auto instances=QDir(tmp.filePath("instances"));
    const auto entryDirs=[&]{return instances.entryList(QDir::Dirs|QDir::NoDotAndDotDot|QDir::Hidden);};
    const auto initial=entryDirs();
    const auto changedZip=tmp.filePath("changed-after-preview.zip");
    if(!QFile::copy(zip,changedZip) || !begin(changedZip)) return 61;
    entry->setProperty("packName",QStringLiteral("Must not use old preview"));
    const auto priorTime=QFileInfo(changedZip).lastModified();
    const auto priorSize=QFileInfo(changedZip).size();
    {
        QFile alter(changedZip);
        if(!alter.open(QIODevice::ReadWrite) || !alter.seek(12) || alter.write("X",1)!=1 ||
           !alter.flush() || !alter.setFileTime(priorTime,QFileDevice::FileModificationTime)) return 62;
    }
    done=false;
    if(QFileInfo(changedZip).size()!=priorSize || !confirmImport(4096) || !finish(false) ||
       !message.contains(QStringLiteral("после предпросмотра")) || entryDirs()!=initial || lib.total()!=2 ||
       !call(entry,"close")) return 63;

    done=false;
    if(!begin(zip)) return 187;
    auto *pool=QThreadPool::globalInstance();
    const auto threads=pool->maxThreadCount(); pool->setMaxThreadCount(1);
    QSemaphore entered,release;
    auto blocker=QtConcurrent::run([&]{entered.release();release.acquire();});
    entered.acquire();
    // An accepted archive leaves the picker and receives a background library card.
    // Block the worker so the UI cancellation cannot lose a race to successful import.
    window->setProperty("currentPage",QStringLiteral("library"));
    page->setProperty("edition",0);
    const bool submitted=confirmImport(4096);
    const auto findVisible=[](auto &&self,QQuickItem *parent,const QString &name)->QQuickItem * {
        if(!parent || !parent->isVisible()) return nullptr;
        if(parent->objectName()==name) return parent;
        for(auto *child:parent->childItems()) if(auto *match=self(self,child,name)) return match;
        return nullptr;
    };
    QQuickItem *cancel=nullptr;
    auto *pageItem=qobject_cast<QQuickItem *>(page);
    for(int i=0;i<60 && submitted;++i) {
        const auto card=findVisible(findVisible,pageItem,QStringLiteral("libraryBackgroundArchive"));
        cancel=findVisible(findVisible,card,QStringLiteral("libraryCancelInstall"));
        if(cancel && cancel->isEnabled() && !entry->property("visible").toBool()) break;
        cancel=nullptr;
        wait(15);
    }
    const auto rows=lib.archiveImportRows();
    const auto key=rows.size()==1?rows.first().toMap().value("key").toString():QString{};
    const bool beforeCancel=submitted && !entry->property("visible").toBool() &&
        page->property("backgroundArchiveActive").toBool() && lib.sharedImportBusy() && !key.isEmpty();
    const auto zipQueued=beforeCancel && cancel && call(cancel,"clicked") &&
        lib.sharedImportStatus().value("cancelling").toBool();
    release.release(); blocker.waitForFinished(); pool->setMaxThreadCount(threads);
    if(!zipQueued || !finish(false) || !lib.archiveImportRows().isEmpty() ||
       lib.total()!=2 || entryDirs()!=initial || entry->property("visible").toBool()) {
        std::fprintf(stderr,"ZIP background lifecycle failed: submitted=%d beforeCancel=%d cardCancel=%d completed=%d busy=%d\n",
                     int(submitted),int(beforeCancel),int(zipQueued),int(done),int(lib.sharedImportBusy()));
        return 188;
    }
    done=false;
    if(!begin(zip) || done || lib.sharedImportBusy() || !entry->property("visible").toBool() ||
       lib.total()!=2 || entryDirs()!=initial) return 189;
    entry->setProperty("packName",QStringLiteral("Restored ZIP"));
    if(!confirmImport(8192) || !finish(true) || entry->property("visible").toBool() || lib.total()!=3) return 190;
    const auto id=importedId;
    const auto copied=QDir(lib.ensurePackFolder(id)).filePath(QStringLiteral("game/config/настройки.toml"));
    QFile delivered(copied);
    if(!delivered.open(QIODevice::ReadOnly) || delivered.readAll()!=contents ||
       !QFileInfo(QDir(lib.ensurePackFolder(id)).filePath("game/resourcepacks/empty")).isDir()) return 191;
    const auto corrupted=tmp.filePath("truncated.zip");
    QFile truncated(corrupted);
    QFile good(zip);
    if(!good.open(QIODevice::ReadOnly) || !truncated.open(QIODevice::WriteOnly) || truncated.write(good.read(70))!=70) return 192;
    truncated.close();
    const auto after=entryDirs();
    done=false;
    if(!selectArchive(corrupted) || submit->property("enabled").toBool() || entry->property("notice").toString().isEmpty() ||
       lib.sharedImportBusy() || lib.total()!=3 || entryDirs()!=after ||
       !call(entry,"close")) return 193;
    Library reloaded;
    if(!reloaded.setOwnedPath(tmp.filePath("catalog.json")) ||
       reloaded.previewPack(id).value("name").toString()!="Restored ZIP" ||
       reloaded.previewPack(id).value("prepared").toBool() || reloaded.previewPack(id).value("archiveFormat")!="Wither" ||
        reloaded.previewPack(id).value("memory").toInt()!=8192) return 194;
    const auto personalGame=QDir(reloaded.ensurePackFolder(id)).filePath("game");
    const auto portableOnly=[](const QString &game){
        return QDir(game).exists("config") && !QFileInfo::exists(QDir(game).filePath("libraries")) &&
               !QFileInfo::exists(QDir(game).filePath("versions")) && !QFileInfo::exists(QDir(game).filePath("natives"));
    };
    VanillaClientControl zipClient(reloaded,tmp.path());
    if(!portableOnly(personalGame) || !zipClient.canPrepare(id) || zipClient.preparedFiles(id)) return 220;
    // Same prepared form consumed after the friend relay verifies/downloads a ZIP.
    const auto recipient=tmp.filePath("recipient");
    if(!QDir().mkpath(recipient)) return 221;
    Library friendLib;
    if(!friendLib.setOwnedPath(QDir(recipient).filePath("catalog.json"))) return 222;
    VanillaClientControl friendClient(friendLib,recipient);
    const QStringList loaders{"Vanilla","Fabric","Quilt","Forge","NeoForge"};
    const QStringList builds{"","0.16.14","0.27.1","47.4.13","21.1.209"};
    for(qsizetype index=0;index<loaders.size();++index) {
        const auto loader=loaders[index], build=builds[index];
        const auto friendZip=tmp.filePath("friend-"+loader+".zip");
        ContentTransfer deliver;
        if(!PackShareZip::write(instance,QUrl::fromLocalFile(friendZip),{{"Format",3},{"Name","Friend "+loader},
           {"Minecraft",loader=="Forge"?"1.20.1":"1.21.1"},{"Loader",loader},{"LoaderVersion",build.isEmpty()?QJsonValue(QJsonValue::Null):QJsonValue(build)},
           {"Source",QJsonValue::Null}},deliver).isEmpty()) return 223;
        ContentTransfer receive;
        const auto staged=PackShareImport::read(recipient,friendZip,{}, {},receive);
        const auto received=friendLib.commitFriendPack(recipient,staged,"Friend "+loader,2048);
        const auto info=friendLib.previewPack(received);
        const bool contentOk=!received.isEmpty() && portableOnly(QDir(friendLib.ensurePackFolder(received)).filePath("game"));
        const bool prepare=friendClient.canPrepare(received), prepared=friendClient.preparedFiles(received);
        if(received.isEmpty() || info.value("archiveFormat")!="Wither" || info.value("build").toString()!=build ||
           !contentOk || !prepare || prepared) {
            std::fprintf(stderr,"Friend ZIP loader=%s consumed=%d format=%s build=%s content=%d canPrepare=%d prepared=%d archive=%s notice=%s\n",
                qPrintable(loader),!received.isEmpty(),qPrintable(info.value("archiveFormat").toString()),qPrintable(info.value("build").toString()),
                contentOk,prepare,prepared,qPrintable(staged.error),qPrintable(friendLib.jobNotice()));
            return 224;
        }
    }
    std::puts("Wither ZIP and friend imports: runtime preparation enabled for five exact loader fixtures; Windows-only runtime files excluded.");
    // Prepare an ordinary ZIP with valid CRCs but a wrong inventory hash.
    // The test distinguishes the inventory check from ZIP-envelope validation.
    const auto wrongHash=tmp.filePath("wrong-hash.zip");
    {
        QFile out(wrongHash);
        if(!out.open(QIODevice::WriteOnly)) return 197;
        QVector<PackShareZip::Item> entries;
        const auto append=[&](QByteArray name,const QByteArray &bytes) {
            const PackShareZip::Item e{name,quint32(out.pos()),quint32(bytes.size()),
                quint32(crc32(0,reinterpret_cast<const Bytef *>(bytes.constData()),uInt(bytes.size())))};
            entries.append(e);
            const auto header=PackShareZip::local(e);
            return out.write(header)==header.size() && out.write(bytes)==bytes.size();
        };
        if(!append("wither-share.json",R"({"Format":3,"Name":"Wrong hash","Minecraft":"1.21.1","Loader":"Vanilla"})") ||
           !append("config/sample.txt","test") ||
           !append("wither-files.json",QByteArray(R"([{"Path":"config/sample.txt","Size":4,"Sha256":")")+QByteArray(64,'0')+R"("}])")) return 197;
        const auto start=out.pos();
        for(const auto &e:entries) { const auto h=PackShareZip::central(e); if(out.write(h)!=h.size()) return 197; }
        QByteArray end;
        using namespace PackShareZip;
        put32(end,0x06054b50); put16(end,0); put16(end,0); put16(end,3); put16(end,3);
        put32(end,quint32(out.pos()-start)); put32(end,quint32(start)); put16(end,0);
        if(out.write(end)!=end.size() || !out.flush()) return 197;
    }
    done=false;
    if(!begin(wrongHash) || !confirmImport(4096) || !finish(false) ||
       !message.contains(QStringLiteral("целостности")) || lib.total()!=3 || entryDirs()!=after ||
       !call(entry,"close")) return 198;
    const auto wpf=qEnvironmentVariable("WITHERCC_WPF_SHARE_ZIP");
    if(!wpf.isEmpty()) {
        done=false;
        if(!begin(wpf) || !confirmImport(4096) || !finish(true)) {
            std::fprintf(stderr,"WPF import failed: %s\n",qPrintable(message)); return 195;
        }
        QFile settings(QDir(lib.ensurePackFolder(importedId)).filePath(QStringLiteral("game/config/настройки.toml")));
        if(!settings.open(QIODevice::ReadOnly) || settings.readAll()!=QByteArray(16384,'w') ||
           lib.previewPack(importedId).value("name").toString()!="Vanilla 1.21.1") return 196;
    }
    if(!reloaded.openLocalLibrary() ||
       reloaded.addPreviewPack("Concurrent edit","1.21.1","Vanilla","","",false).isEmpty()) return 199;
    const auto beforeConflict=entryDirs();
    const auto visibleBefore=lib.total();
    done=false;
    if(!begin(zip)) return 200;
    entry->setProperty("packName",QStringLiteral("Must not be published"));
    if(!confirmImport(4096) || !finish(false) || lib.total()!=visibleBefore || entryDirs()!=beforeConflict ||
       !lib.openLocalLibrary() || lib.total()!=visibleBefore+1 || !call(entry,"close")) return 200;
    const auto writeExternal=[&](const QString &path,const QList<QPair<QByteArray,QByteArray>> &records) {
        QFile out(path);
        if(!out.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return false;
        QVector<PackShareZip::Item> rows;
        for(const auto &[name,bytes]:records) {
            const PackShareZip::Item item{name,quint32(out.pos()),quint32(bytes.size()),
                quint32(crc32(0,reinterpret_cast<const Bytef *>(bytes.constData()),uInt(bytes.size())))};
            const auto header=PackShareZip::local(item);
            if(out.write(header)!=header.size() || out.write(bytes)!=bytes.size()) return false;
            rows.append(item);
        }
        const auto start=out.pos();
        for(const auto &item:rows) { const auto h=PackShareZip::central(item); if(out.write(h)!=h.size()) return false; }
        using namespace PackShareZip;
        QByteArray end;
        put32(end,0x06054b50); put16(end,0); put16(end,0); put16(end,quint16(rows.size())); put16(end,quint16(rows.size()));
        put32(end,quint32(out.pos()-start)); put32(end,quint32(start)); put16(end,0);
        return out.write(end)==end.size() && out.flush();
    };
    // Adding a mod must not mark already qualified runtime paths for reinstallation.
    // These are synthetic runtime files; this exercises import and readiness,
    // not Java launch or genuine upstream payload contents.
    const auto suppliedMod=tmp.filePath("runtime-preserve-mod.jar");
    if(!writeExternal(suppliedMod,{{"fabric.mod.json",
        R"({"schemaVersion":1,"id":"runtime_guard","version":"1.0.0","name":"Runtime guard fixture"})"}})) return 230;
    for(const auto &format:QStringList{"Wither","Prism","LocalZip","VersionProfile","ModsZip"}) {
        const auto place=tmp.filePath("runtime-mod-"+format);
        const auto catalogPath=QDir(place).filePath("catalog.json");
        const auto packId=QUuid::createUuid().toString(QUuid::WithoutBraces);
        OwnedPackCatalog rawCatalog(catalogPath);
        QJsonArray initialRows;
        if(!rawCatalog.load(initialRows) || !rawCatalog.save(QJsonArray{QJsonObject{
            {"Id",packId},{"Name","Runtime "+format},{"Minecraft","1.21.1"},{"Loader","Fabric"},
            {"LoaderVersion","0.16.14"},{"ArchiveFormat",format}}})) return 231;
        Library contentLib;
        if(!contentLib.setOwnedPath(catalogPath)) return 231;
        const auto localInstance=contentLib.ensurePackFolder(packId);
        const auto localRuntime=PackShareRuntime::path(localInstance,"1.21.1","Fabric","0.16.14",format);
        if(localRuntime.isEmpty() || !QDir(localInstance).mkpath("game/mods") ||
           !QDir(localRuntime).mkpath("versions/1.21.1") || !QDir(localRuntime).mkpath("assets/objects")) return 232;
        const QMap<QString,QByteArray> expected{
            {"versions/1.21.1/1.21.1.json",R"({"id":"1.21.1"})"},
            {"versions/1.21.1/1.21.1.jar","client sentinel"},
            {"wither-fabric.json",R"({"loader":"0.16.14"})"}
        };
        for(auto it=expected.cbegin();it!=expected.cend();++it) {
            QFile f(QDir(localRuntime).filePath(it.key()));
            if(!f.open(QIODevice::WriteOnly|QIODevice::NewOnly) || f.write(it.value())!=it.value().size()) return 232;
        }
        std::atomic_int upstreamCalls{0},artifactCalls{0};
        VanillaPrepare::Source offlineFixture;
        offlineFixture.document=[&](const QUrl &,qint64,ContentTransfer &)->QByteArray {++upstreamCalls;return {};};
        // A prepared source needs both transports; a failed metadata lookup must never request artifacts.
        offlineFixture.artifact=[&](const QUrl &,qint64,QIODevice &,ContentTransfer &){++artifactCalls;return false;};
        VanillaClientControl localClient(contentLib,place,nullptr,offlineFixture);
        if(!localClient.preparedFiles(packId) || localClient.canPrepare(packId)) return 233;
        bool imported=false;
        QEventLoop completed;
        const auto signal=QObject::connect(&contentLib,&Library::contentImportFinished,&completed,
            [&](const QString &actual,int kind,bool ok,const QString &){
                imported=actual==packId && kind==1 && ok;
                completed.quit();
            });
        QTimer::singleShot(8000,&completed,&QEventLoop::quit);
        if(!contentLib.importPackContent(packId,1,QUrl::fromLocalFile(suppliedMod))) return 234;
        completed.exec();
        QObject::disconnect(signal);
        if(!imported || !QFileInfo::exists(QDir(localInstance).filePath("game/mods/runtime-preserve-mod.jar")) ||
           !localClient.preparedFiles(packId) || localClient.canPrepare(packId) || localClient.start(packId) ||
           upstreamCalls.load()!=0 || artifactCalls.load()!=0) return 235;
        for(auto it=expected.cbegin();it!=expected.cend();++it) {
            QFile f(QDir(localRuntime).filePath(it.key()));
            if(!f.open(QIODevice::ReadOnly) || f.readAll()!=it.value()) return 236;
        }
        const auto marker=QDir(localRuntime).filePath("wither-fabric.json");
        if(!localClient.canRepairRuntime(packId) || !QFile::rename(marker,marker+".fixture") ||
           localClient.preparedFiles(packId) || !localClient.canPrepare(packId)) return 237;
        bool repairFailed=false;
        QEventLoop repairFinished;
        QObject::connect(&localClient,&VanillaClientControl::finished,&repairFinished,[&](bool ok,int,int){
            repairFailed=!ok;
            repairFinished.quit();
        });
        QTimer::singleShot(8000,&repairFinished,&QEventLoop::quit);
        if(!localClient.start(packId)) return 238;
        repairFinished.exec();
        QFile retained(QDir(localRuntime).filePath("versions/1.21.1/1.21.1.jar"));
        if(!repairFailed || upstreamCalls.load()!=1 || artifactCalls.load()!=0 || !retained.open(QIODevice::ReadOnly) ||
           retained.readAll()!="client sentinel" || !QFileInfo::exists(marker+".fixture") ||
           !QFileInfo::exists(QDir(localInstance).filePath("game/mods/runtime-preserve-mod.jar"))) return 239;
    }
    std::puts("Wither/Prism/Local ZIP mod import preserves local runtime; failed repair leaves files untouched.");
    const auto mrpack=tmp.filePath("Пример Modrinth.mrpack"), curse=tmp.filePath("Curse sample.zip");
    const QByteArray pendingBytes("expected42");
    const auto mrJson=QByteArray(R"json({"formatVersion":1,"game":"minecraft","name":"Modrinth archive","versionId":"local-1","dependencies":{"minecraft":"1.21.1","fabric-loader":"0.16.9"},"files":[{"path":"mods/pending.jar","hashes":{"sha512":")json")
        +QCryptographicHash::hash(pendingBytes,QCryptographicHash::Sha512).toHex()+R"json("},"fileSize":10,"downloads":["https://example.invalid/pending.jar"]},{"path":"mods/optional.jar","env":{"client":"optional"}},{"path":"mods/server.jar","env":{"client":"unsupported"}}]})json";
    const auto cfJson=QByteArray(R"json({"manifestType":"minecraftModpack","manifestVersion":1,"name":"Curse archive","version":"local-1","minecraft":{"version":"1.20.1","modLoaders":[{"id":"forge-47.4.0","primary":true}]},"files":[{"projectID":15,"fileID":25,"required":true},{"projectID":16,"fileID":26,"required":false},{"projectID":1115,"fileID":2125,"required":true}],"overrides":"payload"})json");
    if(!writeExternal(mrpack,{{"modrinth.index.json",mrJson},{"overrides/config/default.txt","both"},
       {"client-overrides/config/default.txt","client"},{"server-overrides/config/default.txt","server"},
       {"overrides/options.txt","guiScale:2"},{"overrides/launcher_accounts.json","private"}}) ||
       !writeExternal(curse,{{"manifest.json",cfJson},{"payload/config/default.txt","curse"},{"overrides/config/ignore.txt","ignore"}})) return 21;
    const auto readExternal=[](const QString &path){
        QFile f(path); return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
    };
    if(!begin(mrpack) || !entry->property("archiveTitle").toString().contains(QStringLiteral("Пример"))) {
        std::fprintf(stderr,"MR preview title=%s notice=%s ready=%d\n",qPrintable(entry->property("archiveTitle").toString()),
            qPrintable(entry->property("notice").toString()),submit->property("enabled").toBool()); return 22;
    }
    auto *previewInfo=entry->findChild<QObject *>("archivePreviewDetails");
    if(!previewInfo || !previewInfo->property("text").toString().contains("Minecraft 1.21.1") ||
       !previewInfo->property("text").toString().contains(QStringLiteral("Требуют скачивания: 1"))) return 60;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(70);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-mrpack-import-theme-"+QString::number(theme)+".png"))) return 23;
    }
    const auto beforeExternal=lib.total();
    done=false;
    if(!confirmImport(4096) || !finish(true) || lib.total()!=beforeExternal+1) return 24;
    const auto mrId=importedId;
    const auto mrInfo=lib.previewPack(mrId);
    const auto mrRoot=lib.ensurePackFolder(mrId);
    const auto mrNotes=readExternal(QDir(mrRoot).filePath("import-pending.json"));
    if(mrInfo.value("archiveFormat")!="Modrinth" || mrInfo.value("pendingFiles").toInt()!=1 ||
       mrInfo.value("prepared").toBool() || mrInfo.value("loader")!="Fabric" ||
       readExternal(QDir(mrRoot).filePath("game/config/default.txt"))!="client" ||
       readExternal(QDir(mrRoot).filePath("game/options.txt"))!="guiScale:2" ||
       QFileInfo::exists(QDir(mrRoot).filePath("game/launcher_accounts.json")) ||
       mrNotes.contains("example.invalid") || mrNotes.contains("optional.jar") || mrNotes.contains("server.jar") ||
       !mrNotes.contains("pending.jar")) return 25;
    if(!call(entry,"showEntry") || !click("packEntryCurse") || !archive(mrpack) || !entry->property("archiveTitle").toString().isEmpty() || !archive(curse) || !entry->property("sharedZip").toBool() || !waitPreview() || !submit->property("enabled").toBool()) return 26;
    done=false;
    if(!confirmImport(4096) || !finish(true)) return 27;
    const auto cfId=importedId;
    const auto cfRoot=lib.ensurePackFolder(cfId);
    Library afterArchives;
    if(!afterArchives.setOwnedPath(tmp.filePath("catalog.json")) ||
       afterArchives.previewPack(cfId).value("archiveFormat")!="CurseForge" ||
       afterArchives.previewPack(cfId).value("pendingFiles").toInt()!=2 ||
       afterArchives.previewPack(cfId).value("loader")!="Forge" ||
       readExternal(QDir(cfRoot).filePath("game/config/default.txt"))!="curse" ||
       QFileInfo::exists(QDir(cfRoot).filePath("game/config/ignore.txt")) ||
       afterArchives.previewPack(mrId).value("pendingFiles").toInt()!=1) return 28;
    const auto invalidMix=tmp.filePath("ambiguous.zip");
    if(!writeExternal(invalidMix,{{"modrinth.index.json",mrJson},{"manifest.json",cfJson}})) return 29;
    done=false;
    if(!selectArchive(invalidMix) || submit->property("enabled").toBool() || entry->property("notice").toString().isEmpty() ||
       lib.total()!=beforeExternal+2 || !call(entry,"close")) return 30;
    const auto independent=qEnvironmentVariable("WITHERCC_INDEPENDENT_MRPACK");
    if(!independent.isEmpty()) {
        done=false;
        if(!begin(independent) || !confirmImport(4096) || !finish(true) ||
           lib.previewPack(importedId).value("loader")!="Quilt" ||
           readExternal(QDir(lib.ensurePackFolder(importedId)).filePath("game/config/compressed.txt"))!=QByteArray(16384,'r')) return 31;
        std::fprintf(stderr,"Independently generated .NET deflated MRPACK imported and checked.\n");
    }
    const auto target=QDir(mrRoot).filePath("game/mods/pending.jar");
    const auto validPath=tmp.filePath("local copy.jar");
    const auto wrongPath=tmp.filePath("same size.jar");
    const auto putPending=[](const QString &path,const QByteArray &bytes) {
        QFile f(path);
        return QDir().mkpath(QFileInfo(path).absolutePath()) && f.open(QIODevice::WriteOnly|QIODevice::NewOnly) &&
            f.write(bytes)==bytes.size() && f.flush();
    };
    if(!putPending(validPath,pendingBytes) || !putPending(wrongPath,"wrongbytes") ||
       lib.pendingPackFiles(cfId).value("available").toBool()) return 34;
    auto *actions=window->findChild<QObject *>("packActions");
    if(!actions || !QMetaObject::invokeMethod(window,"openPackAction",Q_ARG(QString,QStringLiteral("pendingFiles")),Q_ARG(QString,mrId)) ||
       !actions->property("visible").toBool() ||
       lib.pendingPackFiles(mrId).value("rows").toList().size()!=1) return 35;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(70);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-pending-theme-"+QString::number(theme)+".png"))) return 36;
    }
    const auto choose=[&](const QString &path) {
        bool ok=false;
        return QMetaObject::invokeMethod(actions,"choosePendingFile",Q_RETURN_ARG(bool,ok),
            Q_ARG(QString,QStringLiteral("mods/pending.jar")),Q_ARG(QUrl,QUrl::fromLocalFile(path))) && ok;
    };
    bool verifyFinished=false,verified=false;
    const auto observed=QObject::connect(&lib,&Library::pendingFileFinished,window,[&](const QString &,bool success,const QString &why) {
        verifyFinished=true; verified=success;
        if(!success) std::fprintf(stderr,"Pending file: %s\n",qPrintable(why));
    });
    const auto removeObserver=qScopeGuard([&]{QObject::disconnect(observed);});
    const auto verifyOutcome=[&](bool ok) {
        for(int i=0;i<100 && !verifyFinished;++i) wait(20);
        return verifyFinished && verified==ok && !lib.pendingFileBusy();
    };
    if(!choose(wrongPath) || !verifyOutcome(false) || QFileInfo::exists(target) ||
       lib.pendingPackFiles(mrId).value("rows").toList().size()!=1) return 37;
    verifyFinished=false;
    if(!putPending(target,"other bytes") || !choose(validPath) || !verifyOutcome(false) ||
       readExternal(target)!="other bytes" || !QFile::remove(target)) return 38;
    QSemaphore inPending, releasePending;
    pool->setMaxThreadCount(1);
    auto pendingBlocker=QtConcurrent::run([&]{inPending.release(); releasePending.acquire();});
    inPending.acquire();
    verifyFinished=false;
    auto *cancelPending=actions->findChild<QObject *>("packShareCancel");
    const bool stopPending=choose(validPath) && !lib.cancelPendingFile(cfId) && call(cancelPending,"clicked");
    releasePending.release(); pendingBlocker.waitForFinished(); pool->setMaxThreadCount(threads);
    if(!stopPending || !verifyOutcome(false) || QFileInfo::exists(target)) return 39;
    verifyFinished=false;
    if(!choose(validPath) || !verifyOutcome(true) || readExternal(validPath)!=pendingBytes ||
       readExternal(target)!=pendingBytes || !lib.pendingPackFiles(mrId).value("rows").toList().isEmpty() ||
       lib.previewPack(mrId).value("pendingFiles").toInt()!=0 || lib.previewPack(mrId).value("prepared").toBool()) return 40;
    Library afterVerified;
    if(!afterVerified.setOwnedPath(tmp.filePath("catalog.json")) ||
       afterVerified.previewPack(mrId).value("pendingFiles").toInt()!=0 ||
       !afterVerified.pendingPackFiles(mrId).value("rows").toList().isEmpty() || !QFile::remove(target) ||
       afterVerified.pendingPackFiles(mrId).value("rows").toList().size()!=1 ||
       !QDir(mrRoot).entryList({".withercc-pending-*"},QDir::Files|QDir::Hidden).isEmpty()) return 41;
    std::fprintf(stderr,"Pending Modrinth files: SHA-512, matching-size wrong bytes, no overwrite, cancel, reload, and deleted verified file recognized.\n");
    const auto batchPath=tmp.filePath("batch.mrpack");
    const QByteArray firstBytes("validated-one"), secondBytes("validated-two"), blockedBytes("requires-safe"), nestedBytes("nested-hidden");
    const auto spec=[](const QString &path,const QByteArray &bytes) {
        return QJsonObject{{"path",path},{"fileSize",bytes.size()},
            {"hashes",QJsonObject{{"sha512",QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha512).toHex())}}},
            {"downloads",QJsonArray{"https://example.invalid/local-only"}}};
    };
    const auto batchDoc=QJsonDocument(QJsonObject{{"formatVersion",1},{"game","minecraft"},{"name","Batch dependencies"},
        {"dependencies",QJsonObject{{"minecraft","1.21.1"},{"fabric-loader","0.16.9"}}},
        {"files",QJsonArray{spec("mods/one.jar",firstBytes),spec("mods/two.jar",secondBytes),spec("mods/occupied.jar",blockedBytes),
          spec("mods/nested.jar",nestedBytes)}}}).toJson(QJsonDocument::Compact);
    if(!writeExternal(batchPath,{{"modrinth.index.json",batchDoc}})) return 42;
    call(actions,"close");
    done=false;
    if(!begin(batchPath) || !confirmImport(4096) || !finish(true)) return 43;
    const auto batchId=importedId, batchRoot=lib.ensurePackFolder(batchId);
    const auto batchMods=QDir(batchRoot).filePath("game/mods");
    const auto stagedFolder=tmp.filePath("Selected Downloads");
    if(!putPending(QDir(stagedFolder).filePath("renamed.jar"),firstBytes) ||
       !putPending(QDir(stagedFolder).filePath("some other.jar"),secondBytes) ||
       !putPending(QDir(stagedFolder).filePath("original name.jar"),blockedBytes) ||
       !putPending(QDir(stagedFolder).filePath("ignored/subfolder.jar"),nestedBytes) ||
       !putPending(QDir(stagedFolder).filePath("wrong-content.jar"),QByteArray(firstBytes.size(),'x')) ||
       !putPending(QDir(batchMods).filePath("occupied.jar"),"keep existing contents")) return 44;
    if(!QMetaObject::invokeMethod(window,"openPackAction",Q_ARG(QString,QStringLiteral("pendingFiles")),Q_ARG(QString,batchId)) ||
       !actions->property("visible").toBool()) return 45;
    const auto chooseFolder=[&]{
        bool ok=false;
        return QMetaObject::invokeMethod(actions,"choosePendingFolder",Q_RETURN_ARG(bool,ok),
            Q_ARG(QUrl,QUrl::fromLocalFile(stagedFolder))) && ok;
    };
    QSemaphore inBatch, releaseBatch;
    pool->setMaxThreadCount(1);
    auto batchBlocker=QtConcurrent::run([&]{inBatch.release(); releaseBatch.acquire();});
    inBatch.acquire();
    verifyFinished=false;
    const bool stopBatch=chooseFolder() && call(cancelPending,"clicked");
    releaseBatch.release(); batchBlocker.waitForFinished(); pool->setMaxThreadCount(threads);
    if(!stopBatch || !verifyOutcome(false) || QFileInfo::exists(QDir(batchMods).filePath("one.jar"))) return 46;
    verifyFinished=false;
    if(!chooseFolder() || !verifyOutcome(true) || lib.previewPack(batchId).value("pendingFiles").toInt()!=2 ||
       !actions->property("status").toString().contains(QStringLiteral("Конфликтов: 1")) ||
       readExternal(QDir(batchMods).filePath("one.jar"))!=firstBytes ||
       readExternal(QDir(batchMods).filePath("two.jar"))!=secondBytes ||
       readExternal(QDir(batchMods).filePath("occupied.jar"))!="keep existing contents" ||
       QFileInfo::exists(QDir(batchMods).filePath("nested.jar")) ||
       readExternal(QDir(stagedFolder).filePath("renamed.jar"))!=firstBytes ||
       !QDir(batchRoot).entryList({".withercc-pending-batch-*"},QDir::Dirs|QDir::Hidden).isEmpty()) return 47;
    verifyFinished=false;
    if(!chooseFolder() || !verifyOutcome(true) || lib.previewPack(batchId).value("pendingFiles").toInt()!=2 ||
       !actions->property("status").toString().contains(QStringLiteral("Проверено и принято: 0"))) return 48;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(70);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-batch-modrinth-theme-"+QString::number(theme)+".png"))) return 49;
    }
    const auto rewritePreservingTime=[](const QString &path,const QByteArray &bytes) {
        const auto stamp=QFileInfo(path).lastModified();
        QFile out(path);
        if(!out.open(QIODevice::ReadWrite) || out.size()!=bytes.size() ||
           out.write(bytes)!=bytes.size() || !out.flush() || !out.setFileTime(stamp,QFileDevice::FileModificationTime)) return false;
        out.close();
        return QFileInfo(path).lastModified()==stamp;
    };
    const auto first=QDir(batchMods).filePath("one.jar");
    const auto second=QDir(batchMods).filePath("two.jar");
    const auto nested=QDir(batchMods).filePath("nested.jar");
    const auto receipts=QDir(batchRoot).filePath("import-verified.json");
    const QByteArray modified(firstBytes.size(),'x');
    if(!rewritePreservingTime(first,modified) || !QFile::remove(second) || !putPending(nested,nestedBytes) ||
       lib.pendingPackFiles(batchId).value("rows").toList().size()!=3 ||
       lib.verifyInstalledPendingFiles(cfId)) return 67;
    const auto beforeScan=readExternal(receipts);
    auto *scanButton=window->findChild<QObject *>("verifyInstalledModrinth");
    const auto startScan=[&] {
        verifyFinished=false;
        return scanButton && scanButton->property("visible").toBool() &&
            scanButton->property("enabled").toBool() && click("verifyInstalledModrinth") &&
            lib.pendingFileBusy() && !scanButton->property("enabled").toBool();
    };
    QSemaphore inScan, releaseScan;
    pool->setMaxThreadCount(1);
    auto scanBlocker=QtConcurrent::run([&]{inScan.release(); releaseScan.acquire();});
    inScan.acquire();
    const auto cancelScan=startScan() && lib.cancelPendingFile(batchId);
    releaseScan.release(); scanBlocker.waitForFinished();
    pool->setMaxThreadCount(threads);
    if(!cancelScan || !verifyOutcome(false) || readExternal(receipts)!=beforeScan ||
       readExternal(first)!=modified || lib.previewPack(batchId).value("pendingFiles").toInt()!=2) return 68;
    if(!startScan() || !verifyOutcome(true) || lib.previewPack(batchId).value("pendingFiles").toInt()!=3 ||
       !actions->property("status").toString().contains(QStringLiteral("Совпали: 1. Нет файлов: 1. Не совпали или не читаются: 2.")) ||
       lib.pendingPackFiles(batchId).value("rows").toList().size()!=3 || readExternal(first)!=modified ||
       readExternal(nested)!=nestedBytes || QFileInfo::exists(second) ||
       readExternal(QDir(batchMods).filePath("occupied.jar"))!="keep existing contents") return 69;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(70);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-modrinth-verify-theme-"+QString::number(theme)+".png"))) return 70;
    }
    Library afterScan;
    if(!afterScan.setOwnedPath(tmp.filePath("catalog.json")) ||
       afterScan.pendingPackFiles(batchId).value("rows").toList().size()!=3 ||
       afterScan.previewPack(batchId).value("pendingFiles").toInt()!=3 ||
       !rewritePreservingTime(first,firstBytes) || !putPending(second,secondBytes) ||
       !startScan() || !verifyOutcome(true) || lib.previewPack(batchId).value("pendingFiles").toInt()!=1 ||
       lib.pendingPackFiles(batchId).value("rows").toList().size()!=1) return 71;
    const auto occupied=QDir(batchMods).filePath("occupied.jar");
    const auto replacementPath=QDir(stagedFolder).filePath("known-good-occupied.jar");
    const auto wrongReplacement=QDir(stagedFolder).filePath("wrong-occupied.jar");
    if(!putPending(replacementPath,blockedBytes) || !putPending(wrongReplacement,QByteArray(blockedBytes.size(),'x')) ||
       !lib.pendingPackFiles(batchId).value("rows").toList().first().toMap().value("replaceable").toBool()) return 72;
    const auto pickReplacement=[&](const QString &path) {
        actions->setProperty("repairKey",QStringLiteral("mods/occupied.jar"));
        bool accepted=false;
        return QMetaObject::invokeMethod(actions,"setRepairSource",Q_RETURN_ARG(bool,accepted),Q_ARG(QUrl,QUrl::fromLocalFile(path))) && accepted;
    };
    const auto backups=[&]{return QDir(batchRoot).entryList({"repair-backup-*"},QDir::Dirs|QDir::NoDotAndDotDot);};
    if(!pickReplacement(replacementPath) || lib.pendingFileBusy()) return 73;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(70);
        auto *confirm=window->findChild<QObject *>("confirmPendingRepair");
        if(!confirm || !confirm->property("visible").toBool() ||
           (!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-modrinth-repair-theme-"+QString::number(theme)+".png")))) return 74;
    }
    if(!click("cancelPendingRepair") || lib.pendingFileBusy() ||
       !actions->property("repairSource").toUrl().isEmpty() || !backups().isEmpty()) return 75;
    verifyFinished=false;
    if(!pickReplacement(wrongReplacement) || !click("confirmPendingRepair") || !verifyOutcome(false) ||
       readExternal(occupied)!="keep existing contents" || !backups().isEmpty()) return 76;
    QSemaphore inRepair, releaseRepair;
    pool->setMaxThreadCount(1);
    auto repairBlocker=QtConcurrent::run([&]{inRepair.release(); releaseRepair.acquire();});
    inRepair.acquire();
    verifyFinished=false;
    const auto cancelledRepair=pickReplacement(replacementPath) && click("confirmPendingRepair") && lib.cancelPendingFile(batchId);
    releaseRepair.release(); repairBlocker.waitForFinished();
    pool->setMaxThreadCount(threads);
    if(!cancelledRepair || !verifyOutcome(false) || !backups().isEmpty() ||
       readExternal(occupied)!="keep existing contents") return 77;
    verifyFinished=false;
    if(!pickReplacement(replacementPath) || !click("confirmPendingRepair") || !verifyOutcome(true) ||
       readExternal(occupied)!=blockedBytes || readExternal(replacementPath)!=blockedBytes ||
       lib.previewPack(batchId).value("pendingFiles").toInt()!=0 || backups().size()!=1) return 78;
    const auto rescue=QDir(batchRoot).filePath(backups().first());
    Library afterRepair;
    if(readExternal(QDir(rescue).filePath("original.bak"))!="keep existing contents" ||
       readExternal(QDir(rescue).filePath("path.txt"))!="mods/occupied.jar" ||
       !afterRepair.setOwnedPath(tmp.filePath("catalog.json")) ||
       !afterRepair.pendingPackFiles(batchId).value("rows").toList().isEmpty() ||
       afterRepair.previewPack(batchId).value("pendingFiles").toInt()!=0 ||
       !afterRepair.localPackHistory(batchId).value("rows").toList().first().toMap().value("label").toString().contains(QStringLiteral("Заменён файл Modrinth"))) return 79;
    verifyFinished=false;
    if(!lib.repairPendingFile(batchId,QStringLiteral("mods/occupied.jar"),QUrl::fromLocalFile(replacementPath)) ||
       !verifyOutcome(false) || backups().size()!=1 || readExternal(occupied)!=blockedBytes) return 80;
    const auto points=afterRepair.pendingRepairPoints(batchId);
    if(points.size()!=1 || points.first().toMap().value("path")!="mods/occupied.jar" ||
       !lib.pendingRepairPoints(cfId).isEmpty()) return 81;
    const auto point=points.first().toMap().value("key").toString();
    if(!click("pendingRollbackList") || !actions->property("showRepairPoints").toBool() ||
       !click("preparePendingRollback") || actions->property("rollbackKey").toString()!=point) return 82;
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(70);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-modrinth-rollback-theme-"+QString::number(theme)+".png"))) return 83;
    }
    if(!click("cancelPendingRollback") || lib.pendingFileBusy() || !actions->property("rollbackKey").toString().isEmpty()) return 84;
    const auto restore=[&] {
        verifyFinished=false;
        return click("preparePendingRollback") && click("confirmPendingRollback") && lib.pendingFileBusy();
    };
    const auto rescueBytes=QByteArray("keep existing contents");
    const auto rescueFile=QDir(rescue).filePath("original.bak");
    if(!rewritePreservingTime(rescueFile,QByteArray(rescueBytes.size(),'x')) || !restore() || !verifyOutcome(false) ||
       readExternal(occupied)!=blockedBytes || backups().size()!=1 || !rewritePreservingTime(rescueFile,rescueBytes)) return 85;
    if(!rewritePreservingTime(occupied,QByteArray(blockedBytes.size(),'z')) || !restore() || !verifyOutcome(false) ||
       readExternal(occupied)!=QByteArray(blockedBytes.size(),'z') || backups().size()!=1 ||
       !rewritePreservingTime(occupied,blockedBytes)) return 86;
    if(!restore() || !verifyOutcome(true) || readExternal(occupied)!=rescueBytes ||
       readExternal(rescueFile)!=rescueBytes || backups().size()!=2 ||
       lib.previewPack(batchId).value("pendingFiles").toInt()!=1) return 87;
    const auto savedCurrent=backups()[0]==point?backups()[1]:backups()[0];
    Library afterRollback;
    if(readExternal(QDir(batchRoot).filePath(savedCurrent+"/original.bak"))!=blockedBytes ||
       !afterRollback.setOwnedPath(tmp.filePath("catalog.json")) ||
       afterRollback.pendingPackFiles(batchId).value("rows").toList().size()!=1 ||
       afterRollback.pendingRepairPoints(batchId).size()!=1 || !restore() || !verifyOutcome(false) ||
       backups().size()!=2 || readExternal(occupied)!=rescueBytes) return 88;
    std::fprintf(stderr,"Modrinth rollback: confirmation, corrupt backup, changed current file, safe rollback, restart, and repeat refusal.\n");
    std::fprintf(stderr,"Modrinth local repair: confirmation, wrong file, cancellation, unchanged source, safeguarded prior bytes, restart, and five themes.\n");
    std::fprintf(stderr,"Installed Modrinth verification: same-size same-timestamp changes, missing data, adopted local files, cancellation, recheck, and five themes.\n");
    std::fprintf(stderr,"Batch Modrinth: renamed matches, conflicts left intact, same-size wrong bytes, no subfolder traversal, queued cancel, repeat and cleanup.\n");
    call(actions,"close");
    const auto curseData=lib.cursePackFiles(cfId);
    const auto curseRows=curseData.value("rows").toList();
    if(!curseData.value("available").toBool() || curseRows.size()!=2 ||
       curseRows.first().toMap().value("project").toInt()!=15 ||
       curseRows.first().toMap().value("file").toInt()!=25 ||
       curseRows.last().toMap().value("project").toInt()!=1115 ||
       curseRows.last().toMap().value("file").toInt()!=2125 ||
       curseRows.first().toMap().value("url").toString()!="https://www.curseforge.com/projects/15" ||
       lib.cursePackFiles(mrId).value("available").toBool()) return 51;
    if(!QMetaObject::invokeMethod(window,"openPackAction",Q_ARG(QString,QStringLiteral("curseFiles")),Q_ARG(QString,cfId)) ||
       !actions->property("visible").toBool()) return 52;
    const auto shownCurse=[&]{ return actions->property("visibleCurseRows").value<QJSValue>().property("length").toInt(); };
    if(shownCurse()!=2 || !actions->setProperty("curseQuery",QStringLiteral("2125")) ||
       shownCurse()!=1 || !actions->setProperty("curseQuery",QStringLiteral("no match")) ||
       shownCurse()!=0 || !actions->setProperty("curseQuery",QString{}) || shownCurse()!=2) return 53;
    if(lib.openCurseProject(cfId,15,2125) || lib.openCurseProject(cfId,-1,25)) return 54;
    if(QGuiApplication::platformName()=="offscreen") {
        auto *copyAll=actions->findChild<QObject *>("curseCopyAll");
        if(!call(copyAll,"clicked")) return 55;
        const auto text=QGuiApplication::clipboard()->text();
        if(!text.contains("Project ID: 15") || !text.contains("File ID: 25") || !text.contains("File ID: 2125") ||
           text.contains("File ID: 26") || text.contains("example.invalid") ||
           !lib.copyCursePackFiles(cfId,15,25) || !QGuiApplication::clipboard()->text().contains("File ID: 25") ||
           QGuiApplication::clipboard()->text().contains("2125") || lib.copyCursePackFiles(cfId,15,2125)) return 55;
        actions->setProperty("status",QString{});
    }
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme); wait(70);
        if(!evidence.isEmpty() && !window->grabWindow().save(QDir(evidence).filePath("qt-curse-list-theme-"+QString::number(theme)+".png"))) return 56;
    }
    if(!call(actions,"close")) return 57;
    QFile badList(QDir(cfRoot).filePath("import-pending.json"));
    const auto damaged=QByteArray(R"json({"Format":1,"Provider":"CurseForge","Required":[{"Project":15,"File":25},{"Project":15,"File":25}]})json");
    if(!badList.open(QIODevice::WriteOnly|QIODevice::Truncate) || badList.write(damaged)!=damaged.size() || !badList.flush()) return 58;
    badList.close();
    if(lib.cursePackFiles(cfId).value("available").toBool() ||
       lib.copyCursePackFiles(cfId,0,0) || readExternal(badList.fileName())!=damaged ||
       lib.previewPack(cfId).value("pendingFiles").toInt()!=2) return 58;
    // Only the manufactured pack is eligible; keep the adjacent pack and its save intact.
    QTemporaryDir deletionLab;
    Library deletion;
    if(!deletionLab.isValid() || !deletion.setOwnedPath(deletionLab.filePath("catalog.json"))) return 240;
    const auto deleteId=deletion.addPreviewPack("Deletion fixture","1.21.1","Vanilla",{},{},false);
    const auto otherId=deletion.addPreviewPack("Deletion neighbor","1.21.1","Vanilla",{},{},false);
    if(deleteId.isEmpty() || otherId.isEmpty()) return 241;
    const auto deleteRoot=deletion.ensurePackFolder(deleteId),neighbor=deletion.ensurePackFolder(otherId);
    for(const auto &root:{deleteRoot,neighbor}) {
        if(root.isEmpty() || !QDir(root).mkpath("game/saves/sample")) return 241;
        QFile save(QDir(root).filePath("game/saves/sample/level.dat"));
        if(!save.open(QIODevice::WriteOnly|QIODevice::NewOnly) || save.write("fixture")!=7) return 241;
    }
    const auto remove=deletion.packRemovalPaths(deleteId);
    if(remove.isEmpty() || !deletion.removePackPermanently(deleteId,remove) || !deletion.packRemovalBusy() ||
       deletion.installationOperations().isEmpty() || deletion.removePackPermanently(otherId,deletion.packRemovalPaths(otherId))) return 242;
    QElapsedTimer deletionTime;deletionTime.start();
    while(deletion.packRemovalBusy() && deletionTime.elapsed()<8000) wait(15);
    if(deletion.packRemovalBusy() || !deletion.previewPack(deleteId).isEmpty() ||
       QFileInfo::exists(deleteRoot) || readExternal(QDir(neighbor).filePath("game/saves/sample/level.dat"))!="fixture" ||
       !deletion.installationOperations().isEmpty()) return 243;

    // Five real local ZIP drops: one automatic inspection failure and one failure after approval.
    window->setProperty("currentPage",QStringLiteral("library"));
    page->setProperty("edition",0);
    wait(100);
    const int batchBefore=lib.total();
    QSet<QString> previousBatchIds;
    for(int row=0; row<lib.count(); ++row)
        previousBatchIds.insert(lib.data(lib.index(row),Library::PackId).toString());
    QStringList batchFiles;
    QList<QUrl> batchUrls;
    for(int i=1;i<=5;++i) {
        const auto candidate=tmp.filePath(QStringLiteral("batch-%1.zip").arg(i));
        if(!QFile::copy(i==2?corrupted:zip,candidate)) return 801;
        batchFiles<<candidate;
        batchUrls<<QUrl::fromLocalFile(candidate);
    }
    batchUrls.insert(1,batchUrls.front()); // same source is queued once
    if(!dropArchives(batchUrls)) return 802;
    const auto batchReview=[&](int pos,bool ready) {
        QElapsedTimer clock; clock.start();
        while(clock.elapsed()<2500) {
            auto *position=entry->findChild<QObject *>("packEntryBatchPosition");
            const auto open=entry->property("visible").toBool() && stage()=="file" &&
                entry->property("manifestFile").toUrl()==QUrl::fromLocalFile(batchFiles[pos-1]) &&
                entry->property("droppedBatchSize").toInt()==5 &&
                entry->property("droppedBatchPosition").toInt()==pos &&
                position && position->property("visible").toBool() && !lib.archiveInspectBusy();
            if(open && submit->property("enabled").toBool()==ready &&
               (ready || !entry->property("notice").toString().isEmpty())) return true;
            wait(15);
        }
        std::fprintf(stderr,"Batch review failed: position=%d path=%s size=%d text=%s\n",pos,
                     qPrintable(entry->property("manifestFile").toUrl().toLocalFile()),
                     entry->property("droppedBatchSize").toInt(),qPrintable(entry->property("notice").toString()));
        return false;
    };
    const auto approveBatchFile=[&](int position,bool success) {
        done=false;
        entry->setProperty("packName",QStringLiteral("Queue confirmed %1").arg(position));
        return confirmImport(4096) && finish(success);
    };
    if(!batchReview(1,true) || lib.total()!=batchBefore || !approveBatchFile(1,true) ||
       !batchReview(3,true)) return 803;
    {
        const auto sameTimestamp=QFileInfo(batchFiles[2]).lastModified();
        QFile altered(batchFiles[2]);
        if(!altered.open(QIODevice::ReadWrite) || !altered.seek(12) || altered.write("X",1)!=1 ||
           !altered.flush() || !altered.setFileTime(sameTimestamp,QFileDevice::FileModificationTime)) return 804;
    }
    if(!approveBatchFile(3,false) || !batchReview(4,true) || lib.total()!=batchBefore+1 ||
       !approveBatchFile(4,true) || !batchReview(5,true) || lib.total()!=batchBefore+2 ||
       !approveBatchFile(5,true)) return 805;
    for(int i=0;i<100 && window->property("droppedBatchActive").toBool();++i) wait(15);
    if(window->property("droppedBatchActive").toBool() || lib.total()!=batchBefore+3 ||
       window->property("droppedArchiveImported").toInt()!=3 || window->property("droppedArchiveFailed").toInt()!=2 ||
       window->property("droppedArchiveSkipped").toInt()!=0 || entry->property("visible").toBool() ||
       !lib.archiveImportRows().isEmpty()) return 806;
    wait(240); // Wait for the import modal to finish its exit transition.
    auto *report=window->findChild<QObject *>("archiveBatchReport");
    auto *reportList=window->findChild<QObject *>("archiveBatchReportList");
    auto *reportButton=window->findChild<QQuickItem *>("archiveBatchReportButton");
    if(!report || !reportList || !reportButton || !reportButton->isVisible()) {
        std::fprintf(stderr,"Import report controls: dialog=%d list=%d button=%d visible=%d ready=%d\n",
            bool(report),bool(reportList),bool(reportButton),reportButton&&reportButton->isVisible(),
            window->property("droppedArchiveReportReady").toBool());
        return 810;
    }
    const auto at=reportButton->mapToScene(reportButton->boundingRect().center());
    if(!QRectF(0,0,window->width(),window->height()).contains(at)) {
        std::fprintf(stderr,"Import report button outside the window: %g,%g.\n",at.x(),at.y());
        return 810;
    }
    const auto global=QPointF(window->mapToGlobal(at.toPoint()));
    qt_handleMouseEvent(window,at,global,Qt::NoButton,Qt::NoButton,QEvent::MouseMove,Qt::NoModifier,22000);
    wait(90);
    qt_handleMouseEvent(window,at,global,Qt::LeftButton,Qt::LeftButton,QEvent::MouseButtonPress,Qt::NoModifier,22001);
    qt_handleMouseEvent(window,at,global,Qt::NoButton,Qt::LeftButton,QEvent::MouseButtonRelease,Qt::NoModifier,22002);
    wait(160);
    if(!report->property("visible").toBool() || reportList->property("count").toInt()!=2) {
        std::fprintf(stderr,"Import report after click: visible=%d count=%d.\n",
            report->property("visible").toBool(),reportList->property("count").toInt());
        return 810;
    }
    auto *reportContent=reportList->property("contentItem").value<QQuickItem *>();
    QSet<QString> reported;
    if(!reportContent) return 811;
    for(const auto *row:reportContent->childItems()) {
        const auto name=row->property("archiveName").toString();
        if(name.isEmpty()) continue;
        const bool failed=row->property("failure").toBool();
        if((name!="batch-2.zip" && name!="batch-3.zip") || !failed || row->property("message").toString().isEmpty() ||
           (name=="batch-3.zip" && !row->property("message").toString().contains(QStringLiteral("после предпросмотра")))) return 811;
        reported.insert(name);
    }
    if(reported.size()!=2 || !call(report,"close")) return 811;
    std::fputs("Import results: footer action lists the exact skipped and failed archives and the failure reason.\n",stderr);
    QHash<QString,QString> batchCovers;
    for(int row=0; row<lib.count(); ++row) {
        const auto idx=lib.index(row);
        const auto id=lib.data(idx,Library::PackId).toString();
        if(!previousBatchIds.contains(id)) batchCovers.insert(id,lib.data(idx,Library::Cover).toString());
    }
    Library reopenedBatch;
    if(batchCovers.size()!=3 || !reopenedBatch.setOwnedPath(tmp.filePath("catalog.json"))) return 807;
    for(auto it=batchCovers.cbegin();it!=batchCovers.cend();++it)
        if(it.value().isEmpty() || reopenedBatch.previewPack(it.key()).value("cover").toString()!=it.value()) return 807;

    QTemporaryDir artworkLab;
    const auto artworkPath=artworkLab.filePath("catalog.json");
    Library artwork;
    if(!artworkLab.isValid() || !artwork.setOwnedPath(artworkPath)) return 808;
    QHash<QString,QString> choices;
    QSet<QString> distinct;
    for(int i=0;i<10;++i) {
        const auto id=artwork.addPreviewPack(QStringLiteral("Artwork %1").arg(i),"1.21.1","Vanilla",{},{},false);
        const auto cover=artwork.previewPack(id).value("cover").toString();
        if(id.isEmpty() || cover.isEmpty() || distinct.contains(cover)) return 808;
        choices.insert(id,cover);
        distinct.insert(cover);
    }
    const auto adjusted=choices.constBegin().key();
    const auto chosen=choices.value(adjusted)=="islands"?QStringLiteral("cherry"):QStringLiteral("islands");
    if(!artwork.coverPreview(adjusted,chosen)) return 809;
    choices[adjusted]=chosen;
    if(artwork.addPreviewPack("After manual choice","1.21.1","Vanilla",{},{},false).isEmpty()) return 809;
    Library reopenedArtwork;
    if(!reopenedArtwork.setOwnedPath(artworkPath)) return 809;
    for(auto it=choices.cbegin();it!=choices.cend();++it)
        if(reopenedArtwork.previewPack(it.key()).value("cover").toString()!=it.value()) return 809;
    std::fputs("Built-in covers: 10 distinct defaults; batch assignments persist on reload and explicit choice survives new imports.\n",stderr);
    std::fputs("Five ZIP drop: duplicate ignored; every valid pack still required review and RAM approval; 3 imported, 1 skipped, 1 failed.\n",stderr);

    std::fprintf(stderr,"CurseForge checklist: required IDs, safe project URL construction, filter, scope, corrupt data protection, native clipboard untouched.\n");
    std::fprintf(stderr,"Archive preview: verified metadata before publication, read-only on cancel, changed same-length archive refused.\n");
    std::fprintf(stderr,"External archives: Modrinth and CurseForge via UI, client overrides, safe local files, pending dependencies, reload, and ambiguous input rejected.\n");
    std::fprintf(stderr,"Wither ZIP import: cancelled, duplicate, truncated, wrong SHA-256, round-trip, reopen and catalog conflict rollback; five themes; WPF cross-import %s.\n",
                 wpf.isEmpty()?"not requested":"passed");
    std::fprintf(stderr,"Create, local/CurseForge import, Modrinth link/catalogue; FIFO, cancellation and cleanup; production manifest confirmation and cancellation, all themes.\n");
    return 0;
}
