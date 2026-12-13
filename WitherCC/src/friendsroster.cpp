#include "friendsroster.h"
#include "withershop.h"
#include <QJsonArray>
#include <QSet>
#include <QUuid>

namespace {
bool readable(const QString &s,int limit) {
    if(s.size()>limit) return false;
    for(const auto ch:s)
        if(ch.category()==QChar::Other_Control) return false;
    return true;
}
QString duration(qint64 s) {
    return s>=3600 ? QStringLiteral("%1 ч %2 мин").arg(s/3600).arg(s%3600/60) :
        s>=60 ? QStringLiteral("%1 мин").arg(s/60) : QStringLiteral("%1 сек").arg(s);
}
}
std::optional<QVariantMap> parseFriendsRoster(const QJsonObject &body) {
    if(!body["sharing"].isBool() || !body["friends"].isArray()) return {};
    const auto list=body["friends"].toArray();
    if(list.size()>80) return {};
    QSet<QUuid> seen;
    QVariantList friends;
    for(const auto &value:list) {
        if(!value.isObject()) return {};
        const auto row=value.toObject();
        const QUuid id(row["player_id"].toString());
        const auto nick=row["display_name"].toString();
        const auto status=row["status"].toString();
        const auto title=row["pack_title"];
        const auto stats=row["statistics"];
        const auto session=row.contains("session_seconds")?row["session_seconds"].toInteger(-1):0;
        const auto pack=row.contains("pack_seconds")?row["pack_seconds"].toInteger(-1):0;
        const bool hasTitle=!(title.isNull() || title.isUndefined());
        const bool hasStats=!(stats.isNull() || stats.isUndefined());
        const bool hidden=status=="hidden", playing=status=="playing", online=status=="online" || playing;
        if(id.isNull() || seen.contains(id) || nick.trimmed().isEmpty() || !readable(nick,16) ||
           (!hidden && !online && status!="offline") ||
           session<0 || pack<0 || (hasTitle && (!title.isString() || !readable(title.toString(),192))) ||
           (hidden && (hasTitle || hasStats || session || pack))) return {};
        seen.insert(id);
        QVariantMap person{{"id",id.toString(QUuid::WithoutBraces)},{"nick",nick},{"online",online},
            {"status",status},{"activity",hidden?QStringLiteral("Активность скрыта"):playing?QStringLiteral("В игре"):
                online?QStringLiteral("В сети · в лаунчере"):QStringLiteral("Не в сети")},
            {"game",playing?title.toString():QString{}},{"art",QString{}}};
        if(playing) person.insert("sessionLabel",duration(session));
        if(hasStats) {
            if(!stats.isObject()) return {};
            const auto statsObj=stats.toObject();
            const auto total=statsObj["total_seconds"].toInteger(-1);
            const auto recent=statsObj["recent_packs"];
            if(total<0 || (!recent.isUndefined() && !recent.isNull() && !recent.isArray())) return {};
            const auto packs=recent.toArray();
            if(packs.size()>2) return {};
            for(const auto &p:packs) {
                const auto pObj=p.toObject();
                const auto label=pObj["title"].toString();
                const auto seconds=pObj["seconds"].toInteger(-1);
                if(label.trimmed().isEmpty() || !readable(label,128) || seconds<=0 || seconds>total) return {};
            }
            person["total"]=duration(total);
        }
        // WPF only applies optional roster artwork when the friend shares activity.
        // Invalid cosmetic data is ignored; the roster remains available.
        if(!hidden && row["cosmetics"].isObject()) {
            const auto payload=row["cosmetics"].toObject();
            QVariantMap cosmetics;
            for(const auto &slot:WitherShop::slotNames) {
                const auto key=payload[slot].toString();
                if(WitherShop::validId(key)) cosmetics.insert(slot,key);
            }
            if(!cosmetics.isEmpty()) person.insert("cosmetics",cosmetics);
        }
        friends.append(person);
    }
    return QVariantMap{{"sharing",body["sharing"].toBool()},{"friends",friends}};
}
