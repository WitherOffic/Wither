#pragma once
#include "withernickui.h"

inline int testWitherShop(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                          WitherTime &service,WitherTimeFixture &fixture) {
    auto *profile=root->findChild<QObject *>("profileState");
    auto *dialog=root->findChild<QObject *>("profileDialog");
    auto *window=qobject_cast<QQuickWindow *>(root);
    if(!profile || !dialog || !window || !root->setProperty("currentPage",QStringLiteral("profile"))) return 208;
    const auto walk=[](auto &self,QQuickItem *item,const QString &name)->QQuickItem * {
        if(item->objectName()==name) return item;
        for(auto *child:item->childItems()) if(auto *found=self(self,child,name)) return found;
        return nullptr;
    };
    const auto click=[&](const char *name) {
        auto *action=walk(walk,window->contentItem(),QString::fromLatin1(name));
        return action && action->property("enabled").toBool() && QMetaObject::invokeMethod(action,"clicked");
    };
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(40,&app,[&]{if(!click("profileWorkshop")) app.exit(209);});
    });
    int stage=0;
    QTimer tick;
    const QString id="farmer-hat-frame";
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        if(service.shopBusy()) return;
        const auto snapshot=service.shopState();
        const auto balance=snapshot.value("balance",-1).toInt();
        const auto equipped=snapshot["equipped"].toMap().value("1").toString();
        if(stage==0 && balance==260) {
            if(fixture.shopReads!=1 || fixture.shopBuys || service.buyShopItem(id,61) ||
               !QMetaObject::invokeMethod(dialog,"requestBuy",Q_ARG(QString,id)) || fixture.shopBuys || 
               !QMetaObject::invokeMethod(dialog,"confirmBuy")) {app.exit(210);return;}
            stage=1;
        } else if(stage==1 && fixture.shopBuys==1) {
            if(!snapshot.isEmpty() || service.buyShopItem(id,60)) {app.exit(211);return;}
            service.watchShop(true);
            stage=2;
        } else if(stage==2 && balance==200) {
            if(fixture.shopReads!=2 || fixture.shopBuys!=1 || service.buyShopItem(id,60) ||
               !QMetaObject::invokeMethod(dialog,"equipOffer",Q_ARG(QString,id))) {app.exit(212);return;}
            stage=3;
        } else if(stage==3 && equipped==id) {
            if(!QMetaObject::invokeMethod(dialog,"unequip",Q_ARG(int,1))) {app.exit(213);return;}
            stage=4;
        } else if(stage==4 && equipped.isEmpty() && balance==200 && fixture.shopEquips==2) {
            profile->setProperty("offline",true);
            if(!service.shopState().isEmpty() || fixture.shopBuys!=1 || !fixture.valid) {app.exit(214);return;}
            app.exit(0);
        }
    });
    tick.start(40);
    QTimer::singleShot(100,&app,[&]{if(!click("profileMicrosoft")) app.exit(215);});
    QTimer::singleShot(11000,&app,[&]{std::fprintf(stderr,"Shop stage %d, reads %d, buys %d, equips %d: %s\n",
        stage,fixture.shopReads,fixture.shopBuys,fixture.shopEquips,qUtf8Printable(service.shopNotice()));app.exit(216);});
    return app.exec();
}
