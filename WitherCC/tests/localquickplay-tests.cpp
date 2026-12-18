#include "../src/vanillaclientcontrol.h"
#include "../src/vanillaservercontrol.h"
#include "../src/library.h"
#include "../src/minecraftauthcontroller.h"
#include "minecraftauthfixture.h"
#include "jarfixture.h"
#include "../src/packfiles.h"
#include "../src/packshareruntime.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QThread>
#include <QScopeGuard>
#include "../src/durableclientwin.h"
#include "../src/playtimebinding.h"
#include <QTcpServer>
#include <QTcpSocket>
#include <algorithm>
#include <cstdio>

namespace {
bool writeFile(const QString &path,const QByteArray &data) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly|QIODevice::Truncate) && f.write(data)==data.size() && f.flush();
}
QByteArray readFile(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly)?f.read(16384):QByteArray{};
}
bool waitFor(const std::function<bool()> &done,int timeoutMs=6000) {
    QElapsedTimer elapsed;
    elapsed.start();
    while(!done() && elapsed.elapsed()<timeoutMs) {
        QCoreApplication::processEvents();
        QThread::msleep(3);
    }
    return done();
}
class LeaseFixture final : public QTcpServer {
public:
    struct Row {QByteArray route;QJsonObject body;};
    QVector<Row> rows;
    bool valid=true;
    LeaseFixture() {
        connect(this,&QTcpServer::newConnection,this,[this]{
            while(auto *s=nextPendingConnection()) {
                connect(s,&QTcpSocket::disconnected,s,&QObject::deleteLater);
                connect(s,&QTcpSocket::readyRead,s,[this,s]{
                    const auto request=s->property("request").toByteArray()+s->readAll();
                    s->setProperty("request",request);
                    if(s->property("recorded").toBool()) return;
                    const auto split=request.indexOf("\r\n\r\n");
                    if(split<0) return;
                    const auto head=request.left(split).toLower(),body=request.mid(split+4);
                    const auto route=head.split(' ').value(1);
                    for(const auto &row:head.split('\n')) {
                        if(row.startsWith("content-length:") && body.size()<row.mid(15).trimmed().toInt()) return;
                    }
                    const auto json=QJsonDocument::fromJson(body).object();
                    s->setProperty("recorded",true);
                    const bool start=route=="/v1/sessions/start",heart=route=="/v1/sessions/heartbeat",end=route=="/v1/sessions/end";
                    const int expect=start?(json.contains("pack_title")?3:2):2;
                    valid &= head.startsWith("post ") && head.contains("\r\nauthorization: bearer isolated-restart-lease") &&
                             (start||heart||end) && !QUuid(json["session_id"].toString()).isNull() && json.size()==expect &&
                             (start ? json.contains("pack_key") && !json.contains("seq") :
                                      json["seq"].toInt(-1)>0 && !json.contains("pack_key") && !json.contains("pack_title"));
                    rows.append({route,json});
                    s->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}");
                    s->disconnectFromHost();
                });
            }
        });
    }
    int count(const QByteArray &route) const {
        return std::count_if(rows.begin(),rows.end(),[&](const auto &row){return row.route==route;});
    }
};
struct Listener {
    QString pidFile;
    std::atomic_bool replaced=false;
};
class Status final : public LocalStatus::Connection {
    Listener &listener;
    bool sent=false;
public:
    explicit Status(Listener &l):listener(l) {}
    qint64 owner(quint16 server,quint16 client) override {
        if(server!=25577 || (client && client!=41000) || listener.replaced) return -1;
        return readFile(listener.pidFile).toLongLong();
    }
    quint16 connectLocal(quint16 port,int) override {return port==25577?41000:0;}
    bool sendRequest(const QByteArray &,int) override {return sent=true;}
    QByteArray receive(int) override {
        if(!sent) return {};
        sent=false;
        const QByteArray json=R"({"players":{"online":1,"max":5}})";
        return QByteArray(1,char(json.size()+2))+'\0'+char(json.size())+json;
    }
};
int javaStub(const QStringList &args) {
    if(args.contains("-jar") && args.contains("server.jar")) {
        if(!writeFile("fixture.pid",QByteArray::number(QCoreApplication::applicationPid()))) return 1;
        char line[128];
        while(std::fgets(line,sizeof(line),stdin))
            if(QByteArray(line).trimmed()=="stop") return 0;
        return 2;
    }
    const auto access=args.value(args.indexOf("--accessToken")+1);
    if(!args.contains("fixture.Main")) return 3;
    if(access=="0") {
        return args.value(args.indexOf("--username")+1)=="LocalFirstPlay" &&
            args.contains("--disableMultiplayer") && args.contains("--disableChat") &&
            writeFile("offline-first-play.ok","offline")?0:3;
    }
    if(access!="fake-minecraft") return 3;
    if(QFile::exists("durable.fixture")) {
        if(!writeFile("durable.pid",QByteArray::number(QCoreApplication::applicationPid()))) return 7;
        if(!waitFor([]{return QFile::exists("durable.release");},10000)) return 8;
        std::fputs("durable output: fake-minecraft\n",stdout);std::fflush(stdout);
        return 0;
    }
    const auto pos=args.indexOf("--quickPlayMultiplayer");
    if(pos<0) return writeFile("plain.ok","plain")?0:4;
    if(pos!=args.size()-2 || args.count("--quickPlayMultiplayer")!=1 || args.last()!="127.0.0.1:25577") return 5;
    return writeFile("join.ok",args.last().toLatin1())?0:6;
}
}
#define CHECK(expr) do {if(!(expr)) {qWarning()<<"failed at"<<__LINE__<<#expr;return 1;}} while(false)
#include "playerchecks.h"
#include "serverbackupchecks.h"
#include "serverrestorechecks.h"
#include "witherproductiongame.h"
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    if(app.arguments().value(1)=="--authorized-live-game") return RealPlaytimeCheck::run(app);
    if(app.arguments().value(1)=="--private-client-worker") return DurableClient::worker();
    if(app.arguments().value(1)=="--restore-child") return RestoreChecks::child(app.arguments());
    if(QFileInfo(app.applicationFilePath()).fileName()=="java.exe" && QFileInfo::exists("backup.fixture"))
        return BackupChecks::child();
    if(QFileInfo(app.applicationFilePath()).fileName()=="java.exe")
        return QFileInfo::exists("roster.fixture")?PlayerChecks::child():javaStub(app.arguments());
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const auto home=tmp.filePath("stub java");
    CHECK(QDir().mkpath(home+"/bin") && QFile::copy(app.applicationFilePath(),home+"/bin/java.exe") &&
          writeFile(home+"/release","JAVA_VERSION=\"17.0.10\"\n"));
    qputenv("JAVA_HOME",home.toUtf8());
    if(app.arguments().contains("--server-backup")) return BackupChecks::run(tmp);
    if(app.arguments().contains("--server-restore")) return RestoreChecks::run(tmp);
    if(app.arguments().contains("--players")) return PlayerChecks::run(tmp,home);
    if(app.arguments().contains("--commands")) return PlayerChecks::run(tmp,home,true);
    const QString version="1.20.1",profile="local-vanilla-server";
    const auto dir=tmp.filePath(profile);
    const bool firstPlay=app.arguments().contains("--first-play");
    const QByteArray klass=QByteArray::fromHex("cafebabe010012")+"disableMultiplayer"+
        QByteArray::fromHex("01000b")+"disableChat";
    const QByteArray jar=firstPlay?JarFixture::jar(klass,"net/minecraft/client/main/Main.class"):QByteArray("test jar");
    const QByteArray sound="resource";
    const auto sha=[](const QByteArray &data){return QString::fromLatin1(QCryptographicHash::hash(data,QCryptographicHash::Sha1).toHex());};
    const auto ref=[&](const QString &url,const QByteArray &v){return QJsonObject{{"url",url},{"sha1",sha(v)},{"size",v.size()}};};
    const auto index=QJsonDocument(QJsonObject{{"objects",QJsonObject{{"sound",QJsonObject{{"hash",sha(sound)},{"size",sound.size()}}}}}}).toJson();
    auto asset=ref("https://piston-meta.mojang.com/index.json",index);
    asset["id"]="5";
    const auto artifact=ref("https://piston-data.mojang.com/test.jar",jar);
    const auto args=QJsonDocument::fromJson(R"({
        "jvm":["-cp","${classpath}"],"game":["--accessToken","${auth_access_token}","--uuid","${auth_uuid}","--username","${auth_player_name}",
        {"rules":[{"action":"allow","features":{"is_quick_play_multiplayer":true}}],
         "value":["--quickPlayMultiplayer","${quickPlayMultiplayer}"]}]})").object();
    const auto meta=QJsonDocument(QJsonObject{{"id",version},{"type","release"},{"mainClass","fixture.Main"},
        {"javaVersion",QJsonObject{{"majorVersion",17}}},{"assetIndex",asset},{"arguments",args},
        {"downloads",QJsonObject{{"server",artifact},{"client",artifact}}},{"libraries",QJsonArray{}}}).toJson();
    const auto manifest=QJsonDocument(QJsonObject{{"versions",QJsonArray{QJsonObject{{"id",version},
        {"type","release"},{"url","https://piston-meta.mojang.com/version.json"},{"sha1",sha(meta)}}}}}).toJson();
    std::atomic_bool hold=false;
    std::atomic_int metadataRequests=0;
    VanillaPrepare::Source source{
        [&](const QUrl &u,qint64,ContentTransfer &task){
            ++metadataRequests;
            for(int i=0;hold && i<2500 && !task.cancelled();++i) QThread::msleep(5);
            return u.path()=="/version.json"?meta:manifest;
        },
        [&](const QUrl &u,qint64,QIODevice &sink,ContentTransfer &){
            const auto bytes=u.path()=="/index.json"?index:u.host()=="resources.download.minecraft.net"?sound:jar;
            return sink.write(bytes)==bytes.size();
        },{}
    };
    const QByteArray properties="server-ip=127.0.0.1\nserver-port=25577\n";
    CHECK(QDir().mkpath(dir) && writeFile(dir+"/version.json",meta) && writeFile(dir+"/server.jar",jar) &&
          writeFile(dir+"/server.properties",properties) && writeFile(dir+"/eula.txt","eula=true\n"));
    Listener listener{dir+"/fixture.pid"};
    VanillaServerControl server(tmp.path(),nullptr,source,[&]{return std::make_unique<Status>(listener);});
    Library library;
    CHECK(library.setOwnedPath(tmp.filePath("library.json")));
    const auto id=library.addPreviewPack("Local test",version,"Vanilla","","",false);
    CHECK(!id.isEmpty());
    const auto instance=PackFiles::instancePath(tmp.path(),id);
    CHECK(!instance.isEmpty());
    const auto game=QDir(instance).filePath("game/");
    std::atomic_int calls=0;
    MinecraftAuthController auth(nullptr,[](const QUrl &){return false;},
        [&](MinecraftAuthFixture::Route route,const QByteArray &body,const QByteArray &token,ContentTransfer &t){
            return MinecraftAuthFixture::next(route,body,token,t,calls);
        },tmp.path());
    VanillaClientControl client(library,tmp.path(),nullptr,source);
    client.setAuth(&auth);
    client.setLocalServer(&server);
    if(!firstPlay)
        CHECK(client.start(id) && waitFor([&]{return !client.busy();}) && client.preparedFiles(id));
    CHECK(!client.launchLocal(id,profile) && client.notice().contains("Microsoft"));
    CHECK(!client.localLaunchOptions(profile)["ok"].toBool() &&
          client.localLaunchOptions(profile)["message"].toString().contains("Microsoft"));
    CHECK(MinecraftSessionStore(tmp.path()).save({"1234567890ab4def8123456789ab0123","fake-refresh"}));
    auth.restore();
    CHECK(waitFor([&]{return !auth.busy();}) && calls==6 && auth.nickname()=="FixturePlayer");
    if(firstPlay) {
        int onlineLaunches=0;
        QObject::connect(&client,&VanillaClientControl::gameStarted,&app,[&]{++onlineLaunches;});
        const auto pack=[&](const QString &name){return library.createPackWithMemory(name,version,"Vanilla",{},4096,false);};
        const auto mark=[&](const QString &key,const QString &file) {
            return QDir(PackFiles::instancePath(tmp.path(),key)).filePath("game/"+file);
        };
        const auto idle=[&]{return !client.busy() && client.runningId().isEmpty();};
        const auto online=pack("Online one click");
        CHECK(!online.isEmpty() && !client.preparedFiles(online) && client.play(online,false));
        if(!waitFor([&]{return QFileInfo::exists(mark(online,"plain.ok")) && idle();},18000)) {
            qWarning()<<"online first play"<<client.notice()<<client.preparationError(online)<<client.launchError(online)
                      <<client.preparedFiles(online)<<client.runningId()<<metadataRequests.load();
            return 1;
        }
        CHECK(client.preparedFiles(online) && onlineLaunches==1);

        const auto importVanilla=[&](const QString &title,bool pending) {
            using namespace PackShareZip;
            QJsonArray files;
            if(pending)
                files.append(QJsonObject{{"path","config/required.txt"},{"fileSize",3},
                    {"downloads",QJsonArray{"https://cdn.modrinth.com/fixture.txt"}},
                    {"hashes",QJsonObject{{"sha512",QString(128,'a')}}}});
            const QByteArray manifest=QJsonDocument(QJsonObject{{"formatVersion",1},{"game","minecraft"},
                {"versionId","fixture"},{"name",title},{"dependencies",QJsonObject{{"minecraft",version}}},
                {"files",files}}).toJson();
            QByteArray contents,directory;
            const auto entry=[&](const QByteArray &name,const QByteArray &bytes) {
                Item item{name,quint32(contents.size()),quint32(bytes.size()),
                    quint32(crc32(0,reinterpret_cast<const Bytef *>(bytes.constData()),bytes.size()))};
                contents+=local(item)+bytes;
                directory+=central(item);
            };
            entry("modrinth.index.json",manifest);
            entry("overrides/options.txt","keep these settings");
            const auto centralStart=contents.size();
            contents+=directory;
            put32(contents,0x06054b50); put16(contents,0); put16(contents,0);
            put16(contents,2); put16(contents,2); put32(contents,directory.size());
            put32(contents,centralStart); put16(contents,0);
            const auto file=tmp.filePath(title+".mrpack");
            if(!writeFile(file,contents)) return QString{};
            QString id;
            const auto completion=QObject::connect(&library,&Library::sharedImportFinished,&app,
                [&](const QString &key,const QString &){id=key;});
            const bool imported=library.importLocalArchive(QUrl::fromLocalFile(file),{},false)
                && waitFor([&]{return !library.sharedImportBusy();},12000);
            QObject::disconnect(completion);
            return imported?id:QString{};
        };
        const auto vanilla=importVanilla("Vanilla Modrinth pack",false);
        const auto vanillaPack=library.previewPack(vanilla);
        CHECK(!vanilla.isEmpty() && vanillaPack.value("loader")=="Vanilla" &&
              vanillaPack.value("build").toString().isEmpty() && vanillaPack.value("archiveFormat")=="Modrinth" &&
              vanillaPack.value("pendingFiles")==0 && readFile(mark(vanilla,"options.txt"))=="keep these settings");
        QString archiveConsent;
        const auto warning=QObject::connect(&client,&VanillaClientControl::archiveLaunchWarningRequested,&app,
            [&](const QString &token,const QString &){archiveConsent=token;});
        const auto beforeApproval=metadataRequests.load();
        CHECK(!client.preparedFiles(vanilla) && client.canPrepare(vanilla) && client.play(vanilla,false));
        CHECK(!archiveConsent.isEmpty() && idle() && metadataRequests==beforeApproval &&
              !QFileInfo::exists(mark(vanilla,"plain.ok")));
        const auto rejected=archiveConsent;
        CHECK(client.answerArchiveLaunchWarning(rejected,false) && idle() && metadataRequests==beforeApproval);
        CHECK(client.play(vanilla,false) && !archiveConsent.isEmpty() && archiveConsent!=rejected &&
              !client.answerArchiveLaunchWarning(rejected,true));
        CHECK(client.answerArchiveLaunchWarning(archiveConsent,true));

        CHECK(waitFor([&]{return QFileInfo::exists(mark(vanilla,"plain.ok")) && idle();},12000) &&
              client.preparedFiles(vanilla) && onlineLaunches==2 &&
              readFile(mark(vanilla,"options.txt"))=="keep these settings" &&
              !QFileInfo::exists(mark(vanilla,"versions")));
        const auto vanillaRuntime=PackShareRuntime::path(PackFiles::instancePath(tmp.path(),vanilla),
            version,"Vanilla",{},"Modrinth");
        CHECK(QFileInfo::exists(QDir(vanillaRuntime).filePath("versions/"+version+"/"+version+".jar")));
        const auto incomplete=importVanilla("Vanilla with missing file",true);
        const auto requests=metadataRequests.load();
        CHECK(!incomplete.isEmpty() && library.previewPack(incomplete).value("pendingFiles")==1 &&
              !client.canPrepare(incomplete) && client.play(incomplete,false) && !archiveConsent.isEmpty() &&
              metadataRequests==requests && onlineLaunches==2);

        CHECK(archiveConsent!=rejected && !client.answerArchiveLaunchWarning(archiveConsent,true) &&
              idle() && metadataRequests==requests && onlineLaunches==2);
        QObject::disconnect(warning);

        const auto changed=pack("Do not switch profile");
        CHECK(!changed.isEmpty());
        hold=true;
        CHECK(client.play(changed,false) && client.preparing());
        client.setOfflineProfile([]{return QStringLiteral("LocalFirstPlay");});
        client.selectOfflineMode(true);
        hold=false;
        CHECK(waitFor(idle,12000) && client.preparedFiles(changed) &&
            !QFileInfo::exists(mark(changed,"plain.ok")) && !QFileInfo::exists(mark(changed,"offline-first-play.ok")));

        const auto offline=pack("Offline one click");
        const auto before=metadataRequests.load();
        CHECK(!offline.isEmpty() && !client.play(offline,false) && !client.busy() && metadataRequests==before);
        CHECK(client.play(offline,true));
        if(!waitFor([&]{return QFileInfo::exists(mark(offline,"offline-first-play.ok")) && idle();},18000)) {
            qWarning()<<"offline first play"<<client.notice()<<client.preparationError(offline)<<client.launchError(offline)
                      <<client.preparedFiles(offline)<<client.runningId()<<metadataRequests.load();
            return 1;
        }
        CHECK(client.offlineReady(offline) && metadataRequests==before+2 && onlineLaunches==2);

        const auto cancelled=pack("Cancelled first play");
        CHECK(!cancelled.isEmpty());
        hold=true;
        CHECK(client.play(cancelled,true) && client.cancel());
        hold=false;
        CHECK(waitFor(idle,12000) && !client.preparedFiles(cancelled) &&
            !QFileInfo::exists(mark(cancelled,"offline-first-play.ok")));
        return 0;
    }
    CHECK(!client.launchLocal(id,profile));
    const auto start=[&]{
        return server.start(false) && waitFor([&]{return server.running() &&
            server.localStatus()["kind"]=="minecraft";},16000);
    };
    const auto stop=[&]{return server.stop() && waitFor([&]{return !server.running();});};
    CHECK(start() && !client.launchLocal(id,"not-this-profile"));
    const auto first=client.localLaunchOptions(profile);
    CHECK(first["ok"].toBool() && first["port"].toInt()==25577);
    CHECK(stop() && QFile::remove(listener.pidFile) && start());
    CHECK(!client.launchLocalSelected(id,profile,first["run"].toString(),25577) &&
          client.notice().contains("изменился") && !client.busy());
    QString error;
    CHECK(!server.joinTarget(profile,{{"game","1.21"}},error) && error.contains(version));
    int started=0,ended=0;
    QObject::connect(&client,&VanillaClientControl::gameStarted,&app,[&]{++started;});
    QObject::connect(&client,&VanillaClientControl::gameEnded,&app,[&]{++ended;});
    auto idle=[&]{return !client.busy() && client.runningId().isEmpty();};
    for(int mode=0;mode<4;++mode) {
        hold=true;
        CHECK(client.launchLocal(id,profile) && !client.launch(id));
        if(mode==0) CHECK(client.cancel());
        if(mode==1) listener.replaced=true;
        if(mode==2) CHECK(writeFile(dir+"/server.properties","server-ip=127.0.0.1\nserver-port=25578\n"));
        if(mode==3) CHECK(stop() && QFile::remove(listener.pidFile) && start());
        hold=false;
        CHECK(waitFor(idle) && !started && !ended && !QFileInfo::exists(game+"join.ok"));
        CHECK(client.notice().contains(mode==0?"отменён":"изменился"));
        listener.replaced=false;
        if(mode==2) CHECK(writeFile(dir+"/server.properties",properties));
    }
    const auto clientJar=game+"versions/"+version+"/"+version+".jar";
    CHECK(writeFile(clientJar,"tampered") && client.launchLocal(id,profile) && waitFor(idle) &&
          client.notice().contains("Minecraft JAR") && !started && !ended && writeFile(clientJar,jar));
    const auto offer=client.localLaunchOptions(profile);
    CHECK(offer["ok"].toBool() && client.launchLocalSelected(id,profile,offer["run"].toString(),offer["port"].toInt()) &&
          waitFor(idle) && started==1 && ended==1 &&
          readFile(game+"join.ok")=="127.0.0.1:25577");
    CHECK(client.launch(id) && waitFor(idle) && started==2 && ended==2 && readFile(game+"plain.ok")=="plain");
    hold=true;
    CHECK(client.launchLocal(id,profile) && auth.signOut());
    hold=false;
    CHECK(waitFor(idle) && client.notice().contains("Microsoft") && started==2 && ended==2 && stop());
    const auto logs=QDir(QDir(instance).filePath("wither-journals")).entryInfoList({"*.log"},QDir::Files);
    CHECK(logs.size()==2);
    for(const auto &file:logs) {
        const auto text=readFile(file.absoluteFilePath());
        CHECK(text.contains("Minecraft exit: 0") && !text.contains("fake-minecraft"));
    }
    CHECK(MinecraftSessionStore(tmp.path()).save({"1234567890ab4def8123456789ab0123","fake-refresh"}));
    calls=0; auth.restore();
    CHECK(waitFor([&]{return !auth.busy();}) && auth.launchIdentity());
    CHECK(writeFile(game+"durable.fixture","1"));
    const auto firstCleanup=qScopeGuard([&]{
        writeFile(game+"durable.release","1");
        waitFor([&]{return DurableClient::occupancy(tmp.path())==DurableClient::Occupancy::Idle;},3000);
    });
    LeaseFixture lease;
    CHECK(lease.listen(QHostAddress::LocalHost));
    const WitherHttp::Api fixtureApi(QUrl(QString("http://127.0.0.1:%1").arg(lease.serverPort())));
    bool trackingAllowed=true,showTitle=true; int refreshed=0;
    const auto access=[&]{return PlaytimeBinding::Access{
        [&]{return trackingAllowed;},
        [&](const QString &owner){return showTitle && owner=="1234567890ab4def8123456789ab0123";},
        [](const QString &){return std::optional<WitherHttp::Session>(WitherHttp::Session{"isolated-restart-lease",
            QDateTime::currentDateTimeUtc().addSecs(3600)});},
        [&](const QString &){++refreshed;}
    };};
    QByteArray firstId,secondId;
    qint64 durablePid=0; int durableStarts=0,durableEnds=0;
    {
        VanillaClientControl firstWindow(library,tmp.path(),nullptr,source);
        firstWindow.setAuth(&auth); firstWindow.enableDurableWindows();
        WitherGameSession tracker(fixtureApi,80,10);
        PlaytimeBinding binding(firstWindow,auth,tracker,access());
        QObject::connect(&firstWindow,&VanillaClientControl::gameStarted,&app,[&]{
            ++durableStarts;
        });
        CHECK(firstWindow.launch(id));
        CHECK(waitFor([&]{return durableStarts==1 && QFile::exists(game+"durable.pid");}));
        durablePid=readFile(game+"durable.pid").toLongLong();
        CHECK(durablePid>0 && firstWindow.liveGame() && !firstWindow.mayEditPack(id));
        const auto firstTarget=firstWindow.playtimeTarget();
        CHECK(firstTarget && firstTarget->pid==durablePid && firstTarget->key==library.playtimeKey(id) &&
              firstTarget->owner=="1234567890ab4def8123456789ab0123");
        CHECK(waitFor([&]{return lease.count("/v1/sessions/heartbeat")>=1;}) &&
              lease.valid && lease.rows.first().route=="/v1/sessions/start" &&
              lease.rows.first().body["pack_key"].toString()==library.playtimeKey(id) &&
              lease.rows.first().body["pack_title"].toString()=="Local test");
        firstId=lease.rows.first().body["session_id"].toString().toLatin1();
        // Drain the first server lease independently of the still-live OS process.
        tracker.end();
        CHECK(waitFor([&]{return !tracker.pending();}) && lease.count("/v1/sessions/end")==1 && refreshed==1);
    }
    CHECK(auth.signOut());
    {
        trackingAllowed=false;showTitle=false;
        VanillaClientControl reopened(library,tmp.path(),nullptr,source);
        QObject::connect(&reopened,&VanillaClientControl::gameStarted,&app,[&](const QString &owner,const QString &key,const QString &title){
            if(owner=="1234567890ab4def8123456789ab0123" && key==library.playtimeKey(id) && title=="Local test")
                ++durableStarts;
        });
        QObject::connect(&reopened,&VanillaClientControl::gameEnded,&app,[&]{++durableEnds;});
        reopened.setAuth(&auth);
        WitherGameSession tracker(fixtureApi,80,10);
        PlaytimeBinding binding(reopened,auth,tracker,access());
        reopened.enableDurableWindows();
        CHECK(reopened.runningId().isEmpty() && !reopened.playtimeTarget() && !reopened.liveGame() && !reopened.mayEditPack(id) &&
              !reopened.launch(id) && DurableClient::occupancy(tmp.path())==DurableClient::Occupancy::Busy);
        CHECK(MinecraftSessionStore(tmp.path()).save({"1234567890ab4def8123456789ab0123","fake-refresh"}));
        calls=0;auth.restore();
        CHECK(waitFor([&]{return durableStarts==2;}) && reopened.liveGame() && reopened.runningId()==id &&
              readFile(game+"durable.pid").toLongLong()==durablePid && !reopened.launch(id));
        const auto target=reopened.playtimeTarget();
        CHECK(target && target->pid==durablePid && target->owner=="1234567890ab4def8123456789ab0123" &&
              target->key==library.playtimeKey(id));
        CHECK(lease.count("/v1/sessions/start")==1 && !tracker.pending());
        const auto firstHeartbeats=lease.count("/v1/sessions/heartbeat");
        trackingAllowed=true;
        binding.accessChanged();binding.accessChanged();
        CHECK(waitFor([&]{return lease.count("/v1/sessions/heartbeat")>firstHeartbeats;}) &&
              lease.valid && lease.count("/v1/sessions/start")==2);
        for(const auto &row:lease.rows) if(row.route=="/v1/sessions/start" && row.body["session_id"].toString().toLatin1()!=firstId) {
            secondId=row.body["session_id"].toString().toLatin1();
            CHECK(row.body["pack_key"].toString()==library.playtimeKey(id) && !row.body.contains("pack_title"));
        }
        CHECK(!secondId.isEmpty() && firstId!=secondId);
        CHECK(writeFile(game+"durable.release","1"));
        CHECK(waitFor([&]{return durableEnds==1 && DurableClient::occupancy(tmp.path())==DurableClient::Occupancy::Idle;}) &&
              reopened.runningId().isEmpty() && !reopened.playtimeTarget() && reopened.mayEditPack(id));
        CHECK(waitFor([&]{return !tracker.pending();}) && lease.valid && refreshed==2 &&
              lease.count("/v1/sessions/start")==2 && lease.count("/v1/sessions/end")==2 &&
              lease.rows.last().route=="/v1/sessions/end" && lease.rows.last().body["session_id"].toString().toLatin1()==secondId);
        const auto durable=QDir(QDir(instance).filePath("wither-journals")).entryInfoList({"*.log"},QDir::Files,QDir::Time);
        CHECK(durable.size()==3 && readFile(durable.first().absoluteFilePath()).contains("durable output: [REDACTED]"));
    }
    return 0;
}
