#pragma once
#include "withernickui.h"

inline int testWitherPublicFriend(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                                  WitherTime &service,WitherTimeFixture &fixture) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    auto *dialog=root->findChild<QObject *>("profileDialog");
    auto *social=root->findChild<QObject *>("friendsState");
    if(!window || !dialog || !social || !root->setProperty("currentPage",QStringLiteral("profile"))) return 399;
    int stage=0;
    bool started=false;
    const auto click=[&]{
        auto *center=activeFriends(window);
        auto *button=center?center->findChild<QObject *>("FriendsProfileButton"):nullptr;
        return button && button->property("enabled").toBool() && QMetaObject::invokeMethod(button,"clicked");
    };
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(0,&app,[&]{root->setProperty("currentPage",QStringLiteral("friends"));});
    });
    QObject::connect(&service,&WitherTime::friendsChanged,&app,[&]{
        if(started || service.friendsRoster().isEmpty()) return;
        started=true;
        QTimer::singleShot(80,&app,[&]{
            if(service.openPublicFriend("20200000-0000-4000-8000-000000000099") || !click()) app.exit(400);
        });
    });
    QTimer tick;
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        const auto data=service.publicFriend();
        const auto notice=service.publicFriendNotice();
        if(stage==0 && !data.isEmpty()) {
            if(data.value("nick")!="Hermit" || data.value("level").toInt()!=2 || data.value("xp").toInt()!=350 ||
               data.value("total")!=QStringLiteral("0 сек") || data.value("week").toList().size()!=7 ||
               data.value("awards").toStringList()!=QStringList{"friend-first"} ||
               !dialog->property("publicContent").toBool() || !dialog->property("visible").toBool()) {
                app.exit(401);return;
            }
            stage=1;
            QMetaObject::invokeMethod(dialog,"close");
        } else if(stage==1 && !dialog->property("visible").toBool() && data.isEmpty()) {
            social->setProperty("selectedId",QStringLiteral("20200000-0000-4000-8000-000000000002"));
            stage=2;
            if(!click()) app.exit(402);
        } else if(stage==2 && notice.contains(QStringLiteral("закрыт"))) {
            if(!data.isEmpty() || dialog->property("publicContent").toBool()) {app.exit(403);return;}
            stage=3;
            QMetaObject::invokeMethod(dialog,"close");
        } else if(stage==3 && !dialog->property("visible").toBool() && notice.isEmpty()) {
            social->setProperty("selectedId",QStringLiteral("20200000-0000-4000-8000-000000000001"));
            stage=4;
            if(!click()) app.exit(404);
        } else if(stage==4 && notice.contains(QStringLiteral("Не удалось загрузить"))) {
            if(!data.isEmpty() || dialog->property("publicContent").toBool()) {app.exit(405);return;}
            stage=5;
            QMetaObject::invokeMethod(dialog,"close");
        } else if(stage==5 && !dialog->property("visible").toBool() && notice.isEmpty()) {
            stage=6;
            if(!click()) app.exit(406);
        }
    });
    fixture.pendingPublic=[&]{
        if(stage!=6) {app.exit(407);return;}
        service.setActive(false);
        QMetaObject::invokeMethod(dialog,"close");
        QTimer::singleShot(550,&app,[&]{
            if(fixture.valid && fixture.publicReads==4 && service.publicFriend().isEmpty() &&
               service.publicFriendNotice().isEmpty() && !dialog->property("visible").toBool()) {
                std::fprintf(stderr,"Public profile: zero playtime, rank XP, 404, mismatched nickname and delayed response after leaving verified.\n");
                app.exit(0);
            } else app.exit(408);
        });
    };
    tick.start(30);
    QTimer::singleShot(100,&app,[&]{
        auto *button=root->findChild<QObject *>("profileMicrosoft");
        if(!button || !QMetaObject::invokeMethod(button,"clicked")) app.exit(409);
    });
    QTimer::singleShot(10000,&app,[&]{std::fprintf(stderr,"Public profile stage %d, requests %d\n",stage,fixture.publicReads);app.exit(410);});
    return app.exec();
}
