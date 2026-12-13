#include "../src/unreadcounts.h"
#include <QJsonArray>
#include <cstdio>

int main() {
    const QJsonObject user{{"player_id","04900000-0000-4000-8000-000000000001"},{"display_name","Friend"},{"count",4}};
    const auto parse=[](int total,QJsonArray rows,QJsonValue cursor=QJsonValue(QJsonValue::Null)){
        return parseUnreadCounts({{"conversations",rows},{"total",total},{"cursor",cursor}});
    };
    const auto valid=parse(1000,{user},QString(64,'a'));
    if(!valid || valid->total!=1000 || valid->byPeer.value("04900000-0000-4000-8000-000000000001")!=4 ||
        valid->cursor!=QString(64,'a') || valid->conversations.size()!=1 ||
        valid->conversations.first().toMap().value("name")!="Friend") return 1;
    if(!parse(0,{}) || parse(3,{user}) || parse(10,{user,user}) || parse(4,{user},QString(64,'z')) ||
       parse(4,{user},"") || parse(-1,{})) return 2;
    auto bad=user;
    bad["count"]=0;
    if(parse(4,{bad})) return 3;
    bad=user;
    bad["display_name"]=QString(101,'x');
    if(parse(4,{bad}) || validUnreadCursor(QString(65,'1')) || !validUnreadCursor(QString(64,'F'))) return 4;
    auto controls=user;
    controls["display_name"]=QStringLiteral("  Name\u202e\n\t player  ");
    const auto sanitized=parse(4,{controls});
    if(!sanitized || sanitized->conversations.first().toMap().value("name")!="Name player") return 5;
    std::puts("Unread totals, bounds, cursor format, duplicates, zero and server totals validated.");
    return 0;
}
