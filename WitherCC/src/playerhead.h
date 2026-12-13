#pragma once
#include "friendnickname.h"
#include "githubworlddownload.h"
#include "skinpreview.h"

namespace PlayerHead {
using Read = std::function<QByteArray(const QUrl &,qint64,ContentTransfer &)>;
inline bool exact(const QString &a,const QString &b) {
    return validFriendNickname(a) && a.compare(b,Qt::CaseInsensitive)==0;
}
inline QString uuid(const QString &value) {
    static const QRegularExpression compact(QStringLiteral(R"(\A[0-9a-fA-F]{32}\z)"));
    return compact.match(value).hasMatch() && value!=QString(32,'0') ? value.toLower() : QString{};
}
inline QUrl texture(const QByteArray &profile,const QString &id,const QString &nick,bool *slim=nullptr) {
    const auto json=QJsonDocument::fromJson(profile).object();
    const auto props=json["properties"].toArray();
    if(uuid(json["id"].toString())!=id || !exact(json["name"].toString(),nick) || props.size()>16) return {};
    QString value;
    bool seen=false;
    for(const auto &row:props) {
        const auto item=row.toObject();
        if(item["name"]!="textures") continue;
        if(std::exchange(seen,true)) return {};
        value=item["value"].toString();
    }
    if(value.isEmpty() || value.size()>12288) return {};
    const auto bin=QByteArray::fromBase64Encoding(value.toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
    if(!bin) return {};
    const auto data=QJsonDocument::fromJson(bin.decoded).object();
    if(uuid(data["profileId"].toString())!=id || (data.contains("profileName") && !exact(data["profileName"].toString(),nick))) return {};
    const auto skin=data["textures"].toObject()["SKIN"].toObject();
    const QUrl url(skin["url"].toString(),QUrl::StrictMode);
    static const QRegularExpression leaf(QStringLiteral(R"(\A/texture/[0-9a-fA-F]{32,64}\z)"));
    if(!url.isValid() || (url.scheme()!="http" && url.scheme()!="https") ||
       url.authority()!="textures.minecraft.net" || url.hasFragment() || url.hasQuery() ||
       !leaf.match(url.path(QUrl::FullyEncoded)).hasMatch()) return {};
    // Mojang has historically returned HTTP texture URLs. Never fetch over HTTP.
    if(slim) *slim=skin["metadata"].toObject()["model"].toString().compare("slim",Qt::CaseInsensitive)==0;
    return QUrl("https://textures.minecraft.net"+url.path(QUrl::FullyEncoded));
}
struct SkinData { QByteArray bytes; bool slim=false; };
inline SkinData lookupSkin(const QString &nick,ContentTransfer &task,const Read &fetch,
                           const QString &verifiedId={}) {
    if(!validFriendNickname(nick) || task.cancelled()) return {};
    QNetworkAccessManager net; QDeadlineTimer deadline(9000);
    const auto read=[&](const QUrl &url,qint64 max,const QByteArray &media) {
        if(task.cancelled() || deadline.hasExpired()) return QByteArray{};
        if(fetch) {
            const auto response=fetch(url,max,task);
            return response.size()<=max && !task.cancelled()?response:QByteArray{};
        }
        // Only constant hosts and pre-validated paths arrive here. No redirects, cookies or credentials.
        QBuffer buffer; buffer.open(QIODevice::WriteOnly);
        return GitHubWorld::request(net,url,true,buffer,max,deadline,task,media).ok ? buffer.data():QByteArray{};
    };
    auto id=uuid(verifiedId);
    if(verifiedId.isEmpty()) {
        const auto name=QJsonDocument::fromJson(read(QUrl("https://api.mojang.com/users/profiles/minecraft/"+nick),
                                                    8192,"application/json")).object();
        id=uuid(name["id"].toString());
        if(!exact(name["name"].toString(),nick)) return {};
    }
    if(id.isEmpty()) return {};
    const auto session=read(QUrl("https://sessionserver.mojang.com/session/minecraft/profile/"+id),16*1024,"application/json");
    bool slim=false;
    const auto address=texture(session,id,nick,&slim);
    if(address.isEmpty()) return {};
    const auto image=read(address,64*1024,"image/png");
    return task.cancelled()?SkinData{}:SkinData{image,slim};
}
inline QString lookup(const QString &nick,ContentTransfer &task,const Read &fetch={}) {
    return SkinPreview::publicFace(lookupSkin(nick,task,fetch).bytes);
}
inline QVariantMap accountSkin(const QString &id,const QString &nick,ContentTransfer &task,const Read &fetch={}) {
    if(uuid(id).isEmpty()) return {};
    auto skin=lookupSkin(nick,task,fetch,id);
    return task.cancelled()?QVariantMap{}:SkinPreview::displayBytes(std::move(skin.bytes),skin.slim);
}
}
