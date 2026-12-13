#pragma once
#include "accountprogress.h"
#include "withershop.h"
#include <QDateTime>
#include <QJsonArray>
#include <QRegularExpression>
#include <optional>

inline std::optional<QVariantMap> parseFriendPublicProfile(const QJsonObject &body,const QString &expectedNick,const QUuid &peer) {
    static const QRegularExpression nickPattern(QStringLiteral(R"(\A[A-Za-z0-9_]{3,16}\z)"));
    static const QRegularExpression awardPattern(QStringLiteral(R"(\A[a-z0-9_-]{1,48}\z)"));
    const auto nick=body["nickname"].toString();
    const auto xp=body["total_xp"].toInteger(-1),total=body["total_seconds"].toInteger(-1);
    const auto level=body["level"].toInteger(-1);
    const bool ranked=body.contains("rank_xp") && !body["rank_xp"].isNull();
    const auto score=ranked?body["rank_xp"].toInteger(-1):xp;
    if(!nickPattern.match(nick).hasMatch() || nick.compare(expectedNick,Qt::CaseInsensitive)!=0 ||
       (body.contains("player_id") && !peer.isNull() && QUuid(body["player_id"].toString())!=peer) ||
       xp<0 || xp>10000000 || score<0 || score>10000000 || level!=1+xp/500 || total<0 ||
       !body.contains("favorite") || !body["week"].isArray() || body["week"].toArray().size()!=7) return {};
    const auto duration=[](qint64 s){
        return s>=3600?QStringLiteral("%1 ч %2 мин").arg(s/3600).arg(s%3600/60):
               s>=60?QStringLiteral("%1 мин").arg(s/60):QStringLiteral("%1 сек").arg(s);
    };
    const auto rank=AccountProgress::rankDisplay(int(score),ranked);
    QVariantMap out{{"nick",nick},{"level",rank["level"]},{"xp",rank["step"]},{"target",rank["target"]},
                    {"max",rank["max"]},{"rankTotal",score},{"total",duration(total)},{"totalSeconds",total}};
    if(!body["favorite"].isNull()) {
        const auto data=body["favorite"].toObject();
        const auto title=data["name"].toString();
        const auto seconds=data["seconds"].toInteger(-1);
        if(title.trimmed().isEmpty() || title.size()>200 || seconds<=0 || seconds>total) return {};
        for(const auto ch:title) if(ch.category()==QChar::Other_Control || ch.category()==QChar::Other_Format) return {};
        out["game"]=title;
        out["gameTime"]=duration(seconds);
    }
    const auto date=[](const QString &text){
        const auto d=QDate::fromString(text,Qt::ISODate);
        return d.isValid() && d.toString(Qt::ISODate)==text ? d : QDate{};
    };
    const auto joined=date(body["joined_date"].toString());
    if(joined.isValid() && joined.year()>=2020 && joined<=QDateTime::currentDateTimeUtc().date().addDays(1))
        out["last"]=QStringLiteral("С нами с %1").arg(joined.toString("dd.MM.yyyy"));
    QDate previous;
    QList<qint64> values;
    QStringList labels,days;
    qint64 remaining=total, peak=0;
    bool consistent=true;
    for(const auto &item:body["week"].toArray()) {
        const auto row=item.toObject();
        const auto day=date(row["date"].toString());
        const auto seconds=row["seconds"].toInteger(-1);
        if(!day.isValid() || (previous.isValid() && day!=previous.addDays(1)) || seconds<0) return {};
        if(seconds>remaining) consistent=false;
        if(consistent) remaining-=seconds;
        peak=qMax(peak,seconds);
        values.append(seconds);
        labels.append(day.toString("dd.MM"));
        static const QStringList shortDays{QStringLiteral("пн"),QStringLiteral("вт"),QStringLiteral("ср"),
            QStringLiteral("чт"),QStringLiteral("пт"),QStringLiteral("сб"),QStringLiteral("вс")};
        days.append(shortDays.at(day.dayOfWeek()-1));
        previous=day;
    }
    if(consistent) {
        QVariantList heights,weekSeconds;
        for(auto seconds:values) { heights.append(peak?100.0*double(seconds)/double(peak):0.0); weekSeconds.append(seconds); }
        out["weekSeconds"]=weekSeconds;
        out["weekSumSeconds"]=total-remaining;
        out["week"]=heights;out["weekLabels"]=labels;out["weekDays"]=days;out["weekTotal"]=duration(total-remaining);
    }
    QStringList ids;
    QSet<QString> seen;
    const auto awards=body["achievements"];
    if(!awards.isUndefined()) {
        if(!awards.isArray() || awards.toArray().size()>128) return {};
        for(const auto &item:awards.toArray()) {
            const auto o=item.toObject();
            const auto id=o["id"].toString();
            const auto at=o["earned_at"].toInteger(-1);
            if(!awardPattern.match(id).hasMatch() || seen.contains(id) || at<=0 || at>253402300799LL) return {};
            seen.insert(id);ids.append(id);
        }
    }
    // Optional decoration never makes a public profile unreadable nor loads a remote URL.
    QVariantMap cosmetics;
    const auto decoration=body["cosmetics"].toObject();
    for(const auto &slot:{QStringLiteral("frame"),QStringLiteral("background"),QStringLiteral("accessory"),QStringLiteral("effect"),QStringLiteral("nickname")}) {
        const auto id=decoration[slot].toString();
        if(WitherShop::validId(id)) cosmetics.insert(slot,id);
    }
    out["cosmetics"]=cosmetics;
    out["awards"]=ids;
    out["awardsKnown"]=!awards.isUndefined();
    return out;
}
