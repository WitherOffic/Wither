#pragma once
#include <QGuiApplication>
#include <QTimer>
#include <QWindow>
#include <cstdio>

inline int testWitherToast(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                           WitherTime &service,WitherTimeFixture &fixture) {
    auto *toast=root->findChild<QWindow *>("witherMessageNotice");
    auto *settings=root->findChild<QObject *>("launcherSettingsState");
    auto *profile=root->findChild<QObject *>("profileState");
    auto *openLogin=root->findChild<QObject *>("profileMicrosoft");
    if(!toast || !settings || !profile || !root->setProperty("currentPage",QStringLiteral("profile"))) return 741;
    auto *input=toast->findChild<QObject *>("witherNoticeReply");
    auto *send=toast->findChild<QObject *>("witherNoticeSend");
    auto *status=toast->findChild<QObject *>("witherNoticeStatus");
    if(!input || !send || !status) return 742;
    const auto setDnd=[&](bool enabled){
        auto prefs=settings->property("committed").toMap();
        prefs["dnd"]=enabled;
        prefs["sound"]=false;
        return settings->setProperty("committed",prefs);
    };
    const auto advance=[&](int a,int b){
        fixture.toastUnreadA=a;
        fixture.toastUnreadB=b;
        service.refreshUnreadNotifications();
    };
    Q_UNUSED(auth);
    Q_UNUSED(openLogin);
    int stage=0;
    QTimer tick; tick.setInterval(45);
    QString ticket;
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        const auto count=service.unreadTotal();
        const auto fail=[&]{
            std::fprintf(stderr,"Toast fixture failure at %d: total=%d reads=%d sends=%d visible=%d valid=%d\n",
                         stage,count,fixture.unreadReads,fixture.chatSends,toast->isVisible(),fixture.valid);
            app.exit(743);
        };
        if(!fixture.valid || fixture.readWrites) {fail();return;}
        switch(stage) {
        case 0:
            if(count!=1) break;
            if(toast->isVisible() || !setDnd(true)) {fail();return;}
            ++stage; advance(2,0); break;
        case 1:
            if(count!=2) break;
            if(toast->isVisible() || !setDnd(false)) {fail();return;}
            service.setMessageNoticeFixtureForeground(false);
            ++stage; advance(3,0); break;
        case 2:
            if(count!=3) break;
            if(toast->isVisible()) {fail();return;}
            service.setMessageNoticeFixtureForeground(true);
            ++stage; advance(4,0); break;
        case 3:
            if(count!=4) break;
            ticket=toast->property("ticket").toString();
            if(!toast->isVisible() || ticket.isEmpty() || toast->size()!=QSize(280,126) ||
               toast->property("senderLabel").toString()!="Hermit" || !input->setProperty("text",QStringLiteral("Fixture quick reply"))) {fail();return;}
            service.setMessageNoticeFixtureForeground(false);
            ++stage; break;
        case 4:
            if(toast->isVisible()) break;
            if(input->property("text").toString()!="Fixture quick reply" ||
               service.replyToMessageNotice(ticket,QStringLiteral("Fixture quick reply"))) {fail();return;}
            service.setMessageNoticeFixtureForeground(true);
            ++stage; break;
        case 5:
            if(!toast->isVisible()) break;
            if(!send->property("enabled").toBool() || !QMetaObject::invokeMethod(send,"clicked")) {fail();return;}
            ++stage; break;
        case 6:
            if(fixture.chatSends!=1 || toast->property("sending").toBool()) break;
            if(!toast->isVisible() || status->property("text").toString().isEmpty() ||
               input->property("text").toString()!="Fixture quick reply" || !QMetaObject::invokeMethod(send,"clicked")) {fail();return;}
            ++stage; break;
        case 7:
            if(fixture.chatSends!=2 || toast->isVisible()) break;
            if(service.replyToMessageNotice(ticket,QStringLiteral("Fixture quick reply")) || fixture.chatReads) {fail();return;}
            ++stage; advance(5,1); break;
        case 8:
            if(count!=6) break;
            if(!toast->isVisible() || toast->size()!=QSize(280,75) || input->property("visible").toBool() ||
               !toast->property("peer").toString().isEmpty() ||
               service.replyToMessageNotice(toast->property("ticket").toString(),QStringLiteral("Fixture quick reply"))) {fail();return;}
            ++stage;
            if(!profile->setProperty("offline",true)) {fail();return;}
            break;
        case 9:
            if(toast->isVisible() || service.unreadTotal() || !toast->property("ticket").toString().isEmpty()) {fail();return;}
            app.exit(0);break;
        }
    });
    tick.start();
    QTimer::singleShot(100,&app,[&]{
        auto *login=root->findChild<QObject *>("profileMicrosoft");
        if(!login || !QMetaObject::invokeMethod(login,"clicked")) app.exit(744);
    });
    QTimer::singleShot(8500,&app,[&]{std::fprintf(stderr,"Toast fixture timeout at stage %d\n",stage);app.exit(745);});
    return app.exec();
}
