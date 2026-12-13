#include "accountprogress.h"
#include <QJsonArray>
#include <QRegularExpression>
#include <algorithm>

namespace {
// WPF 0.30.138 WitherAchievementCatalog and GameWorkspace.Achievements.
// Display metadata only. Never award XP or unlock profile rows from these values.
struct Award {
    QString id,title,english,task,englishTask;
    int xp;
    QString group="social",icon;
    int rank=0;
};
const Award catalog[]={
    {"friend-first", "Первый друг", "First friend", "Добавь первого друга в Wither.", "Add your first Wither friend.", 100},
    {"friend-five", "Свой круг", "Close circle", "Подружись с пятью разными игроками.", "Add five different friends.", 200},
    {"friend-fifteen", "Большая компания", "Good company", "Подружись с пятнадцатью разными игроками.", "Add fifteen different friends.", 500},
    {"chat-first", "Первый разговор", "First conversation", "Обменяйся сообщениями с другом: он должен ответить.", "Have a two-way conversation with a friend.", 175},
    {"chat-five", "На связи", "Keeping in touch", "Обменяйся сообщениями с пятью разными друзьями.", "Have two-way conversations with five different friends.", 350},
    {"invite-first", "По приглашению", "By invitation", "Прими приглашение друга в игру или дождись, пока он примет твоё.", "Accept a friend's game invite or have them accept yours.", 250},
    {"friend-thirty", "Своя компания III", "Your Crew III", "Добавь 30 разных друзей.", "Add 30 different friends.", 1000, "social", "friend-fifteen"},
    {"chat-ten", "На связи II", "Keeping in Touch II", "Пообщайся с 10 разными друзьями: каждый должен ответить.", "Have two-way conversations with 10 different friends.", 1000, "social", "chat-five"},
    {"chat-twentyfive", "На связи III", "Keeping in Touch III", "Пообщайся с 25 разными друзьями: каждый должен ответить.", "Have two-way conversations with 25 different friends.", 1000, "social", "chat-five"},
    {"tenure-30", "Ветеран Wither I", "Wither Veteran I", "Подожди 30 дней с момента первого входа в Wither.", "Reach 30 days since your first Wither sign-in.", 1000, "tenure", "clock"},
    {"tenure-180", "Ветеран Wither II", "Wither Veteran II", "Подожди 180 дней с момента первого входа в Wither.", "Reach 180 days since your first Wither sign-in.", 1000, "tenure", "clock"},
    {"tenure-365", "Ветеран Wither III", "Wither Veteran III", "Подожди 365 дней с момента первого входа в Wither.", "Reach 365 days since your first Wither sign-in.", 1000, "tenure", "clock"},
    {"transfer-1", "Проводник I", "Pathfinder I", "Успешно передай сборку другому игроку.", "Complete a modpack transfer to another player.", 1000, "transfer", "cube"},
    {"transfer-5", "Проводник II", "Pathfinder II", "Передай сборки 5 разным игрокам. Засчитываются завершённые передачи.", "Complete modpack transfers to 5 distinct recipients.", 1000, "transfer", "cube"},
    {"transfer-20", "Проводник III", "Pathfinder III", "Передай сборки 20 разным игрокам. Засчитываются завершённые передачи.", "Complete modpack transfers to 20 distinct recipients.", 1000, "transfer", "cube"},
    {"collection-5", "Коллекционер I", "Collector I", "Купи 5 разных украшений профиля.", "Purchase 5 different profile cosmetics.", 1000, "collection", "collection"},
    {"collection-15", "Коллекционер II", "Collector II", "Купи 15 разных украшений профиля.", "Purchase 15 different profile cosmetics.", 1000, "collection", "collection"},
    {"collection-30", "Коллекционер III", "Collector III", "Купи 30 разных украшений профиля.", "Purchase 30 different profile cosmetics.", 1000, "collection", "collection"},
    {"rarity-all", "Законодатель моды", "Trendsetter", "Купи по украшению каждой магазинной редкости: от обычной до мифической.", "Purchase one profile cosmetic of every shop rarity, from Common to Mythic.", 1000, "collection", "star"},
    {"rank-25", "Легенда Wither I", "Wither Legend I", "Достигни 25-го уровня глобального профиля.", "Reach global profile level 25.", 0, "rank", "star", 25},
    {"rank-50", "Легенда Wither II", "Wither Legend II", "Достигни 50-го уровня глобального профиля.", "Reach global profile level 50.", 0, "rank", "star", 50},
    {"rank-75", "Легенда Wither III", "Wither Legend III", "Достигни 75-го уровня глобального профиля.", "Reach global profile level 75.", 0, "rank", "star", 75},
    {"rank-100", "Легенда Wither IV", "Wither Legend IV", "Достигни 100-го уровня глобального профиля.", "Reach global profile level 100.", 0, "rank", "star", 100},
};
struct PackGoal {
    QString id,title,english,task,englishTask;
    bool distinct;
    int target;
    QString icon;
};
const PackGoal goals[]={
    {"pack-first", "Первые следы", "First Footprints", "Наиграй час в одной сборке.", "Play one hour in one modpack.", false, 3600, "cube"},
    {"pack-three", "Картограф миров", "World Cartographer", "Наиграй по часу в трёх разных сборках.", "Play an hour each in three different modpacks.", true, 3, "map"},
    {"pack-five", "Пять горизонтов", "Five Horizons", "Наиграй по часу в пяти разных сборках.", "Play an hour each in five different modpacks.", true, 5, "star"},
    {"pack-home", "Дом среди миров", "Home Among Worlds", "Наиграй 25 часов в одной сборке.", "Play 25 hours in one modpack.", false, 25 * 3600, "house"},
    {"pack-ten", "Полиглот III", "Polyglot III", "Наиграй по часу в десяти разных сборках.", "Play an hour each in ten different modpacks.", true, 10, "map"},
    {"pack-home-100", "Верность миру II", "Devotion II", "Наиграй 100 часов в одной сборке.", "Play 100 hours in one modpack.", false, 100 * 3600, "house"},
    {"pack-home-500", "Верность миру III", "Devotion III", "Наиграй 500 часов в одной сборке.", "Play 500 hours in one modpack.", false, 500 * 3600, "house"},
};
constexpr int tiers[]={10,25,50,100,200,300,500,750,1000,1250,1500,2000,2500,3000,4000,5000,6000,7500,9000,10000};

QVariantMap rank(int xp,bool ranked) {
    int level=1,target=500,step=xp;
    if(!ranked) {level+=xp/500; step=xp%500;}
    else {
        for(;level<100;++level) {
            target=2500+325*(level-1);
            if(step<target) break;
            step-=target;
        }
        if(level==100) step=target=1;
    }
    return {{"level",level},{"step",step},{"target",target},{"max",ranked && level==100},
            {"ranked",ranked},{"totalXp",xp}};
}
QUuid playerId(const QJsonValue &v) {
    const auto text=v.toString();
    const QUuid id(text);
    return id.toString(QUuid::WithoutBraces)==text.toLower()?id:QUuid{};
}
}

