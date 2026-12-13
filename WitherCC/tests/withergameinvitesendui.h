#pragma once
#include "withernickui.h"

inline int testWitherGameInviteSend(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                                    WitherTime &service,WitherTimeFixture &fixture) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    if(!window || !root->setProperty("currentPage",QStringLiteral("profile"))) return 442;
    int stage=0;
    const auto walk=[](auto &self,QQuickItem *item,const QString &name)->QQuickItem * {
        if(!item) return nullptr;
        if(item->objectName()==name) return item;
        for(auto *child:item->childItems()) if(auto *found=self(self,child,name)) return found;
        return nullptr;
    };
    const auto find=[&](const char *name)->QObject *{
        if(auto *obj=root->findChild<QObject *>(name)) return obj;
        return walk(walk,window->contentItem(),QString::fromLatin1(name));
    };
    const auto click=[&](const char *name) {
        auto *action=find(name);
        return action && action->property("enabled").toBool() && QMetaObject::invokeMethod(action,"clicked");
    };
    const QString peer="20200000-0000-4000-8000-000000000001";
    const QString wanted="10000000-0000-4000-8000-000000000003";
    const auto selectPack=[&] {
        auto *picker=find("friendsPackChoice");
        auto *dialog=find("friendsDialog");
        if(!picker || !dialog || !dialog->property("visible").toBool()) return false;
        const int count=picker->property("count").toInt();
        for(int i=0;i<count;++i) {
            picker->setProperty("currentIndex",i);
            if(dialog->property("invitePackId").toString()==wanted) return true;
        }
        return false;
    };
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(0,&app,[&]{root->setProperty("currentPage",QStringLiteral("friends"));});
    });
    QTimer tick;
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        if(service.gameInviteSending() || service.gameInvitationsBusy()) return;
        const auto notice=service.gameInviteSendNotice();
        if(stage==0 && !service.friendsRoster().isEmpty()) {
            if(service.sendGameInvitation("20200000-0000-4000-8000-000000000099",wanted) ||
               service.sendGameInvitation(peer,"10000000-0000-4000-8000-000000000099") ||
               !click("FriendsGameInviteSend")) {app.exit(443);return;}
            stage=1;
        } else if(stage==1) {
            if(fixture.gameInviteSends || !selectPack() || !click("FriendsDialogSubmit") ||
               service.sendGameInvitation(peer,wanted)) {app.exit(444);return;}
            stage=2;
        } else if(stage==2 && notice.contains(QStringLiteral("не подтверждена"))) {
            if(fixture.gameInviteSends!=1 || !click("FriendsDialogSubmit")) {app.exit(445);return;}
            stage=3;
        } else if(stage==3 && notice.contains(QStringLiteral("отправлено")) &&
                  !find("friendsDialog")->property("visible").toBool()) {
            if(fixture.gameInviteSends!=2 || !click("FriendsGameInviteSend")) {app.exit(446);return;}
            stage=4;
        } else if(stage==4) {
            if(!selectPack() || !click("FriendsDialogSubmit")) {app.exit(447);return;}
            stage=5;
        } else if(stage==5 && notice.contains(QStringLiteral("отправлено"))) {
            const bool ok=fixture.valid && fixture.gameInviteSends==3;
            if(ok) std::fprintf(stderr,"Invite send: explicit recipient and pinned pack, retry retained UUID; subsequent successful action used new UUID.\n");
            app.exit(ok?0:448);
        }
    });
    tick.start(45);
    QTimer::singleShot(100,&app,[&]{if(!click("profileMicrosoft")) app.exit(449);});
    QTimer::singleShot(11000,&app,[&]{std::fprintf(stderr,"Invite send stage %d, sends %d\n",stage,fixture.gameInviteSends);app.exit(450);});
    return app.exec();
}
