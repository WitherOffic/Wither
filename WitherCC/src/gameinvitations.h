#pragma once
#include "packfiles.h"
#include <QDateTime>
#include <QJsonArray>
#include <QSet>
#include <optional>

inline std::optional<QVariantList> parseGameInvites(const QJsonObject &body,qint64 now) {
    const auto list=body["invites"];
    if(!list.isArray() || list.toArray().size()>25) return {};
    QSet<QUuid> seen;
    QVariantList invitations;
    for(const auto &item:list.toArray()) {
        const auto row=item.toObject();
        const QUuid id(row["id"].toString()),senderId(row["from_player"].toString());
        const auto sender=row["sender"].toString(), name=row["name"].toString(), game=row["minecraft"].toString(),
                   loader=row["loader"].toString(), build=row["loader_version"].toString(), version=row["pack_version"].toString();
        const auto expires=row["expires"].toInteger(-1);
        const auto optionalText=[&](const QString &field) {
            const auto v=row[field];
            return v.isUndefined() || v.isNull() || (v.isString() && v.toString().size()<=64 && PackFiles::plain(v.toString()));
        };
        bool pinned=false;
        for(const auto field:{"project","release","sha512"}) pinned|=!row[field].isNull() && !row[field].isUndefined();
        if(id.isNull() || senderId.isNull() || seen.contains(id) || sender.trimmed().isEmpty() || sender.size()>16 ||
           name.trimmed().isEmpty() || name.size()>192 || game.trimmed().isEmpty() || game.size()>64 ||
           !PackFiles::plain(sender) || !PackFiles::plain(name) || !PackFiles::plain(game) ||
           (loader!="Vanilla" && loader!="Fabric" && loader!="Forge" && loader!="NeoForge") ||
           !optionalText("loader_version") || !optionalText("pack_version") || expires<=0 ||
           (pinned && !PackFiles::validSource(QJsonObject{{"Project",row["project"]},{"Version",row["release"]},{"Sha512",row["sha512"]}}))) return {};
        seen.insert(id);
        if(expires<=now) continue;
        invitations.append(QVariantMap{{"id",id.toString(QUuid::WithoutBraces)},{"sender",sender},{"pack",name},
            {"game",game},{"loader",loader},{"build",build},{"version",version},{"pinned",pinned},{"expires",expires},
            {"source",pinned?QVariantMap{{"Project",row["project"].toString()},{"Version",row["release"].toString()},{"Sha512",row["sha512"].toString()}}:QVariantMap{}}});
    }
    return invitations;
}
