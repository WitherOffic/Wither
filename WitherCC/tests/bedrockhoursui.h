#pragma once
#include "withertimefixture.h"
#include "../src/launcherupdatecheck.h"
#include "../src/withertime.h"
#include "../src/withergamesession.h"
#include "../src/vanillaclientcontrol.h"
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QScopeGuard>
#include <QThread>

inline int testBedrockHours(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
    WitherTime &time,WitherTimeFixture &fixture,VanillaClientControl &client,WitherGameSession &tracker,
    const QString &pack,const QString &data,LauncherUpdateCheck &updates) {
    using Block=LauncherUpdateCheck::RestartBlock;
    const auto wait=[&](auto condition,int deadline=7000){
        QElapsedTimer clock;clock.start();
        while(!condition() && clock.elapsed()<deadline) {
            app.processEvents();
            QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
            QThread::msleep(8);
        }
        return condition();
    };
    const auto fail=[&](int step) {
        std::fprintf(stderr,"Bedrock hours step %d: start %d, heartbeat %d, end %d, total %d, valid %d, Java: %s\n",
            step,fixture.starts,fixture.heartbeats,fixture.ends,fixture.hoursTotal,int(fixture.valid),qPrintable(client.notice()));
        return step;
    };
    auto *page=root->findChild<QObject *>("libraryPage");
    auto *progress=root->findChild<QObject *>("progressState");
    if(!page || !progress) return fail(801);
    const auto profileLabel=[&]() -> QObject * {
        auto *other=root->findChild<QObject *>("otherPage");
        auto *section=other ? other->findChild<QObject *>("previewSection") : nullptr;
        auto *profile=section ? section->property("item").value<QObject *>() : nullptr;
        return profile && profile->objectName()=="ownProfile" ? profile->findChild<QObject *>("witherProfilePlaytime") : nullptr;
    };
    const auto profileMatches=[&](int total,const char *label) {
        auto *text=profileLabel();
        return text && text->property("text").toString()==QString::fromUtf8(label) &&
            progress->property("totalSeconds").toInt()==total &&
            !root->findChild<QObject *>("launcherHeaderPlaytime");
    };
    root->setProperty("currentPage",QStringLiteral("profile"));
    if(!wait([&]{return root->findChild<QObject *>("profileMicrosoft")!=nullptr;}) ||
       !QMetaObject::invokeMethod(root->findChild<QObject *>("profileMicrosoft"),"clicked") ||
       !wait([&]{return auth.launchIdentity() && profileMatches(45000,"12 ч 30 мин");})) return fail(802);
    const auto owner=auth.launchIdentity()->id;
    if(!time.gameToken(owner) || time.gameToken(owner+" ") || time.gameToken(owner+"-") ||
       time.gameToken("20200000000040008000000000000002") ||
       time.confirmedPackSeconds(owner+" ","wither:bedrock") || time.mayReportGameTitle(owner+" ")) return fail(803);
    const auto seconds=[&](int expected){
        return time.confirmedPackSeconds(owner,"wither:bedrock")==expected &&
            !time.confirmedPackSeconds("20200000000040008000000000000002","wither:bedrock");
    };
    if(!seconds(600)) return fail(803);
    const auto game=data+"/instances/"+pack+"/game/";
    const auto put=[](const QString &file) {
        QFile f(file);return f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write("1")==1&&f.flush();
    };
    const auto cleanup=qScopeGuard([&]{
        *bedrockFixtureAlive=false;
        if(client.liveGame() && !QFileInfo::exists(game+"durable.release")) put(game+"durable.release");
    });
    const auto state=[&](const QString &value){return page->property("editionState").toString()==value;};
    const auto bedrockClick=[&]{
        root->setProperty("currentPage",QStringLiteral("library"));
        page->setProperty("edition",1);
        if(!wait([&]{return state("installed");})) return false;
        auto *button=page->findChild<QObject *>("clientPrimaryPackAction");
        return button && button->property("enabled").toBool() &&
            button->property("text").toString()==QStringLiteral("Запустить") &&
            QMetaObject::invokeMethod(button,"clicked") && wait([&]{return state("running");});
    };
    if(!bedrockClick() || !wait([&]{return fixture.starts==1 && fixture.heartbeats>0;}) ||
       !seconds(600) || fixture.hoursTotal!=45000 || !fixture.bedrockSession || updates.restartBlock()!=Block::Game) return fail(804);

    // Java starts while Bedrock owns the shared slot, and exits before it can
    // acquire a ticket. Its real process exit must not close Bedrock's lease.
    if(!client.start(pack) || !wait([&]{return !client.busy() && client.preparedFiles(pack);}) ||
       !put(game+"durable.fixture") || !client.launch(pack) ||
       !wait([&]{return client.liveGame() && QFileInfo::exists(game+"durable.pid");})) return fail(805);
    const auto beats=fixture.heartbeats;
    if(!put(game+"durable.release") || !wait([&]{return !client.liveGame() && fixture.heartbeats>beats;}) ||
       !tracker.pending() || !fixture.hoursLive || fixture.ends!=0 || fixture.starts!=1) return fail(806);

    root->setProperty("currentPage",QStringLiteral("profile"));
    if(updates.restartBlock()!=Block::Game) return fail(813);
    if(!wait([&]{return profileMatches(45000,"12 ч 30 мин");}) || !seconds(600)) return fail(807);
    *bedrockFixtureAlive=false;
    if(!wait([&]{return !tracker.pending() && fixture.ends==1 && profileMatches(45125,"12 ч 32 мин 5 сек") && seconds(725);}) ||
       fixture.hoursPack!=3675 || !fixture.valid) return fail(808);

    // Reverse ordering: a Bedrock click can't steal Java's current session,
    // and it does not begin a deferred credit when the Java process ends.
    if(!QFile::remove(game+"durable.release") || !QFile::remove(game+"durable.pid") || !client.launch(pack) ||
       !wait([&]{return fixture.starts==2 && !fixture.bedrockSession && QFileInfo::exists(game+"durable.pid");}) ||
       !bedrockClick()) return fail(809);
    *bedrockFixtureAlive=false;
    if(!wait([&]{return state("installed");}) || fixture.ends!=1 || !tracker.pending() ||
       !put(game+"durable.release") || !wait([&]{return !tracker.pending() && fixture.ends==2;}) ||
       fixture.starts!=2 || fixture.bedrockSeconds!=725 || !fixture.valid) return fail(810);

    // Choosing an offline profile must stop the Bedrock path even though a
    // previously authenticated Microsoft identity is still stored.
    auto *profileState=root->findChild<QObject *>("profileState");
    if(!profileState || !QMetaObject::invokeMethod(profileState,"saveLocal",Q_ARG(QString,QStringLiteral("LocalBedrock")),Q_ARG(bool,true)) ||
       !profileState->property("offline").toBool() || !auth.launchIdentity() || !bedrockClick()) return fail(814);
    *bedrockFixtureAlive=false;
    if(!wait([&]{return state("installed");}) || fixture.starts!=2 || fixture.ends!=2 ||
       tracker.pending() || !fixture.valid) return fail(815);

    if(!auth.signOut() || !wait([&]{return time.data().isEmpty();}) ||
       time.confirmedPackSeconds(owner,"wither:bedrock") || !bedrockClick()) return fail(811);
    *bedrockFixtureAlive=false;
    if(!wait([&]{return state("installed");}) || fixture.starts!=2 || fixture.ends!=2 ||
       tracker.pending() || !fixture.valid || !time.data().isEmpty()) return fail(812);
    std::puts("Qt Bedrock click -> loopback ledger -> profile 45000 to 45125, exact Bedrock 600 to 725. Java/Bedrock are exclusive with both orderings. Sign-out clears confirmed hours.");
    return 0;
}
