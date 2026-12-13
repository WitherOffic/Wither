#include "../src/friendnickname.h"
#include <QJsonArray>
#include <cstdio>
int main() {
    const QJsonObject valid{{"player_id","20200000-0000-4000-8000-000000000003"},{"nickname","QtFriend"},{"relationship","none"}};
    const auto parsed=parseFriendNickname(valid,"qtfriend");
    if(!parsed || parsed->value("nick")!="QtFriend" || !validFriendNickname("Foo_1")) return 1;
    if(parseFriendNickname(valid,"SomeoneElse") || validFriendNickname("bad!") || validFriendNickname("ab") ||
       validFriendNickname(" QtFriend") || validFriendNickname(QString(17,'x'))) return 2;
    auto bad=valid;
    bad["relationship"]="stranger";
    if(parseFriendNickname(bad,"qtfriend")) return 3;
    bad=valid;
    bad["player_id"]="00000000-0000-0000-0000-000000000000";
    if(parseFriendNickname(bad,"qtfriend")) return 4;
    const QJsonObject req{{"id","50500000-0000-4000-8000-000000000001"},{"player_id","20200000-0000-4000-8000-000000000003"},
        {"nickname","Old!Nickname"},{"expires",1700000000}};
    auto sent=req;sent["id"]="50500000-0000-4000-8000-000000000002";sent["created"]=1690000000;sent["status"]="expired";
    const auto requests=parseFriendRequests({{"requests",QJsonArray{req}},{"sent",QJsonArray{sent}}});
    if(!requests || !requests->value("hasOutgoing").toBool() ||
       !requests->value("incoming").toList().first().toMap()["nick"].toString().isEmpty()) return 5;
    if(parseFriendRequests({{"requests",QJsonArray{req,req}}}) || parseFriendRequests({{"requests",QJsonArray{req}},{"sent",QJsonArray{req}}}) ||
       !parseFriendRequests({{"requests",QJsonArray{}}})) return 6;
    sent["status"]="invalid";
    if(parseFriendRequests({{"requests",QJsonArray{}},{"sent",QJsonArray{sent}}})) return 7;
    std::puts("Exact nickname, response match, request IDs, expiry and outgoing states verified.");
    return 0;
}
