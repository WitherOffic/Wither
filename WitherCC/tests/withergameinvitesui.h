#pragma once
#include "withernickui.h"

inline int testWitherGameInvites(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                                 WitherTime &service,WitherTimeFixture &fixture) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    auto *profile=root->findChild<QObject *>("profileState");
    if(!window || !profile || !root->setProperty("currentPage",QStringLiteral("profile"))) return 432;
    int stage=0;
    const auto find=[](auto &self,QQuickItem *item,const QString &name)->QQuickItem * {
        if(!item) return nullptr;
        if(item->objectName()==name) return item;
        for(auto *child:item->childItems()) if(auto *found=self(self,child,name)) return found;
        return nullptr;
    };
    const auto button=[&](QString name){return find(find,window->contentItem(),name);};
    const auto click=[&](QString name){ auto *b=button(name);return b && b->isVisible() && b->isEnabled() && QMetaObject::invokeMethod(b,"clicked"); };
    const QString first="50500000-0000-4000-8000-000000000011", second="50500000-0000-4000-8000-000000000012",
                  pinned="50500000-0000-4000-8000-000000000013";
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(0,&app,[&]{root->setProperty("currentPage",QStringLiteral("friends"));});
    });
    QTimer tick;
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        if(stage>=5 || service.gameInvitationsBusy() || !service.gameInvitationsLoaded()) return;
        const auto rows=service.gameInvitations();
        if(stage==0) {
            if(rows.size()!=3 || service.replyToGameInvitation(first,true) || !click("FriendsGameInvitesTab")) {app.exit(433);return;}
            stage=1;
        } else if(stage==1) {
            auto *locked=button("GameInviteAccept-"+pinned);
            if(!locked || locked->isEnabled() || service.replyToGameInvitation(pinned,true) ||
               service.replyToGameInvitation("50500000-0000-4000-8000-000000000014",true) ||
               !click("GameInviteAccept-"+first) || service.replyToGameInvitation(first,true)) {app.exit(434);return;}
            stage=2;
        } else if(stage==2) {
            if(rows.size()!=2 || fixture.gameInviteReplies!=1 || !service.gameInvitationsNotice().contains(QStringLiteral("принято")) ||
               !click("GameInviteDecline-"+second)) {app.exit(435);return;}
            stage=3;
        } else if(stage==3) {
            if(rows.size()!=2 || fixture.gameInviteReplies!=2 || !service.gameInvitationsNotice().contains(QStringLiteral("не подтверждён")) ||
               !click("GameInviteDecline-"+second)) {app.exit(436);return;}
            stage=4;
        } else if(stage==4) {
            if(rows.size()!=1 || fixture.gameInviteReplies!=3 || !service.gameInvitationsNotice().contains(QStringLiteral("отклонено"))) {app.exit(437);return;}
            stage=5;service.refreshGameInvitations();
        }
    });
    fixture.pendingGameInvites=[&]{
        if(stage!=5) {app.exit(438);return;}
        profile->setProperty("offline",true);
        QTimer::singleShot(550,&app,[&] {
            const bool ok=fixture.valid && fixture.gameInviteReplies==3 && fixture.gameInviteLists==5 &&
                service.gameInvitations().isEmpty() && !service.gameInvitationsLoaded();
            if(ok) std::fprintf(stderr,"Game invitations: expired hidden, pinned acceptance blocked, accepted/declined, lost response refreshed, stale list dropped.\n");
            app.exit(ok?0:439);
        });
    };
    tick.start(45);
    QTimer::singleShot(100,&app,[&]{if(!click("profileMicrosoft")) app.exit(440);});
    QTimer::singleShot(11000,&app,[&]{std::fprintf(stderr,"Invite stage %d, lists %d, replies %d\n",stage,fixture.gameInviteLists,fixture.gameInviteReplies);app.exit(441);});
    return app.exec();
}
