#pragma once
#include "witherfriendsui.h"
#include <QQmlEngine>

inline int testWitherChat(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                           WitherTime &service,WitherTimeFixture &fixture) {
    auto *profile=root->findChild<QObject *>("profileState");
    auto *state=root->findChild<QObject *>("friendsState");
    if(!profile || !state || !root->setProperty("currentPage",QStringLiteral("profile"))) return 321;
    int stage=0;
    bool opened=false;
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(0,&app,[&]{root->setProperty("currentPage",QStringLiteral("friends"));});
    });
    QObject::connect(&service,&WitherTime::friendsChanged,&app,[&]{
        if(opened || service.friendsRoster().isEmpty()) return;
        opened=true;
        QTimer::singleShot(0,&app,[&]{
            auto *center=activeFriends(qobject_cast<QQuickWindow *>(root));
            auto *tab=center?center->findChild<QObject *>("FriendsMessagesTab"):nullptr;
            if(fixture.chatReads || !tab || !tab->property("enabled").toBool() ||
               !QMetaObject::invokeMethod(tab,"clicked")) app.exit(322);
        });
    });
    QObject::connect(&service,&WitherTime::chatChanged,&app,[&]{
        if(stage>=2 || service.chatBusy() || !service.chatLoaded()) return;
        QTimer::singleShot(0,&app,[&]{
            auto *center=activeFriends(qobject_cast<QQuickWindow *>(root));
            auto *older=center?center->findChild<QObject *>("FriendsOlderMessages"):nullptr;
            auto *messages=center?center->findChild<QObject *>("FriendsHistoryMessages"):nullptr;
            const auto lines=service.chatLines();
            if(!fixture.valid || !center || !older || !messages || fixture.chatReads!=stage+1 ||
               messages->property("count").toInt()!=stage+1 || lines.size()!=stage+1 ||
               center->property("actionsAvailable").toBool()) {app.exit(323);return;}
            if(stage==0) {
                auto *engine=qmlEngine(center);
                // This auth fixture normally owns four packs. Exercise the
                // production no-eligible-packs path without editing that library.
                if(!engine || !center->setProperty("libraryModel",QVariant::fromValue(engine->evaluate(
                    "({total:0,runningJobs:0,queuedJobs:0,cleaningJobs:0,previewPacksExcept:function(){return [];}})")))) {
                    app.exit(330);return;
                }
                auto *attach=center->findChild<QObject *>("FriendsChatAttach");
                auto *attachmentCell=center->findChild<QObject *>("FriendsChatAttachCell");
                auto *hint=center->findChild<QObject *>("FriendsChatAttachHint");
                if(!attach || !attachmentCell || !hint || attach->property("enabled").toBool() ||
                   !attachmentCell->property("enabled").toBool() ||
                   hint->property("text").toString()!=QStringLiteral("Нет сборок, которыми можно поделиться.")) {
                    app.exit(330);return;
                }
                ++stage;
                if(lines[0].toMap()["text"]!="New chat line" || !older->property("visible").toBool() ||
                   !QMetaObject::invokeMethod(older,"clicked")) app.exit(324);
            } else {
                ++stage;
                if(lines[0].toMap()["text"]!="Older chat line" || lines[1].toMap()["text"]!="New chat line" ||
                   older->property("visible").toBool()) {app.exit(325);return;}
                fixture.pendingChat=[&]{
                    profile->setProperty("offline",true);
                    QTimer::singleShot(410,&app,[&]{
                        app.exit(fixture.valid && fixture.chatReads==3 && !service.chatLoaded() &&
                            service.chatLines().isEmpty() && !service.chatBusy()?0:326);
                    });
                };
                state->setProperty("selectedId",QStringLiteral("20200000-0000-4000-8000-000000000002"));
                if(!service.chatLines().isEmpty()) app.exit(327);
            }
        });
    });
    QTimer::singleShot(100,&app,[&]{
        auto *button=root->findChild<QObject *>("profileMicrosoft");
        if(!button || !QMetaObject::invokeMethod(button,"clicked")) app.exit(328);
    });
    QTimer::singleShot(8000,&app,[&]{app.exit(329);});
    return app.exec();
}
