#pragma once
#include <QGuiApplication>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>
#include "../src/vanillaclientcontrol.h"

inline int verifyOfflineUI(QGuiApplication &app,QObject *root,VanillaClientControl &client,Library &library,std::atomic_int &requests,const QString &scope) {
    auto *page=root->findChild<QObject *>("libraryPage");
    const auto choices=library.previewPacksExcept(QString{});
    if(!page || choices.size()!=1) return 201;
    const auto id=choices.front().toMap().value("id").toString();
    if(!client.preparedFiles(id) || !client.offlineReady(id)) return 202;
    page->setProperty("selectedKey",id);
    int stage=0, onlineStarts=0, onlineEnds=0;
    QObject::connect(&client,&VanillaClientControl::gameStarted,&app,[&]{++onlineStarts;});
    QObject::connect(&client,&VanillaClientControl::gameEnded,&app,[&]{++onlineEnds;});
    QTimer tick; tick.setInterval(100);
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        const auto fail=[&](int rc){
            std::fprintf(stderr,"offline GUI step=%d HTTP calls=%d start=%d end=%d notice=%s\n",
                  stage,int(requests),onlineStarts,onlineEnds,qUtf8Printable(client.notice()));
            app.exit(rc);
        };
        auto *choice=root->findChild<QObject *>("libraryOfflineEntry");
        auto *primary=root->findChild<QObject *>("clientPrimaryPackAction");
        auto *form=root->findChild<QObject *>("offlineGameProfile");
        auto *input=root->findChild<QObject *>("offlineGameNickname");
        auto *save=root->findChild<QObject *>("offlineGameSave");
        if(!choice || !primary || !form || !input || !save) {fail(203);return;}
        if(stage==0) {
            if(!choice->property("visible").toBool() || !QMetaObject::invokeMethod(choice,"clicked")) {fail(204);return;}
        } else if(stage==1) {
            if(!form->property("visible").toBool() || save->property("enabled").toBool()) {fail(205);return;}
            input->setProperty("text","Local_Wither");
            if(!save->property("enabled").toBool() || !QMetaObject::invokeMethod(save,"clicked")) {fail(206);return;}
        } else if(stage==2) {
            if(!page->property("offlineProfileReady").toBool() || primary->property("text").toString()!=QStringLiteral("Играть локально") ||
               !QMetaObject::invokeMethod(primary,"clicked")) {fail(207);return;}
        } else {
            if(client.playtimeTarget() || requests || onlineStarts || onlineEnds) {fail(208);return;}
            if(client.busy() || !client.runningId().isEmpty()) return;
            const QDir folder(QDir(scope).filePath("instances/"+id+"/wither-journals"));
            const auto logs=folder.entryList({"client-*.log"},QDir::Files);
            if(logs.size()!=1) {fail(209);return;}
            QFile log(folder.filePath(logs.first()));
            if(!log.open(QIODevice::ReadOnly) || !log.readAll().contains("offline verified")) {fail(210);return;}
            if(QFileInfo::exists(QDir(scope).filePath("playtime-receipts"))) {fail(211);return;}
            std::printf("Offline pack: nickname dialog, prepared Minecraft JAR, guarded Java args, zero metadata calls and zero online session signals.\n");
            app.exit(0);return;
        }
        ++stage;
    });
    QTimer::singleShot(30000,&app,[&]{app.exit(212);});
    tick.start();
    return app.exec();
}
