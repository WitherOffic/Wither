#pragma once
#include "witherchatui.h"

inline int testWitherSend(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                           WitherTime &service,WitherTimeFixture &fixture) {
    if(!root->setProperty("currentPage",QStringLiteral("profile"))) return 331;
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
            if(!tab || !QMetaObject::invokeMethod(tab,"clicked")) app.exit(332);
        });
    });
    QObject::connect(&service,&WitherTime::chatChanged,&app,[&]{
        if(stage>=4 || service.chatBusy() || !service.chatLoaded()) return;
        QTimer::singleShot(0,&app,[&]{
            auto *center=activeFriends(qobject_cast<QQuickWindow *>(root));
            auto *button=center?center->findChild<QObject *>("FriendsSendMessage"):nullptr;
            auto *compose=center?center->findChild<QObject *>("friendsChatInput"):nullptr;
            if(!button || !compose || !fixture.valid || fixture.chatSends!=stage) {app.exit(333);return;}
            const auto draft=compose->property("text").toString();
            const auto lines=service.chatLines();
            if(stage==0) {
                if(!compose->setProperty("text",QStringLiteral("  Synthetic <message> ❤️  "))) {app.exit(334);return;}
            } else if(stage==1) {
                if(draft.trimmed()!="Synthetic <message> ❤️" || service.chatNotice().isEmpty() || lines.size()!=1) {app.exit(335);return;}
            } else if(stage==2) {
                if(!draft.isEmpty() || !service.chatNotice().isEmpty() || lines.size()!=2 ||
                   lines.last().toMap().value("text")!="Synthetic <message> ❤️" ||
                   !compose->setProperty("text",QStringLiteral("Synthetic <message> ❤️"))) {app.exit(336);return;}
            } else {
                if(draft.trimmed()!="Synthetic <message> ❤️" || service.chatNotice().isEmpty() || lines.size()!=2 ||
                   fixture.knownSendId.isEmpty() || fixture.otherSendId.isEmpty() ||
                   fixture.knownSendId==fixture.otherSendId) {app.exit(337);return;}
                ++stage;
                app.quit();
                return;
            }
            ++stage;
            if(!button->property("enabled").toBool() || !QMetaObject::invokeMethod(button,"clicked") ||
               !service.chatSending() || service.sendChat("Synthetic <message> ❤️")) app.exit(338);
        });
    });
    QTimer::singleShot(100,&app,[&]{
        auto *button=root->findChild<QObject *>("profileMicrosoft");
        if(!button || !QMetaObject::invokeMethod(button,"clicked")) app.exit(339);
    });
    QTimer::singleShot(8000,&app,[&]{app.exit(340);});
    return app.exec();
}
