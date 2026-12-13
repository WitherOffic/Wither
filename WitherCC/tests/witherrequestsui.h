#pragma once
#include "withernickui.h"

inline int testWitherRequests(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                              WitherTime &service,WitherTimeFixture &fixture) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    if(!window || !root->setProperty("currentPage",QStringLiteral("profile"))) return 373;
    int stage=0;
    bool opened=false;
    const auto find=[](auto &self,QQuickItem *item,const QString &name)->QQuickItem *{
        if(!item) return nullptr;
        if(item->objectName()==name) return item;
        for(auto *child:item->childItems()) if(auto *result=self(self,child,name)) return result;
        return nullptr;
    };
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(0,&app,[&]{root->setProperty("currentPage",QStringLiteral("friends"));});
    });
    QObject::connect(&service,&WitherTime::requestsChanged,&app,[&]{
        if(service.friendRequestsBusy() || service.friendRequests().isEmpty() || stage>=4) return;
        if(!opened) {
            opened=true;
            QTimer::singleShot(0,&app,[&]{
                auto *center=activeFriends(window);
                auto *open=center?center->findChild<QObject *>("FriendsRequestsTab"):nullptr;
                if(!open || !open->property("enabled").toBool() ||
                   open->property("text").toString()!=QStringLiteral("Заявки от игроков · 2") ||
                   service.replyRequest("50500000-0000-4000-8000-000000000001",true) ||
                   !QMetaObject::invokeMethod(open,"clicked")) app.exit(374);
            });
            return;
        }
        QTimer::singleShot(0,&app,[&]{
            if(service.friendRequestsBusy() || stage>=4) return;
            const auto body=service.friendRequests();
            const auto incoming=body.value("incoming").toList(),outgoing=body.value("outgoing").toList();
            if(!fixture.valid || outgoing.size()!=1 || outgoing.first().toMap()["status"]!="pending") {app.exit(375);return;}
            if(stage==3) {
                if(!incoming.isEmpty() || !fixture.requestAccepted || !fixture.requestDeclined || fixture.requestReplies!=3) {
                    app.exit(376);return;
                }
                ++stage;
                QTimer::singleShot(70,&app,[&]{
                    const auto friends=service.friendsRoster().value("friends").toList();
                    bool accepted=false;
                    for(const auto &row:friends) accepted |= row.toMap()["id"]=="20200000-0000-4000-8000-000000000003";
                    app.exit(accepted?0:377);
                });
                return;
            }
            const bool accept=stage==0;
            const auto id=accept ? QStringLiteral("50500000-0000-4000-8000-000000000001") :
                                   QStringLiteral("50500000-0000-4000-8000-000000000002");
            if(incoming.size()!=(accept?2:1) || fixture.requestReplies!=stage ||
               (stage==2 && !service.friendRequestsNotice().contains(QStringLiteral("не подтверждён")))) {app.exit(378);return;}
            auto *action=find(find,window->contentItem(),(accept?"FriendAccept-":"FriendDecline-")+id);
            ++stage;
            if(!action || !action->isVisible() || !action->isEnabled() ||
               !QMetaObject::invokeMethod(action,"clicked") || !service.friendRequestsBusy() || service.replyRequest(id,accept)) app.exit(379);
        });
    });
    QTimer::singleShot(100,&app,[&]{
        auto *button=root->findChild<QObject *>("profileMicrosoft");
        if(!button || !QMetaObject::invokeMethod(button,"clicked")) app.exit(380);
    });
    QTimer::singleShot(8500,&app,[&]{app.exit(381);});
    return app.exec();
}

inline int testBackgroundWitherRequests(QGuiApplication &app,QObject *root,
                                        WitherTime &service,WitherTimeFixture &fixture) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    auto *profile=root->findChild<QObject *>("profileState");
    if(!window || !profile || !root->setProperty("currentPage",QStringLiteral("profile"))) return 741;
    bool checked=false;
    const auto find=[&](const char *name){return root->findChild<QObject *>(QString::fromLatin1(name));};
    QObject::connect(&service,&WitherTime::requestsChanged,&app,[&]{
        if(checked || service.friendRequestsBusy() || service.friendRequests().isEmpty()) return;
        checked=true;
        QTimer::singleShot(0,&app,[&]{
            auto *badge=find("witherUnreadBadge"), *bell=find("witherNotifications");
            if(!fixture.valid || fixture.requestLists!=1 || fixture.requestReplies || fixture.friendsReads ||
               root->property("currentPage").toString()!="profile" || !badge || !badge->property("visible").toBool() ||
               badge->property("text").toString()!="2" || !bell ||
               service.replyRequest("50500000-0000-4000-8000-000000000001",true) ||
               !QMetaObject::invokeMethod(bell,"clicked")) { app.exit(742);return; }
            QTimer::singleShot(40,&app,[&]{
                auto *menu=find("FriendsNotificationMenu"), *row=find("FriendsNotificationRequestItem");
                if(!menu || !menu->property("visible").toBool() || !row || !row->property("visible").toBool() ||
                   row->property("text").toString()!=QStringLiteral("Входящие заявки · 2") ||
                   root->property("currentPage").toString()!="profile" ||
                   !QMetaObject::invokeMethod(row,"triggered")) { app.exit(743);return; }
                QMetaObject::invokeMethod(menu,"close");
                QTimer::singleShot(100,&app,[&]{
                    auto *center=activeFriends(window);
                    if(!center || center->property("tab").toInt()!=3 || fixture.requestReplies ||
                       !root->setProperty("currentPage",QStringLiteral("profile"))) { app.exit(744);return; }
                    QTimer::singleShot(100,&app,[&]{
                        auto *badge=find("witherUnreadBadge");
                        if(!badge || badge->property("text").toString()!="2" || !profile->setProperty("offline",true)) {
                            app.exit(745);return;
                        }
                        QTimer::singleShot(350,&app,[&]{
                            const auto *badge=find("witherUnreadBadge");
                            if(!fixture.valid || fixture.requestReplies || fixture.chatSends ||
                               !service.friendRequests().isEmpty() || !badge || badge->property("visible").toBool()) {
                                app.exit(746);return;
                            }
                            std::puts("Background friend requests: same-owner badge on profile, exact requests tab, survives navigation, clears on sign-out, no writes.");
                            app.exit(0);
                        });
                    });
                });
            });
        });
    });
    QTimer::singleShot(100,&app,[&]{
        auto *button=find("profileMicrosoft");
        if(!button || !QMetaObject::invokeMethod(button,"clicked")) app.exit(747);
    });
    QTimer::singleShot(9500,&app,[&]{app.exit(748);});
    return app.exec();
}