QVariantMap AccountProgress::rankDisplay(int xp,bool ranked) { return rank(xp,ranked); }

quint64 AccountProgress::begin(QUuid identity,const QList<QUuid> &peers) {
    ++request_;
    identity_=identity;
    self_=QUuid{};
    profiles_.clear();
    peers_=QSet<QUuid>(peers.begin(),peers.end());
    error_.clear();
    counts_.clear();
    participants_=0;
    playtime_.clear();packTimes_.clear();
    if(peers.size()>50 || peers_.size()!=peers.size() || peers_.contains(QUuid{})) {
        identity_=QUuid{};
        error_=tr("Неверный список игроков.");
    }
    const auto id=identity_.isNull()?quint64(0):request_;
    emit changed();
    return id;
}
bool AccountProgress::reject(const QString &error) {
    error_=error;
    emit changed();
    return false;
}
bool AccountProgress::acceptProgress(quint64 request,const QJsonObject &response) {
    if(!current(request)) return false;
    const auto bad=[&]{return reject(tr("Сервис вернул некорректный уровень Wither."));};
    const auto self=playerId(response["self_player_id"]);
    const auto list=response["profiles"].toArray();
    if(self.isNull() || list.size()>peers_.size()+1 || (!self_.isNull() && self!=self_)) return bad();
    QHash<QUuid,QVariantMap> parsed;
    static const QRegularExpression key(QStringLiteral("\\A[a-z0-9_-]{1,48}\\z"));
    for(const auto &item:list) {
        const auto row=item.toObject();
        const auto id=playerId(row["player_id"]);
        const auto xp=row["xp"].toInt(-1);
        const bool ranked=row.contains("rank_xp");
        const auto score=ranked?row["rank_xp"].toInt(-1):xp;
        if(id.isNull() || (id!=self && !peers_.contains(id)) || parsed.contains(id) ||
           xp<0 || xp>10000000 || score<0 || score>10000000 || !row["achievements"].isArray()) return bad();
        const auto entries=row["achievements"].toArray();
        if(entries.size()>128) return bad();
        QVariantMap earned;
        for(const auto &value:entries) {
            const auto award=value.toObject();
            const auto name=award["id"].toString();
            const auto date=award["earned_at"].toInteger(-1);
            if(!key.match(name).hasMatch() || earned.contains(name) || date<=0 || date>253402300799LL) return bad();
            earned.insert(name,date);
        }
        int count=0,live=0;
        for(const auto &award:catalog) {
            if(earned.contains(award.id)) ++count;
            if(award.group!="transfer" || earned.contains(award.id)) ++live;
        }
        auto p=rank(score,ranked);
        p.insert("playerId",id);
        p.insert("xp",xp);
        p.insert("badge",row["badge"].toString()=="creator"?"creator":"");
        p.insert("earned",earned);
        p.insert("known",count);
        p.insert("live",live);
        parsed.insert(id,p);
    }
    if(!parsed.contains(self)) return bad();
    profiles_=std::move(parsed);
    self_=self;
    error_.clear();
    emit changed();
    return true;
}
bool AccountProgress::acceptStats(quint64 request,const QJsonObject &response) {
    if(!current(request)) return false;
    const auto stats=response["achievement_stats"];
    const auto data=stats.toObject();
    const auto total=data["participants"].toInteger(-1);
    const auto counts=data["earned"].toObject();
    const auto bad=[&]{return reject(tr("Некорректная статистика достижений."));};
    if(!stats.isNull() && !stats.isUndefined() && (total<5 || !data["earned"].isObject() || counts.size()>128)) return bad();
    for(auto it=counts.begin();it!=counts.end();++it) {
        const auto n=it.value().toInteger(-1);
        if(n<0 || n>total) return bad();
    }
    counts_=counts.toVariantMap();
    participants_=qMax<qint64>(0,total);
    emit changed();
    return true;
}
bool AccountProgress::select(const QString &filter,const QString &category) {
    if(filter!="all" && filter!="earned" && filter!="locked") return false;
    if(category!="all" && std::none_of(std::begin(catalog),std::end(catalog),
        [&](const auto &a){return a.group==category;})) return false;
    filter_=filter;
    category_=category;
    emit changed();
    return true;
}
QVariantList AccountProgress::awards() const {
    if(self_.isNull()) return {};
    const auto earned=profile()["earned"].toMap();
    QVariantList rows;
    for(const auto &a:catalog) {
        const bool has=earned.contains(a.id);
        if((category_!="all" && category_!=a.group) || (filter_=="earned" && !has) || (filter_=="locked" && has)) continue;
        QVariantMap row{{"id",a.id},{"group",a.group},{"title",a.title},{"english",a.english},{"task",a.task},
            {"englishTask",a.englishTask},{"xp",a.xp},{"icon",a.icon.isEmpty()?a.id:a.icon},{"rankLevel",a.rank},
            {"earned",has},{"earnedAt",earned.value(a.id)},{"trackingPending",!has && a.group=="transfer"}};
        if(participants_ && counts_.contains(a.id)) {
            row.insert("participants",participants_);
            row.insert("earnedCount",counts_[a.id]);
        }
        rows.append(row);
    }
    return rows;
}
bool AccountProgress::acceptPlaytime(quint64 request,const QJsonObject &response) {
    if(!current(request)) return false;
    const auto bad=[&]{return reject(tr("Некорректное игровое время Wither."));};
    const auto total=response["total_seconds"].toInteger(-1);
    if(total<0 || !response["packs"].isArray()) return bad();
    QHash<QString,qint64> times;
    qint64 bedrockSeconds=0;
    const auto packs=response["packs"].toArray();
    for(const auto &item:packs) {
        const auto row=item.toObject();
        const auto key=row["pack_key"].toString().toLower();
        const auto seconds=row["seconds"].toInteger(-1);
        if(key.trimmed().isEmpty() || seconds<0) return bad();
        if(key=="wither:bedrock") bedrockSeconds=qMax(bedrockSeconds,seconds);
        if(key.startsWith("local:") || key.startsWith("modrinth:")) times[key]=qMax(times.value(key),seconds);
    }
    qint64 longest=0,used=0;
    for(auto t:times) {longest=qMax(t,longest); used+=t>=3600;}
    // A Bedrock edition is not a distinct Java modpack for the Java goals.
    if(bedrockSeconds>0) times.insert(QStringLiteral("wither:bedrock"),bedrockSeconds);
    QVariantList goalsView;
    for(const auto &g:goals) {
        const auto count=g.distinct?used:longest;
        goalsView.append(QVariantMap{{"id",g.id},{"title",g.title},{"english",g.english},{"task",g.task},
            {"englishTask",g.englishTask},{"icon",g.icon},{"count",count},{"target",g.target},{"earned",count>=g.target}});
    }
    int earned=0;
    QVariantList hours;
    for(int h:tiers) {earned+=total>=h*3600LL;hours.append(h);}
    const int previous=earned?tiers[earned-1]:0;
    const int target=tiers[qMin(earned,int(std::size(tiers))-1)];
    const double fraction=previous==target?1.0:(total-previous*3600LL)/((target-previous)*3600.0);
    packTimes_=std::move(times);
    playtime_={{"totalSeconds",total},{"tiers",hours},{"earned",earned},{"previous",previous},
        {"target",target},{"fraction",fraction},{"goals",goalsView},{"longest",longest},{"used",used}};
    emit changed();
    return true;
}
