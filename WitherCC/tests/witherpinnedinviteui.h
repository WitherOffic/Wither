#pragma once
#include "withernickui.h"

inline int testWitherPinnedInvite(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                                  WitherTime &service,WitherTimeFixture &fixture,Library &library) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    if(!window || !root->setProperty("currentPage",QStringLiteral("profile"))) return 451;
    int stage=0;
    const auto walk=[](auto &self,QQuickItem *item,const QString &name)->QQuickItem * {
        if(!item) return nullptr;
        if(item->objectName()==name) return item;
        for(auto *child:item->childItems()) if(auto *found=self(self,child,name)) return found;
        return nullptr;
    };
    const auto click=[&](QString name) {
        auto *action=walk(walk,window->contentItem(),name);
        return action && action->isVisible() && action->isEnabled() && QMetaObject::invokeMethod(action,"clicked");
    };
    const QString good="50500000-0000-4000-8000-000000000013",bad="50500000-0000-4000-8000-000000000015";
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(0,&app,[&]{root->setProperty("currentPage",QStringLiteral("friends"));});
    });
    QTimer tick;
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        if(service.gameInvitationsBusy() || !service.gameInvitationsLoaded()) return;
        if(stage==0) {
            if(service.gameInvitations().size()!=2 || !click("FriendsGameInvitesTab")) {app.exit(452);return;}
            stage=1;
        } else if(stage==1) {
            stage=2;
            if(!click("GameInviteAccept-"+bad) || !service.installingGameInvite()) app.exit(453);
        } else if(stage==2) {
            stage=3;
            if(fixture.gameInviteReplies || library.total()!=4 ||
               !service.gameInvitationsNotice().contains(QStringLiteral("SHA-512")) ||
               !click("GameInviteAccept-"+good) || !service.installingGameInvite()) app.exit(454);
        }
    });
    QObject::connect(&service,&WitherTime::gameInviteOpenPack,&app,[&](const QString &id){
        const auto pack=library.previewPack(id);
        const auto pin=library.gameInvitationPack(id);
        const bool ok=stage==3 && fixture.valid && fixture.gameInviteReplies==1 && library.total()==5 &&
            pack.value("loader")=="Fabric" && pack.value("build")=="0.18.4" && pack.value("pendingFiles",-1).toInt()==0 &&
            pin["project"]=="BYN9yKrV" && pin["release"]=="z0yA5wkL";
        if(!ok){app.exit(455);return;}
        stage=4;
        QTimer::singleShot(400,&app,[&]{
            const bool opened=root->property("currentPage").toString()=="library";
            if(opened) std::fprintf(stderr,"Pinned Adrenaline: wrong hash rejected; verified archive and dependencies installed; then exactly one acceptance and opened local library.\n");
            app.exit(opened?0:456);
        });
    });
    tick.start(45);
    QTimer::singleShot(100,&app,[&]{if(!click("profileMicrosoft")) app.exit(457);});
    QTimer::singleShot(300000,&app,[&]{std::fprintf(stderr,"Pinned invite stage %d\n",stage);app.exit(458);});
    return app.exec();
}
