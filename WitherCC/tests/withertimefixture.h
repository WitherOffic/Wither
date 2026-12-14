#pragma once
#include <QElapsedTimer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QTimer>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <functional>
#include "../src/relaycode.h"

class WitherTimeFixture : public QTcpServer {
public:
    int exchanges=0, reads=0,friendsReads=0,publicReads=0,ownProgressReads=0,communityReads=0,presencePulses=0;
    std::function<void()> pendingOwnProgress,pendingVisibility;
    int rosterProgressReads=0;
    int gameInviteLists=0,gameInviteReplies=0,gameInviteSends=0;
    QByteArray gameInviteSendPayload;
    QUuid firstGameInviteNonce;
    bool firstGameDone=false,secondGameDone=false,pinnedInviteFixture=false,pinnedGameDone=false;
    std::function<void()> pendingGameInvites;
    int shopReads=0,shopBuys=0,shopEquips=0;
    bool shopOwned=false,shopEquipped=false;
    int visibilityReads=0,visibilityWrites=0,ownPreviews=0,ownOverviewReads=0;
    bool hoursFixture=false, hoursOffline=false;
    bool bedrockHoursFixture=false, bedrockSession=false;
    int bedrockSeconds=600;
    int hoursDisconnects=0;
    int starts=0, heartbeats=0, ends=0;
    int hoursTotal=45000, hoursPack=3675, lastSeq=0;
    QUuid hoursSession;
    bool hoursLive=false;
    bool ownOverviewFixture=false;
    bool visibilityEnabled=true;
    std::function<void()> pendingPublic,pendingPublicFind;
    int publicFinds=0;
    bool nickPublicFixture=false,nickPublicExtras=false,nickMiniFixture=false;
    int miniViews=0,miniFinds=0;
    std::function<void()> pendingMini;
    std::function<void()> pendingFriends,pendingChat;
    int chatReads=0,chatSends=0,readWrites=0;
    bool receiptFixture=false;
    QJsonObject relayFixture,signedVisualFixture;
    QByteArray relayTicket,outgoingImageSha;
    int relayConfigs=0,relayChunks=0,relayCompletes=0,relayPermits=0,relayPuts=0,relayOutgoingSends=0;
    QByteArray relayUploadId,relayUploadTicket,relayReadTicket,relayPublication;
    qint64 relayUploadBytes=0;
    bool relayOutgoing=false;
    int unreadReads=0,nickFinds=0,nickSends=0,requestLists=0,requestReplies=0;
    bool requestAccepted=false,requestDeclined=false;
    QByteArray pendingNickPayload;
    std::function<void()> pendingNick;
    std::function<void()> pendingUnread;
    bool unreadLiveFixture=false, unreadChangedReceipt=false;
    bool toastFixture=false;
    int toastUnreadA=1,toastUnreadB=0;
    QElapsedTimer unreadLiveRenewal;
    std::function<void()> onReadWrite;
    QByteArray knownSendId,otherSendId,knownPayload;
    bool valid=true;
    std::function<void()> pendingRead;
    WitherTimeFixture() {
        connect(this,&QTcpServer::newConnection,this,[this]{
            while(auto *socket=nextPendingConnection()) {
                connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
                connect(socket,&QTcpSocket::readyRead,socket,[this,socket]{
                    const auto request=socket->property("request").toByteArray()+socket->readAll();
                    socket->setProperty("request",request);
                    const auto end=request.indexOf("\r\n\r\n");
                    if(end<0 || socket->property("handled").toBool()) return;
                    const auto headers=request.left(end).toLower();
                    for(const auto &row:headers.split('\n')) {
                        if(row.startsWith("content-length:") && request.size()-end-4<row.mid(15).trimmed().toInt()) return;
                    }
                    socket->setProperty("handled",true);
                    if(hoursFixture && hoursOffline) {
                        ++hoursDisconnects;
                        socket->abort();
                        return;
                    }
                    QByteArray body;
                    bool lostAck=false,noContent=false,notFound=false;
                    const auto payload=request.mid(end+4);
                    if(request.startsWith("POST /v1/auth/minecraft ") &&
                        headers.contains("\r\nauthorization: bearer fake-minecraft")) {
                        valid &= payload==(exchanges==0 ? "{\"interactive_reentry\":true}" : "{}");
                        ++exchanges;
                        body=R"({"token":"wither-session-fixture","expires_at":4102444800})";
                    } else if(request.startsWith("GET /v1/playtime/me ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++reads;
                        if(hoursFixture) {
                            QJsonArray rows{QJsonObject{{"pack_key","local:10000000000040008000000000000001"},{"seconds",hoursPack}}};
                            if(bedrockHoursFixture) rows.append(QJsonObject{{"pack_key","wither:bedrock"},{"seconds",bedrockSeconds}});
                            body=QJsonDocument(QJsonObject{{"total_seconds",hoursTotal},{"packs",rows}}).toJson();
                        }
                        else body=reads==1 ? R"({"total_seconds":45000,"packs":[{"pack_key":"LOCAL:10000000000040008000000000000001","seconds":3601},{"pack_key":"local:10000000000040008000000000000001","seconds":3675},{"pack_key":"modrinth:SameProject","seconds":7200}]})" :
                                       R"({"total_seconds":0,"packs":[]})";
                    } else if(hoursFixture && request.startsWith("POST /v1/sessions/") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        const auto row=QJsonDocument::fromJson(payload).object();
                        const QUuid id(row["session_id"].toString());
                        valid &= !id.isNull() && row.size()==2;
                        if(request.startsWith("POST /v1/sessions/start ")) {
                            bedrockSession=row["pack_key"]=="wither:bedrock";
                            valid &= !hoursLive && id!=hoursSession &&
                                (bedrockSession ? bedrockHoursFixture : row["pack_key"]=="local:10000000000040008000000000000001");
                            ++starts; hoursSession=id; lastSeq=0; hoursLive=true;
                        } else {
                            const int seq=row["seq"].toInt(-1);
                            valid &= hoursLive && id==hoursSession && seq>lastSeq;
                            lastSeq=seq;
                            if(request.startsWith("POST /v1/sessions/heartbeat ")) ++heartbeats;
                            else if(request.startsWith("POST /v1/sessions/end ")) {
                                ++ends; hoursLive=false;
                                if(bedrockSession) {hoursTotal+=125; bedrockSeconds+=125;}
                                else {hoursTotal+=3675; hoursPack+=3675;}
                            } else valid=false;
                        }
                        body="{}";
                    } else if(request.startsWith("POST /v1/friends/pulse ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        if(payload=="{}") { ++presencePulses; body=R"({"sharing":true})"; }
                        else if(QJsonDocument::fromJson(payload).object()["include_friends"]==true) notFound=true;
                        else valid=false;
                    } else if(request.startsWith("GET /v1/friends ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++friendsReads;
                        const QByteArray roster=R"({"sharing":false,"friends":[{"player_id":"20200000-0000-4000-8000-000000000001","display_name":"Hermit","status":"playing","pack_title":"Hermit pack","session_seconds":15,"pack_seconds":3600,"statistics":{"total_seconds":7200}},{"player_id":"20200000-0000-4000-8000-000000000002","display_name":"Silent","status":"hidden"}]})";
                        if(nickPublicExtras) {
                            auto payload=QJsonDocument::fromJson(roster).object();
                            auto rows=payload.value("friends").toArray();
                            rows.append(QJsonObject{{"player_id","20200000-0000-4000-8000-000000000007"},
                                {"display_name","FastPal"},{"status","online"}});
                            payload["friends"]=rows;
                            body=QJsonDocument(payload).toJson(QJsonDocument::Compact);
                        } else body=!signedVisualFixture.isEmpty() ? QJsonDocument(signedVisualFixture["roster"].toObject()).toJson(QJsonDocument::Compact) :
                             relayOutgoing ? roster : requestAccepted ? R"({"sharing":false,"friends":[{"player_id":"20200000-0000-4000-8000-000000000003","display_name":"FellowOne","status":"offline"}]})" :
                             friendsReads==2 ? R"({"sharing":true,"friends":[]})" :
                             friendsReads==3 ? R"({"sharing":false,"friends":[{"player_id":"20200000-0000-4000-8000-000000000002","display_name":"Silent","status":"hidden","pack_title":"not allowed"}]})" : roster;
                    } else if(request.startsWith("POST /v1/friends/game-invites/list ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++gameInviteLists;
                        valid &= payload=="{}";
                        const auto row=[](const QString &id,qint64 until){
                            return QJsonObject{{"id",id},{"from_player","20200000-0000-4000-8000-000000000001"},
                                {"sender","Hermit"},{"name","Friend pack"},{"minecraft","1.20.1"},{"loader","Fabric"},{"loader_version","0.16.10"},{"expires",until}};
                        };
                        QJsonArray rows;
                        if(!pinnedInviteFixture && !firstGameDone) rows.append(row("50500000-0000-4000-8000-000000000011",4102444800LL));
                        if(!pinnedInviteFixture && !secondGameDone) rows.append(row("50500000-0000-4000-8000-000000000012",4102444800LL));
                        auto pinned=row("50500000-0000-4000-8000-000000000013",4102444800LL);
                        pinned["project"]="abc";pinned["release"]="r2";pinned["sha512"]=QString(128,'a');
                        if(pinnedInviteFixture) {
                            pinned["project"]="BYN9yKrV";pinned["release"]="z0yA5wkL";pinned["loader_version"]="0.18.4";
                            pinned["name"]="Adrenaline exact";
                            pinned["sha512"]="c93f636be2651978ff1b3b807c066cdae74c49e4b26c7ee1a4b84a10eca6fbfdbddfd7d342cff7b6c3e6f71d267efe3810310207530cbea26ef3e2d9bb41e169";
                            if(!pinnedGameDone) rows.append(pinned);
                            pinned["id"]="50500000-0000-4000-8000-000000000015";pinned["sha512"]=QString(128,'b');
                            rows.append(pinned);
                        } else rows.append(pinned);
                        rows.append(row("50500000-0000-4000-8000-000000000014",1));
                        body=QJsonDocument(QJsonObject{{"invites",rows}}).toJson();
                    } else if(request.startsWith("POST /v1/friends/game-invites/send ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++gameInviteSends;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        const QUuid nonce(json["id"].toString());
                        valid &= json.size()==10 && json["name"]=="Alpha project" && json["minecraft"]=="1.20.1" &&
                            json["loader"]=="Vanilla" && json["loader_version"].isNull() && json["pack_version"].isNull() &&
                            json["project"]=="SameProject" && json["release"]=="V1" && json["sha512"]==QString(128,'a') &&
                            json["player_id"]=="20200000-0000-4000-8000-000000000001" && !nonce.isNull();
                        if(gameInviteSends==1) {firstGameInviteNonce=nonce;gameInviteSendPayload=payload;lostAck=true;}
                        else if(gameInviteSends==2) valid &= nonce==firstGameInviteNonce && payload==gameInviteSendPayload;
                        else valid &= gameInviteSends==3 && nonce!=firstGameInviteNonce;
                        body=R"({"ok":true})";
                    } else if(request.startsWith("POST /v1/friends/game-invites/reply ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++gameInviteReplies;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        if(pinnedInviteFixture) {
                            valid &= gameInviteReplies==1 && json.size()==2 && json["answer"]=="accepted" && json["id"]=="50500000-0000-4000-8000-000000000013";
                            pinnedGameDone=valid;
                        } else {
                        const bool first=gameInviteReplies==1;
                        valid &= json.size()==2 && gameInviteReplies<=3 && json["answer"].toString()==(first?"accepted":"declined") &&
                            json["id"].toString()==(first?"50500000-0000-4000-8000-000000000011":"50500000-0000-4000-8000-000000000012");
                        if(first) firstGameDone=true;
                        else if(gameInviteReplies==2) lostAck=true;
                        else if(gameInviteReplies==3) secondGameDone=true;
                        }
                        body=R"({"ok":true})";
                    } else if(request.startsWith("POST /v1/profile/public/") &&
                               (request.startsWith("POST /v1/profile/public/shop ") ||
                                request.startsWith("POST /v1/profile/public/buy ") ||
                                request.startsWith("POST /v1/profile/public/equip ")) &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        const auto json=QJsonDocument::fromJson(payload).object();
                        const QString id="farmer-hat-frame";
                        valid &= json["rank_rewards"].toBool() && json["nickname_styles"].toBool();
                        if(request.startsWith("POST /v1/profile/public/shop ")) ++shopReads;
                        else if(request.startsWith("POST /v1/profile/public/buy ")) {
                            ++shopBuys;
                            valid &= !QUuid(json["request_id"].toString()).isNull() && json["expected_price"].toInt()==60 && json["item_id"].toString()==id && !shopOwned;
                            shopOwned=true;
                            lostAck=true;
                        } else {
                            ++shopEquips;
                            valid &= !QUuid(json["request_id"].toString()).isNull() && json["slot"].toString()=="frame" &&
                                (shopEquips==1?json["item_id"].toString()==id:json["item_id"].isNull()) && shopOwned;
                            shopEquipped=shopEquips==1;
                        }
                        auto items=QJsonArray{QJsonObject{{"id",id},{"slot","frame"},{"rarity","common"},
                            {"price",60},{"level",3},{"owned",shopOwned}}};
                        body=QJsonDocument(QJsonObject{{"balance",shopOwned?200:260},{"level",10},{"items",items},
                            {"equipped",shopEquipped?QJsonObject{{"frame",id}}:QJsonObject{}}}).toJson();
                    } else if(request.startsWith("POST /v1/profile/public/settings ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        if(payload=="{}") ++visibilityReads;
                        else {
                            ++visibilityWrites;
                            const auto json=QJsonDocument::fromJson(payload).object();
                            valid &= json.size()==1 && json["enabled"].isBool() && json["enabled"].toBool()==(visibilityWrites==2) && visibilityWrites<=2;
                            visibilityEnabled=json["enabled"].toBool();
                            lostAck=visibilityWrites==2;
                        }
                        body=QJsonDocument(QJsonObject{{"enabled",visibilityEnabled}}).toJson();
                    } else if(nickMiniFixture && headers.contains("\r\nauthorization: bearer wither-session-fixture") &&
                               (request.startsWith("POST /v1/profile/public/view ") || request.startsWith("POST /v1/profile/public/find "))) {
                        const auto json=QJsonDocument::fromJson(payload).object();
                        const bool byName=request.startsWith("POST /v1/profile/public/find ");
                        const auto expected=QStringList{"20200000-0000-4000-8000-000000000003","20200000-0000-4000-8000-000000000004",
                                                        "20200000-0000-4000-8000-000000000005","20200000-0000-4000-8000-000000000006"};
                        auto row=QJsonDocument::fromJson(R"({"nickname":"FreshGuest","level":2,"total_xp":500,"rank_xp":2850,"total_seconds":7200,"favorite":null,"joined_date":"2026-03-15","week":[{"date":"2026-12-01","seconds":0},{"date":"2026-12-02","seconds":0},{"date":"2026-12-03","seconds":0},{"date":"2026-12-04","seconds":0},{"date":"2026-12-05","seconds":0},{"date":"2026-12-06","seconds":0},{"date":"2026-12-07","seconds":0}]})").object();
                        valid &= json.size()==1;
                        if(byName) {
                            ++miniFinds;
                            valid &= miniFinds==1 && json["nickname"]=="PublicOnly";
                            row["nickname"]="PublicOnly"; row["total_seconds"]=0;
                        } else {
                            ++miniViews;
                            valid &= miniViews<=4 && json["player_id"]==expected.value(miniViews-1);
                            notFound=miniViews==2;
                            row["nickname"]=QStringList{"FreshGuest","QuietOne","WrongPair","LateMini"}.value(miniViews-1);
                            row["player_id"]=miniViews==3?"20200000-0000-4000-8000-000000000099":expected.value(miniViews-1);
                            if(miniViews==1)
                                row["cosmetics"]=QJsonObject{{"frame","lava-frame"},{"background","aurora-citadel-background"}};
                        }
                        body=QJsonDocument(row).toJson();
                    } else if(request.startsWith("POST /v1/profile/public/find ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture") && nickPublicFixture) {
                        ++publicFinds;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        const QStringList expected=nickPublicExtras?QStringList{"FreshGuest","QuietOne","QuietOne","WrongNick","BadPeer","LateGuest"}:
                                                                         QStringList{"FreshGuest","QuietOne","QuietOne","WrongNick","LateGuest"};
                        valid &= json.size()==1 && publicFinds<=expected.size() && expected.value(publicFinds-1)==json["nickname"].toString();
                        notFound=publicFinds==2 || publicFinds==3;
                        body=R"({"nickname":"FreshGuest","level":1,"total_xp":0,"total_seconds":0,"favorite":null,"week":[{"date":"2026-12-01","seconds":0},{"date":"2026-12-02","seconds":0},{"date":"2026-12-03","seconds":0},{"date":"2026-12-04","seconds":0},{"date":"2026-12-05","seconds":0},{"date":"2026-12-06","seconds":0},{"date":"2026-12-07","seconds":0}]})";
                        if(nickPublicExtras && publicFinds==5) body.replace("FreshGuest","BadPeer");
                        if(publicFinds==expected.size()) body.replace("FreshGuest","LateGuest");
                        if(nickPublicExtras && (publicFinds==1 || publicFinds==5)) {
                            auto row=QJsonDocument::fromJson(body).object();
                            row["player_id"]="20200000-0000-4000-8000-000000000003";
                            if(publicFinds==1) row["cosmetics"]=QJsonObject{{"frame","founder-frame"},
                                {"background","founders-horizon-background"},{"nickname","nick-founder"}};
                            body=QJsonDocument(row).toJson();
                        }
                    } else if(request.startsWith("POST /v1/profile/public/view ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture") && payload=="{}" && ownOverviewFixture) {
                        ++ownOverviewReads;
                        body=R"({"nickname":"FixturePlayer","level":1,"total_xp":0,"total_seconds":45000,"joined_date":"2026-12-01","favorite":{"name":"Server fixture pack","seconds":4200},"cosmetics":{"background":"founders-horizon-background","nickname":"nick-founder"},"week":[{"date":"2026-12-01","seconds":100},{"date":"2026-12-02","seconds":200},{"date":"2026-12-03","seconds":300},{"date":"2026-12-04","seconds":400},{"date":"2026-12-05","seconds":500},{"date":"2026-12-06","seconds":600},{"date":"2026-12-07","seconds":700}]})";
                    } else if(request.startsWith("POST /v1/profile/public/view ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture") && payload=="{}") {
                        ++ownPreviews;
                        valid &= ownPreviews==1 && !visibilityEnabled;
                        body=R"({"nickname":"FixturePlayer","level":1,"total_xp":0,"total_seconds":0,"favorite":null,"week":[{"date":"2026-12-01","seconds":0},{"date":"2026-12-02","seconds":0},{"date":"2026-12-03","seconds":0},{"date":"2026-12-04","seconds":0},{"date":"2026-12-05","seconds":0},{"date":"2026-12-06","seconds":0},{"date":"2026-12-07","seconds":0}]})";
                    } else if(request.startsWith("POST /v1/friends/progress ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        const auto json=QJsonDocument::fromJson(payload).object();
                        const auto peers=json["player_ids"].toArray();
                        valid &= json.size()==1 && json["player_ids"].isArray();
                        if(peers.isEmpty()) {
                            ++ownProgressReads;
                            body=R"({"self_player_id":"20200000-0000-4000-8000-000000000099","profiles":[{"player_id":"20200000-0000-4000-8000-000000000099","xp":500,"rank_xp":2850,"achievements":[{"id":"friend-first","earned_at":1760000000}]}]})";
                        } else {
                            ++rosterProgressReads;
                            valid &= peers==QJsonArray{QStringLiteral("20200000-0000-4000-8000-000000000001")};
                            body=R"({"self_player_id":"20200000-0000-4000-8000-000000000099","profiles":[{"player_id":"20200000-0000-4000-8000-000000000099","xp":0,"achievements":[]},{"player_id":"20200000-0000-4000-8000-000000000001","xp":800,"rank_xp":2850,"achievements":[]}]})";
                        }
                    } else if(request.startsWith("POST /v1/profile/public/view ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture") &&
                               QJsonDocument::fromJson(payload).object()["achievement_stats"].toBool()) {
                        ++communityReads;
                        valid &= payload=="{\"achievement_stats\":true}";
                        body=R"({"achievement_stats":{"participants":20,"earned":{"friend-first":5}}})";
                    } else if(request.startsWith("POST /v1/profile/public/view ") && signedVisualFixture.value("state")=="Hidden" &&
                              headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++publicReads;
                        valid &= QJsonDocument::fromJson(payload).object()==QJsonObject{{"player_id","20200000-0000-4000-8000-000000000003"}};
                        notFound=true;
                        body="{}";
                    } else if(request.startsWith("POST /v1/profile/public/view ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++publicReads;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        valid &= json.size()==1 && json["player_id"].toString()==(publicReads==2?
                            "20200000-0000-4000-8000-000000000002":"20200000-0000-4000-8000-000000000001");
                        notFound=publicReads==2;
                        body=R"({"player_id":"20200000-0000-4000-8000-000000000001","nickname":"Hermit","level":2,"total_xp":500,"rank_xp":2850,"total_seconds":0,"favorite":null,"joined_date":"2026-12-01","week":[{"date":"2026-12-01","seconds":0},{"date":"2026-12-02","seconds":0},{"date":"2026-12-03","seconds":0},{"date":"2026-12-04","seconds":0},{"date":"2026-12-05","seconds":0},{"date":"2026-12-06","seconds":0},{"date":"2026-12-07","seconds":0}],"achievements":[{"id":"friend-first","earned_at":1760000000}]})";
                        if(publicReads==3) body.replace("\"Hermit\"","\"Mismatch\"");
                    } else if(!relayFixture.isEmpty() && request.startsWith("GET /v1/friends/transfer-config ") &&
                              headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++relayConfigs;
                        body=QJsonDocument(QJsonObject{{"origin",origin().toString()}}).toJson();
                    } else if(relayOutgoing && request.startsWith("POST /v1/friends/transfer-ticket ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++relayPermits;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        relayUploadId=json["id"].toString().toLatin1();
                        relayUploadBytes=json["size"].toInteger(-1);
                        valid &= relayUploadId.size()==32 && relayUploadBytes>22 && relayUploadBytes<65536 &&
                                 relayConfigs==relayPermits && json["ttl_seconds"].toInt()==86400;
                        const auto common=relayUploadId+"."+QByteArray::number(relayUploadBytes)+"."+QByteArray::number(QDateTime::currentSecsSinceEpoch()+600);
                        relayUploadTicket=common+".u."+QByteArray(64,'a');
                        relayReadTicket=common+".r."+QByteArray(64,'b');
                        body=QJsonDocument(QJsonObject{{"origin",origin().toString()},{"upload",QString::fromLatin1(relayUploadTicket)},
                            {"read",QString::fromLatin1(relayReadTicket)}}).toJson();
                    } else if(relayOutgoing && request.startsWith("PUT /v1/chunk/")) {
                        ++relayPuts;
                        valid &= relayPuts==relayPermits && request.startsWith("PUT /v1/chunk/"+relayUploadId+"/0 ") &&
                                 headers.contains("\r\nauthorization: bearer "+relayUploadTicket) &&
                                 !headers.contains("wither-session-fixture") && !headers.contains("fake-minecraft") &&
                                 payload.size()==relayUploadBytes+16;
                        noContent=true;
                    } else if(relayOutgoing && request.startsWith("POST /v1/friends/chat/send ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++relayOutgoingSends;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        const auto share=json["share_code"].toString();
                        const auto code=RelayCode::parse(share);
                        const auto text=json["text"].toString();
                        const bool shot=relayOutgoingSends==3;
                        valid &= relayPuts==(shot?2:1) && code && code->bearer==relayReadTicket &&
                                 code->bytes==relayUploadBytes && code->screenshot==shot &&
                                 json["player_id"]=="20200000-0000-4000-8000-000000000001" &&
                                 !QUuid(json["request_id"].toString()).isNull() &&
                                 (shot ? text==(relayFixture["format"]=="jpeg"?"Screenshot: transfer.jpg":"Screenshot: transfer.png") &&
                                  code->digest==outgoingImageSha : text.contains("Same display name"));
                        if(relayOutgoingSends==1) {relayPublication=payload;lostAck=true;}
                        if(relayOutgoingSends==2) valid &= relayPublication==payload;
                        body=QJsonDocument(QJsonObject{{"message",QJsonObject{{"mine",true},{"seq",901+relayOutgoingSends},
                            {"sent",QDateTime::currentSecsSinceEpoch()},{"text",text},{"share_code",share}}}}).toJson();
                    } else if(!relayFixture.isEmpty() && request.startsWith("POST /v1/complete/")) {
                        ++relayCompletes;
                        valid &= request.startsWith("POST /v1/complete/0123456789abcdef0123456789abcdef ") &&
                                 headers.contains("\r\nauthorization: bearer "+relayTicket) &&
                                 !headers.contains("wither-session-fixture") && !headers.contains("fake-minecraft") && payload.isEmpty();
                        noContent=true;
                    } else if(!relayFixture.isEmpty() && request.startsWith("GET /v1/chunk/")) {
                        ++relayChunks;
                        valid &= request.startsWith("GET /v1/chunk/0123456789abcdef0123456789abcdef/0 ") &&
                                 headers.contains("\r\nauthorization: bearer "+relayTicket) &&
                                 !headers.contains("wither-session-fixture") && !headers.contains("fake-minecraft");
                        body=QByteArray::fromBase64(relayFixture["chunk"].toString().toLatin1());
                        if(relayChunks==1 && !body.isEmpty()) body[body.size()-1]=body.back()^1;
                    } else if(!signedVisualFixture.isEmpty() && request.startsWith("POST /v1/friends/chat/history ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++chatReads;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        valid &= json["player_id"]==signedVisualFixture["peer"] && json["before"].isNull();
                        body=QJsonDocument(signedVisualFixture["history"].toObject()).toJson(QJsonDocument::Compact);
                    } else if(!relayFixture.isEmpty() && request.startsWith("POST /v1/friends/chat/history ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++chatReads;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        valid &= json["player_id"]=="20200000-0000-4000-8000-000000000001" && json["before"].isNull();
                        relayTicket="0123456789abcdef0123456789abcdef."+QByteArray::number(relayFixture["bytes"].toInteger())+
                            "."+QByteArray::number(QDateTime::currentSecsSinceEpoch()+600)+".r."+QByteArray(64,'a');
                        QJsonObject preview{{"Name","Relay Fixture"},{"ModCount",1}};
                        if(relayFixture["screenshot"].toBool()) {
                            preview["Kind"]="screenshot";
                            preview["Name"]=relayFixture["format"]=="jpeg"?"Fixture shot.jpg":"Fixture shot.png";
                        }
                        const auto raw=QJsonDocument(QJsonObject{{"Key",relayFixture["key"]},{"Digest",relayFixture["sha"]},
                            {"Ticket",QString::fromLatin1(relayTicket)},{"Preview",preview}}).toJson(QJsonDocument::Compact);
                        const auto msg=QJsonObject{{"seq",9007199254740993LL},{"mine",false},{"text","A modpack"},{"sent",1760000000},
                            {"shared_pack",true},{"share_code","wither-share:"+QString::fromLatin1(raw.toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals))}};
                        body=QJsonDocument(QJsonObject{{"messages",QJsonArray{msg}},{"has_older",false}}).toJson();
                    } else if(request.startsWith("POST /v1/friends/chat/history ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++chatReads;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        const auto peer=json["player_id"].toString();
                        const auto before=json["before"];
                        valid &= (!receiptFixture && chatReads==3 ? peer=="20200000-0000-4000-8000-000000000002" :
                                                peer=="20200000-0000-4000-8000-000000000001");
                        valid &= (!receiptFixture && chatReads==2 ? before.toInteger()==9007199254740993LL : before.isNull());
                        body=receiptFixture ? (unreadLiveFixture && !unreadChangedReceipt ?
                             R"({"has_older":false,"messages":[{"seq":9007199254740993,"text":"Incoming","mine":false,"sent":1760000000},{"seq":9007199254740994,"text":"Read outgoing","mine":true,"read":false,"sent":1760000002}]})" :
                             R"({"has_older":false,"messages":[{"seq":9007199254740993,"text":"Incoming","mine":false,"sent":1760000000},{"seq":9007199254740994,"text":"Read outgoing","mine":true,"read":true,"sent":1760000002}]})") :
                             chatReads==1 ? R"({"has_older":true,"messages":[{"seq":9007199254740993,"text":"New chat line","mine":false,"sent":1760000000}]})" :
                             chatReads==2 ? R"({"has_older":false,"messages":[{"seq":10,"text":"Older chat line","mine":true,"sent":1759999000}]})" :
                                            R"({"has_older":false,"messages":[{"seq":1,"text":"Other peer","mine":false,"sent":1760000005}]})";
                    } else if(toastFixture && request.startsWith("POST /v1/friends/chat/send ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++chatSends;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        const auto id=json["request_id"].toString();
                        valid &= json.size()==3 && !QUuid(id).isNull() &&
                                 json["player_id"].toString()=="20200000-0000-4000-8000-000000000001" &&
                                 json["text"].toString()=="Fixture quick reply";
                        if(chatSends==1) {
                            knownSendId=id.toLatin1();knownPayload=payload;lostAck=true;
                        } else {
                            valid &= chatSends==2 && id.toLatin1()==knownSendId && payload==knownPayload;
                            body=R"({"message":{"seq":9007199254740994,"text":"Fixture quick reply","mine":true,"sent":1760000002}})";
                        }
                    } else if(request.startsWith("POST /v1/friends/chat/send ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++chatSends;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        const auto id=json["request_id"].toString();
                        valid &= json.size()==3 && !QUuid(id).isNull() &&
                                 json["player_id"].toString()=="20200000-0000-4000-8000-000000000001" &&
                                 json["text"].toString()=="Synthetic <message> ❤️";
                        if(chatSends==1) {
                            knownSendId=id.toLatin1();knownPayload=payload;lostAck=true;
                        } else if(chatSends==2) {
                            valid &= id.toLatin1()==knownSendId && payload==knownPayload;
                            body=R"({"message":{"seq":9007199254740994,"text":"Synthetic <message> ❤️","mine":true,"sent":1760000002}})";
                        } else {
                            otherSendId=id.toLatin1();
                            valid &= chatSends==3 && otherSendId!=knownSendId;
                            body=R"({"message":{"seq":9007199254740995,"text":"Unconfirmed echo","mine":true,"sent":1760000003}})";
                        }
                    } else if(request.startsWith("POST /v1/friends/chat/read ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++readWrites;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        const auto peer=json["player_id"].toString();
                        if(!signedVisualFixture.isEmpty()) valid &= json.size()==2 &&
                            peer==signedVisualFixture["peer"].toString() && json["through"].toInteger()==2;
                        else valid &= json.size()==2 && (peer=="20200000-0000-4000-8000-000000000001" ||
                            (!receiptFixture && peer=="20200000-0000-4000-8000-000000000002")) &&
                            (receiptFixture ? json["through"].toInteger()==9007199254740993LL : json["through"].toInteger()>0);
                        noContent=true;
                        if(onReadWrite) onReadWrite();
                    } else if(toastFixture && request.startsWith("POST /v1/friends/chat/unread ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++unreadReads;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        valid &= json.size()==3 && json["live"].toBool() && json["player_id"].isNull();
                        QJsonArray rows;
                        if(toastUnreadA) rows.append(QJsonObject{{"player_id","20200000-0000-4000-8000-000000000001"},{"display_name","Hermit"},{"count",toastUnreadA}});
                        if(toastUnreadB) rows.append(QJsonObject{{"player_id","20200000-0000-4000-8000-000000000002"},{"display_name","Silent"},{"count",toastUnreadB}});
                        body=QJsonDocument(QJsonObject{{"conversations",rows},{"total",toastUnreadA+toastUnreadB}}).toJson();
                    } else if(request.startsWith("POST /v1/friends/chat/unread ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++unreadReads;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        const auto cursor=json["cursor"];
                        const bool scoped=unreadReads>=2 && unreadReads<=5;
                        valid &= unreadLiveFixture && json.size()==3 && json["live"].toBool() &&
                            (scoped ? json["player_id"].toString()=="20200000-0000-4000-8000-000000000001" :
                                      json["player_id"].isNull()) &&
                            (unreadReads==4?cursor.toString()==QString(64,'b'):
                             unreadReads==5?cursor.toString()==QString(64,'c'):cursor.isNull());
                        if(unreadReads==3) valid &= readWrites==1;
                        if(unreadReads==5) valid &= unreadLiveRenewal.isValid() && unreadLiveRenewal.elapsed()<1200;
                        const int count=unreadReads==1 ? 105 : (unreadReads==3 || unreadReads==4) ? 37 : 182;
                        QJsonArray rows{QJsonObject{{"player_id","20200000-0000-4000-8000-000000000002"},{"display_name","Silent"},{"count",37}}};
                        if(unreadReads==1) rows.append(QJsonObject{{"player_id","20200000-0000-4000-8000-000000000001"},{"display_name","Hermit"},{"count",68}});
                        body=QJsonDocument(QJsonObject{{"conversations",rows},{"total",count},{"cursor",QString(64,unreadReads==1?'a':unreadReads==3?'b':unreadReads==4?'c':'d')}}).toJson();
                    } else if(request.startsWith("POST /v1/friends/nick/find ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++nickFinds;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        const auto nick=json["nickname"].toString();
                        if(nickMiniFixture) {
                            const auto expected=QStringList{"FreshGuest","QuietOne","PublicOnly","WrongPair","LateMini"};
                            valid &= json.size()==1 && nickFinds<=expected.size() && expected.value(nickFinds-1)==nick;
                            notFound=nickFinds==3;
                            const QString id=QStringLiteral("20200000-0000-4000-8000-00000000000")+
                                QString::number(nickFinds==1?3:nickFinds==2?4:nickFinds==4?5:6);
                            body=QJsonDocument(QJsonObject{{"nickname",nick},{"player_id",id},{"relationship","none"}}).toJson();
                        } else {
                        valid &= json.size()==1 && (nickPublicExtras ? (nickFinds==1 ? nick=="FreshGuest" : nickFinds==2 && nick=="BadPeer") :
                                     (nickFinds==1 ? nick=="MissingOne" : nickFinds==2 ? nick=="qtFriend" : nick=="CloseTest"));
                        notFound=!nickPublicExtras && nickFinds==1;
                        body=nickFinds==2 ? R"({"player_id":"20200000-0000-4000-8000-000000000003","nickname":"QTFriend","relationship":"none"})" :
                            R"({"player_id":"20200000-0000-4000-8000-000000000004","nickname":"CloseTest","relationship":"none"})";
                        if(nickPublicExtras) body=QJsonDocument(QJsonObject{{"nickname",nick},{"relationship","none"},
                            {"player_id",nickFinds==1?"20200000-0000-4000-8000-000000000003":"20200000-0000-4000-8000-000000000004"}}).toJson();
                        }
                    } else if(request.startsWith("POST /v1/friends/nick/send ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++nickSends;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        valid &= json.size()==2 && json["player_id"].toString()=="20200000-0000-4000-8000-000000000003" &&
                            !QUuid(json["request_id"].toString()).isNull();
                        if(nickSends==1) {pendingNickPayload=payload;lostAck=true;}
                        else valid &= nickSends==2 && payload==pendingNickPayload;
                        body=R"({"ok":true})";
                    } else if(request.startsWith("POST /v1/friends/nick/list ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++requestLists;
                        valid &= payload=="{}";
                        QJsonArray rows;
                        const auto row=[](const QString &id,const QString &peer,const QString &name){
                            return QJsonObject{{"id",id},{"player_id",peer},{"nickname",name},{"expires",4102444800LL}};
                        };
                        if(!requestAccepted) rows.append(row("50500000-0000-4000-8000-000000000001","20200000-0000-4000-8000-000000000003","FellowOne"));
                        if(!requestDeclined) rows.append(row("50500000-0000-4000-8000-000000000002","20200000-0000-4000-8000-000000000004","FellowTwo"));
                        auto sent=row("50500000-0000-4000-8000-000000000003","20200000-0000-4000-8000-000000000005","Outbound");
                        sent["created"]=1760000000;sent["status"]="pending";
                        body=QJsonDocument(QJsonObject{{"requests",rows},{"sent",QJsonArray{sent}}}).toJson();
                    } else if(request.startsWith("POST /v1/friends/nick/reply ") &&
                               headers.contains("\r\nauthorization: bearer wither-session-fixture")) {
                        ++requestReplies;
                        const auto json=QJsonDocument::fromJson(payload).object();
                        const bool accept=requestReplies==1;
                        valid &= json.size()==2 && json["answer"].toString()==(accept?"accepted":"declined") &&
                            json["id"].toString()==(accept?"50500000-0000-4000-8000-000000000001":"50500000-0000-4000-8000-000000000002");
                        if(accept) requestAccepted=true;
                        else if(requestReplies==2) lostAck=true;
                        else if(requestReplies==3) requestDeclined=true;
                        else valid=false;
                        body=R"({"ok":true})";
                    } else valid=false;
                    const auto reply="HTTP/1.1 "+QByteArray(!valid ? "403 Forbidden" : lostAck ? "503 Service Unavailable" : noContent ? "204 No Content" : notFound ? "404 Not Found" : "200 OK")+
                        "\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: "+
                        QByteArray::number(body.size())+"\r\n\r\n"+body;
                    auto send=[socket,reply]{ socket->write(reply);socket->disconnectFromHost(); };
                    if(request.startsWith("GET ") && reads==3 && pendingRead) {
                        QTimer::singleShot(300,socket,send);
                        pendingRead();
                        return;
                    }
                    if(request.startsWith("GET /v1/friends ") && friendsReads==4 && pendingFriends) {
                        QTimer::singleShot(250,socket,send);
                        pendingFriends();
                        return;
                    }
                    if(request.startsWith("POST /v1/friends/chat/history ") && chatReads==3 && pendingChat) {
                        QTimer::singleShot(250,socket,send);
                        pendingChat();
                        return;
                    }
                    if(request.startsWith("POST /v1/friends/chat/unread ") && unreadLiveFixture) {
                        if(unreadReads==2 || unreadReads==5) {QTimer::singleShot(1500,socket,send);return;}
                        if(unreadReads==4) {
                            QTimer::singleShot(850,socket,[this,send]{
                                unreadChangedReceipt=true;
                                unreadLiveRenewal.start();
                                send();
                            });
                            return;
                        }
                        if(unreadReads==6 && pendingUnread) {
                            QTimer::singleShot(260,socket,send);
                            pendingUnread();
                            return;
                        }
                    }
                    if(request.startsWith("POST /v1/friends/nick/find ") && nickFinds==3 && pendingNick) {
                        QTimer::singleShot(250,socket,send);
                        pendingNick();
                        return;
                    }
                    if(request.startsWith("POST /v1/friends/game-invites/list ") && gameInviteLists==5 && pendingGameInvites) {
                        QTimer::singleShot(250,socket,send);pendingGameInvites();return;
                    }
                    if(request.startsWith("POST /v1/profile/public/settings ") && payload=="{}" && visibilityReads==3 && pendingVisibility) {
                        QTimer::singleShot(250,socket,send);pendingVisibility();return;
                    }
                    if(request.startsWith("POST /v1/friends/progress ") && ownProgressReads==2 && pendingOwnProgress) {
                        QTimer::singleShot(250,socket,send);pendingOwnProgress();return;
                    }
                    if(request.startsWith("POST /v1/profile/public/find ") && publicFinds==(nickPublicExtras?6:5) && pendingPublicFind) {
                        QTimer::singleShot(250,socket,send);pendingPublicFind();return;
                    }
                    if(nickMiniFixture && request.startsWith("POST /v1/profile/public/view ") && miniViews==4 && pendingMini) {
                        QTimer::singleShot(260,socket,send);pendingMini();return;
                    }
                    if(request.startsWith("POST /v1/profile/public/view ") && publicReads==4 && pendingPublic) {
                        QTimer::singleShot(250,socket,send);pendingPublic();return;
                    }
                    send();
                });
            }
        });
    }
    QUrl origin() const { return QUrl(QString("http://127.0.0.1:%1").arg(serverPort())); }
};
