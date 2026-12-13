#pragma once
#include "witherreceiptsui.h"

inline int testWitherUnread(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                            WitherTime &service,WitherTimeFixture &fixture) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    auto *profile=root->findChild<QObject *>("profileState");
    auto *social=root->findChild<QObject *>("friendsState");
    if(!window || !profile || !social || !root->setProperty("currentPage",QStringLiteral("profile")) ||
       !social->setProperty("query",QStringLiteral("does not match")) ||
       !social->setProperty("onlineOnly",true) ||
       !social->setProperty("selectedId",QStringLiteral("20200000-0000-4000-8000-000000000002"))) return 352;
    fixture.unreadLiveFixture=true;
    int stage=0;
    bool opened=false;
    const auto hasBadge=[](auto &self,QQuickItem *item,const QString &value)->bool {
        if(!item) return false;
        if(item->objectName()=="friendUnreadBadge" && item->isVisible() &&
           item->property("text").toString()==value) return true;
        for(auto *child:item->childItems()) if(self(self,child,value)) return true;
        return false;
    };
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        window->requestActivate();
    });
    QObject::connect(&service,&WitherTime::unreadChanged,&app,[&]{
        if(stage>=2) return;
        QTimer::singleShot(0,&app,[&]{
            auto *badge=root->findChild<QObject *>("witherUnreadBadge");
            if(stage==0) {
                auto *open=root->findChild<QObject *>("witherNotifications");
                if(!fixture.valid || fixture.unreadReads!=1 || !badge || !badge->property("visible").toBool() ||
                   badge->property("text").toString()!="99+" || !open || fixture.readWrites ||
                   root->property("currentPage").toString()!="profile") {app.exit(353);return;}
                ++stage;
                if(!QMetaObject::invokeMethod(open,"clicked")) { app.exit(354); return; }
                QTimer::singleShot(40,&app,[&]{
                    auto *menu=root->findChild<QObject *>("FriendsNotificationMenu");
                    auto *notice=menu?menu->findChild<QObject *>("NoticeChat-20200000-0000-4000-8000-000000000001"):nullptr;
                    if(!notice) notice=root->findChild<QObject *>("NoticeChat-20200000-0000-4000-8000-000000000001");
                    if(!menu || !menu->property("visible").toBool() ||
                       root->property("currentPage").toString()!="profile" || fixture.chatReads || !notice ||
                       notice->property("text").toString()!=QStringLiteral("Hermit  ·  68") ||
                       !QMetaObject::invokeMethod(notice,"triggered")) {app.exit(354);return;}
                    QMetaObject::invokeMethod(menu,"close");
                });
            } else {
                if(!fixture.valid || fixture.unreadReads!=3 || fixture.readWrites!=1 || !badge ||
                   badge->property("text").toString()!="37" ||
                   hasBadge(hasBadge,window->contentItem(),"68") || !hasBadge(hasBadge,window->contentItem(),"37")) {
                    app.exit(355);return;
                }
                ++stage;
                fixture.pendingUnread=[&]{
                    profile->setProperty("offline",true);
                    QTimer::singleShot(400,&app,[&]{
                        app.exit(fixture.valid && fixture.unreadReads==6 && fixture.readWrites==1 && !service.unreadTotal() &&
                            service.unreadByPeer().isEmpty() && service.unreadConversations().isEmpty() &&
                            root->property("notificationPeer").toString().isEmpty()?0:356);
                    });
                };
            }
        });
    });
    QTimer follow;
    QObject::connect(&follow,&QTimer::timeout,&app,[&]{
        if(stage!=2 || !fixture.unreadChangedReceipt || fixture.unreadReads<5) return;
        bool read=false;
        for(const auto &row:service.chatLines()) {
            const auto line=row.toMap();
            if(line.value("text").toString()=="Read outgoing") read=line.value("read").toBool();
        }
        if(!read) return;
        follow.stop();
        auto *center=activeFriends(window);
        if(!fixture.valid || fixture.readWrites!=1 || service.unreadTotal()!=37 ||
           !center || !center->setProperty("tab",0)) app.exit(360);
    });
    follow.start(25);
    QObject::connect(&service,&WitherTime::friendsChanged,&app,[&]{
        if(opened || service.friendsRoster().isEmpty()) return;
        opened=true;
        QTimer::singleShot(40,&app,[&]{
            auto *center=activeFriends(window);
            if(!center || center->property("tab").toInt()!=2 ||
               center->property("activeFriend").toString()!="20200000-0000-4000-8000-000000000001" ||
               !social->property("query").toString().isEmpty() || social->property("onlineOnly").toBool() ||
               !root->property("notificationPeer").toString().isEmpty() ||
               !hasBadge(hasBadge,window->contentItem(),"68") || !hasBadge(hasBadge,window->contentItem(),"37"))
                app.exit(357);
        });
    });
    QTimer::singleShot(100,&app,[&]{
        auto *button=root->findChild<QObject *>("profileMicrosoft");
        if(!button || !QMetaObject::invokeMethod(button,"clicked")) app.exit(358);
    });
    QTimer::singleShot(8500,&app,[&]{app.exit(359);});
    return app.exec();
}
