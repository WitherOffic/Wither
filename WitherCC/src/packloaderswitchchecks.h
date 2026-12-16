#pragma once
#include "creationversions.h"
#include "library.h"
#include "packfiles.h"
#include "packshareruntime.h"
#include "vanillaclientcontrol.h"
#include <QEventLoop>
#include <QFile>
#include <QQuickWindow>
#include <QQuickItem>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTimer>

namespace PackLoaderSwitchChecks {
inline QObject *visualChild(QQuickItem *parent, QLatin1String name) {
    if(!parent) return nullptr;
    if(parent->objectName()==name) return parent;
    for(auto *child:parent->childItems()) if(auto *found=visualChild(child,name)) return found;
    return nullptr;
}
inline int run(QQuickWindow *window) {
    QTemporaryDir tmp;
    if(!tmp.isValid()) return 801;
    const auto root=QFileInfo(tmp.path()).canonicalFilePath();
    if(root.isEmpty()) return 802;
    const auto index=QDir(root).filePath("catalog.json");
    Library library;
    if(!library.setOwnedPath(index)) return 803;
    const auto id=library.addPreviewPack("Loader switch fixture","1.21.1","NeoForge","21.1.209","",false);
    if(id.isEmpty() || !library.savePackSettingsWithBackups(id,"Loader switch fixture",6656,4)) return 804;
    const auto instance=library.ensurePackFolder(id);
    if(instance.isEmpty()) return 805;
    const auto write=[&](const QString &rel,const QByteArray &bytes) {
        QFile out(QDir(instance).filePath(rel));
        return QDir().mkpath(QFileInfo(out).absolutePath()) && out.open(QIODevice::WriteOnly|QIODevice::NewOnly) &&
               out.write(bytes)==bytes.size() && out.flush();
    };
    const auto read=[&](const QString &rel) {
        QFile input(QDir(instance).filePath(rel));
        return input.open(QIODevice::ReadOnly)?input.readAll():QByteArray{};
    };
    if(!write("game/saves/test/level.dat","world") || !write("game/mods/fixture.jar","mod") ||
       !write("game/config/test.txt","config") || !write("game/options.txt","options") ||
       !write("game/versions/1.21.1/1.21.1.json","previous metadata") ||
       !write("game/wither-neoforge-client.json","previous marker") ||
       !QDir().mkpath(QDir(instance).filePath("game/assets/objects"))) return 806;
    VanillaClientControl client(library,root);
    if(!client.preparedFiles(id)) return 807;
    CreationVersions versions(false,true,nullptr,[](const QUrl &url,qint64,ContentTransfer &)->QByteArray {
        if(url.host()!="maven.neoforged.net") return {};
        return R"(<metadata><versioning><versions><version>21.1.209</version><version>21.1.267</version><version>21.1.268</version></versions></versioning></metadata>)";
    });
    auto *dialog=window->findChild<QObject *>("packDialog");
    if(!dialog) return 808;
    const auto wait=[](int ms) { QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit); loop.exec(); };
    const auto set=[&](const char *name,const QVariant &value) { dialog->setProperty(name,value); };
    const auto oldLibrary=dialog->property("libraryModel"), oldVersions=dialog->property("versionCatalog"),
               oldControl=dialog->property("clientControl");
    const auto restore=qScopeGuard([&]{
        QMetaObject::invokeMethod(dialog,"close");
        set("libraryModel",oldLibrary); set("versionCatalog",oldVersions); set("clientControl",oldControl);
    });
    set("libraryModel",QVariant::fromValue(static_cast<QObject *>(&library)));
    set("versionCatalog",QVariant::fromValue(static_cast<QObject *>(&versions)));
    set("clientControl",QVariant::fromValue(static_cast<QObject *>(&client)));
    set("packId",id); set("packName","Loader switch fixture"); set("minecraft","1.21.1"); set("loader","NeoForge"); set("memoryMiB",6656);
    if(!QMetaObject::invokeMethod(dialog,"show",Q_ARG(QVariant,QVariant("settings")))) return 809;
    wait(50);
    const auto find=[&](const char *name) {
        if(auto *object=window->findChild<QObject *>(name)) return object;
        return visualChild(window->contentItem(),QLatin1String(name));
    };
    auto *tab=find("packLoaderTab");
    if(!tab || !QMetaObject::invokeMethod(tab,"clicked") || dialog->property("section").toInt()!=5) return 810;
    QElapsedTimer clock; clock.start(); while(versions.busy() && clock.elapsed()<3000) wait(15);
    if(versions.busy() || versions.canInstallBuild("21.1.267") || !versions.canInstallBuild("21.1.268")) return 811;
    auto *choice=find("packLoaderBuildChoice");
    auto *request=find("requestPackLoaderBuild");
    auto *confirm=find("confirmPackLoaderBuild");
    if(!choice || !request || !confirm || choice->property("count").toInt()!=2 ||
       !QMetaObject::invokeMethod(choice,"activated",Q_ARG(int,0)) ||
       dialog->property("selectedLoaderBuild")!="21.1.268" || !QMetaObject::invokeMethod(request,"clicked") ||
       !dialog->property("confirmLoaderBuild").toBool() ||
       library.previewPack(id)["build"]!="21.1.209" || !client.preparedFiles(id)) return 812;
    if(!QMetaObject::invokeMethod(confirm,"clicked") || dialog->property("loaderBuild")!="21.1.268" ||
       client.busy() || client.liveGame() || client.preparedFiles(id) || !client.canPrepare(id)) return 813;
    if(client.changeLoaderBuild(id,"1.21.2","NeoForge","21.1.268","21.1.209",&versions) ||
       client.changeLoaderBuild(id,"1.21.1","NeoForge","21.1.209","21.1.268",&versions) ||
       client.changeLoaderBuild(id,"1.21.1","NeoForge","21.1.268","21.1.267",&versions)) return 814;
    Library reopened;
    if(!reopened.setOwnedPath(index)) return 815;
    const auto row=reopened.previewPack(id);
    if(row["build"]!="21.1.268" || row["loader"]!="NeoForge" || row["game"]!="1.21.1" ||
       row["memory"].toInt()!=6656 || row["backupDays"].toInt()!=4 ||
       !row["switchedRuntime"].toBool() || row["prepared"].toBool() ||
       read("game/saves/test/level.dat")!="world" || read("game/mods/fixture.jar")!="mod" ||
       read("game/config/test.txt")!="config" || read("game/options.txt")!="options" ||
       read("game/wither-neoforge-client.json")!="previous marker" ||
       QFileInfo::exists(PackShareRuntime::path(instance,"1.21.1","NeoForge","21.1.268"))) return 816;
    return 0;
}
}
