#pragma once
#include "withertimefixture.h"
#include "../src/withertime.h"
#include <QGuiApplication>
#include <QTimer>
#include "../src/friendschecks.h"
#include <QJSValue>

inline int testWitherFriends(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                             WitherTime &service,WitherTimeFixture &fixture) {
    auto *profile=root->findChild<QObject *>("profileState");
    auto *state=root->findChild<QObject *>("friendsState");
    if(!profile || !state || !root->setProperty("currentPage",QStringLiteral("profile"))) return 310;
    service.enableFriendsPulse();
    QTimer pulseCheck;
    pulseCheck.setInterval(20);
    QObject::connect(&pulseCheck,&QTimer::timeout,&app,[&]{
        if(fixture.friendsReads!=0) {app.exit(311);return;}
        const auto identity=auth.launchIdentity();
        if(!identity || !service.mayReportGameTitle(identity->id)) return;
        if(fixture.presencePulses!=1 || !fixture.valid ||
           root->property("currentPage").toString()!="profile") {app.exit(322);return;}
        pulseCheck.stop();
        root->setProperty("currentPage",QStringLiteral("friends"));
    });
    bool verified=false;
    int stage=0;
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        pulseCheck.start();
    });
    QObject::connect(&service,&WitherTime::friendsChanged,&app,[&]{
        if(stage>=3 || service.friendsBusy() || !fixture.friendsReads) return;
        QTimer::singleShot(0,&app,[&]{
            auto *center=activeFriends(qobject_cast<QQuickWindow *>(root));
            auto *refresh=center?center->findChild<QObject *>("FriendsRefresh"):nullptr;
            auto *chat=center?center->findChild<QObject *>("FriendsMessagesTab"):nullptr;
            auto *title=center?center->findChild<QObject *>("FriendsActivityTitle"):nullptr;
            if(!fixture.valid || !center || !refresh || !chat || !title ||
               !refresh->property("enabled").toBool() || chat->property("enabled").toBool()!=(stage==0) ||
               center->property("actionsAvailable").toBool()) {app.exit(312);return;}
            const auto identity=auth.launchIdentity();
            if(!identity || service.mayReportGameTitle(identity->id)!=(stage==1) ||
               service.mayReportGameTitle(QString(32,QLatin1Char('f')))) {app.exit(321);return;}
            const auto body=service.friendsRoster();
            const auto rows=body.value("friends").toList();
            if(stage==0) {
                if(rows.size()!=2 || !center->property("available").toBool() ||
                   title->property("text").toString()!="Hermit pack" ||
                   !title->property("visible").toBool() ||
                   fixture.rosterProgressReads!=1 || rows[0].toMap()["level"].toInt()!=2 ||
                   rows[1].toMap()["status"]!="hidden" || rows[1].toMap().contains("total") || rows[1].toMap().contains("level") ||
                   state->property("activityVisible").toBool() || state->property("onlineCount").toInt()!=1) {app.exit(313);return;}
                state->setProperty("onlineOnly",true);
                const auto filter=state->property("filtered").value<QJSValue>();
                if(filter.property("length").toInt()!=1) {app.exit(314);return;}
            } else if(stage==1) {
                if(!rows.isEmpty() || body.isEmpty() || !center->property("available").toBool()) {app.exit(315);return;}
            } else {
                if(!body.isEmpty() || service.friendsNotice().isEmpty() || center->property("available").toBool()) {app.exit(316);return;}
                fixture.pendingFriends=[&]{
                    profile->setProperty("offline",true);
                    QTimer::singleShot(420,&app,[&]{
                        verified=fixture.friendsReads==4 && service.friendsRoster().isEmpty() && !service.friendsBusy();
                        app.exit(verified?0:317);
                    });
                };
            }
            ++stage;
            if(!QMetaObject::invokeMethod(refresh,"clicked")) app.exit(318);
        });
    });
    QTimer::singleShot(100,&app,[&]{
        auto *button=root->findChild<QObject *>("profileMicrosoft");
        if(!button || !QMetaObject::invokeMethod(button,"clicked")) app.exit(319);
    });
    QTimer::singleShot(7000,&app,[&]{app.exit(320);});
    return app.exec();
}
