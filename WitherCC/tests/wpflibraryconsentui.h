#pragma once
#include "../src/library.h"
#include <QElapsedTimer>
#include <QFile>
#include <QDir>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>

inline int testWpfAutomaticUpgrade(QGuiApplication &app,QObject *root,Library &library,const QString &source,const QString &data) {
    if(QFileInfo(data).fileName()!="WitherCCData" || QFileInfo(data).absolutePath()!=QFileInfo(source).absolutePath() ||
       !QFileInfo(QFileInfo(data).absolutePath()).fileName().startsWith("wpf-consent-fixture-")) return 200;
    if(root->findChild<QObject *>("wpfMigrationConsent")) return 201;
    bool showedMigration=false;
    const auto hook=QObject::connect(&library,&Library::cloneChanged,&app,[&] {
        if(library.wpfImportRunning() && !library.wpfImportStatus().isEmpty()) showedMigration=true;
    });
    QElapsedTimer clock;
    clock.start();
    while((library.total()!=1 || library.cloneBusy()) && clock.elapsed()<12000) {
        app.processEvents();
        QThread::msleep(8);
    }
    if(library.total()!=1 || library.cloneBusy() || root->findChild<QObject *>("wpfMigrationConsent")) return 202;
    QObject::disconnect(hook);
    auto *footer=root->findChild<QObject *>("launcherFooterNotice");
    auto *cancel=root->findChild<QObject *>("cancelWpfImport");
    if(!showedMigration || !footer || !cancel || cancel->property("visible").toBool() ||
       library.wpfImportRunning() || !library.wpfImportStatus().isEmpty() ||
       library.wpfImportNotice().isEmpty() || footer->property("text").toString()!=library.wpfImportNotice()) return 210;
    const QString id="09fbb610-4809-4edd-a3c8-6ab1ba3c72f0";
    if(library.previewPack(id).value("name").toString()!="WPF fixture") return 206;
    QFile src(QDir(source).filePath("data/game/instances/Legacy Pack/game/saves/Test/level.dat"));
    QFile dst(QDir(data).filePath("instances/"+id+"/game/saves/Test/level.dat"));
    if(!src.open(QIODevice::ReadOnly)||!dst.open(QIODevice::ReadOnly)||src.readAll()!="test world"||dst.readAll()!="test world") return 207;
    const auto index=QDir(data).filePath("pack-catalog.json");
    QFile before(index);
    if(!before.open(QIODevice::ReadOnly)) return 208;
    const auto original=before.readAll();
    before.close();
    library.startWpfUpgradeImport(source);
    if(library.cloneBusy() || library.total()!=1 || !before.open(QIODevice::ReadOnly) || before.readAll()!=original) return 209;
    clock.restart();
    while(!library.wpfImportNotice().isEmpty() && clock.elapsed()<8000) {
        app.processEvents();
        QThread::msleep(8);
    }
    app.processEvents();
    if(!library.wpfImportNotice().isEmpty() || !footer->property("text").toString().isEmpty()) return 211;
    before.close(); // Windows must be able to replace the catalogue for the next import.
    // A compatible pack and an unavailable pack after an already imported row.
    const auto writeIndex=[&](const QJsonArray &rows) {
        QFile catalog(QDir(source).filePath("data/game/instances.json"));
        const auto bytes=QJsonDocument(rows).toJson();
        return catalog.open(QIODevice::WriteOnly|QIODevice::Truncate) && catalog.write(bytes)==bytes.size() && catalog.flush();
    };
    const QString extra="05ac00fd-907d-4c54-9865-9a9fc57bf11a";
    const QString omitted="b7bdcab6-3ad7-45e0-96b6-65a0e44d841f";
    const auto row=[](const QString &id,const QString &name,const QString &folder) {
        return QJsonObject{{"Id",id},{"Name",name},{"Folder",folder},{"Minecraft","1.21.1"},{"Loader","Vanilla"}};
    };
    const QJsonArray rows{row(id,"WPF fixture","Legacy Pack"),
        row(extra,"WPF extra fixture","Extra Pack"),row(omitted,"WPF unavailable fixture","Unavailable Pack")};
    const auto extraGame=QDir(source).filePath("data/game/instances/Extra Pack/game");
    if(!QDir().mkpath(extraGame) || !writeIndex(rows)) return 212;
    library.startWpfUpgradeImport(source);
    clock.restart();
    while((library.total()!=2 || library.cloneBusy()) && clock.elapsed()<12000) {
        app.processEvents();
        QThread::msleep(8);
    }
    app.processEvents();
    if(library.total()!=2 || library.cloneBusy() || !library.previewPack(omitted).isEmpty() ||
       library.wpfImportNotice()!=Library::tr("Из WPF перенесено сборок: %1. Не перенесено: %2. Оригиналы на месте.").arg(1).arg(1) ||
       footer->property("text").toString()!=library.wpfImportNotice()) {
        std::fprintf(stderr,"Partial import test: total=%d busy=%d notice=%s\n",library.total(),int(library.cloneBusy()),qUtf8Printable(library.wpfImportNotice()));
        return 213;
    }
    library.startWpfUpgradeImport(source);
    app.processEvents();
    if(library.total()!=2 || library.cloneBusy() ||
       library.wpfImportNotice()!=Library::tr("Сборок WPF не перенесено: %1. Оригиналы на месте.").arg(1)) return 214;
    std::puts("PASS missing WPF entry is reported on partial import and retry, without counting duplicated IDs.");
    std::puts("PASS migration footer stops showing progress, reports success, and dismisses itself.");
    std::puts("PASS C++ opened without a migration dialog, brought over the old world automatically, and left both the source and next opening intact.");
    return 0;
}
