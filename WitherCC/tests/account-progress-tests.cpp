#include "../src/accountprogress.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <cstdio>

#define CHECK(test) do { if(!(test)) {std::fprintf(stderr,"failed at %d: %s\n",__LINE__,#test);return 1;} } while(false)

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    AccountProgress model;
    const auto user=QUuid::createUuid(),player=QUuid::createUuid(),peer=QUuid::createUuid();
    auto request=model.begin(user,{peer});
    CHECK(request && model.profile().isEmpty() && model.awards().isEmpty());
    const QJsonObject award{{"id","friend-first"},{"earned_at",12345}};
    QJsonObject mine{{"player_id",player.toString(QUuid::WithoutBraces)},{"xp",999},{"badge","creator"},
                     {"achievements",QJsonArray{award}}};
    const QJsonObject other{{"player_id",peer.toString(QUuid::WithoutBraces)},{"xp",0},{"achievements",QJsonArray{}}};
    auto response=[&]{return QJsonObject{{"self_player_id",player.toString(QUuid::WithoutBraces)},{"profiles",QJsonArray{mine,other}}};};
    CHECK(model.acceptProgress(request,response()));
    CHECK(model.profile()["level"]==2 && model.profile()["step"]==499 && model.profile()["target"]==500);
    CHECK(model.peer(peer)["level"]==1 && model.profile()["known"]==1 && model.profile()["live"]==20);
    CHECK(model.awards().size()==23 && model.select("earned","social") && model.awards().size()==1);
    CHECK(model.awards().first().toMap()["earnedAt"].toLongLong()==12345);
    CHECK(model.acceptStats(request,{{"achievement_stats",QJsonObject{{"participants",10},{"earned",QJsonObject{{"friend-first",2}}}}}}));
    CHECK(model.awards().first().toMap()["earnedCount"]==2);
    CHECK(!model.acceptStats(request,{{"achievement_stats",QJsonObject{{"participants",4},{"earned",QJsonObject{}}}}}));
    CHECK(model.select("locked","transfer") && model.awards().size()==3 && model.awards()[0].toMap()["trackingPending"].toBool());
    CHECK(!model.select("fake","all"));
    mine["rank_xp"]=2500;
    CHECK(model.acceptProgress(request,response()));
    CHECK(model.profile()["level"]==2 && model.profile()["step"]==0 && model.profile()["target"]==2825);
    mine["rank_xp"]=10000000;
    CHECK(model.acceptProgress(request,response()) && model.profile()["level"]==100 && model.profile()["max"].toBool());
    CHECK(model.select("earned","rank") && model.awards().isEmpty());
    const auto before=model.profile();
    mine["rank_xp"]=-1;
    CHECK(!model.acceptProgress(request,response()) && model.profile()==before);
    mine["rank_xp"]=0;
    mine["achievements"]=QJsonArray{award,award};
    CHECK(!model.acceptProgress(request,response()));
    mine["achievements"]=QJsonArray{award};
    auto foreign=response();
    foreign["profiles"]=QJsonArray{mine,QJsonObject{{"player_id",user.toString(QUuid::WithoutBraces)},{"xp",0},{"achievements",QJsonArray{}}}};
    CHECK(!model.acceptProgress(request,foreign));
    auto pack=[](QString key,int t){return QJsonObject{{"pack_key",key},{"seconds",t}};};
    QJsonObject snapshot{{"total_seconds",17*3600+1800},{"packs",QJsonArray{
        pack("LOCAL:abc",3600),pack("local:abc",7200),pack("modrinth:xyz",3600),pack("other:key",90000)}}};
    CHECK(model.acceptPlaytime(request,snapshot));
    const auto stage=model.playtime();
    CHECK(stage["earned"]==1 && stage["target"]==25 && stage["fraction"].toDouble()==0.5);
    CHECK(stage["totalSeconds"]==63000 && stage["longest"]==7200 && stage["used"]==2);
    CHECK(!model.acceptPlaytime(request,{{"total_seconds",-1},{"packs",QJsonArray{}}}));
    CHECK(model.playtime()==stage && model.packTimes().value("local:abc")==7200 && model.packTimes().size()==2);
    const auto goals=stage["goals"].toList();
    CHECK(goals.size()==7 && goals[0].toMap()["count"]==7200 && goals[1].toMap()["count"]==2);
    snapshot["total_seconds"]=10000*3600;
    CHECK(model.acceptPlaytime(request,snapshot) && model.playtime()["earned"]==20 && model.playtime()["fraction"]==1);
    CHECK(model.profile()==before);
    CHECK(!model.begin({}) && model.awards().isEmpty() && model.profile().isEmpty() && model.playtime().isEmpty() && model.packTimes().isEmpty());
    CHECK(!model.acceptProgress(request,response()) && !model.acceptPlaytime(request,snapshot));
    CHECK(model.begin(QUuid::createUuid()) && !model.acceptProgress(request,response()));
    CHECK(!model.begin(user,{peer,peer}));
    return 0;
}
