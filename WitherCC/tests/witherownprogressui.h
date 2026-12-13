#pragma once
#include "withernickui.h"
#include "../src/profilechecks.h"

inline int testWitherOwnProgress(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                                 WitherTime &service,WitherTimeFixture &fixture) {
    auto *progress=root->findChild<QObject *>("progressState");
    auto *profile=root->findChild<QObject *>("profileState");
    if(!progress || !profile || !root->setProperty("currentPage",QStringLiteral("profile"))) return 411;
    bool initial=false;
    const auto signedInReady=[&]{
        if(initial || auth.profileSkin().isEmpty() || service.verifiedProfile().isEmpty() || service.ownOverview().isEmpty()) return;
        initial=true;
        QTimer::singleShot(60,&app,[&]{
            const auto rank=progress->property("rank").toMap();
            const auto dates=progress->property("dates").toMap();
            const auto rarity=progress->property("rarity").toMap();
            const auto identity=auth.launchIdentity();
            auto *own=activeProfile(qobject_cast<QQuickWindow *>(root));
            auto *favorite=own?own->findChild<QObject *>("profileFavoriteName"):nullptr;
            auto *head=own?own->findChild<QQuickItem *>("ownProfileSkin"):nullptr;
            auto *shield=own?own->findChild<QQuickItem *>("ownProfileRankBadge"):nullptr;
            auto *railFace=root->findChild<QQuickItem *>("railVerifiedSkin");
            auto *railRank=root->findChild<QQuickItem *>("railRankBadge");
            auto *railSeal=root->findChild<QQuickItem *>("railCreatorBadge");
            if(!head || !head->isVisible() || !railFace || !railFace->isVisible() || !shield || shield->width()<27 ||
               shield->property("level").toInt()!=2 || shield->property("status").toInt()!=1 ||
               !railRank || !railRank->isVisible() || !railSeal || !railSeal->isVisible() || !auth.profileSkin().value("slim").toBool()) {
                std::fputs("Own profile portrait or badge did not render.\n",stderr);app.exit(416);return;
            }
            if(!identity || !fixture.valid || fixture.ownProgressReads!=1 || fixture.communityReads!=1 ||
               fixture.ownOverviewReads!=1 || service.ownOutfit().value("2").toString()!="founders-horizon-background" ||
               !favorite || favorite->property("text").toString()!="Server fixture pack" || !own->property("founderArt").toBool() ||
               service.ownOverview().value("weekSeconds").toList().size()!=7 ||
               progress->property("demoAvailable").toBool() || !progress->property("available").toBool() ||
               rank.value("level").toInt()!=2 || rank.value("step").toInt()!=350 ||
               progress->property("totalXp").toInt()!=2850 || dates.size()!=1 ||
               dates.value("friend-first").toString().isEmpty() || rarity.value("friend-first").toDouble()!=25.0) {
                app.exit(412);return;
            }
            auto *railCard=root->findChild<QQuickItem *>("railProfileShortcut");
            auto *joinDate=root->findChild<QQuickItem *>("railProfileJoined");
            if(!railCard || !joinDate || !joinDate->isVisible() ||
               joinDate->property("text").toString()!=QStringLiteral("С нами с 01.12.2026") ||
               joinDate->property("truncated").toBool() ||
               !railCard->boundingRect().contains(joinDate->mapRectToItem(railCard,joinDate->boundingRect()))) {
                std::fputs("Joined date is clipped or missing from the compact profile.\n",stderr);app.exit(418);return;
            }
            const auto shot=qEnvironmentVariable("WITHER_OWN_PROFILE_SHOT");
            if(!shot.isEmpty() && !qobject_cast<QQuickWindow *>(root)->grabWindow().save(shot)) {app.exit(417);return;}
            root->setProperty("currentPage",QStringLiteral("achievements"));
            service.refreshAfterGame(identity->id);
        });
    };
    QObject::connect(&service,&WitherTime::verifiedProgressChanged,&app,signedInReady);
    QObject::connect(&service,&WitherTime::ownOverviewChanged,&app,signedInReady);
    QObject::connect(&auth,&MinecraftAuthController::changed,&app,signedInReady);
    fixture.pendingOwnProgress=[&]{
        profile->setProperty("offline",true);
        QTimer::singleShot(550,&app,[&]{
            const auto ok=initial && fixture.valid && fixture.ownProgressReads==2 &&
                !progress->property("available").toBool() && progress->property("dates").toMap().isEmpty() &&
                progress->property("rarity").toMap().isEmpty() && service.verifiedProfile().isEmpty() &&
                service.ownOverview().isEmpty() && service.ownOutfit().isEmpty();
            if(ok) std::fprintf(stderr,"Own progress: rank XP, server-earned date, 25%% rarity and delayed reply after local-profile switch checked.\n");
            app.exit(ok?0:413);
        });
    };
    QTimer::singleShot(100,&app,[&]{
        auto *button=root->findChild<QObject *>("profileMicrosoft");
        if(!button || !QMetaObject::invokeMethod(button,"clicked")) app.exit(414);
    });
    QTimer::singleShot(10000,&app,[&]{std::fprintf(stderr,"Own progress: requests %d, community %d\n",fixture.ownProgressReads,fixture.communityReads);app.exit(415);});
    return app.exec();
}
