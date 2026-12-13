#pragma once
#include "withernickui.h"

inline int testWitherMiniCard(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                              WitherTime &service,WitherTimeFixture &fixture) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    if(!window || !root->setProperty("currentPage",QStringLiteral("profile"))) return 602;
    const auto click=[](QObject *o){
        return o && o->property("enabled").toBool() && QMetaObject::invokeMethod(o,"clicked");
    };
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(0,&app,[&]{root->setProperty("currentPage",QStringLiteral("friends"));});
    });
    const auto shots=qEnvironmentVariable("WITHER_MINI_PROFILE_SHOTS");
    int step=0,theme=0;
    QTimer tick;
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        const auto fail=[&](int code) {
            std::fprintf(stderr,"Mini step=%d code=%d find=%d view=%d fallback=%d send=%d %s\n",step,code,
                fixture.nickFinds,fixture.miniViews,fixture.miniFinds,fixture.nickSends,qUtf8Printable(service.nicknameNotice()));
            app.exit(code);
        };
        auto *center=activeFriends(window);
        if(!center || service.friendsRoster().isEmpty()) return;
        auto *search=center->findChild<QObject *>("friendsDialog");
        auto *field=search?search->findChild<QObject *>("friendsDialogField"):nullptr;
        auto *find=search?search->findChild<QObject *>("FriendsNicknameSearch"):nullptr;
        auto *submit=search?search->findChild<QObject *>("FriendsNicknameSubmit"):nullptr;
        auto *card=search?search->findChild<QObject *>("NicknameMiniProfile"):nullptr;
        auto *head=card?card->findChild<QObject *>("NicknameMiniAvatar"):nullptr;
        const auto data=service.nicknameMini();
        const auto query=[&](const QString &name){return field && field->setProperty("text",name) && click(find);};
        const auto visible=[&](){return card && card->property("visible").toBool();};
        if(!fixture.valid || fixture.nickSends) {fail(603);return;}
        if(step==0) {
            if(!click(center->findChild<QObject *>("FriendsFindPlayer")) || !query("FreshGuest")) {fail(604);return;}
        } else if(step==1) {
            if(data.isEmpty() || !head || !head->property("portraitReady").toBool()) return;
            if(!visible() || card->property("nickname").toString()!="FreshGuest" ||
               card->property("played").toString()!=QStringLiteral("2 ч 0 мин") ||
               !card->property("frameArt").toString().endsWith("lava-frame.png") ||
               !card->property("backgroundArt").toString().endsWith("aurora-citadel-background.jpg") ||
               data["level"].toInt()!=2 || data["publicOnly"].toBool() ||
               fixture.miniViews!=1 || !submit || !submit->property("enabled").toBool()) {fail(605);return;}
            if(!shots.isEmpty() && theme<6) {
                if(theme>0 && !window->grabWindow().save(QDir(shots).filePath("Mini-"+QString::number(theme-1)+".png"))) {fail(606);return;}
                if(theme<5) root->setProperty("currentTheme",theme);
                ++theme;return;
            }
            if(!query("QuietOne") || !service.nicknameMini().isEmpty()) {fail(607);return;}
        } else if(step==2) {
            if(fixture.miniViews<2 || service.nicknameBusy()) return;
            if(!visible() || card->property("nickname").toString()!="QuietOne" ||
               !card->property("played").toString().isEmpty() || !card->property("backgroundArt").toString().isEmpty() ||
               !data.isEmpty() || (head && head->property("portraitReady").toBool()) || !query("PublicOnly")) {fail(608);return;}
        } else if(step==3) {
            if(data.isEmpty()) return;
            if(!visible() || !data["publicOnly"].toBool() || !service.nicknameResult().isEmpty() ||
               card->property("nickname").toString()!="PublicOnly" || card->property("played").toString()!=QStringLiteral("0 сек") ||
               fixture.miniFinds!=1 || !submit || submit->property("enabled").toBool() ||
               service.sendNicknameRequest() || !query("WrongPair")) {fail(609);return;}
        } else if(step==4) {
            if(fixture.miniViews<3 || service.nicknameBusy()) return;
            if(!visible() || !data.isEmpty() || card->property("nickname").toString()!="WrongPair" ||
               !card->property("played").toString().isEmpty()) {fail(610);return;}
            fixture.pendingMini=[&,field,card,search]{
                if(!field || !field->setProperty("text",QStringLiteral("ChangedNow"))) {app.exit(611);return;}
                QTimer::singleShot(480,&app,[&,card,search]{
                    const bool safe=fixture.valid && fixture.nickFinds==5 && fixture.miniViews==4 &&
                        fixture.miniFinds==1 && fixture.nickSends==0 && service.nicknameMini().isEmpty() &&
                        service.nicknameResult().isEmpty() && !card->property("visible").toBool();
                    if(safe) {
                        QMetaObject::invokeMethod(search,"close");
                        std::puts("Mini profile: exact ID, portrait and art, hidden data, public-only zero, no write, response canceled on edit.");
                    }
                    app.exit(safe?0:612);
                });
            };
            if(!query("LateMini")) {fail(613);return;}
        }
        ++step;
    });
    tick.start(105);
    QTimer::singleShot(100,&app,[&]{if(!click(root->findChild<QObject *>("profileMicrosoft"))) app.exit(614);});
    QTimer::singleShot(14000,&app,[&]{std::fprintf(stderr,"Mini profile timeout step=%d\n",step);app.exit(615);});
    return app.exec();
}

