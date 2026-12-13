#pragma once
#include "../src/discordlink.h"
#include "../src/minecraftauthcontroller.h"
#include "../src/withertime.h"
#include "withertimefixture.h"
#include <QDateTime>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimer>
#include <QtConcurrentRun>
#include <atomic>
#include <cstdio>

namespace WitherDiscordLinkFixture {
struct Counters {std::atomic_int docs{0},archives{0};};
inline QByteArray metadata(const QUrl &u,ContentTransfer &task,Counters &counts) {
    if(task.cancelled() || u.scheme()!="https" || u.host()!="api.modrinth.com") return {};
    ++counts.docs;
    const auto path=u.path();
    if(path=="/v2/project/Proj1234")
        return R"({"id":"Proj1234","slug":"trusted-fixture","project_type":"modpack","title":"Published fixture"})";
    if(path!="/v2/version/Vers1234") return {};
    return QJsonDocument(QJsonObject{{"id","Vers1234"},{"project_id","Proj1234"},{"status","listed"},
        {"name","Exact fixture release"},{"version_number","1.0"},{"version_type","release"},
        {"game_versions",QJsonArray{"1.20.1"}},{"loaders",QJsonArray{"fabric"}},
        {"files",QJsonArray{QJsonObject{{"primary",true},{"filename","fixture.mrpack"},{"size",500},
           {"url","https://cdn.modrinth.com/data/Proj1234/versions/Vers1234/fixture.mrpack"},
           {"hashes",QJsonObject{{"sha512",QString(128,'a')}}}}}}}).toJson(QJsonDocument::Compact);
}

inline int verify(QGuiApplication &,QObject *root,MinecraftAuthController &auth,WitherTime &service,
                  const WitherTimeFixture &fixture,const QString &scope,const Counters &counts) {
    const auto bad={"https://example.com/friend/Alice","wither-offic://open//friend/Alice",
        "wither-offic://open/friend/Al%69ce","wither-offic://open/friend/Alice?x=1",
        "wither-offic://open/friend/Alice#x","wither-offic://open/friend/ab",
        "wither-offic://open/pack/Proj1234/invalid!/abcdef","wither-offic://open/friend/Alice/extra",
        "wither-offic://open@host/friend/Alice","wither-offic://open/friend/Alice\n"};
    for(const auto uri:bad) if(WitherDiscordLink::parseUri(QString::fromLatin1(uri))) return 792;
    const auto friendLink=WitherDiscordLink::parseUri("wither-offic://open/friend/FreshGuest");
    const auto pack=WitherDiscordLink::parseUri(QString("wither-offic://open/pack/Proj1234/Vers1234/")+QString(128,'A'));
    const auto wrongPin=WitherDiscordLink::parseUri(QString("wither-offic://open/pack/Proj1234/Vers1234/")+QString(128,'b'));
    if(!friendLink || !pack || !wrongPin || pack->sha512!=QString(128,'a')) return 793;
    auto *review=root->findChild<QObject *>("discordReview");
    auto *profile=root->findChild<QObject *>("profileDialog");
    auto *entry=root->findChild<QObject *>("packEntry");
    auto *go=review?review->findChild<QObject *>("discordReviewContinue"):nullptr;
    auto *cancel=review?review->findChild<QObject *>("discordReviewCancel"):nullptr;
    auto *install=entry?entry->findChild<QObject *>("packEntrySubmit"):nullptr;
    if(!review || !profile || !entry || !go || !cancel || !install) return 794;
    const auto pause=[](int ms){QEventLoop loop;QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec();};
    const auto wait=[&](auto condition,int ms=2500) {
        QElapsedTimer t;t.start();
        while(!condition() && t.elapsed()<ms) pause(15);
        return condition();
    };
    const auto click=[](QObject *o){return o && o->property("enabled").toBool() && QMetaObject::invokeMethod(o,"clicked");};
    const auto visible=[](QObject *o){return o->property("visible").toBool();};
    const auto forward=[&](const WitherDiscordLink::Link &link,bool expected) {
        auto check=QtConcurrent::run([scope,link]{return DiscordLinkReceiver::forward(scope,link);});
        return wait([&]{return check.isFinished();},1950) && check.result()==expected;
    };
    if(!visible(review) || review->property("subject").toString()!="FreshGuest" || fixture.publicFinds ||
       counts.docs || counts.archives || !forward(*pack,false) || !click(go) ||
       !wait([&]{return root->property("currentPage").toString()=="profile" && !visible(review);}) ||
       fixture.publicFinds || visible(profile)) return 795;
    if(!auth.begin() || !wait([&]{return auth.launchIdentity().has_value();},6000)) return 796;
    if(!forward(*friendLink,true) || !visible(review) || fixture.publicFinds || !click(go) ||
       !wait([&]{return visible(profile) && service.publicFriend().value("nick").toString()=="FreshGuest";},5500) ||
       fixture.publicFinds!=1 || fixture.nickSends || !QMetaObject::invokeMethod(profile,"close") || !wait([&]{return !visible(profile);})) return 797;
    if(!wait([&]{return !profile->property("livePublic").toBool();})) return 798;
    if(!forward(*pack,true)) {
        const auto info=[&](QObject *o,const char *k){return o->property(k).toString();};
        std::fprintf(stderr,"Warm pack not accepted: visible=%s, packVisible=%s, liveCatalog=%s, docs=%d, profileVisible=%s\n",
            qUtf8Printable(info(review,"visible")),qUtf8Printable(info(entry,"visible")),
            qUtf8Printable(info(entry,"liveCatalog")),int(counts.docs.load()),qUtf8Printable(info(profile,"visible")));
        return 798;
    }
    if(!visible(review) || counts.docs || !click(cancel) || !wait([&]{return !visible(review);}) || counts.docs || counts.archives) {
        std::fprintf(stderr,"Pack cancel path: visible=%d, docs=%d, archives=%d\n",visible(review),int(counts.docs.load()),int(counts.archives.load()));
        return 798;
    }
    if(!forward(*wrongPin,true) || counts.docs || !click(go) ||
       !wait([&]{return visible(entry) && !entry->property("catalogBusy").toBool() &&
           entry->property("notice").toString().contains("SHA-512");}) ||
       counts.docs!=2 || counts.archives || install->property("enabled").toBool() || !QMetaObject::invokeMethod(entry,"close") || !wait([&]{return !visible(entry);})) return 799;
    if(!forward(*pack,true) || counts.docs!=2 || !click(go) ||
       !wait([&]{return entry->property("stage").toString()=="release";}) ||
       counts.docs!=4 || counts.archives || install->property("enabled").toBool()) return 800;
    QMetaObject::invokeMethod(entry,"submit");pause(60);
    if(counts.archives || !entry->setProperty("confirmed",true) || !click(install) ||
       !wait([&]{return counts.archives==1 && !entry->property("zipImporting").toBool();},5000) ||
       counts.docs!=5 || fixture.nickSends || !fixture.valid) return 801;
    std::puts("Discord links: strict URI, cold prompt, warm private IPC, signed-out gate, read-only friend profile, pack cancel and wrong digest, explicit pinned install only.");
    return 0;
}
}
