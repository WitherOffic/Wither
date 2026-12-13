#pragma once
#include "withersendui.h"
#include <QQuickItem>

inline int testWitherReceipts(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                              WitherTime &service,WitherTimeFixture &fixture) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    if(!window || !root->setProperty("currentPage",QStringLiteral("profile"))) return 341;
    int stage=0;
    bool opened=false,receipt=false;
    const auto tabMessages=[&]{
        auto *center=activeFriends(window);
        auto *button=center?center->findChild<QObject *>("FriendsMessagesTab"):nullptr;
        return button && QMetaObject::invokeMethod(button,"clicked");
    };
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(0,&app,[&]{
            window->requestActivate();
            root->setProperty("currentPage",QStringLiteral("friends"));
        });
    });
    QObject::connect(&service,&WitherTime::friendsChanged,&app,[&]{
        if(opened || service.friendsRoster().isEmpty()) return;
        opened=true;
        QTimer::singleShot(0,&app,[&]{
            if(fixture.readWrites || !tabMessages()) app.exit(342);
        });
    });
    QObject::connect(&service,&WitherTime::chatChanged,&app,[&]{
        if(stage>=2 || service.chatBusy() || !service.chatLoaded()) return;
        auto *center=activeFriends(window);
        if(!center) {app.exit(343);return;}
        if(stage==0) {
            ++stage;
            if(fixture.readWrites || !QMetaObject::invokeMethod(center,"navigate",Q_ARG(int,1))) {app.exit(344);return;}
            QTimer::singleShot(350,&app,[&]{
                if(fixture.readWrites || !tabMessages()) app.exit(345);
            });
        } else {
            ++stage;
            QTimer::singleShot(100,&app,[&]{
                auto search=[](auto &self,QQuickItem *item)->bool {
                    if(!item) return false;
                    if(item->objectName()=="FriendsChatReadMark" && item->isVisible() &&
                       item->property("text").toString()==QStringLiteral("✓✓")) return true;
                    for(auto *child:item->childItems()) if(self(self,child)) return true;
                    return false;
                };
                if(!search(search,window->contentItem())) app.exit(346);
            });
        }
    });
    fixture.onReadWrite=[&]{
        if(stage!=2 || receipt || !fixture.valid || !window->isActive()) {app.exit(347);return;}
        receipt=true;
        QTimer::singleShot(140,&app,[&]{
            auto *center=activeFriends(window);
            auto *refresh=center?center->findChild<QObject *>("FriendsRefresh"):nullptr;
            if(!refresh || !QMetaObject::invokeMethod(refresh,"clicked")) {app.exit(348);return;}
            QTimer::singleShot(500,&app,[&]{
                app.exit(receipt && fixture.valid && fixture.readWrites==1 && fixture.chatReads>=3?0:349);
            });
        });
    };
    QTimer::singleShot(100,&app,[&]{
        auto *button=root->findChild<QObject *>("profileMicrosoft");
        if(!button || !QMetaObject::invokeMethod(button,"clicked")) app.exit(350);
    });
    QTimer::singleShot(7800,&app,[&]{app.exit(351);});
    return app.exec();
}
