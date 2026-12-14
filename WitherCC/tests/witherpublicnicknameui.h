#pragma once
#include "withernickui.h"

inline int testWitherPublicNickname(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                                    WitherTime &service,WitherTimeFixture &fixture) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    auto *profile=root->findChild<QObject *>("profileState");
    auto *publicDialog=root->findChild<QObject *>("profileDialog");
    if(!window || !profile || !publicDialog || !root->setProperty("currentPage",QStringLiteral("profile"))) return 472;
    const auto click=[](QObject *o){
        return o && o->property("enabled").toBool() && QMetaObject::invokeMethod(o,"clicked");
    };
    const auto visual=[](auto self,QQuickItem *item,const QString &name)->QQuickItem * {
        if(!item) return nullptr;
        if(item->objectName()==name) return item;
        for(auto *child:item->childItems()) if(auto *match=self(self,child,name)) return match;
        return nullptr;
    };
    const auto shots=qEnvironmentVariable("WITHER_PUBLIC_PROFILE_SHOTS");
    int step=0,theme=0,actionState=0;
    bool fastBeforeSlow=false;
    const bool extras=fixture.nickPublicExtras;
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        if(extras) return;
        QTimer::singleShot(0,&app,[&]{
            root->setProperty("currentPage",QStringLiteral("friends"));
        });
    });
    QTimer tick;
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        const auto fail=[&](int code) {
            std::fprintf(stderr,"Public nickname step=%d code=%d find=%d: %s\n",step,code,fixture.publicFinds,
                qUtf8Printable(service.publicFriendNotice()));
            app.exit(code);
        };
        if(extras && root->property("currentPage").toString()=="profile" && step==0) {
            const auto slow=service.rosterPortrait("20200000-0000-4000-8000-000000000001");
            const auto fast=service.rosterPortrait("20200000-0000-4000-8000-000000000007");
            if(slow.isEmpty()) { fastBeforeSlow |= !fast.isEmpty(); return; }
            if(fast.isEmpty() || !fastBeforeSlow) { fail(495); return; }
            std::puts("Startup portrait cache warmed before entering Friends.");
            root->setProperty("currentPage",QStringLiteral("friends"));
            auto *page=root->findChild<QObject *>("otherPage");
            if(!page || !page->setProperty("tab",1)) fail(493);
            return;
        }
        auto *center=activeFriends(window);
        if(!center || service.friendsRoster().isEmpty()) return;
        auto *search=center->findChild<QObject *>("friendsDialog");
        auto *field=search?search->findChild<QObject *>("friendsDialogField"):nullptr;
        auto *open=search?search->findChild<QObject *>("NicknamePublicProfile"):nullptr;
        const auto shown=publicDialog->property("visible").toBool();
        const auto notice=service.publicFriendNotice();
        const auto data=service.publicFriend();
        const auto query=[&](const QString &name){return field && field->setProperty("text",name) && click(open);};
        if(!fixture.valid) {fail(473);return;}
        if(step==8 && extras) {
            const auto state=service.publicFriendAction();
            if(service.publicFriendBusy() || state.value("busy").toBool()) return;
            if(data["nick"]!="BadPeer" || fixture.nickFinds!=2 || state.value("relationship")=="none" ||
               service.sendPublicFriendRequest() || fixture.nickSends!=2) {fail(484);return;}
            QMetaObject::invokeMethod(publicDialog,"close");
            ++step;
            return;
        }
        if(step==0) {
            if(extras) {
                if(!service.rosterPortrait("20200000-0000-4000-8000-000000000002").isEmpty()) {fail(491);return;}
                const auto friendId=QStringLiteral("20200000-0000-4000-8000-000000000001");
                const auto fastId=QStringLiteral("20200000-0000-4000-8000-000000000007");
                if(center->property("tab").toInt()!=1) {fail(494);return;}
                if(center->property("activeFriend").toString()!=friendId) return;
                if(service.rosterPortrait(friendId).isEmpty()) {
                    fastBeforeSlow |= !service.rosterPortrait(fastId).isEmpty();
                    return;
                }
                if(!fastBeforeSlow || service.rosterPortrait(fastId).isEmpty()) {fail(495);return;}
                // Repeater delegates are visual children, not necessarily QObject children.
                auto *surface=qobject_cast<QQuickItem *>(center);
                auto *fastRow=visual(visual,surface,QStringLiteral("FriendsRosterPortrait-")+fastId);
                if(!fastRow || !fastRow->property("portraitReady").toBool()) return;
                auto *card=visual(visual,surface,QStringLiteral("FriendsSelectedPortrait"));
                auto *row=visual(visual,surface,QStringLiteral("FriendsRosterPortrait-")+friendId);
                if(!card || !row || !card->isVisible() || !row->isVisible() ||
                   !card->property("portraitReady").toBool() || !row->property("portraitReady").toBool()) return;
            }
            if(!click(center->findChild<QObject *>("FriendsFindPlayer")) || !field || !open ||
               !field->setProperty("text",QStringLiteral("Bad!")) || open->property("enabled").toBool() ||
               service.openPublicNickname("FreshGuest") || fixture.publicFinds || !query("FreshGuest")) {fail(474);return;}
        } else if(step==1) {
            if(service.publicFriendBusy()) return;
            if(!shown || data["nick"]!="FreshGuest" || data["total"]!=QStringLiteral("0 сек") ||
               data["week"].toList().size()!=7 || fixture.publicFinds!=1 || (!extras && (fixture.nickFinds || fixture.nickSends)) ||
               !publicDialog->property("publicContent").toBool()) {fail(475);return;}
            if(!shots.isEmpty() && theme<6) {
                if(theme>0 && !window->grabWindow().save(QDir(shots).filePath("Profile-"+QString::number(theme-1)+".png"))) {fail(476);return;}
                if(theme<5) root->setProperty("currentTheme",theme);
                ++theme;
                return;
            }
            if(extras) {
                const auto state=service.publicFriendAction();
                auto *add=publicDialog->findChild<QObject *>("PublicProfileAddFriend");
                auto *portrait=publicDialog->findChild<QObject *>("publicSkinFace");
                if(state.value("busy").toBool() || !portrait || !portrait->property("portraitReady").toBool()) return;
                auto *mark=publicDialog->findChild<QQuickItem *>("publicProfileRank");
                auto *seal=publicDialog->findChild<QQuickItem *>("publicProfileSeal");
                auto *cover=publicDialog->findChild<QQuickItem *>("publicProfileCover");
                auto *frame=portrait->findChild<QQuickItem *>("publicPortraitFrame");
                if(!mark || !seal || !cover || !frame || !mark->isVisible() || !seal->isVisible() ||
                   !cover->property("source").toUrl().path().endsWith("founders-horizon-background.jpg") ||
                   !frame->property("source").toUrl().path().endsWith("founder-frame.svg")) {fail(490);return;}
                if(!add || !service.publicPortrait().startsWith("data:image/png;base64,") || fixture.nickFinds!=1) {fail(485);return;}
                if(actionState==0 || actionState==1) {
                    if(fixture.nickSends!=actionState || state["relationship"]!="none" ||
                       (actionState==1 && !state["notice"].toString().contains(QStringLiteral("не подтверждена"))) ||
                       !click(add) || service.sendPublicFriendRequest()) {fail(486);return;}
                    ++actionState;
                    return;
                }
                if(actionState!=2 || fixture.nickSends!=2 || state["relationship"]!="pending" ||
                   add->property("enabled").toBool() || service.sendPublicFriendRequest()) {fail(487);return;}
            }
            QMetaObject::invokeMethod(publicDialog,"close");
        } else if(step==2 || step==5 || step==7 || (extras && step==9)) {
            if(shown || !notice.isEmpty()) return;
            if(!search || !search->property("visible").toBool() || !data.isEmpty() ||
               !query(step==2?"QuietOne":step==5?"WrongNick":step==7 && extras?"BadPeer":"LateGuest")) {fail(477);return;}
        } else if(step==3 || step==4) {
            if(service.publicFriendBusy()) return;
            if(!shown || fixture.publicFinds!=(step==3?2:3) || !data.isEmpty() ||
               !notice.contains(QStringLiteral("закрыт или недоступен"))) {fail(478);return;}
            if(step==3) {
                if(!click(publicDialog->findChild<QObject *>("PublicProfileRetry"))) {fail(479);return;}
            } else QMetaObject::invokeMethod(publicDialog,"close");
        } else if(step==6) {
            if(service.publicFriendBusy()) return;
            if(!shown || fixture.publicFinds!=4 || !data.isEmpty() ||
               !notice.contains(QStringLiteral("Не удалось загрузить"))) {fail(480);return;}
            fixture.pendingPublicFind=[&] {
                profile->setProperty("offline",true);
                QTimer::singleShot(460,&app,[&]{
                    const bool ok=fixture.valid && fixture.publicFinds==(extras?6:5) && fixture.publicReads==0 &&
                        fixture.nickFinds==(extras?2:0) && fixture.nickSends==(extras?2:0) && service.publicFriend().isEmpty() &&
                        service.publicPortrait().isEmpty() && service.publicFriendAction().isEmpty() &&
                        service.publicFriendNotice().isEmpty() && !publicDialog->property("visible").toBool();
                    if(ok) std::puts(extras?
                        "Portrait rendered; add by explicit click, unchanged retry nonce, pending and identity mismatch refused, state cleared on exit.":
                        "Exact public nickname: zero playtime, no friend request, 404 + retry, wrong identity rejected, delayed reply ignored after offline.");
                    app.exit(ok?0:481);
                });
            };
            QMetaObject::invokeMethod(publicDialog,"close");
        }
        ++step;
    });
    tick.start(90);
    QTimer::singleShot(100,&app,[&]{if(!click(root->findChild<QObject *>("profileMicrosoft"))) app.exit(482);});
    QTimer::singleShot(14000,&app,[&]{std::fprintf(stderr,"Public nickname UI timeout at step %d\n",step);app.exit(483);});
    return app.exec();
}

