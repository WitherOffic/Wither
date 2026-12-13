#pragma once
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QVariantMap>
#include <optional>

namespace RelayCode {
constexpr qint64 limit=2000000000;
constexpr int part=8*1024*1024;
constexpr qint64 screenshotLimit=20*1024*1024;
struct Ticket { QByteArray bearer,id,key,digest; qint64 bytes=0,expires=0; bool screenshot=false; QVariantMap preview; };
inline QString clean(const QString &source,int limit) {
    QString text;
    for(const auto point:source.toUcs4()) {
        const auto group=QChar::category(point);
        if(group==QChar::Other_Control || group==QChar::Other_Format || group==QChar::Separator_Line || group==QChar::Separator_Paragraph) continue;
        if(text.size()+(point>0xffff?2:1)>limit) break;
        const char32_t u=char32_t(point);
        text+=QString::fromUcs4(&u,1);
    }
    return text.trimmed();
}
inline std::optional<Ticket> parse(const QString &raw,qint64 now=QDateTime::currentSecsSinceEpoch()) {
    static const QString prefix="wither-share:";
    static const QRegularExpression base(R"(\A[A-Za-z0-9_-]+\z)"),
       digest(R"(\A[0-9a-f]{64}\z)"), id(R"(\A[0-9a-f]{32}\z)"), number(R"(\A[1-9][0-9]{0,11}\z)");
    if(raw.size()>1024 || !raw.startsWith(prefix) || !base.match(raw.mid(prefix.size())).hasMatch()) return {};
    const auto body=QByteArray::fromBase64Encoding(raw.mid(prefix.size()).toLatin1(),QByteArray::Base64UrlEncoding|QByteArray::AbortOnBase64DecodingErrors);
    if(!body) return {};
    const auto o=QJsonDocument::fromJson(body.decoded).object();
    const auto key=o["Key"].toString(),sha=o["Digest"].toString(),bearer=o["Ticket"].toString();
    const auto fields=bearer.split('.');
    if(!digest.match(key).hasMatch() || !digest.match(sha).hasMatch() || fields.size()!=5 ||
       !id.match(fields[0]).hasMatch() || !number.match(fields[1]).hasMatch() || !number.match(fields[2]).hasMatch() ||
       fields[3]!="r" || !digest.match(fields[4]).hasMatch()) return {};
    const auto bytes=fields[1].toLongLong(), expires=fields[2].toLongLong();
    if(bytes<1 || bytes>limit || expires<=now || expires>now+86400+120) return {};
    const auto p=o["Preview"].toObject();
    const bool screenshot=p["Kind"]=="screenshot";
    // As in WPF, attachment metadata can only select a bundled artwork.
    static const QStringList builtInCovers{"mountains","ruins","pines","desert","snow",
                                           "mushrooms","coast","swamp","cherry","islands"};
    const auto cover=p["CoverId"].toString();
    const auto names=[](const QJsonArray &rows,int width) {
        QStringList out;
        for(qsizetype i=0;i<qMin<qsizetype>(8,rows.size());++i) {
            const auto leaf=clean(rows.at(i).toString(),width);
            if(!leaf.isEmpty()) out.append(leaf);
        }
        return out;
    };
    return Ticket{bearer.toLatin1(),fields[0].toLatin1(),QByteArray::fromHex(key.toLatin1()),QByteArray::fromHex(sha.toLatin1()),
        bytes,expires,screenshot,{{"name",clean(p["Name"].toString(),64)},{"mods",names(p["Mods"].toArray(),52)},
        {"folders",names(p["Folders"].toArray(),24)},{"modCount",qBound(0,p["ModCount"].toInt(-1),100000)},
        {"builtinCover",builtInCovers.contains(cover)?cover:QString{}},
        {"hasPreview",!p.isEmpty()},{"bytes",bytes},{"screenshot",screenshot}}};
}
}

