#include "unreadcounts.h"
#include <QJsonArray>
#include <QRegularExpression>
#include <QUuid>

bool validUnreadCursor(const QString &cursor) {
    static const QRegularExpression hex(QStringLiteral(R"(\A[0-9a-fA-F]{64}\z)"));
    return hex.match(cursor).hasMatch();
}
std::optional<UnreadCounts> parseUnreadCounts(const QJsonObject &body) {
    if(!body["conversations"].isArray()) return {};
    const auto rows=body["conversations"].toArray();
    const auto total=body["total"].toInt(-1);
    if(rows.size()>1000 || total<0) return {};
    UnreadCounts result;
    result.total=total;
    const auto cursor=body["cursor"];
    if(!cursor.isUndefined() && !cursor.isNull()) {
        result.cursor=cursor.toString();
        if(!validUnreadCursor(result.cursor)) return {};
    }
    qint64 sum=0;
    for(const auto &item:rows) {
        if(!item.isObject()) return {};
        const auto row=item.toObject();
        const QUuid id(row["player_id"].toString());
        const auto key=id.toString(QUuid::WithoutBraces);
        const auto count=row["count"].toInt(-1);
        const auto name=row["display_name"];
        if(id.isNull() || count<=0 || result.byPeer.contains(key) ||
           (!name.isNull() && !name.isUndefined() && (!name.isString() || name.toString().size()>100))) return {};
        sum+=count;
        if(sum>total) return {};
        result.byPeer.insert(key,count);
        QString label;
        for(const auto scalar:name.toString().toUcs4()) {
            const auto group=QChar::category(scalar);
            if(group==QChar::Other_Control || group==QChar::Other_Format ||
               group==QChar::Separator_Line || group==QChar::Separator_Paragraph) continue;
            const char32_t u=char32_t(scalar);
            label+=QString::fromUcs4(&u,1);
        }
        result.conversations.append(QVariantMap{{"id",key},{"name",label.trimmed()},{"count",count}});
    }
    return result;
}
