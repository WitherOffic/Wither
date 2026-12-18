#include "witherhoursui.h"
#include "../src/withertime.h"
#include "../src/gametimeoverlay.h"
#include "withertimefixture.h"
#include "../src/vanillaclientcontrol.h"
#include "../src/withergamesession.h"
#include "../src/library.h"
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QThread>
#include <QEvent>

namespace WitherHoursFixture {
VanillaPrepare::Source source() {
    const auto sha=[](const QByteArray &v){return QString::fromLatin1(QCryptographicHash::hash(v,QCryptographicHash::Sha1).toHex());};
    const auto ref=[&](const QString &url,const QByteArray &v){return QJsonObject{{"url",url},{"sha1",sha(v)},{"size",v.size()}};};
    const QByteArray jar="hours fixture", resource="fixture asset";
    const auto index=QJsonDocument(QJsonObject{{"objects",QJsonObject{{"fixture.ogg",QJsonObject{
        {"hash",sha(resource)},{"size",resource.size()}}}}}}).toJson();
    auto asset=ref("https://piston-meta.mojang.com/hours-index.json",index);asset["id"]="5";
    const QString v="1.20.1";
    const auto metadata=QJsonDocument(QJsonObject{{"id",v},{"type","release"},{"mainClass","fixture.Main"},
        {"javaVersion",QJsonObject{{"majorVersion",17}}},{"assetIndex",asset},{"libraries",QJsonArray{}},
        {"downloads",QJsonObject{{"client",ref("https://piston-data.mojang.com/hours.jar",jar)}}},
        {"arguments",QJsonObject{{"jvm",QJsonArray{"-cp","${classpath}"}},
            {"game",QJsonArray{"--accessToken","${auth_access_token}"}}}}}).toJson();
    const auto manifest=QJsonDocument(QJsonObject{{"versions",QJsonArray{QJsonObject{{"id",v},{"type","release"},
        {"url","https://piston-meta.mojang.com/hours.json"},{"sha1",sha(metadata)}}}}}).toJson();
    return {
        [metadata,manifest](const QUrl &u,qint64,ContentTransfer &){return u.path()=="/hours.json"?metadata:manifest;},
        [index,resource,jar](const QUrl &u,qint64,QIODevice &sink,ContentTransfer &){
            const auto v=u.path()=="/hours-index.json"?index:u.host()=="resources.download.minecraft.net"?resource:jar;
            return sink.write(v)==v.size();
        },{}
    };
}
inline bool put(const QString &path,QByteArray bytes="1") {
    QFile f(path);return f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(bytes)==bytes.size()&&f.flush();
}
bool prepare(const QString &root,const QString &java) {
    if(QFileInfo(java).fileName()!="local-quickplay-tests.exe") return false;
    const auto home=root+"/test-java";

    return QDir().mkpath(home+"/bin") && QFile::copy(java,home+"/bin/java.exe") &&
        put(home+"/release","JAVA_VERSION=\"17.0.10\"\n") && qputenv("JAVA_HOME",home.toUtf8());
}
int run(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,WitherTime &service,
               WitherTimeFixture &fixture,VanillaClientControl &client,WitherGameSession &tracker,
               Library &library,const QString &pack,const QString &data) {
    auto wait=[&](const auto &done,int limit=7000) {
        QElapsedTimer clock;clock.start();
        while(!done() && clock.elapsed()<limit) {
            app.processEvents();
            QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
            QThread::msleep(8);
        }
        return done();
    };
    auto *progress=root->findChild<QObject *>("progressState");
    auto *page=root->findChild<QObject *>("libraryPage");
    const auto game=data+"/instances/"+pack+"/game/";
    const auto guard=qScopeGuard([&]{if(client.liveGame() && !QFileInfo::exists(game+"durable.release")) put(game+"durable.release");});
    const auto totals=[&](int total,int seconds) {
        return fixture.valid && progress->property("timeAvailable").toBool() &&
            progress->property("totalSeconds").toInt()==total &&
            !root->findChild<QObject *>("launcherHeaderPlaytime") && service.data().value("totalSeconds").toInt()==total &&
            library.activePack(pack).value("played").toInt()==seconds;
    };
    const auto profileLabel=[&]() -> QObject * {
        auto *other=root->findChild<QObject *>("otherPage");
        auto *section=other?other->findChild<QObject *>("previewSection"):nullptr;
        auto *profile=section?section->property("item").value<QObject *>():nullptr;
        return profile && profile->objectName()=="ownProfile" ? profile->findChild<QObject *>("witherProfilePlaytime") : nullptr;
    };
    const auto show=[&](int total,int seconds,const QString &chipText,const QString &profileText) {
        root->setProperty("currentPage",QStringLiteral("library"));
        page->setProperty("selectedKey",pack);
        if(!wait([&]{
            auto *chip=root->findChild<QObject *>("libraryPlaytimeChip");
            if(!totals(total,seconds)) return false;
            if(chip && chip->property("visible").toBool()) return chip->property("text").toString().startsWith(chipText);
            auto *window=qobject_cast<QQuickWindow *>(root);
            if(!window) return false;
            const auto scan=[&](auto &self,QQuickItem *item)->bool {
                if(!item || !item->isVisible()) return false;
                if(item->objectName()=="atlasPackActivity" || item->objectName()=="libraryPackCardRuntime") {
                    for(auto *card=item->parentItem();card;card=card->parentItem()){
                        if(card->objectName()!="libraryPackCard") continue;
                        return card->property("atlasCoverKey").toString()==pack &&
                            card->property("playedSeconds").toInt()==seconds &&
                            item->property("text").toString().contains(chipText.section(' ',0,3));
                    }
                }
                for(auto *child:item->childItems()) if(self(self,child)) return true;
                return false;
            };
            return scan(scan,window->contentItem());
        },2000)) {std::fprintf(stderr,"hours: pack card, expected %d and %d\n",total,seconds);return false;}
        root->setProperty("currentPage",QStringLiteral("profile"));
        if(!wait([&]{
            auto *label=profileLabel();
            return totals(total,seconds) && label &&
                    label->property("text").toString()==profileText;
        },2000)) {
            auto *label=profileLabel();
            std::fprintf(stderr,"hours: profile expected %d, totals %d, expected text '%s', received '%s'\n",
                total,int(totals(total,seconds)),profileText.toUtf8().constData(),
                label?label->property("text").toString().toUtf8().constData():"<missing>");
            return false;
        }
        return true;
    };
    if(!progress || !page || !root->setProperty("currentPage",QStringLiteral("profile"))) return 782;
    if(!wait([&]{return root->findChild<QObject *>("profileMicrosoft")!=nullptr;})) return 783;
    auto *button=root->findChild<QObject *>("profileMicrosoft");
    if(!QMetaObject::invokeMethod(button,"clicked") || !wait([&]{return auth.launchIdentity() && totals(45000,3675);}))
        return 784;
    const auto owner=auth.launchIdentity()->id;
    auto *overlay=root->property("playtimeOverlay").value<GameTimeOverlay *>();
    auto *settings=root->findChild<QObject *>("launcherSettingsState");
    if(!overlay || !settings || !overlay->enabled()) return 794;
    const auto timer=[&](bool enabled) {
        bool saved=false;
        return QMetaObject::invokeMethod(settings,"write",Q_ARG(QString,QStringLiteral("timer")),Q_ARG(QVariant,QVariant(enabled))) &&
               QMetaObject::invokeMethod(settings,"save",Q_RETURN_ARG(bool,saved)) && saved &&
               wait([&]{return overlay->enabled()==enabled;},1000);
    };
    if(!timer(false) || !timer(true)) return 795;
    const auto sameGame=[&](int seconds) {
        const auto target=client.playtimeTarget();
        return target && target->pid>0 && target->owner==owner &&
            service.confirmedPackSeconds(owner,target->key)==seconds &&
            !service.confirmedPackSeconds("20200000000040008000000000000002",target->key) &&
            service.confirmedPackSeconds(owner,"local:10000000000040008000000000000002")==0 &&
            !service.confirmedPackSeconds(owner,"invalid-key");
    };
    if(!show(45000,3675,QStringLiteral("1 ч 1 мин 15 сек"),QStringLiteral("12 ч 30 мин"))) return 785;
    if(!client.start(pack) || !wait([&]{return !client.busy() && client.preparedFiles(pack);}) ||
       !put(game+"durable.fixture") || !client.launch(pack) || !wait([&]{return client.liveGame() && fixture.heartbeats>0 && QFileInfo::exists(game+"durable.pid");})) {
        std::fprintf(stderr,"hours: fixture Java: %s\n",qPrintable(client.notice()));return 786;
    }
    if(!sameGame(3675)) return 796;
    if(!put(game+"durable.release") || !wait([&]{return !client.liveGame() && !tracker.pending() && fixture.ends==1 && totals(48675,7350);}) ||
       !show(48675,7350,QStringLiteral("2 ч 2 мин 30 сек"),QStringLiteral("13 ч 31 мин 15 сек"))) return 787;
    std::puts("End of game exchanged over loopback, and confirmed total changed to 48675; pack to 7350. Launcher header contains no total.");
    if(!QFile::remove(game+"durable.release") || !QFile::remove(game+"durable.pid") || !client.launch(pack) ||
       !wait([&]{return client.liveGame() && fixture.starts==2 && QFileInfo::exists(game+"durable.pid");})) return 788;
    fixture.hoursOffline=true;
    service.refreshAfterGame(owner);
    if(!wait([&]{return fixture.hoursDisconnects>0 && !service.notice().isEmpty();}) ||
       !show(48675,7350,QStringLiteral("2 ч 2 мин 30 сек"),QStringLiteral("13 ч 31 мин 15 сек"))) return 789;
    int renewedReadFailures=0;
    const auto connection=QObject::connect(&service,&WitherTime::changed,&app,[&]{
        if(!service.notice().isEmpty()) ++renewedReadFailures;
    });
    const auto disconnect=qScopeGuard([&]{QObject::disconnect(connection);});
    QElapsedTimer offline;offline.start();
    if(!wait([&]{return offline.elapsed()>=2200;},2500) || !sameGame(7350) || !totals(48675,7350) ||
       !put(game+"durable.release") || !wait([&]{return !client.playtimeTarget() && !tracker.pending() && renewedReadFailures>0;}) || fixture.ends!=1 ||
       !show(48675,7350,QStringLiteral("2 ч 2 мин 30 сек"),QStringLiteral("13 ч 31 мин 15 сек"))) {
        std::fprintf(stderr,"hours: lost end during outage: live %d, tracking %d, read failures %d, ack ends %d\n",
            int(client.liveGame()),int(tracker.pending()),renewedReadFailures,fixture.ends);
        return 790;
    }
    std::puts("API connections reset with Java still running; through failure and game exit, all displays held the last server values.");
    fixture.hoursLive=false;fixture.hoursTotal=56789;fixture.hoursPack=8123;
    const auto previouslyRead=fixture.reads;
    fixture.hoursOffline=false;
    // Do not trigger a retry manually: the production failed-poll timer must recover unaided.
    if(!wait([&]{return fixture.reads>previouslyRead && totals(56789,8123) && service.notice().isEmpty();},70000) ||
       !show(56789,8123,QStringLiteral("2 ч 15 мин 23 сек"),QStringLiteral("15 ч 46 мин 29 сек")) ||
       fixture.starts!=2 || fixture.ends!=1) return 792;
    if(!auth.signOut() || !wait([&]{
        return !progress->property("timeAvailable").toBool() && !root->findChild<QObject *>("launcherHeaderPlaytime") &&
            service.data().isEmpty() && library.activePack(pack).value("played").toInt()==0;
    })) return 793;
    std::puts("Overlay sources verified: saved switch, exact Java PID, current owner and pack, frozen through a disconnect, no target after exit.");
    std::puts("Automatic reconnect replaced total/pack with 56789/8123; sign-out cleared both. No offline backfill.");
    return 0;
}
}
