#include "../src/withershop.h"
#include <QJsonDocument>
#include "../src/witherhttp.h"
#include "launcherupdateconfig.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QTemporaryFile>
#include <cstdio>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QTcpServer server;
    if(!server.listen(QHostAddress::LocalHost)) return 1;
    const auto base=QUrl(QString("http://127.0.0.1:%1").arg(server.serverPort()));
    QByteArray last;
    int hits=0, relayReads=0, artifactReads=0;
    QObject::connect(&server,&QTcpServer::newConnection,&server,[&]{
        while(auto *socket=server.nextPendingConnection()) {
            QObject::connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
            QObject::connect(socket,&QTcpSocket::readyRead,socket,[&,socket]{
                auto head=socket->property("request").toByteArray()+socket->readAll();
                socket->setProperty("request",head);
                const auto headerEnd=head.indexOf("\r\n\r\n");
                if(headerEnd<0 || socket->property("handled").toBool()) return;
                for(auto row:head.left(headerEnd).split('\n')) {
                    if(row.toLower().startsWith("content-length:") &&
                       head.size()-headerEnd-4 < row.mid(15).trimmed().toInt()) return;
                }
                socket->setProperty("handled",true);
                last=head; ++hits;
                const auto path=head.split(' ').value(1);
                if(path=="/hang") return;
                if(path=="/official-offline") {
                    socket->write("HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\n\r\n");
                    socket->disconnectFromHost();
                    return;
                }
                if(path=="/official-recover") {
                    ++artifactReads;
                    if(artifactReads==1) {
                        socket->write("HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\n\r\n");
                    } else {
                        // In the second attempt the expected declared length is valid,
                        // but the connection closes after a prefix of different bytes.
                        socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 3\r\n\r\n"
                                      +QByteArray(artifactReads==2?"xx":"jar"));
                    }
                    socket->disconnectFromHost();
                    return;
                }
                if(path=="/refusal") {
                    // A header is enough to reject. The fixture never sends a body.
                    socket->write("HTTP/1.1 403 Forbidden\r\nContent-Length: 10\r\n\r\n");
                    return;
                }
                QByteArray code="200 OK", body="jar", extra;
                if(path=="/encoding") extra="Content-Encoding: fixture\r\n";
                if(path=="/redirect") {code="302 Found"; extra="Location: /asset\r\nSet-Cookie: fixture=blocked; Path=/\r\n";}
                if(path=="/escape") {code="302 Found"; extra="Location: https://example.invalid/blocked\r\n";}
                if(path=="/v1/friends") {code="302 Found"; extra="Location: /asset\r\n";}
                if(path=="/v1/playtime/me") body="{\"total_seconds\":0,\"packs\":[]}";
                if(path=="/healthz") body="{\"ok\":true}";
                if(path=="/v1/auth/minecraft") {
                    const bool expired=head.contains("Bearer expired-fixture");
                    body=expired ? "{\"token\":\"wither-test\",\"expires_at\":1}" :
                        "{\"token\":\"wither-test\",\"expires_at\":4102444800}";
                }
                if(path=="/v1/friends/transfer-config") {code="401 Unauthorized";body="{}";}
                if(path=="/v1/friends/invite") body=R"({"code":"ABCDEFGHIJKLMNOPQRSTUV"})";
                if(path=="/v1/friends/share" || path=="/v1/friends/accept" || path=="/v1/friends/remove") {code="204 No Content";body.clear();}
                if(path=="/v1/friends/pulse") body=R"({"sharing":true,"friends":[]})";
                if(path=="/v1/profile/public/shop" || path=="/v1/profile/public/buy" || path=="/v1/profile/public/equip") {
                    body=R"({"balance":140,"level":11,"items":[{"id":"rune-frame","price":80,"owned":true,"level":3,"slot":"frame","rarity":"rare"}],"equipped":{}})";
                    if(path.endsWith("/shop") && head.contains("nickname_styles")) {code="501 Not Implemented";body="{}";}
                }
                if(path.startsWith("/v1/chunk/")) {
                    if(path.endsWith("/0")) {
                        ++relayReads;
                        const QByteArray cipher(21,'x');
                        socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 21\r\n\r\n"
                                      +(relayReads==1?cipher.left(3):cipher));
                        socket->disconnectFromHost();
                        return;
                    }
                    if(path.endsWith("/1")) body=QByteArray(20,'y');
                    if(path.endsWith("/2")) {code="302 Found";extra="Location: /asset\r\n";}
                }
                socket->write("HTTP/1.1 "+code+"\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "+
                    QByteArray::number(body.size())+"\r\n"+extra+"\r\n"+body);
                socket->disconnectFromHost();
            });
        }
    });
    const auto url=[&](const char *path){auto u=base;u.setPath(path);return u;};
    const auto dl=WitherHttp::download(WitherHttp::loopback);
    QBuffer bytes;
    ContentTransfer transfer;
    bytes.open(QIODevice::ReadWrite);
    if(!dl(url("/redirect"),3,bytes,transfer) || bytes.data()!="jar" || hits!=2 ||
        last.toLower().contains("authorization:") || last.toLower().contains("cookie:")) return 2;
    bytes.buffer().clear(); bytes.seek(0);
    if(!last.toLower().contains("user-agent: wither/" WITHER_CC_VERSION "\r\n")) return 70;
    if(dl(url("/escape"),3,bytes,transfer) || !bytes.data().isEmpty() || hits!=3) return 3;
    if(dl(url("/asset"),2,bytes,transfer) || !bytes.data().isEmpty() || hits!=4) return 4;
    QTimer::singleShot(100,&app,[&]{transfer.cancel();});
    if(dl(url("/hang"),3,bytes,transfer) || !transfer.cancelled() || hits!=5) return 5;
    const WitherHttp::Api api(base);
    ContentTransfer request;
    auto h=api.read(WitherHttp::Read::Health,"fixture",request);
    if(!h.ok || !h.body["ok"].toBool() || last.toLower().contains("authorization:")) return 6;
    auto t=api.read(WitherHttp::Read::Playtime,"test-session",request);
    if(!t.ok || t.body["total_seconds"].toInt(-1)!=0 || !last.toLower().contains("authorization: bearer test-session")) return 7;
    const int before=hits;
    auto denial=api.read(WitherHttp::Read::Friends,"test-session",request);
    if(denial.ok || denial.status!=302 || hits!=before+1) return 8;
    if(api.read(WitherHttp::Read::Friends,"bad\r\nheader",request).ok || hits!=before+1) return 9;
    if(api.read(WitherHttp::Read::TransferConfig,"test-session",request).status!=401) return 10;
    const auto session=api.exchange("minecraft-test",true,request);
    if(!session || session->token!="wither-test" || !last.startsWith("POST /v1/auth/minecraft ") ||
       !last.toLower().contains("authorization: bearer minecraft-test") || !last.endsWith("{\"interactive_reentry\":true}")) return 11;
    if(api.exchange("expired-fixture",false,request) || !last.endsWith("\r\n\r\n{}")) return 12;
    if(!api.read(WitherHttp::Read::Playtime,session->token,request).ok ||
       !last.toLower().contains("authorization: bearer wither-test")) return 13;
    const auto key=QUuid::createUuid();
    const int shopBefore=hits;
    const auto shop=api.profileShop(session->token,request);
    const auto shopState=WitherShop::parse(shop.body);
    if(!shop.ok || hits!=shopBefore+2 || !last.endsWith("\r\n\r\n{}") || shopState["balance"]!=140 ||
       shopState["items"].toList().size()!=1 || !last.toLower().contains("authorization: bearer wither-test")) return 14;
    if(!api.buyCosmetic("rune-frame",80,key,session->token,request).ok || !last.startsWith("POST /v1/profile/public/buy ") ||
       !last.contains("\"expected_price\":80") || !last.contains(key.toString(QUuid::WithoutBraces).toLatin1()) ||
       hits!=shopBefore+3) return 15;
    if(!api.equipCosmetic(1,{},key,session->token,request).ok || !last.startsWith("POST /v1/profile/public/equip ") ||
       !last.contains("\"slot\":\"frame\"") || !last.contains("\"item_id\":null") || hits!=shopBefore+4) return 16;
    if(api.buyCosmetic("../bad",1,key,session->token,request).ok ||
       api.equipCosmetic(6,"rune-frame",key,session->token,request).ok || hits!=shopBefore+4) return 17;
    const auto invite=api.friendAction("invite",{},session->token,request);
    const auto inviteCode=invite.body["code"].toString();
    if(!invite.ok || !WitherHttp::Api::validFriendCode(inviteCode) ||
       !api.friendAction("accept",{{"code",inviteCode}},session->token,request).ok ||
       !api.friendAction("share",{{"enabled",false}},session->token,request).ok ||
       !api.friendAction("remove",{{"player_id",key.toString(QUuid::WithoutBraces)}},session->token,request).ok ||
       !api.friendAction("pulse",{{"include_friends",true}},session->token,request).ok ||
       api.friendAction("delete",{},session->token,request).ok || hits!=shopBefore+9) return 19;
    auto badShop=shop.body;
    badShop["equipped"]=QJsonObject{{"frame","not-owned"}};
    if(!WitherShop::parse(badShop).isEmpty()) return 18;
    const QByteArray relayId(32,'a');
    const auto relayRead=relayId+".5.2000000000.r."+QByteArray(64,'b');
    QByteArray chunk="previous";
    if(api.relayChunk(base,relayRead,relayId,0,21,chunk,request)!=0 || !chunk.isEmpty() || relayReads!=1) return 20;
    if(api.relayChunk(base,relayRead,relayId,0,21,chunk,request)!=200 || chunk!=QByteArray(21,'x') ||
       relayReads!=2 || !last.contains(relayRead)) return 21;
    if(api.relayChunk(base,relayRead,relayId,1,21,chunk,request)!=422 || !chunk.isEmpty()) return 22;
    const auto beforeRelayRedirect=hits;
    if(api.relayChunk(base,relayRead,relayId,2,21,chunk,request)!=302 || !chunk.isEmpty() ||
       hits!=beforeRelayRedirect+1) return 23;
    std::puts("Relay: interrupted exact-length response retryable, bad length and redirects stopped.");
    ContentTransfer framed;
    QBuffer blocked;
    blocked.open(QIODevice::WriteOnly);
    if(dl(url("/encoding"),3,blocked,framed) || !blocked.data().isEmpty()) return 41;
    QTimer budget;
    budget.setSingleShot(true);
    QObject::connect(&budget,&QTimer::timeout,&app,[&]{framed.cancel();});
    budget.start(2000);
    if(dl(url("/refusal"),3,blocked,framed) || framed.cancelled() || !blocked.data().isEmpty()) return 42;
    budget.stop();
    std::puts("Unexpected encoding and refused response without body rejected before writing.");
    const auto official=[&](const char *path,QFile &file,ContentTransfer &meter,qint64 expected=3) {
        return WitherHttp::downloadOfficialServerArtifact(WitherHttp::loopback,url(path),expected,file,meter);
    };
    QTemporaryFile asset;
    ContentTransfer fresh;
    if(!asset.open() || !official("/official-recover",asset,fresh) || artifactReads!=3 ||
       fresh.copied!=3 || !asset.seek(0) || asset.readAll()!="jar") return 43;
    QTemporaryFile rejected;
    ContentTransfer fail;
    const auto safeBefore=hits;
    if(!rejected.open() || official("/asset",rejected,fail,2) || hits!=safeBefore+1 ||
       official("/encoding",rejected,fail) || hits!=safeBefore+2 ||
       official("/escape",rejected,fail) || hits!=safeBefore+3 ||
       official("/official-offline",rejected,fail) || hits!=safeBefore+6 ||
       rejected.size()!=0 || fail.copied!=0) return 44;
    ContentTransfer stopped;
    QTimer::singleShot(50,&app,[&]{stopped.cancel();});
    if(official("/official-offline",rejected,stopped) || hits!=safeBefore+7 ||
       !stopped.cancelled() || rejected.size()!=0 || stopped.copied!=0) return 45;
    std::puts("Official artifact: bounded retries after 503 and partial EOF, strict length/origin/encoding, clean staging, cancellation.");
    std::puts("Download restrictions, API routes, token exchange and expired-token rejection verified.");
    {
        QTcpServer primary,reserve;
        if(!primary.listen(QHostAddress::LocalHost) || !reserve.listen(QHostAddress::LocalHost)) return 80;
        auto local=[](const QTcpServer &srv){return QUrl(QString("http://127.0.0.1:%1").arg(srv.serverPort()));};
        QByteArray primaryStatus="503 Service Unavailable", primaryExtra, primaryBody="{}";
        QByteArray observedReserve;
        int reserveHits=0;
        auto connectFixture=[&](QTcpServer &server,bool isReserve){
            QObject::connect(&server,&QTcpServer::newConnection,&server,[&,isReserve]{
                while(auto *sock=server.nextPendingConnection()) {
                    QObject::connect(sock,&QTcpSocket::disconnected,sock,&QObject::deleteLater);
                    QObject::connect(sock,&QTcpSocket::readyRead,sock,[&,sock,isReserve]{
                        auto head=sock->property("head").toByteArray()+sock->readAll();
                        sock->setProperty("head",head);
                        const auto end=head.indexOf("\r\n\r\n");
                        if(end<0 || sock->property("handled").toBool()) return;
                        for(const auto &row:head.left(end).split('\n'))
                            if(row.toLower().startsWith("content-length:") && head.size()-end-4<row.mid(15).trimmed().toInt()) return;
                        sock->setProperty("handled",true);
                        if(isReserve){ ++reserveHits; observedReserve=head; }
                        const auto body=isReserve ? QByteArray("{\"reserve\":true}") : primaryBody;
                        sock->write("HTTP/1.1 "+(isReserve ? QByteArray("200 OK") : primaryStatus)+
                                    "\r\nConnection: close\r\nContent-Length: "+QByteArray::number(body.size())+
                                    "\r\n"+(isReserve ? QByteArray{} : primaryExtra)+"\r\n"+body);
                        sock->disconnectFromHost();
                    });
                }
            });
        };
        connectFixture(primary,false);
        connectFixture(reserve,true);
        const WitherHttp::Api failover(local(primary),local(reserve));
        const auto read=[&]{return failover.read(WitherHttp::Read::Friends,"test-session",request);};
        const auto failoverRead=read();
        if(!failoverRead.ok || !failoverRead.body.value("reserve").toBool() || reserveHits!=1 ||
           !observedReserve.startsWith("GET /v1/friends ") ||
           !observedReserve.toLower().contains("authorization: bearer test-session")) return 81;
        if(!failover.read(WitherHttp::Read::Health,"not-for-health",request).ok || reserveHits!=2 ||
           observedReserve.toLower().contains("authorization:")) return 82;
        if(failover.friendAction("invite",{},"test-session",request).ok || reserveHits!=2) return 83;
        for(const auto &status:{QByteArray("401 Unauthorized"),QByteArray("403 Forbidden"),QByteArray("404 Not Found"),
                                QByteArray("302 Found"),QByteArray("200 OK")}) {
            primaryStatus=status;
            primaryExtra=status.startsWith("302") ? "Location: "+local(reserve).toEncoded()+"/v1/friends\r\n" : QByteArray{};
            primaryBody="broken-json";
            if(read().ok || reserveHits!=2) return 84;
        }
        primaryStatus="503 Service Unavailable";
        const WitherHttp::Api noCustomReserve(local(primary),QUrl("http://192.0.2.1:12345"));
        if(noCustomReserve.read(WitherHttp::Read::Friends,"test-session",request).status!=503 || reserveHits!=2) return 85;
        if(!failover.ownProgress("test-session",request).ok || reserveHits!=3 ||
           !observedReserve.startsWith("POST /v1/friends/progress ") ||
           !observedReserve.endsWith(R"({"player_ids":[]})")) return 87;
        if(!failover.publicAchievementStats("test-session",request).ok || reserveHits!=4 ||
           !observedReserve.startsWith("POST /v1/profile/public/view ") ||
           !observedReserve.endsWith(R"({"achievement_stats":true})")) return 88;
        if(!failover.profileShop("test-session",request).ok || reserveHits!=5 ||
           !observedReserve.startsWith("POST /v1/profile/public/shop ") ||
           !observedReserve.endsWith(R"({"nickname_styles":true,"rank_rewards":true})")) return 89;
        if(failover.listGameInvites("test-session",request).status!=503 ||
           failover.listFriendRequests("test-session",request).status!=503 ||
           failover.buyCosmetic("rune-frame",10,QUuid::createUuid(),"test-session",request).status!=503 ||
           failover.publicVisibility(true,"test-session",request).status!=503 || reserveHits!=5) return 90;
        primary.close();
        if(!read().ok || reserveHits!=6) return 86;
    }
    return 0;
}
