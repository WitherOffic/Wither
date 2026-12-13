#include "../src/friendsroster.h"
#include <QJsonArray>
#include <cstdio>

int main() {
    const auto parse=[](QJsonArray friends){return parseFriendsRoster({{"sharing",false},{"friends",friends}});};
    QJsonObject friend1{{"player_id","20200000-0000-4000-8000-000000000001"},{"display_name","Watcher"},{"status","playing"},
        {"pack_title","<b>Vanilla</b>"},{"session_seconds",42},{"pack_seconds",3600},
        {"statistics",QJsonObject{{"total_seconds",7200},{"recent_packs",QJsonArray{QJsonObject{{"title","Vanilla"},{"seconds",3600}}}}}}};
    QJsonObject hidden{{"player_id","20200000-0000-4000-8000-000000000002"},{"display_name","Silent"},{"status","hidden"}};
    friend1["cosmetics"]=QJsonObject{{"frame","founder-frame"},{"background","founders-horizon-background"},
        {"nickname","nick-founder"},{"effect","https://example.test/unknown"}};
    hidden["cosmetics"]=QJsonObject{{"frame","founder-frame"}};
    const auto valid=parse({friend1,hidden});
    if(!valid || valid->value("sharing").toBool()) return 1;
    const auto rows=valid->value("friends").toList();
    if(rows.size()!=2 || rows[0].toMap().value("game").toString()!="<b>Vanilla</b>" ||
       rows[1].toMap().contains("total") || rows[1].toMap().value("online").toBool()) return 2;
    const auto style=rows[0].toMap().value("cosmetics").toMap();
    if(style.value("frame").toString()!="founder-frame" || style.value("background").toString()!="founders-horizon-background" ||
       style.value("nickname").toString()!="nick-founder" || style.contains("effect") || rows[1].toMap().contains("cosmetics")) return 7;
    if(!parse({}) || parse({hidden,hidden}) || parseFriendsRoster({{"friends",QJsonArray{}}})) return 3;
    hidden["statistics"]=QJsonObject{{"total_seconds",12}};
    if(parse({hidden})) return 4;
    hidden.remove("statistics");
    hidden["pack_title"]="Leaked";
    if(parse({hidden})) return 5;
    friend1["session_seconds"]=-1;
    if(parse({friend1})) return 6;
    std::puts("Roster validation: normal, empty, duplicates, negative counters and private activity.");
    return 0;
}
