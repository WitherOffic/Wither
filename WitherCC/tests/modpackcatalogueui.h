#pragma once
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <QJSValue>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QWindow>
#include <cstdio>

namespace ModpackCatalogueUi {
inline QVariantList list(const QVariant &v) { return v.canConvert<QVariantList>()?v.toList():v.value<QJSValue>().toVariant().toList(); }
inline QVariantMap map(const QVariant &v) { return v.canConvert<QVariantMap>()?v.toMap():v.value<QJSValue>().toVariant().toMap(); }
inline int run(QObject *root,Library &library,const QString &profile,const std::atomic_int &downloads,bool testUpdate=false) {
    auto *entry=root->findChild<QObject *>("packEntry");
    if(!entry) return 520;
    const auto click=[&](const char *name){
        auto *o=entry->findChild<QObject *>(name);
        return o && o->property("enabled").toBool() && QMetaObject::invokeMethod(o,"clicked");
    };
    const auto wait=[](const auto &condition,int ms=30000){
        QElapsedTimer clock;
        clock.start();
        while(!condition() && clock.elapsed()<ms) {
            QEventLoop loop;
            QTimer::singleShot(40,&loop,&QEventLoop::quit);
            loop.exec();
        }
        return condition();
    };
    const auto idle=[&]{return !entry->property("catalogBusy").toBool();};
    const auto fail=[&](int code){
        std::fprintf(stderr,"Catalogue step %d: %s (%s)\n",code,qUtf8Printable(entry->property("stage").toString()),
            qUtf8Printable(entry->property("notice").toString()));
        return code;
    };
    if(!QMetaObject::invokeMethod(entry,"showEntry") || !click("packEntryModrinth") ||
       !click("packEntryCatalogue") || !entry->setProperty("searchText",QStringLiteral("Adrenaline")) ||
       !QMetaObject::invokeMethod(entry,"loadCatalog",Q_ARG(int,0)) || !wait(idle)) return fail(521);
    const auto rows=list(entry->property("catalogRows"));
    const QString project="BYN9yKrV",version="z0yA5wkL";
    auto *query=entry->findChild<QObject *>("packEntrySearch");
    auto *resultList=entry->findChild<QObject *>("ContentCatalogResults");
    auto *window=qobject_cast<QWindow *>(root);
    const auto target=std::find_if(rows.cbegin(),rows.cend(),[&](const QVariant &r){return r.toMap().value("slug")==project;});
    if(!query || !resultList || !window || target==rows.cend() ||
       !wait([&]{return query->property("activeFocus").toBool();},1500)) return fail(522);
    const auto key=[&](Qt::Key code){
        QKeyEvent press(QEvent::KeyPress,code,Qt::NoModifier);
        QKeyEvent release(QEvent::KeyRelease,code,Qt::NoModifier);
        QGuiApplication::sendEvent(window,&press);
        QGuiApplication::sendEvent(window,&release);
    };
    key(Qt::Key_Down);
    if(!resultList->property("activeFocus").toBool() || resultList->property("currentIndex").toInt()!=0) return fail(522);
    for(auto at=rows.cbegin();at!=target;++at) key(Qt::Key_Down);
    if(resultList->property("currentIndex").toInt()!=std::distance(rows.cbegin(),target)) return fail(522);
    key(Qt::Key_Return);
    if(!wait(idle)) return fail(522);
    const auto choices=list(map(entry->property("liveProject")).value("versions"));
    int selected=-1;
    for(int i=0;i<choices.size();++i) if(choices.at(i).toMap().value("id")==version) selected=i;
    if(selected<0 || entry->property("stage")!="catalogue" || !entry->setProperty("releaseIndex",selected) ||
       !click("packEntrySubmit") || entry->property("stage")!="release" ||
       !QMetaObject::invokeMethod(entry,"submit") || downloads.load()!=0 || library.total()!=0) return fail(523);
    QString imported,notice;
    bool ended=false,checked=false;
    QObject observer;
    QObject::connect(&library,&Library::sharedImportFinished,&observer,[&](QString id,QString message){
        imported=id;notice=message;ended=true;
    });
    QObject::connect(&library,&Library::pendingFileFinished,&observer,[&](QString id,bool yes,QString){
        checked=id==imported && yes;
    });
    if(!entry->setProperty("confirmed",true) || !click("packEntrySubmit") ||
       !wait([&]{return ended;},90000) || imported.isEmpty() || !library.verifyInstalledPendingFiles(imported) || !wait([&]{return checked;})) {
        std::fprintf(stderr,"%s\n",qUtf8Printable(notice));
        return fail(524);
    }
    const auto first=library.previewPack(imported);
    const auto store=QDir(profile).filePath("pack-catalog.json");
    QFile records(store);
    if(!records.open(QIODevice::ReadOnly)) return 525;
    const auto row=QJsonDocument::fromJson(records.readAll()).object()["packs"].toArray().at(0).toObject();
    records.close();
    const auto source=row["ManifestSource"].toObject();
    if(first["game"]!="1.20.1" || first["loader"]!="Fabric" || first["build"]!="0.18.4" ||
       first["provider"]!="Modrinth" || first.value("pendingFiles",-1).toInt()!=0 || source["Project"]!=project ||
       source["Version"]!=version || source["Sha512"]!="c93f636be2651978ff1b3b807c066cdae74c49e4b26c7ee1a4b84a10eca6fbfdbddfd7d342cff7b6c3e6f71d267efe3810310207530cbea26ef3e2d9bb41e169") return 526;
    const int firstCalls=downloads.load();
    if(firstCalls<18 || !QMetaObject::invokeMethod(entry,"showEntry") || !click("packEntryModrinth") ||
       !entry->setProperty("linkText","https://modrinth.com/modpack/adrenaline/version/"+version) ||
       !click("packEntrySubmit") || !wait(idle)) return fail(527);
    const auto pinned=list(map(entry->property("liveProject")).value("versions"));
    if(pinned.size()!=1 || pinned.first().toMap().value("id")!=version || downloads.load()!=firstCalls ||
       library.total()!=1) return fail(528);
    if(testUpdate) {
        QMetaObject::invokeMethod(entry,"close");
        const auto game=QDir(profile).filePath("instances/"+imported+"/game");
        const auto world=QDir(game).filePath("saves/Fixture/wither-check.txt");
        if(!QDir().mkpath(QFileInfo(world).absolutePath())) return 529;
        QFile save(world);
        if(!save.open(QIODevice::WriteOnly|QIODevice::NewOnly) || save.write("existing world")!=14 || !save.flush()) return 529;
        save.close();
        const auto snapshot=[](const QString &dir) {
            QDirIterator entries(dir,QDir::Files|QDir::Hidden,QDirIterator::Subdirectories);
            QMap<QString,QByteArray> files;
            while(entries.hasNext()) {
                QFile f(entries.next());
                QCryptographicHash sha(QCryptographicHash::Sha256);
                if(files.size()>=3000 || !f.open(QIODevice::ReadOnly) || !sha.addData(&f)) return QMap<QString,QByteArray>{};
                files.insert(QDir(dir).relativeFilePath(f.fileName()),sha.result());
            }
            return files;
        };
        const auto userFile=QDir(game).filePath("config/wither-user-fixture.toml");
        if(!QDir().mkpath(QFileInfo(userFile).absolutePath())) return 529;
        QFile localConfig(userFile);
        if(!localConfig.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
           localConfig.write("fixture-setting=true\n")!=21 || !localConfig.flush()) return 529;
        localConfig.close();
        const auto before=snapshot(game);
        auto *updates=root->findChild<QObject *>("packUpdates");
        const auto press=[&](const char *name){
            auto *o=updates?updates->findChild<QObject *>(name):nullptr;
            return o && o->property("enabled").toBool() && QMetaObject::invokeMethod(o,"clicked");
        };
        const auto show=[&]{return updates && QMetaObject::invokeMethod(updates,"showFor",Q_ARG(QString,imported));};
        const auto waitPhase=[&](const QString &phase){return wait([&]{return updates->property("liveJob").toString().isEmpty();},120000) && updates->property("phase")==phase;};
        if(before.isEmpty() || !show() || !press("packUpdateSubmit") || !press("packUpdateCheckPack") || !waitPhase("pack")) {
            std::fprintf(stderr,"Release check: %s\n",qUtf8Printable(updates?updates->property("notice").toString():QString{}));return 530;
        }
        const auto offered=map(map(updates->property("releaseCheckResult")).value("next"));
        const auto newest=offered.value("id").toString();
        if(newest.isEmpty() || newest==version || downloads.load()!=firstCalls || snapshot(game)!=before || library.total()!=1)
            return 531;
        // Stop the previous import observer from replacing the original pack ID.
        const auto originalId=imported;
        if(!press("packReleaseInstallSeparate") || !waitPhase("result")) {
            std::fprintf(stderr,"Release import: %s\n",qUtf8Printable(updates->property("notice").toString()));return 532;
        }
        const auto newPack=updates->property("newReleaseId").toString();
        const auto latest=library.previewPack(newPack);
        const QDir output(QDir(profile).filePath("instances/"+newPack+"/game"));
        if(newPack.isEmpty() || newPack==originalId || library.total()!=2 || latest["game"]!="1.20.1" || latest["loader"]!="Fabric" ||
           latest.value("pendingFiles",-1).toInt()!=0 || output.exists("saves/Fixture/wither-check.txt") || snapshot(game)!=before ||
           !output.exists("mods")) return 533;
        imported=originalId;
        QMetaObject::invokeMethod(updates,"close");
        const auto afterCalls=downloads.load();
        if(!show() || !press("packUpdateSubmit") || !press("packUpdateCheckPack") || !waitPhase("pack") ||
           map(updates->property("releaseCheckResult")).value("already").toString().isEmpty() || downloads.load()!=afterCalls) return 534;
        std::fprintf(stderr,"New release %s installed alongside %s; %lld old files unchanged, world not copied, duplicate offered version recognized.\n",
            qUtf8Printable(newest),qUtf8Printable(version),static_cast<long long>(before.size()));
        if(!press("packUpdateSubmit") || !waitPhase("result")) {
            std::fprintf(stderr,"In-place import: %s\n",qUtf8Printable(updates->property("notice").toString()));return 535;
        }
        if(updates->property("newReleaseId")!=originalId || library.total()!=2 ||
           library.previewPack(originalId).value("pendingFiles",-1).toInt()!=0) return 536;
        QFile newerWorld(world),newerConfig(userFile);
        if(!newerWorld.open(QIODevice::ReadOnly) || newerWorld.readAll()!="existing world" ||
           !newerConfig.open(QIODevice::ReadOnly) || newerConfig.readAll()!="fixture-setting=true\n") return 537;
        if(!records.open(QIODevice::ReadOnly)) return 538;
        auto found=false;
        for(const auto &candidate:QJsonDocument::fromJson(records.readAll()).object()["packs"].toArray()) {
            const auto o=candidate.toObject();
            if(o["Id"]==originalId && o["ManifestSource"].toObject()["Version"]==newest) found=true;
        }
        if(!found || QDir(QDir(profile).filePath("instances")).entryList({".withercc-release-backup-*"},
            QDir::Dirs|QDir::Hidden|QDir::NoDotAndDotDot).isEmpty()) return 539;
        std::puts("In-place UI verified: same pack ID and two catalogue rows, updated release pin, unchanged world and config, previous instance retained.");
    }
    std::fprintf(stderr,"Catalogue verified: %lld results, %lld exact releases, Adrenaline %s imported (%d artifact requests), pinned link resolves without downloading before confirmation.\n",
        static_cast<long long>(rows.size()),static_cast<long long>(choices.size()),qUtf8Printable(version),firstCalls);
    return 0;
}
}
