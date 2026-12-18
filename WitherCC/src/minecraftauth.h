#pragma once
#include "witherhttp.h"
#include <QUrl>

namespace MinecraftAuth {
struct Callback {
    enum class Kind { Invalid, Cancelled, Rejected, Code };
    Kind kind = Kind::Invalid;
    QByteArray code;
};
// Native-only, taken from the licensed account's successful profile response.
struct Skin {
    QUrl texture;
    bool slim=false;
    bool operator==(const Skin &) const = default;
};
QUrl skinTextureUrl(const QString &raw);
std::optional<Skin> activeSkin(const QJsonObject &profile);
struct Identity {
    QString name,id,xuid;
    QByteArray minecraftBearer;
    QDateTime expires;
    std::optional<Skin> skin;
    bool skinMetadataPresent=false;
};
struct Outcome { std::optional<Identity> identity; QString notice; QByteArray refresh; };
using Request = std::function<WitherHttp::Result(WitherHttp::MinecraftRoute,const QByteArray &,
                                                const QByteArray &,ContentTransfer &)>;
struct SkinUploadOutcome {
    bool ok=false;
    std::optional<Skin> skin;
    QString notice;
};
SkinUploadOutcome uploadSkin(const Identity &identity,const QByteArray &encodedPng,bool slim,
                             const Request &request,ContentTransfer &task);
QString appId();
QByteArray random();
QByteArray challenge(const QByteArray &verifier);
QUrl authorize(const QString &redirect,const QByteArray &state,const QByteArray &verifier);
Callback callback(const QByteArray &target,const QByteArray &state);
Outcome exchange(const QByteArray &code,const QString &redirect,const QByteArray &verifier,
                 const Request &request,ContentTransfer &task);
Outcome refresh(const QString &expectedId,const QByteArray &token,const Request &request,ContentTransfer &task);
}
