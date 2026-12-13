#include "../src/launcherupdatecheck.h"
#include "launchertesttrayitems.h"
#include "../src/withergamesession.h"
#include "../src/withertime.h"
#include "../src/launchertray.h"
#include "../src/vanillaservercontrol.h"
#include "../src/vanillaclientcontrol.h"
#include "../src/minecraftauthcontroller.h"
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QScopeGuard>
#include <QTcpServer>
#include <QThread>

inline constexpr auto trayUnacceptedId="local-server-5d1ccb88-c884-4ecd-98aa-70a53c4b7863";
inline bool putTrayFixture(const QString &path,const QByteArray &v) {
    QFile f(path);return f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(v)==v.size();
}
bool prepareTrayServers(const QString &root) {
    const auto ready=QDir(root).filePath("local-vanilla-server");
    const auto blocked=QDir(root).filePath(trayUnacceptedId);
    const QByteArray jar="private fake tray server";
    const auto sha=QString::fromLatin1(QCryptographicHash::hash(jar,QCryptographicHash::Sha1).toHex());
    const auto meta=QJsonDocument(QJsonObject{{"id","1.20.1"},{"javaVersion",QJsonObject{{"majorVersion",17}}},
        {"downloads",QJsonObject{{"server",QJsonObject{{"size",jar.size()},{"sha1",sha}}}}}}).toJson();
    for(const auto &row:{ready,blocked}) {
        QTcpServer freePort;
        if(!freePort.listen(QHostAddress::LocalHost)) return false;
        const auto port=QByteArray::number(freePort.serverPort());
        freePort.close();
        if(!QDir().mkpath(row) || !putTrayFixture(row+"/version.json",meta) || !putTrayFixture(row+"/server.jar",jar) ||
           !putTrayFixture(row+"/wither-name.txt",row==ready ? "Zeta & server" : "alpha server") ||
           !putTrayFixture(row+"/server.properties",
              "server-ip=127.0.0.1\nserver-port="+port+"\nenable-status=false\nonline-mode=true\nenable-rcon=false\n")) return false;
    }
    // A fake server has a preseeded fixture marker for the previously accepted branch.
    return putTrayFixture(ready+"/eula.txt","eula=true\n");
}
int testLauncherTrayItems(QGuiApplication &app,QWindow *window,LauncherTray &tray,
        VanillaServerControl &server,VanillaClientControl &client,MinecraftAuthController &auth,
        WitherGameSession &tracker,WitherTime &time,
        const QString &first,const QString &second,const QString &root,const QString &gameRoot,LauncherUpdateCheck &updates) {
    using Block=LauncherUpdateCheck::RestartBlock;
    const auto wait=[&](auto condition,int ms=7000){
        QElapsedTimer clock;clock.start();
        while(!condition() && clock.elapsed()<ms) {app.processEvents();QThread::msleep(8);}
        return condition();
    };
    const auto fail=[&](int n){
        std::fprintf(stderr,"Tray entries step %d: server %s client %s with %lld servers %lld packs\n",
            n,qPrintable(server.notice()),qPrintable(client.notice()),
            static_cast<long long>(tray.entries(true).size()),static_cast<long long>(tray.entries(false).size()));
        return n;
    };
    const auto trace=[](const char *v){std::puts(v);std::fflush(stdout);};
    const auto ready=QStringLiteral("local-vanilla-server");
    const auto game=gameRoot+"/instances/"+first+"/game/";
    const auto cleanup=qScopeGuard([&]{
        if(server.running()) server.stop();
        if(client.liveGame() && !QFileInfo::exists(game+"durable.release")) putTrayFixture(game+"durable.release","1");
    });
    const auto servers=tray.entries(true),packs=tray.entries(false);
    if(servers.size()!=2 || servers.first().toMap().value("id").toString()!=trayUnacceptedId ||
       servers.last().toMap().value("name").toString()!="Zeta & server" ||
       packs.size()!=4 || packs.first().toMap().value("name").toString()!="Alpha project" ||
       packs.last().toMap().value("id").toString()!=second || !tray.testNativeMenu()) return fail(211);

    // Check an ID that disappeared after the platform menu was constructed.
    LauncherTray obsolete(window,LauncherTray::Mode::TestAvailable,[]{},[]{return false;});
    bool present=true,callback=false;
    obsolete.setEntries([&](bool){return present ? QVariantList{QVariantMap{{"id","removed"},{"name","Removed"}}} : QVariantList{};},
        [&](bool,const QString &){callback=true;return true;});
    if(obsolete.entries(true).size()!=1) return fail(212);
    present=false;
    if(obsolete.openEntry(true,"removed") || callback || !obsolete.testNativeMenu()) return fail(213);

    trace("tray native rows and stale target verified");
    if(!tray.openEntry(true,trayUnacceptedId)) return fail(214);
    auto *eula=window->findChild<QObject *>("serverEulaDialog");
    if(!eula || !wait([&]{return eula->property("visible").toBool();}) ||
       server.selectedProfile()!=trayUnacceptedId || server.running() ||
       QFileInfo::exists(QDir(root).filePath(QString(trayUnacceptedId)+"/eula.txt")) ||
       tray.openEntry(false,first) || !QMetaObject::invokeMethod(eula,"close") ||
       !wait([&]{return !eula->property("visible").toBool();})) return fail(215);
    trace("tray unaccepted consent opened and blocked");
    if(!tray.openEntry(true,ready) || !wait([&]{return server.running() && QFileInfo::exists(QDir(root).filePath(ready+"/fixture.pid"));}))
        return fail(216);
    if(updates.restartBlock()!=Block::Server) return fail(671);
    if(!tray.openEntry(true,ready) || !server.running() || !tray.openEntry(true,trayUnacceptedId) ||
       server.selectedProfile()!=ready || !server.running() ||
       !server.stop() || !wait([&]{return !server.running();})) return fail(217);

    if(!wait([&]{return updates.restartBlock()==Block::None;})) return fail(673);
    trace("tray sandbox server started and stopped; update gate deferred only while active");
    if(!tray.openEntry(false,first) || !wait([&]{return !client.busy() && client.preparedFiles(first);}) ||
       client.liveGame()) return fail(218);
    if(!tray.openEntry(false,first) || !wait([&]{return auth.launchIdentity().has_value();}) || client.liveGame()) return fail(219);
    if(!putTrayFixture(game+"durable.fixture","1") ||
       !tray.openEntry(false,first) || !wait([&]{return client.liveGame() && QFileInfo::exists(game+"durable.pid");})) return fail(220);
    if(updates.restartBlock()!=Block::Game) return fail(672);
    trace("tray sandbox client process launched; update gate deferred");
    auto *page=window->findChild<QObject *>("libraryPage");
    if(!page || page->property("selectedKey").toString()!=first ||
       !tray.openEntry(false,second) || client.runningId()!=first ||
       !putTrayFixture(game+"durable.release","1") || !wait([&]{return !client.liveGame();})) return fail(221);
    trace("tray sandbox client exited");
    auto *settings=window->findChild<QObject *>("launcherSettingsState");
    window->setProperty("currentPage",QStringLiteral("settings"));
    if(!settings || !QMetaObject::invokeMethod(settings,"write",Q_ARG(QString,QStringLiteral("tray")),Q_ARG(QVariant,QVariant(false))) ||
       !tray.openEntry(true,ready) || server.running()) return fail(222);
    auto *leave=window->findChild<QObject *>("leaveLauncherSettings");
    auto *stay=window->findChild<QObject *>("settingsStay");
    if(!leave || !stay || !wait([&]{return leave->property("visible").toBool();}) ||
       !QMetaObject::invokeMethod(stay,"clicked") || !wait([&]{return !leave->property("visible").toBool();}) ||
       !settings->property("dirty").toBool() || server.running()) return fail(223);
    if(!QFile::remove(QDir(root).filePath(ready+"/fixture.pid")) || !tray.openEntry(true,ready) ||
       !wait([&]{return leave->property("visible").toBool();}) || server.running()) return fail(224);
    trace("tray settings stay verified");
    auto *discard=window->findChild<QObject *>("settingsDiscardLeave");
    if(!discard || !QMetaObject::invokeMethod(discard,"clicked") ||
       !wait([&]{return server.running() && QFileInfo::exists(QDir(root).filePath(ready+"/fixture.pid"));}) ||
       settings->property("dirty").toBool() || !server.stop() ||
       !wait([&]{return !server.running();})) return fail(225);
    trace("tray settings discard and selected start verified");
    if(!wait([&]{return !tracker.pending();}) || !auth.signOut() || !wait([&]{return time.data().isEmpty();})) return fail(226);
    std::puts("Tray menus: four Win32 menu groups, locale sort, identical names retain distinct IDs, disappeared ID rejected. EULA and sign-in protected, isolated Java/server paths ran, no duplicate, draft stay prevents start.");
    std::fflush(stdout);
    return 0;
}
