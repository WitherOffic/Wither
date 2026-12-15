#pragma once
#include "../src/witherscope.h"
#include "../src/minecraftauthcontroller.h"
#include "../src/accountprogress.h"
#include "../src/friendpublicprofile.h"
#include "../src/friendsroster.h"
#include "../src/friendnickname.h"
#include "../src/gameinvitations.h"
#include "../src/unreadcounts.h"
#include "../src/withershop.h"
#include "../src/chatpage.h"
#include "../src/packfiles.h"
#include <QEventLoop>
#include <QElapsedTimer>
#include <QLockFile>
#include <QRegularExpression>
#include <QTimer>
#include <cstdio>

inline int testWitherProduction(const QString &storage,const QString &expectedNick,bool socialWrites) {
    if(!QRegularExpression(QStringLiteral(R"(\A[A-Za-z0-9_]{3,16}\z)")).match(expectedNick).hasMatch() ||
       !PackFiles::plainDirectoryTree(storage)) return 811;
    const auto lockPath=QDir(storage).filePath(".wither-launcher-window.lock");
    if(PackFiles::redirected(QFileInfo(lockPath))) return 812;
    QLockFile lock(lockPath);
    lock.setStaleLockTime(0);
    if(!lock.tryLock(0)) {
        std::puts("Production diagnostic stopped: the saved profile is in use by another launcher.");
        return 813;
    }
    MinecraftAuthController auth(nullptr,[](const QUrl &){return false;},{},storage);
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout,&QTimer::timeout,&loop,&QEventLoop::quit);
    QObject::connect(&auth,&MinecraftAuthController::changed,&loop,[&] {if(!auth.busy()) loop.quit();});
    timeout.start(36000);
    auth.restore();
    if(auth.busy()) loop.exec();
    const auto identity=auth.launchIdentity();
    if(!identity || identity->name.compare(expectedNick,Qt::CaseInsensitive)!=0) {
        std::puts(identity?"Production diagnostic stopped: the stored Minecraft account does not match the authorized account.":
                            "Production diagnostic stopped: saved Microsoft sign-in did not restore.");
        return 814;
    }
    std::puts("Microsoft, Xbox Live, XSTS, Minecraft entitlement and exact account check passed.");
    ContentTransfer task;
    const WitherHttp::Api api;
    const auto session=api.exchange(identity->minecraftBearer,false,task);
    if(!session) {std::puts("Production Wither token exchange did not return a usable session.");return 815;}
    std::puts("Production Wither token exchange passed (no interactive reset).");
    const auto bearer=session->token;
    int passed=0, failed=0;
    const auto check=[&](const char *name,const WitherHttp::Result &r,bool parsed) {
        const bool ok=r.ok && parsed;
        if(ok) ++passed; else ++failed;
        std::printf("%s: HTTP %d, %s\n",name,r.status,ok?"valid contract":"not verified");
        std::fflush(stdout);
        return ok;
    };
    AccountProgress progress;
    const auto generation=progress.begin(QUuid::fromRfc4122(QByteArray::fromHex(identity->id.toLatin1())));
    const auto time=api.read(WitherHttp::Read::Playtime,bearer,task);
    if(check("playtime/me",time,time.ok && progress.acceptPlaytime(generation,time.body)))
        std::printf("Confirmed own Wither playtime (seconds): %lld\n",static_cast<long long>(progress.playtime().value("totalSeconds").toLongLong()));
    const auto rank=api.ownProgress(bearer,task);
    check("verified progress",rank,rank.ok && progress.acceptProgress(generation,rank.body));
    const auto trends=api.publicAchievementStats(bearer,task);
    check("community achievements",trends,trends.ok && progress.acceptStats(generation,trends.body));
    const auto friends=api.read(WitherHttp::Read::Friends,bearer,task);
    const auto roster=friends.ok?parseFriendsRoster(friends.body):std::nullopt;
    check("friends roster",friends,bool(roster));
    const auto requests=api.listFriendRequests(bearer,task);
    check("nickname requests",requests,bool(parseFriendRequests(requests.body)));
    const auto game=api.listGameInvites(bearer,task);
    check("game invitations",game,bool(parseGameInvites(game.body,QDateTime::currentSecsSinceEpoch())));
    const auto unread=api.unreadChats({},bearer,task);
    check("unread overview",unread,bool(parseUnreadCounts(unread.body)));
    const auto privacy=api.publicVisibility(std::nullopt,bearer,task);
    check("own profile settings (read)",privacy,privacy.body["enabled"].isBool());
    const auto own=api.ownPublicPreview(bearer,task);
    check("own profile overview",own,bool(parseFriendPublicProfile(own.body,identity->name,{})));
    const auto shop=api.profileShop(bearer,task);
    const auto store=WitherShop::parse(shop.body);
    check("profile shop",shop,!store.isEmpty());
    const auto relay=api.read(WitherHttp::Read::TransferConfig,bearer,task);
    const QUrl origin(relay.body["origin"].toString(),QUrl::StrictMode);
    check("relay configuration",relay,origin.isValid() && origin.scheme()=="https" && !origin.host().isEmpty() && origin.userInfo().isEmpty());
    if(!socialWrites && roster) {
        const auto rows=roster->value("friends").toList();
        if(!rows.isEmpty()) {
            const QUuid peer(rows.front().toMap().value("id").toString());
            if(!peer.isNull()) {
                const auto initial=api.unreadChats({},bearer,task,peer);
                const auto first=parseUnreadCounts(initial.body);
                if(check("scoped chat unread initial",initial,first && !first->cursor.isEmpty())) {
                    QElapsedTimer hold;
                    hold.start();
                    const auto renewed=api.unreadChats(first->cursor,bearer,task,peer);
                    const auto second=parseUnreadCounts(renewed.body);
                    check("scoped chat unread continuation",renewed,second && !second->cursor.isEmpty());
                    std::printf("Scoped continuation duration (ms): %lld\n",static_cast<long long>(hold.elapsed()));
                    if(const auto global=parseUnreadCounts(unread.body))
                        std::printf("Initial scoped and global unread totals agree: %s\n",global->total==first->total?"yes":"no or changed");
                }
            }
        }
    }
    std::printf("Authenticated production reads: %d passed, %d not verified.\n",passed,failed);
    if(!socialWrites) return failed?816:0;

    // One declared test message, only to the project collaborator already present in the authenticated roster.
    QUuid friendId;
    if(roster) for(const auto &row:friends.body["friends"].toArray()) {
        const auto peer=row.toObject();
        const auto nick=peer["display_name"].toString().toLower();
        if(nick=="ximik21" || nick=="ximik_101") {
            if(!friendId.isNull()) { friendId=QUuid{};break; } // Do not guess if the result is ambiguous.
            friendId=QUuid(peer["player_id"].toString());
        }
    }
    bool sent=false, purchase=false;
    if(friendId.isNull()) std::puts("Production chat write skipped: one unambiguous project collaborator was not found.");
    else {
        const QString message=QStringLiteral("Тест Wither: проверяю доставку сообщения 😊 Отвечать не нужно.");
        const auto r=api.sendChat(friendId,QUuid::createUuid(),message,bearer,task);
        const auto row=r.body["message"].toObject();
        const auto seq=row["seq"].toInteger(-1);
        const bool echo=r.ok && row["mine"]==true && row["text"]==message && seq>0;
        if(echo) {
            const auto back=api.readChat(friendId,0,bearer,task);
            for(const auto &line:back.body["messages"].toArray()) {
                const auto msg=line.toObject();
                sent |= back.ok && msg["mine"]==true && msg["seq"].toInteger(-1)==seq && msg["text"]==message;
            }
        }
        // Never replay an unconfirmed live mutation.
        std::printf("Production chat write HTTP %d: %s\n",r.status,sent?"confirmed by exact history readback":
                                                            echo?"accepted, history readback did not match":"not confirmed; not retried");
    }
    if(!store.isEmpty()) {
        const auto balance=store["balance"].toInt(),level=store["level"].toInt();
        QString selected;int price=0;
        for(const auto &value:store["items"].toList()) {
            const auto item=value.toMap();
            const auto p=item["price"].toInt();
            if(item["owned"].toBool() || !WitherShop::validId(item["id"].toString()) ||
                item["level"].toInt()>level || p<=0 || p>balance || (price && p>=price)) continue;
            price=p;selected=item["id"].toString();
        }
        if(!selected.isEmpty()) {
            const auto reply=api.buyCosmetic(selected,price,QUuid::createUuid(),bearer,task);
            const auto check=api.profileShop(bearer,task);
            const auto after=WitherShop::parse(check.body);
            bool owned=false;
            for(const auto &value:after.value("items").toList()) {
                const auto item=value.toMap();
                owned |= item["id"]==selected && item["owned"].toBool();
            }
            purchase=reply.ok && check.ok && owned && after.value("balance").toInt()==balance-price;
            std::printf("Production shop write HTTP %d: cheapest eligible item %s, %d in-game coins, %s.\n",
                reply.status,qUtf8Printable(selected),price,purchase?"ownership and debit verified":
                owned?"owned after request but exact debit not confirmed; not retried":"not confirmed; not retried");
        } else std::puts("Production shop write skipped: no affordable unowned item.");
    } else std::puts("Production shop write skipped: catalogue contract not verified.");
    return (sent && purchase && !failed)?0:817;
}
