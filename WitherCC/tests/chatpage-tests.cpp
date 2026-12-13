#include "../src/chatpage.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QDateTime>
#include <QVariantMap>
#include <cstdio>

int main() {
    const auto row=[](qint64 seq){return QJsonObject{{"seq",seq},{"mine",false},{"text","<b>hello</b>"},
        {"sent",1760000000},{"share_code","test-secret-not-for-qml"}};};
    const auto parse=[](QJsonArray messages,bool older=false,qint64 before=0){
        return parseChatPage({{"messages",messages},{"has_older",older}},before);
    };
    constexpr qint64 cursor=9007199254740993LL;
    const auto ok=parse({row(cursor),row(cursor+1)},true);
    if(!ok || ok->first!=cursor || !ok->hasOlder || ok->lines.size()!=2) return 1;
    const auto first=ok->lines.first().toMap();
    if(first["text"]!="<b>hello</b>" || first.contains("share_code") || !first["sharedPack"].toBool()) return 2;
    if(parse({row(cursor),row(cursor)}) || parse({row(cursor+1),row(cursor)}) || parse({row(cursor)},false,cursor)) return 3;
    if(!parse({}) || parse({},true) || parse({row(0)})) return 4;
    QJsonArray tooMany;
    for(int i=1;i<=21;++i) tooMany.append(row(i));
    if(parse(tooMany)) return 5;
    const auto now=QDateTime::currentDateTime();
    auto today=row(1);
    today["sent"]=now.toSecsSinceEpoch();
    const auto todayPage=parse({today});
    if(!todayPage || todayPage->lines.first().toMap()["time"]!=now.toString("dd.MM HH:mm")) return 6;
    const auto cover=[&](const QString &id){
        auto shared=row(1);
        const auto token=QString(32,'a')+".500."+QString::number(now.toSecsSinceEpoch()+600)+".r."+QString(64,'a');
        const QJsonObject code{{"Ticket",token},{"Key",QString(64,'b')},{"Digest",QString(64,'c')},
            {"Preview",QJsonObject{{"Name","Chat fixture"},{"CoverId",id}}}};
        shared["share_code"]="wither-share:"+QString::fromLatin1(QJsonDocument(code).toJson(QJsonDocument::Compact)
            .toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals));
        return parse({shared});
    };
    const auto known=cover("mountains"), other=cover("https://example.invalid/track.jpg");
    if(!known || !other ||
       known->lines.first().toMap()["attachment"].toMap()["builtinCover"]!="mountains" ||
       !other->lines.first().toMap()["attachment"].toMap()["builtinCover"].toString().isEmpty()) return 7;
    std::puts("Chat page bounds, cursor precision, order, empty history, and private attachment code handling verified.");
    return 0;
}
