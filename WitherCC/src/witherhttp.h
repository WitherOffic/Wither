#pragma once
#include "contentdownload.h"
#include <QJsonObject>
#include <QDateTime>
#include <QUuid>
#include <optional>

namespace WitherHttp {
using UrlPolicy = std::function<bool(const QUrl &)>;
ContentDownload::Source download(UrlPolicy allowed);
// For official Java runtime archives. Same redirect checks, a longer overall deadline,
// and a short idle timeout. Caller still checks exact size and published SHA-256.
ContentDownload::Source downloadRuntime(UrlPolicy allowed);
// Retry only a transient result from a direct, pinned public Modrinth CDN file.
ContentDownload::Source downloadPackFiles(UrlPolicy allowed);
ContentDownload::Source downloadAtMost(UrlPolicy allowed);
// For official Minecraft server artifacts only. Caller verifies the pinned digest
// before publication. Output must be a private, newly opened empty staging file.
bool downloadOfficialServerArtifact(UrlPolicy allowed,const QUrl &url,qint64 expected,QFile &out,ContentTransfer &task);
// Fresh transport for a pinned, public Minecraft client asset after an ordinary request fails.
bool recoverOfficialClientAsset(const QUrl &url,qint64 expected,QFile &out,ContentTransfer &task);
// Construct, use and destroy within one worker thread; reuses network connections.
ContentDownload::Source downloadSession(UrlPolicy allowed);
bool loopback(const QUrl &url);
// Public /healthz on the two fixed Wither origins; no credentials or redirects.
int healthLatency(bool reserve, ContentTransfer &task);
// Public bounded metadata, no redirects and no credentials. Caller validates the URL provenance.
QByteArray publicDocument(const QUrl &url,qint64 max,ContentTransfer &task);
QJsonDocument lookupPublicModrinthHashes(const QStringList &hashes,ContentTransfer &task,
                                         const QString &game={},const QString &loader={});

enum class Read { Health, Playtime, Friends, TransferConfig };
enum class GameEvent { Start, Heartbeat, End };
struct Result {
    int status = 0;
    QJsonObject body;
    bool ok = false;
};
enum class MinecraftRoute { MicrosoftToken, Xbox, Xsts, MinecraftLogin, Entitlements, Profile, SkinClassic, SkinSlim };
Result minecraftJson(MinecraftRoute route,const QByteArray &body,const QByteArray &bearer,ContentTransfer &task);

struct Session {
    QByteArray token;
    QDateTime expires;
};
class Api {
    QUrl origin_;
    QUrl loopbackReadReserve_;
    // Contract-declared queries only; do not pass mutations to this adapter.
    Result readJson(const QString &path,const QByteArray &bearer,ContentTransfer &task,
                    const QByteArray &post={},qint64 limit=1024*1024,
                    const QByteArray &legacyPost={}) const;
public:
    explicit Api(QUrl origin = QUrl("https://witherlauncher.top")) : origin_(std::move(origin)) {}
    // Test seam: a caller-supplied reserve is honored only for valid loopback pairs.
    Api(QUrl origin,QUrl loopbackReadReserve)
        : origin_(std::move(origin)), loopbackReadReserve_(std::move(loopbackReadReserve)) {}
    Result sendGameInvite(const QUuid &id,const QUuid &peer,QJsonObject pack,const QByteArray &bearer,ContentTransfer &task) const;
    Result listGameInvites(const QByteArray &bearer,ContentTransfer &task) const;
    Result replyGameInvite(const QUuid &id,bool accept,const QByteArray &bearer,ContentTransfer &task) const;
    Result ownProgress(const QByteArray &bearer,ContentTransfer &task) const;
    Result verifiedProgress(const QList<QUuid> &peers,const QByteArray &bearer,ContentTransfer &task) const;
    Result publicAchievementStats(const QByteArray &bearer,ContentTransfer &task) const;
    static bool validFriendCode(const QString &code);
    Result friendAction(const QString &action,const QJsonObject &body,const QByteArray &bearer,ContentTransfer &task) const;
    Result profileShop(const QByteArray &bearer,ContentTransfer &task) const;
    Result buyCosmetic(const QString &id,int price,const QUuid &nonce,const QByteArray &bearer,ContentTransfer &task) const;
    Result equipCosmetic(int slot,const QString &id,const QUuid &nonce,const QByteArray &bearer,ContentTransfer &task) const;
    Result ownPublicPreview(const QByteArray &bearer,ContentTransfer &task) const;
    Result publicVisibility(std::optional<bool> enabled,const QByteArray &bearer,ContentTransfer &task) const;
    Result viewPublicFriend(const QUuid &peer,const QByteArray &bearer,ContentTransfer &task) const;
    Result findPublicProfile(const QString &nickname,const QByteArray &bearer,ContentTransfer &task) const;
    Result listFriendRequests(const QByteArray &bearer,ContentTransfer &task) const;
    Result replyFriendRequest(const QUuid &id,bool accept,const QByteArray &bearer,ContentTransfer &task) const;
    Result findFriend(const QString &nickname,const QByteArray &bearer,ContentTransfer &task) const;
    Result requestFriend(const QUuid &peer,const QUuid &nonce,const QByteArray &bearer,ContentTransfer &task) const;
    Result unreadChats(const QString &cursor,const QByteArray &bearer,ContentTransfer &task,const QUuid &peer={}) const;
    Result markChatRead(const QUuid &peer,qint64 through,const QByteArray &bearer,ContentTransfer &task) const;
    Result sendChat(const QUuid &peer,const QUuid &nonce,const QString &text,const QByteArray &bearer,ContentTransfer &task,const QString &shareCode={}) const;
    QUrl configuredOrigin() const { return origin_; }
    Result readChat(const QUuid &peer,qint64 before,const QByteArray &witherBearer,ContentTransfer &task) const;
    static bool validPackKey(const QString &key);
    Result gameEvent(GameEvent event,const QUuid &id,qint64 seq,const QString &key,const QString &title,
                     const QByteArray &witherBearer,ContentTransfer &task) const;
    // Run off the UI thread. Accepts only a Wither session bearer, never a Minecraft token.
    Result read(Read request, const QByteArray &witherBearer, ContentTransfer &task) const;
    bool relayComplete(const QUrl &relay,const QByteArray &ticket,const QByteArray &id,ContentTransfer &task) const;
    int relayChunk(const QUrl &relay,const QByteArray &ticket,const QByteArray &id,int index,qint64 bytes,
                   QByteArray &sink,ContentTransfer &task) const;
    // Set interactiveReentry only after the actual browser login completed.
    std::optional<Session> exchange(const QByteArray &minecraftBearer, bool interactiveReentry,
                                    ContentTransfer &task) const;
};
}
