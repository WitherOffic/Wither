#pragma once
#include "witherunreadui.h"

inline int testWitherNickname(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                              WitherTime &service,WitherTimeFixture &fixture) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    auto *profile=root->findChild<QObject *>("profileState");
    if(!window || !profile || !root->setProperty("currentPage",QStringLiteral("profile"))) return 360;
    int stage=0;
    bool opened=false;
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(0,&app,[&]{root->setProperty("currentPage",QStringLiteral("friends"));});
    });
    QObject::connect(&service,&WitherTime::friendsChanged,&app,[&]{
        if(opened || service.friendsRoster().isEmpty()) return;
        opened=true;
        QTimer::singleShot(0,&app,[&]{
            auto *center=activeFriends(window);
            auto *open=center?center->findChild<QObject *>("FriendsFindPlayer"):nullptr;
            if(!open || !open->property("enabled").toBool() || !QMetaObject::invokeMethod(open,"clicked")) {app.exit(361);return;}
            auto *dialog=center->findChild<QObject *>("friendsDialog");
            auto *field=dialog?dialog->findChild<QObject *>("friendsDialogField"):nullptr;
            auto *submit=dialog?dialog->findChild<QObject *>("FriendsNicknameSubmit"):nullptr;
            auto *search=dialog?dialog->findChild<QObject *>("FriendsNicknameSearch"):nullptr;
            if(!field || !submit || !search || !dialog->property("visible").toBool() ||
               !field->setProperty("text",QStringLiteral("Bad!")) || search->property("enabled").toBool() || submit->property("enabled").toBool() ||
               service.findNickname() || fixture.nickFinds || fixture.nickSends) {app.exit(362);return;}
            field->setProperty("text",QStringLiteral("MissingOne"));
            stage=1;
            if(!QMetaObject::invokeMethod(search,"clicked")) app.exit(363);
        });
    });
    QObject::connect(&service,&WitherTime::nicknameChanged,&app,[&]{
        if(!stage || stage>=5 || service.nicknameBusy() ||
           (service.nicknameNotice().isEmpty() && service.nicknameResult().isEmpty())) return;
        QTimer::singleShot(0,&app,[&]{
            auto *center=activeFriends(window);
            auto *dialog=center?center->findChild<QObject *>("friendsDialog"):nullptr;
            auto *field=dialog?dialog->findChild<QObject *>("friendsDialogField"):nullptr;
            auto *submit=dialog?dialog->findChild<QObject *>("FriendsNicknameSubmit"):nullptr;
            auto *search=dialog?dialog->findChild<QObject *>("FriendsNicknameSearch"):nullptr;
            if(!fixture.valid || !field || !submit || !search) {app.exit(364);return;}
            if(stage==1) {
                if(!service.nicknameResult().isEmpty() || fixture.nickFinds!=1 || fixture.nickSends ||
                   !service.nicknameNotice().contains(QStringLiteral("не найден"))) {app.exit(365);return;}
                field->setProperty("text",QStringLiteral("qtFriend"));
            } else if(stage==2) {
                if(service.nicknameResult().value("nick")!="QTFriend" || fixture.nickFinds!=2 || fixture.nickSends ||
                   submit->property("text").toString()!=QStringLiteral("Отправить заявку")) {app.exit(366);return;}
            } else if(stage==3) {
                if(fixture.nickSends!=1 || service.nicknameResult().value("relationship")!="none" ||
                   !service.nicknameNotice().contains(QStringLiteral("не подтверждена"))) {app.exit(367);return;}
            } else {
                if(fixture.nickSends!=2 || service.nicknameResult().value("relationship")!="pending" ||
                   submit->property("enabled").toBool() || service.sendNicknameRequest()) {app.exit(368);return;}
                fixture.pendingNick=[&]{
                    profile->setProperty("offline",true);
                    QTimer::singleShot(400,&app,[&]{
                        app.exit(fixture.valid && fixture.nickFinds==3 && fixture.nickSends==2 &&
                            service.nicknameResult().isEmpty() && !service.nicknameBusy()?0:369);
                    });
                };
                field->setProperty("text",QStringLiteral("CloseTest"));
            }
            const auto sent=stage==2 || stage==3;
            ++stage;
            auto *action=sent?submit:search;
            if(!action->property("enabled").toBool() || !QMetaObject::invokeMethod(action,"clicked") ||
               (sent && (!service.nicknameSending() || service.sendNicknameRequest()))) app.exit(370);
        });
    });
    QTimer::singleShot(100,&app,[&]{
        auto *button=root->findChild<QObject *>("profileMicrosoft");
        if(!button || !QMetaObject::invokeMethod(button,"clicked")) app.exit(371);
    });
    QTimer::singleShot(8500,&app,[&]{app.exit(372);});
    return app.exec();
}
