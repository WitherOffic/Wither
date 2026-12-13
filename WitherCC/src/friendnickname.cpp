#include "friendnickname.h"
#include <QRegularExpression>
#include <QUuid>
#include <QJsonArray>
#include <QSet>

bool validFriendNickname(const QString &nickname) {
    static const QRegularExpression nick(QStringLiteral(R"(\A[A-Za-z0-9_]{3,16}\z)"));
    return nick.match(nickname).hasMatch();
}

std::optional<QVariantMap> parseFriendNickname(const QJsonObject &body,const QString &requested) {
    const QUuid id(body["player_id"].toString());
    const auto name=body["nickname"].toString();
    const auto relationship=body["relationship"].toString();
    if(id.isNull() || !validFriendNickname(requested) || !validFriendNickname(name) ||
       name.compare(requested,Qt::CaseInsensitive)!=0 ||
       (relationship!="friend" && relationship!="pending" && relationship!="none")) return {};
    return QVariantMap{{"id",id.toString(QUuid::WithoutBraces)},{"nick",name},{"relationship",relationship}};
}

std::optional<QVariantMap> parseFriendRequests(const QJsonObject &body) {
    const auto incoming=body["requests"],sent=body["sent"];
    if(!incoming.isArray() || (!sent.isUndefined() && !sent.isArray())) return {};
    QSet<QUuid> ids,incomingPeers;
    const auto parse=[&](const QJsonArray &rows,bool outgoing) -> std::optional<QVariantList> {
        if(rows.size()>100) return {};
        QVariantList result;
        for(const auto &item:rows) {
            if(!item.isObject()) return {};
            const auto o=item.toObject();
            const QUuid id(o["id"].toString()),peer(o["player_id"].toString());
            const auto expires=o["expires"].toInteger(-1);
            const auto nick=o["nickname"].toString();
            if(id.isNull() || peer.isNull() || ids.contains(id) || expires<=0 || expires>253402300799 ||
               (!outgoing && incomingPeers.contains(peer))) return {};
            ids.insert(id);
            if(!outgoing) incomingPeers.insert(peer);
            QVariantMap row{{"id",id.toString(QUuid::WithoutBraces)},{"peer",peer.toString(QUuid::WithoutBraces)},
                {"nick",validFriendNickname(nick)?nick:QString{}},{"expires",expires}};
            if(outgoing) {
                const auto created=o["created"].toInteger(-1);
                const auto status=o["status"].toString();
                if(created<=0 || created>=expires ||
                   (status!="pending" && status!="accepted" && status!="declined" && status!="expired")) return {};
                row.insert("status",status);
                row.insert("created",created);
            }
            result.append(row);
        }
        return result;
    };
    const auto in=parse(incoming.toArray(),false);
    const auto out=parse(sent.toArray(),true);
    if(!in || !out) return {};
    QVariantMap result{{"incoming",*in},{"outgoing",*out},{"hasOutgoing",sent.isArray()}};
    const auto quota=body["quota"].toObject();
    const auto remaining=quota["remaining"].toInt(-1),limit=quota["limit"].toInt(-1);
    if(remaining>=0 && limit>0 && remaining<=limit) result["quota"]=QVariantMap{{"remaining",remaining},{"limit",limit}};
    return result;
}
