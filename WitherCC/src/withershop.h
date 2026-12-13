#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QVariantMap>
namespace WitherShop {
inline const QStringList slotNames={"frame","background","accessory","effect","nickname"};
inline const QStringList rarities={"common","rare","epic","legendary","mythic","special"};
inline bool validId(const QString &id) {
    static const QRegularExpression pattern(QStringLiteral("\\A[a-z0-9-]{1,48}\\z"));
    return pattern.match(id).hasMatch();
}
inline QVariantMap parse(const QJsonObject &body) {
    const auto balance=body["balance"].toInt(-1),rank=body["level"].toInt(-1);
    const auto items=body["items"].toArray();
    if(balance<0 || balance>10000000 || rank<1 || rank>100 || !body["items"].isArray() ||
       items.size()>200 || !body["equipped"].isObject()) return {};
    QSet<QString> seen; QHash<QString,int> owned;
    QVariantList list;
    for(const auto &raw:items) {
        const auto row=raw.toObject();
        const auto key=row["id"].toString();
        const int slot=slotNames.indexOf(row["slot"].toString())+1,rarity=rarities.indexOf(row["rarity"].toString())+1;
        const int level=row["level"].toInt(-1), price=row["price"].isNull()?0:row["price"].toInt(-1);
        if(!validId(key) || seen.contains(key) || slot<1 || level<1 || level>100 || !row["owned"].isBool() ||
           price<0 || price>100000 || (price==0 && !row["price"].isNull()) || (rarity==6 && price!=0)) return {};
        seen.insert(key);
        if(row["owned"].toBool()) owned.insert(key,slot);
        if(rarity<1) continue;
        list.append(QVariantMap{{"id",key},{"slot",slot},{"rarity",rarity},{"owned",row["owned"].toBool()},
                                {"price",price==0?QVariant::fromValue(nullptr):QVariant(price)},{"level",level}});
    }
    QVariantMap applied;
    const auto active=body["equipped"].toObject();
    for(qsizetype i=0;i<slotNames.size();++i) {
        const auto value=active.value(slotNames[i]);
        if(value.isUndefined() || value.isNull()) continue;
        const auto key=value.toString();
        if(!validId(key) || owned.value(key)!=i+1) return {};
        applied.insert(QString::number(i+1),key);
    }
    return {{"balance",balance},{"level",rank},{"items",list},{"equipped",applied}};
}
}
