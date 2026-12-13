#pragma once
#include "withernickui.h"

inline int testWitherVisibility(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                                WitherTime &service,WitherTimeFixture &fixture) {
    auto *profile=root->findChild<QObject *>("profileState");
    auto *preview=root->findChild<QObject *>("profileDialog");
    if(!profile || !preview || !root->setProperty("currentPage",QStringLiteral("profile"))) return 416;
    int stage=0;
    auto *window=qobject_cast<QQuickWindow *>(root);
    const auto walk=[](auto &self,QQuickItem *item,const QString &name)->QQuickItem * {
        if(!item) return nullptr;
        if(item->objectName()==name) return item;
        for(auto *child:item->childItems()) if(auto *found=self(self,child,name)) return found;
        return nullptr;
    };
    const auto find=[&](const char *name)->QObject * {
        if(auto *found=root->findChild<QObject *>(name)) return found;
        return window ? walk(walk,window->contentItem(),QString::fromLatin1(name)) : nullptr;
    };
    const auto click=[&](const char *name) {
        auto *action=find(name);
        return action && action->property("enabled").toBool() && QMetaObject::invokeMethod(action,"clicked");
    };
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(30,&app,[&]{if(!click("profileVisibility")) app.exit(417);});
    });
    QTimer tick;
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        if(service.profileVisibilityBusy()) return;
        auto *draft=find("liveProfileVisibilityDraft");
        if(stage==0 && service.profileVisibility()==1) {
            if(!draft || !draft->property("checked").toBool() || fixture.visibilityWrites!=0 ||
               service.saveProfileVisibility(true) || click("SavePublicVisibility")) {
                std::fprintf(stderr,"Initial visibility: draft %d checked %d writes %d\n",bool(draft),draft?draft->property("checked").toBool():false,fixture.visibilityWrites);
                app.exit(418);return;
            }
            stage=1;
            draft->setProperty("checked",false);
            if(!click("SavePublicVisibility") || service.saveProfileVisibility(false)) app.exit(419);
        } else if(stage==1 && service.profileVisibility()==0) {
            if(!draft || draft->property("checked").toBool() || fixture.visibilityWrites!=1) {app.exit(420);return;}
            stage=2;
            if(!click("PreviewPublicVisibility")) app.exit(421);
        } else if(stage==2 && !service.publicFriend().isEmpty()) {
            if(service.publicFriend().value("nick")!="FixturePlayer" || !preview->property("visible").toBool() ||
               service.profileVisibility()!=0) {app.exit(422);return;}
            stage=3;
            QMetaObject::invokeMethod(preview,"close");
        } else if(stage==3 && !preview->property("visible").toBool() && service.publicFriend().isEmpty()) {
            stage=4;
            if(!draft) {app.exit(423);return;}
            draft->setProperty("checked",true);
            if(!click("SavePublicVisibility")) app.exit(423);
        } else if(stage==4 && service.profileVisibilityNotice().contains(QStringLiteral("не подтверждено"))) {
            if(service.profileVisibility()!=-1 || fixture.visibilityWrites!=2 || click("SavePublicVisibility")) {app.exit(424);return;}
            stage=5;
            if(!click("RefreshPublicVisibility")) app.exit(425);
        } else if(stage==5 && service.profileVisibility()==1) {
            if(!draft || !draft->property("checked").toBool() || fixture.visibilityReads!=2) {app.exit(426);return;}
            stage=6;
            if(!click("RefreshPublicVisibility")) app.exit(427);
        }
    });
    fixture.pendingVisibility=[&]{
        if(stage!=6) {app.exit(428);return;}
        stage=7;
        profile->setProperty("offline",true);
        QTimer::singleShot(550,&app,[&]{
            const auto ok=fixture.valid && fixture.visibilityReads==3 && fixture.visibilityWrites==2 &&
                fixture.ownPreviews==1 && service.profileVisibility()==-1 && !service.profileVisibilityBusy() &&
                !service.saveProfileVisibility(false);
            if(ok) std::fprintf(stderr,"Visibility: explicit save, private own preview, ambiguous write/read recovery, and cancelled delayed response checked.\n");
            app.exit(ok?0:429);
        });
    };
    tick.start(30);
    QTimer::singleShot(100,&app,[&]{if(!click("profileMicrosoft")) app.exit(430);});
    QTimer::singleShot(11000,&app,[&]{std::fprintf(stderr,"Visibility stage %d, reads %d, writes %d, previews %d\n",stage,fixture.visibilityReads,fixture.visibilityWrites,fixture.ownPreviews);app.exit(431);});
    return app.exec();
}
