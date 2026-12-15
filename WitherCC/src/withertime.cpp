#include "packlan.h"
#include "packlansend.h"
#include <QMutex>
#include "withertime.h"
#include "withershop.h"
#include "friendsroster.h"
#include "gameinvitations.h"
#include "library.h"
#include "friendpublicprofile.h"
#include "playerhead.h"
#include "chatpage.h"
#include "relayreceive.h"
#include "relayuploadhttp.h"
#include "screenshotgallery.h"
#include "packsharezip.h"
#include "packshareimport.h"
#include <QBuffer>
#include <QImageReader>
#include <QElapsedTimer>
#include "unreadcounts.h"
#include "friendnickname.h"
#include <QtConcurrentRun>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QTimeZone>
#include <algorithm>
#include <utility>

namespace {
constexpr int FriendsRosterFreshMs=30000;
struct VerifiedSnapshot { WitherHttp::Result profile,community; };
struct Snapshot {
    std::optional<WitherHttp::Session> session;
    WitherHttp::Result read;
};
}

WitherTime::WitherTime(MinecraftAuthController &auth,WitherHttp::Api api,QObject *parent)
    :QObject(parent),auth_(auth),api_(std::move(api)) {
    ownOverviewPoll_.setSingleShot(true);
    connect(&ownOverviewPoll_,&QTimer::timeout,this,&WitherTime::refreshOwnOverview);
    poll_.setSingleShot(true);
    unreadPoll_.setSingleShot(true);
    requestsPoll_.setSingleShot(true);
    gameInvitesPoll_.setSingleShot(true);
    connect(&gameInvitesPoll_,&QTimer::timeout,this,&WitherTime::refreshGameInvitations);
    connect(&requestsPoll_,&QTimer::timeout,this,&WitherTime::refreshRequests);
    connect(&unreadPoll_,&QTimer::timeout,this,&WitherTime::fetchUnread);
    receiptTimer_.setSingleShot(true);
    connect(&receiptTimer_,&QTimer::timeout,this,&WitherTime::markViewed);
    friendsPoll_.setSingleShot(true);
    connect(&friendsPoll_,&QTimer::timeout,this,&WitherTime::refreshFriends);
    friendsRosterExpiry_.setSingleShot(true);
    friendsRosterExpiry_.setTimerType(Qt::PreciseTimer);
    connect(&friendsRosterExpiry_,&QTimer::timeout,this,[this]{
        if(friendsOpen_) return;
        friendsRosterAge_.invalidate();
        friendsRoster_.clear();
        watchRosterPortraits({});
        emit friendsChanged();
    });
    presencePoll_.setSingleShot(true);
    connect(&presencePoll_,&QTimer::timeout,this,&WitherTime::pulseBackgroundPresence);
    connect(&poll_,&QTimer::timeout,this,&WitherTime::fetch);
    connect(&auth_,&MinecraftAuthController::changed,this,[this]{
        if(!auth_.launchIdentity() && !owner_.isNull()) {
            owner_=QUuid{};
            reentry_=false;
            reset();
        }
    });
    connect(&auth_,&MinecraftAuthController::sessionReady,this,[this](bool interactive){
        const auto identity=auth_.launchIdentity();
        if(!identity) return;
        const auto next=QUuid::fromRfc4122(QByteArray::fromHex(identity->id.toLatin1()));
        if(next.isNull() || next.toString(QUuid::Id128)!=identity->id) return;
        const bool changedOwner=owner_!=next;
        owner_=next;
        if(changedOwner || interactive) {
            reentry_=interactive;
            reset();
        }
        if(active_ && !task_ && (changedOwner || interactive || data().isEmpty())) poll_.start(0);
    });
}

WitherTime::~WitherTime() {
    clearMessageNotice();
    if(lanSendTask_) lanSendTask_->cancel();
    if(presenceTask_) presenceTask_->cancel();
    if(task_) task_->cancel();
    if(friendsTask_) friendsTask_->cancel();
    if(chatTask_) chatTask_->cancel();
    if(chatSendTask_) chatSendTask_->cancel();
    if(relayTask_) relayTask_->cancel();
    if(relayPictureJob_) relayPictureJob_->cancel();
    if(shareRosterTask_) shareRosterTask_->cancel();
    if(outgoingTask_) outgoingTask_->cancel();
    stopReceipt();
    if(unreadTask_) unreadTask_->cancel();
    if(nicknameTask_) nicknameTask_->cancel();
    if(nicknameMiniTask_) nicknameMiniTask_->cancel();
    if(nicknameMiniPortraitTask_) nicknameMiniPortraitTask_->cancel();
    if(requestsTask_) requestsTask_->cancel();
    if(publicFriendTask_) publicFriendTask_->cancel();
    if(publicPortraitTask_) publicPortraitTask_->cancel();
    for(const auto &task:rosterPortraitTasks_) task->cancel();
    if(publicActionTask_) publicActionTask_->cancel();
    if(verifiedTask_) verifiedTask_->cancel();
    if(ownOverviewTask_) ownOverviewTask_->cancel();
    if(visibilityTask_) visibilityTask_->cancel();
    if(gameInvitesTask_) gameInvitesTask_->cancel();
    if(gameInviteSendTask_) gameInviteSendTask_->cancel();
}

void WitherTime::watchShop(bool open) {
    shopOpen_=open;
    if(open && !shopTask_) requestShop(QStringLiteral("shop"),{},0,0);
}
bool WitherTime::buyShopItem(const QString &id,int price) {
    if(!shopOpen_ || price<1 || shopState_.isEmpty()) return false;
    for(const auto &value:shopState_["items"].toList()) {
        const auto row=value.toMap();
        if(row["id"]!=id || row["owned"].toBool() || row["price"].toInt()!=price ||
           row["level"].toInt()>shopState_["level"].toInt() || price>shopState_["balance"].toInt()) continue;
        return requestShop(QStringLiteral("buy"),id,0,price);
    }
    return false;
}
bool WitherTime::setShopItem(int slot,const QString &id) {
    if(!shopOpen_ || slot<1 || slot>5 || shopState_.isEmpty()) return false;
    const auto old=shopState_["equipped"].toMap().value(QString::number(slot)).toString();
    if(old==id) return false;
    if(!id.isEmpty()) {
        bool owned=false;
        for(const auto &value:shopState_["items"].toList()) {
            const auto row=value.toMap();
            if(row["id"]==id && row["slot"].toInt()==slot && row["owned"].toBool()) {owned=true;break;}
        }
        if(!owned) return false;
    }
    return requestShop(QStringLiteral("equip"),id,slot,0);
}
bool WitherTime::requestShop(const QString &action,const QString &id,int slot,int price) {
    if(!shopOpen_ || !trackingAllowed() || shopTask_ || shopWaiting_) return false;
    const bool read=action=="shop";
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        shopWaiting_=true;
        shopState_.clear();
        shopNotice_=tr("Подключаюсь к мастерской Wither…");
        if(!task_) poll_.start(0);
        emit shopChanged();
        return read;
    }
    const auto token=session_->token;
    const auto key=action+u':'+id+u':'+QString::number(slot)+u':'+QString::number(price);
    if(!read && !shopNonces_.contains(key) && shopNonces_.size()>=64) return false;
    QUuid nonce;
    if(!read) {
        if(!shopNonces_.contains(key)) shopNonces_.insert(key,QUuid::createUuid());
        nonce=shopNonces_.value(key);
    }
    const auto task=shopTask_=std::make_shared<ContentTransfer>();
    shopNotice_=read?tr("Загружаю мастерскую…"):tr("Жду подтверждения Wither…");
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,owner=owner_,token,action,id,slot,read,key]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(shopTask_!=task || !trackingAllowed() || owner_!=owner || task->cancelled()) return;
        shopTask_.reset();
        const bool current=session_ && session_->token==token && session_->expires>QDateTime::currentDateTimeUtc();
        auto snapshot=current && result.ok ? WitherShop::parse(result.body) : QVariantMap{};
        bool confirmed=!snapshot.isEmpty();
        if(confirmed && action=="buy") {
            confirmed=false;
            for(const auto &value:snapshot["items"].toList()) {
                const auto row=value.toMap();
                if(row["id"]==id && row["owned"].toBool()) {confirmed=true;break;}
            }
        }
        if(confirmed && action=="equip")
            confirmed=snapshot["equipped"].toMap().value(QString::number(slot)).toString()==id;
        if(!confirmed) {
            if(current && result.status==401) session_.reset();
            shopState_.clear();
            shopNotice_=read?tr("Мастерская недоступна. Попробуйте обновить."):
                       tr("Операция не подтверждена. Обновите витрину перед повтором.");
        } else {
            shopState_=std::move(snapshot);
            ++ownOutfitRevision_;
            ownOutfit_=shopState_.value("equipped").toMap();
            emit ownOverviewChanged();
            if(!read) shopNonces_.remove(key);
            shopNotice_=action=="buy"?tr("Покупка подтверждена."):action=="equip"?
                         (id.isEmpty()?tr("Оформление снято."):tr("Оформление надето.")):QString{};
        }
        emit shopChanged();
    });
    watcher->setFuture(QtConcurrent::run([api=api_,action,id,slot,price,nonce,token,task]{
        if(action=="buy") return api.buyCosmetic(id,price,nonce,token,*task);
        if(action=="equip") return api.equipCosmetic(slot,id,nonce,token,*task);
        return api.profileShop(token,*task);
    }));
    emit shopChanged();
    return true;
}

void WitherTime::reset() {
    clearMessageNotice();
    stopLanShare();
    presencePoll_.stop();
    if(presenceTask_) presenceTask_->cancel();
    presenceTask_.reset();
    presenceUnsupportedUntil_={};
    clearOutgoing();
    if(friendActionTask_) friendActionTask_->cancel();
    friendActionTask_.reset(); friendActionNotice_.clear(); friendInviteCode_.clear();
    if(shopTask_) shopTask_->cancel();
    shopTask_.reset(); shopWaiting_=false; shopOpen_=false; shopState_.clear(); shopNotice_.clear(); shopNonces_.clear();
    emit shopChanged();
    poll_.stop();
    clearUnread();
    clearVerifiedProgress();
    clearOwnOverview();
    clearRequests();
    clearGameInvitations();
    clearGameInviteSend();
    gameInviteNonces_.clear();
    closePublicFriend();
    watchRosterPortraits({});
    portraitCache_.clear();
    ++rosterPortraitRevision_;
    emit rosterPortraitChanged();
    visibilityOpen_=false;
    clearProfileVisibility();
    watchNicknameLookup(false);
    if(task_) task_->cancel();
    task_.reset();
    session_.reset();
    notice_.clear();
    friendsPoll_.stop();
    if(friendsTask_) friendsTask_->cancel();
    friendsTask_.reset();
    friendsRoster_.clear();
    friendsRosterAge_.invalidate();
    friendsRosterExpiry_.stop();
    clearChat();
    if(pendingSendOwner_!=owner_) {
        pendingSends_.clear();
        confirmedReceipts_.clear();
        pendingNicknameRequests_.clear();
        pendingSendOwner_=owner_;
    }
    emit chatAccountCleared();
    friendsNeedsSession_=friendsOpen_;
    startupRosterRequested_=false;
    friendsNotice_.clear();
    emit friendsChanged();
    friendsSharingConfirmedUntil_={};
    generation_=progress_.begin(active_ ? owner_ : QUuid{});
    emit changed();
    emit trackingChanged();
}

void WitherTime::setActive(bool active) {
    if(active==active_) return;
    active_=active;
    reset();
    if(active_ && !owner_.isNull()) poll_.start(0);
}

std::optional<WitherHttp::Session> WitherTime::gameToken(const QString &owner) const {
    if(!trackingAllowed() || owner!=owner_.toString(QUuid::Id128) || !session_ ||
       !session_->expires.isValid() || session_->expires<=QDateTime::currentDateTimeUtc()) return {};
    return session_;
}

bool WitherTime::mayReportGameTitle(const QString &owner) const {
    return trackingAllowed() && owner==owner_.toString(QUuid::Id128) &&
           !friendActionTask_ && friendsSharingConfirmedUntil_.isValid() &&
           friendsSharingConfirmedUntil_>QDateTime::currentDateTimeUtc();
}

std::optional<qint64> WitherTime::confirmedPackSeconds(const QString &owner,const QString &key) const {
    if(!trackingAllowed() || owner!=owner_.toString(QUuid::Id128) ||
       !WitherHttp::Api::validPackKey(key) || data().isEmpty()) return {};
    // The WPF API snapshot treats an unlisted pack as zero, not the account-wide total.
    return progress_.packTimes().value(key.toLower(),0);
}
void WitherTime::refreshAfterGame(const QString &owner) {
    if(!trackingAllowed() || owner!=owner_.toString(QUuid::Id128)) return;
    if(task_) task_->cancel();
    task_.reset();
    poll_.start(0);
}

void WitherTime::watchFriends(bool open) {
    if(friendsOpen_==open) return;
    friendsOpen_=open;
    if(open) {
        presencePoll_.stop();
        if(presenceTask_) presenceTask_->cancel();
        presenceTask_.reset();
        friendsRosterExpiry_.stop();
        const auto remaining=friendsRosterAge_.isValid() && friendsRoster_.contains("sharing")
            ? FriendsRosterFreshMs-friendsRosterAge_.elapsed() : 0;
        if(remaining>0 && !friendsTask_) friendsPoll_.start(int(remaining));
        else refreshFriends();
        refreshRequests();refreshGameInvitations();
    }
    else {
        watchPackCode(false);
        requestsView_=false;
        if(!requestsBackground_) clearRequests();
        gameInvitesOpen_=false;
        clearGameInvitations();
        clearGameInviteSend();
        closePublicFriend();
        watchRosterPortraits({});
        watchNicknameLookup(false);
        friendsNeedsSession_=false;
        friendsPoll_.stop();
        scheduleBackgroundPresence(0);
        // Keep the same-account roster briefly and let an in-flight refresh finish.
        if(friendsRosterAge_.isValid())
            friendsRosterExpiry_.start(int(qMax<qint64>(0,FriendsRosterFreshMs-friendsRosterAge_.elapsed())));
        clearChat();
        emit friendsChanged();
    }
}

void WitherTime::scheduleBackgroundPresence(int delayMs) {
    if(!friendsPulseEnabled_ || friendsOpen_ || !trackingAllowed()) return;
    if(presenceUnsupportedUntil_.isValid())
        delayMs=qMax(delayMs,int(std::clamp<qint64>(QDateTime::currentDateTimeUtc().msecsTo(presenceUnsupportedUntil_),0,300000)));
    presencePoll_.start(delayMs);
}

void WitherTime::pulseBackgroundPresence() {
    if(!friendsPulseEnabled_ || friendsOpen_ || !trackingAllowed() || presenceTask_) return;
    if(friendActionTask_) {
        scheduleBackgroundPresence(27000);
        return;
    }
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        friendsSharingConfirmedUntil_={};
        if(!task_) poll_.start(0);
        scheduleBackgroundPresence(27000);
        return;
    }
    const auto task=presenceTask_=std::make_shared<ContentTransfer>();
    const auto token=session_->token;
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,owner=owner_,token]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(presenceTask_!=task || friendsOpen_ || !trackingAllowed() || owner!=owner_ || task->cancelled()) return;
        presenceTask_.reset();
        friendsSharingConfirmedUntil_={};
        if(session_ && session_->token==token && session_->expires>QDateTime::currentDateTimeUtc()) {
            if(result.status==404 || result.status==405)
                presenceUnsupportedUntil_=QDateTime::currentDateTimeUtc().addSecs(300);
            if(result.status==401) {
                session_.reset();
                if(!task_) poll_.start(0);
            }
            if(result.ok && !friendActionTask_ && result.body["sharing"]==QJsonValue(true))
                friendsSharingConfirmedUntil_=QDateTime::currentDateTimeUtc().addSecs(60);
        }
        scheduleBackgroundPresence(result.ok?27000:60000);
    });
    // The WPF API checks the saved server opt-in atomically with publishing seen_at.
    // An empty pulse does not opt in, send pack names, or load the roster.
    watcher->setFuture(QtConcurrent::run([api=api_,token,task]{
        return api.friendAction(QStringLiteral("pulse"),{},token,*task);
    }));
}

bool WitherTime::runFriendAction(const QString &action,const QString &value) {
    if(!friendsOpen_ || !trackingAllowed() || friendActionTask_ ||
       !session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) return false;
    QJsonObject body;
    if(action=="share") {
        if((value!="true" && value!="false") || !friendsRoster_.contains("sharing") ||
           friendsRoster_["sharing"].toBool()==(value=="true")) return false;
        body["enabled"]=value=="true";
        friendsSharingConfirmedUntil_={};
    } else if(action=="remove") {
        const QUuid id(value);
        if(id.isNull() || rosterNickname(id).isEmpty()) return false;
        body["player_id"]=id.toString(QUuid::WithoutBraces);
    } else if(action=="accept") {
        if(!WitherHttp::Api::validFriendCode(value)) return false;
        body["code"]=value;
    } else if(action!="invite") return false;
    const auto task=friendActionTask_=std::make_shared<ContentTransfer>();
    const auto token=session_->token;
    friendActionNotice_=tr("Жду ответа Wither…");
    if(action=="invite") friendInviteCode_.clear();
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,owner=owner_,token,action]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(friendActionTask_!=task || !trackingAllowed() || owner_!=owner || task->cancelled()) return;
        friendActionTask_.reset();
        const bool current=session_ && session_->token==token && session_->expires>QDateTime::currentDateTimeUtc();
        const auto code=result.body["code"].toString();
        const bool confirmed=current && result.ok && (action=="invite" ? WitherHttp::Api::validFriendCode(code) :
             !result.body.contains("ok") || result.body["ok"]==QJsonValue(true));
        if(confirmed && action=="invite") friendInviteCode_=code;
        friendActionNotice_=confirmed ? (action=="invite"?tr("Код готов."):tr("Wither подтвердил действие. Список обновляется.")) :
                                      tr("Действие не подтверждено. Проверьте состояние перед повтором.");
        if(current && result.status==401) session_.reset();
        if(action!="invite") {
            if(friendsTask_) friendsTask_->cancel();
            friendsTask_.reset();
            if(action=="share") friendsRoster_.remove("sharing");
            refreshFriends();
        }
        emit friendsChanged();
    });
    watcher->setFuture(QtConcurrent::run([api=api_,action,body,token,task]{return api.friendAction(action,body,token,*task);}));
    emit friendsChanged();
    return true;
}

void WitherTime::refreshFriends() {
    const bool startup=!friendsOpen_ && publicExtras_ && !startupRosterRequested_;
    if((!friendsOpen_ && !startup) || !trackingAllowed() || friendsTask_) return;
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        friendsNeedsSession_=true;
        friendsNotice_=tr("Подключаем центр друзей…");
        emit friendsChanged();
        if(!task_) poll_.start(0);
        return;
    }
    friendsNeedsSession_=false;
    startupRosterRequested_=true;
    friendsPoll_.stop();
    const auto task=std::make_shared<ContentTransfer>();
    friendsTask_=task;
    friendsNotice_.clear();
    const auto token=session_->token;
    const auto owner=owner_;
    struct RosterResponse { WitherHttp::Result wire; QHash<QUuid,int> levels; };
    auto *watcher=new QFutureWatcher<RosterResponse>(this);
    connect(watcher,&QFutureWatcher<RosterResponse>::finished,this,[this,watcher,task,owner,used=token,startup]{
        const auto response=watcher->result();
        const auto &result=response.wire;
        watcher->deleteLater();
        if(friendsTask_!=task || !trackingAllowed() || owner!=owner_ || task->cancelled()) return;
        friendsTask_.reset();
        const auto parsed=result.ok ? parseFriendsRoster(result.body) : std::nullopt;
        // A read already in flight at the time of a mutation cannot reconfirm sharing.
        friendsSharingConfirmedUntil_={};
        if(parsed) {
            friendsRoster_=*parsed;
            auto rows=friendsRoster_.value("friends").toList();
            for(auto &entry:rows) {
                auto row=entry.toMap();
                const auto level=response.levels.value(QUuid(row.value("id").toString()));
                if(level>0 && row.value("status")!="hidden") {
                    row.insert("level",level);
                    entry=row;
                }
            }
            friendsRoster_.insert("friends",rows);
            friendsRosterAge_.start();
            if(!friendsOpen_) friendsRosterExpiry_.start(FriendsRosterFreshMs);
            if(!friendActionTask_ && parsed->value("sharing").toBool())
                friendsSharingConfirmedUntil_=QDateTime::currentDateTimeUtc().addSecs(60);
        }
        else {
            // Do not continue to show old presence/statistics after they can have been hidden.
            friendsRoster_.clear();
            friendsRosterAge_.invalidate();
            friendsRosterExpiry_.stop();
            friendsNotice_=tr("Не удалось обновить список друзей.");
        }
        if(result.status==401 && session_ && session_->token==used) session_.reset();
        if(!chatPeer_.isNull() && !canReadChat(chatPeer_)) clearChat();
        if(publicLookupNick_.isEmpty() && !publicFriendPeer_.isNull() && rosterNickname(publicFriendPeer_).isEmpty()) closePublicFriend();
        if(startup && wantedRosterPortraits_.isEmpty()) {
            QStringList peers;
            for(const auto &row:friendsRoster_.value("friends").toList())
                peers.append(row.toMap().value("id").toString());
            watchRosterPortraits(peers);
        } else drainRosterPortraits();
        emit friendsChanged();
        if(friendsOpen_) friendsPoll_.start(startup?0:(parsed?30000:60000));
    });
    emit friendsChanged();
    const bool pulse=friendsPulseEnabled_ && friendsRoster_["sharing"].toBool() &&
        (!presenceUnsupportedUntil_.isValid() || presenceUnsupportedUntil_<=QDateTime::currentDateTimeUtc());
    watcher->setFuture(QtConcurrent::run([api=api_,token,task,pulse,owner,verified=rosterProgressEnabled_ && !startup]{
        RosterResponse response;
        if(pulse) response.wire=api.friendAction(QStringLiteral("pulse"),{{"include_friends",true}},token,*task);
        if(task->cancelled()) return response;
        if(!pulse || (response.wire.status!=401 && !(response.wire.ok && response.wire.body["friends"].isArray())))
            response.wire=api.read(WitherHttp::Read::Friends,token,*task);
        if(!verified || !response.wire.ok || task->cancelled()) return response;
        const auto roster=parseFriendsRoster(response.wire.body);
        if(!roster) return response;
        QList<QUuid> players;
        for(const auto &entry:roster->value("friends").toList()) {
            const auto row=entry.toMap();
            if(row.value("status")!="hidden") players.append(QUuid(row.value("id").toString()));
        }
        // Keep private friends out of the request. Bind every result to this roster and identity.
        QUuid self;
        QHash<QUuid,int> levels;
        for(qsizetype offset=0;offset<players.size();offset+=50) {
            if(task->cancelled()) return response;
            const auto batch=players.mid(offset,50);
            const auto progress=api.verifiedProgress(batch,token,*task);
            AccountProgress parser;
            if(!progress.ok || !parser.acceptProgress(parser.begin(owner,batch),progress.body)) return response;
            const auto returnedSelf=parser.profile().value("playerId").toUuid();
            if(returnedSelf.isNull() || (!self.isNull() && self!=returnedSelf) || players.contains(returnedSelf)) return response;
            self=returnedSelf;
            for(const auto &peer:batch) {
                const auto row=parser.peer(peer);
                if(!row.isEmpty()) levels.insert(peer,row.value("level").toInt());
            }
        }
        response.levels=std::move(levels);
        return response;
    }));
}

QString WitherTime::rosterNickname(const QUuid &peer) const {
    if(!canReadChat(peer)) return {};
    const auto id=peer.toString(QUuid::WithoutBraces);
    for(const auto &row:friendsRoster_.value("friends").toList())
        if(row.toMap().value("id").toString()==id) return row.toMap().value("nick").toString();
    return {};
}

QString WitherTime::viewedPublicNickname() const {
    if(!publicLookupNick_.isEmpty()) return friendsOpen_ && trackingAllowed()?publicLookupNick_:QString{};
    if(!publicSelf_) return rosterNickname(publicFriendPeer_);
    const auto account=auth_.launchIdentity();
    return trackingAllowed() && account?account->name:QString{};
}

bool WitherTime::openOwnPublicPreview() {
    if(!visibilityOpen_ || !trackingAllowed() || profileVisibilityBusy() || !auth_.launchIdentity()) return false;
    closePublicFriend();
    publicSelf_=true;
    loadPublicFriend();
    return true;
}

void WitherTime::clearProfileVisibility() {
    if(visibilityTask_) visibilityTask_->cancel();
    visibilityTask_.reset();
    visibilityWaiting_=false;
    visibility_=-1;
    visibilityNotice_.clear();
    emit profileVisibilityChanged();
}

void WitherTime::watchProfileVisibility(bool open) {
    if(open==visibilityOpen_) return;
    visibilityOpen_=open;
    clearProfileVisibility();
    if(open) refreshProfileVisibility();
}

bool WitherTime::refreshProfileVisibility() { return requestProfileVisibility(std::nullopt); }
bool WitherTime::saveProfileVisibility(bool enabled) {
    if(visibility_<0 || visibility_==int(enabled)) return false;
    return requestProfileVisibility(enabled);
}

bool WitherTime::requestProfileVisibility(std::optional<bool> enabled) {
    if(!visibilityOpen_ || !trackingAllowed() || profileVisibilityBusy()) return false;
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        visibilityWaiting_=true;
        visibility_=-1;
        visibilityNotice_=tr("Проверяю настройки…");
        if(!task_) poll_.start(0);
        emit profileVisibilityChanged();
        return !enabled.has_value();
    }
    const auto token=session_->token;
    const auto task=visibilityTask_=std::make_shared<ContentTransfer>();
    visibilityNotice_=enabled?tr("Сохраняю…"):tr("Проверяю настройки…");
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,owner=owner_,token,enabled]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(visibilityTask_!=task || !visibilityOpen_ || !trackingAllowed() || owner_!=owner || task->cancelled()) return;
        visibilityTask_.reset();
        const auto state=result.body["enabled"];
        const bool current=session_ && session_->token==token && session_->expires>QDateTime::currentDateTimeUtc();
        if(current && result.ok && state.isBool() && (!enabled || *enabled==state.toBool())) {
            visibility_=state.toBool()?1:0;
            visibilityNotice_=visibility_?tr("Профиль открыт игрокам Wither."):
                                          tr("Профиль закрыт. Предпросмотр доступен только тебе.");
        } else {
            if(current && result.status==401) session_.reset();
            visibility_=-1;
            visibilityNotice_=enabled?tr("Изменение не подтверждено. Нажми «Обновить», чтобы проверить фактическую видимость."):
                                      tr("Не удалось получить настройки. Попробуй обновить.");
        }
        emit profileVisibilityChanged();
    });
    watcher->setFuture(QtConcurrent::run([api=api_,enabled,token,task]{return api.publicVisibility(enabled,token,*task);}));
    emit profileVisibilityChanged();
    return true;
}

bool WitherTime::openPublicFriend(const QString &id) {
    const QUuid peer(id);
    if(peer.isNull() || peer.toString(QUuid::WithoutBraces)!=id || rosterNickname(peer).isEmpty()) return false;
    closePublicFriend();
    publicFriendPeer_=peer;
    loadPublicFriend();
    return true;
}

bool WitherTime::openRequestProfile(const QString &requestId) {
    if(!requestsView_ || !friendsOpen_ || !trackingAllowed() || friendRequestsBusy()) return false;
    const auto incoming=friendRequests_.value("incoming").toList();
    for(const auto &item:incoming) {
        const auto row=item.toMap();
        if(row.value("id")!=requestId) continue;
        const auto nick=row.value("nick").toString();
        const QUuid peer(row.value("peer").toString());
        if(peer.isNull() || !validFriendNickname(nick) ||
           row.value("expires").toLongLong()<=QDateTime::currentSecsSinceEpoch()) return false;
        closePublicFriend();
        publicLookupNick_=nick;
        publicFriendPeer_=peer;
        loadPublicFriend();
        return true;
    }
    return false;
}

bool WitherTime::openPublicNickname(const QString &input) {
    const auto nickname=input.trimmed();
    if(!nicknameOpen_ || !friendsOpen_ || !trackingAllowed() || nicknameBusy() ||
       !validFriendNickname(nickname) || nickname!=nicknameInput_) return false;
    QUuid known;
    if(nicknameResult_.value("nick").toString().compare(nickname,Qt::CaseInsensitive)==0)
        known=QUuid(nicknameResult_.value("id").toString());
    closePublicFriend();
    publicLookupNick_=nickname;
    publicFriendPeer_=known;
    loadPublicFriend();
    return true;
}

bool WitherTime::openDiscordNickname(const QString &nickname) {
    if(!friendsOpen_ || !trackingAllowed() || !validFriendNickname(nickname) ||
       nickname.compare(auth_.nickname(),Qt::CaseInsensitive)==0) return false;
    closePublicFriend();
    publicLookupNick_=nickname;
    loadPublicFriend();
    return true;
}

bool WitherTime::retryPublicProfile() {
    if(publicFriendBusy() || !publicFriend_.isEmpty() || viewedPublicNickname().isEmpty()) return false;
    loadPublicFriend();
    return true;
}

void WitherTime::closePublicFriend() {
    clearPublicExtras();
    if(!publicFriendTask_ && !publicFriendWaiting_ && !publicSelf_ && publicFriendPeer_.isNull() && publicLookupNick_.isEmpty() &&
       publicFriend_.isEmpty() && publicFriendNotice_.isEmpty()) return;
    if(publicFriendTask_) publicFriendTask_->cancel();
    publicFriendTask_.reset();
    publicFriendWaiting_=false;
    publicFriendPeer_=QUuid{};
    publicSelf_=false;
    publicLookupNick_.clear();
    publicFriend_.clear();
    publicFriendNotice_.clear();
    emit publicFriendChanged();
}

void WitherTime::loadPublicFriend() {
    const auto peer=publicFriendPeer_;
    const auto nickname=viewedPublicNickname();
    const bool own=publicSelf_;
    if(nickname.isEmpty() || publicFriendTask_) return;
    publicFriendNotice_=tr("Загрузка профиля…");
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        publicFriendWaiting_=true;
        if(!task_) poll_.start(0);
        emit publicFriendChanged();
        return;
    }
    publicFriendWaiting_=false;
    const auto token=session_->token;
    const auto task=publicFriendTask_=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,peer,nickname,own,owner=owner_,token]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(publicFriendTask_!=task || publicFriendPeer_!=peer || publicSelf_!=own || owner_!=owner || !trackingAllowed() || task->cancelled()) return;
        publicFriendTask_.reset();
        const auto currentNick=viewedPublicNickname();
        const auto data=result.ok && nickname.compare(currentNick,Qt::CaseInsensitive)==0 ?
            parseFriendPublicProfile(result.body,nickname,peer):std::nullopt;
        if(data) {
            publicFriend_=*data;
            publicFriendNotice_.clear();
            if(publicExtras_) {
                loadPublicPortrait(data->value("nick").toString());
                if(!own) {
                    const QUuid responseId(result.body["player_id"].toString());
                    if(!result.body.contains("player_id") || !responseId.isNull())
                        loadPublicFriendAction(data->value("nick").toString(),peer.isNull()?responseId:peer);
                }
            }
        } else {
            publicFriend_.clear();
            if(result.status==401 && session_ && session_->token==token) session_.reset();
            publicFriendNotice_=result.status==403 || result.status==404 ? tr("Профиль закрыт или недоступен.") :
                result.status==401 ? tr("Сеанс Wither истёк. Открой профиль снова.") : tr("Не удалось загрузить публичный профиль.");
        }
        emit publicFriendChanged();
    });
    watcher->setFuture(QtConcurrent::run([api=api_,peer,nickname,own,token,task]{
        if(own) return api.ownPublicPreview(token,*task);
        return peer.isNull()?api.findPublicProfile(nickname,token,*task):api.viewPublicFriend(peer,token,*task);
    }));
    emit publicFriendChanged();
}

void WitherTime::clearPublicExtras() {
    if(publicPortraitTask_) publicPortraitTask_->cancel();
    if(publicActionTask_) publicActionTask_->cancel();
    publicPortraitTask_.reset();
    publicActionTask_.reset();
    publicPortrait_.clear();
    publicActionNotice_.clear();
    publicCandidate_.clear();
    publicActionOpen_=false;
}

QString WitherTime::rosterPortraitName(const QUuid &peer) const {
    if(!publicExtras_ || peer.isNull() || !trackingAllowed()) return {};
    const auto id=peer.toString(QUuid::WithoutBraces);
    for(const auto &value:friendsRoster_.value("friends").toList()) {
        const auto row=value.toMap();
        if(row.value("id").toString()!=id || row.value("status").toString()=="hidden") continue;
        const auto nick=row.value("nick").toString();
        return validFriendNickname(nick) ? nick : QString{};
    }
    return {};
}

QString WitherTime::rosterPortrait(const QString &peer) const {
    const auto name=rosterPortraitName(QUuid(peer)).toLower();
    const auto saved=portraitCache_.value(name);
    return !name.isEmpty() && saved.first>QDateTime::currentMSecsSinceEpoch() ? saved.second : QString{};
}

void WitherTime::watchRosterPortraits(const QStringList &peers) {
    constexpr qsizetype maxWanted=16;
    QList<QUuid> wanted;
    for(const auto &peer:peers) {
        const QUuid id(peer);
        if(!wanted.contains(id) && !rosterPortraitName(id).isEmpty()) wanted.append(id);
        if(wanted.size()>=maxWanted) break;
    }
    wantedRosterPortraits_=std::move(wanted);
    if(wantedRosterPortraits_.isEmpty())
        for(const auto &task:rosterPortraitTasks_) task->cancel();
    drainRosterPortraits();
}

void WitherTime::drainRosterPortraits() {
    // Cancel hidden or removed friends immediately; let an eligible in-flight
    // request finish on scroll/selection changes instead of starting it over.
    for(auto it=rosterPortraitTasks_.cbegin();it!=rosterPortraitTasks_.cend();++it)
        if(rosterPortraitName(it.key()).isEmpty()) it.value()->cancel();
    constexpr qsizetype maxActive=3;
    const auto now=QDateTime::currentMSecsSinceEpoch();
    const auto wanted=wantedRosterPortraits_;
    for(const auto &id:wanted) {
        if(rosterPortraitTasks_.size()>=maxActive) return;
        const auto nick=rosterPortraitName(id);
        const auto key=nick.toLower();
        if(key.isEmpty() || rosterPortraitTasks_.contains(id) || portraitCache_.value(key).first>now) continue;
        auto task=std::make_shared<ContentTransfer>();
        rosterPortraitTasks_.insert(id,task);
        auto *watcher=new QFutureWatcher<QString>(this);
        connect(watcher,&QFutureWatcher<QString>::finished,this,[this,watcher,task,id,key,owner=owner_]{
            const auto face=watcher->result();
            watcher->deleteLater();
            if(rosterPortraitTasks_.value(id)!=task) return;
            rosterPortraitTasks_.remove(id);
            if(owner_==owner && !task->cancelled() && rosterPortraitName(id).toLower()==key) {
                rememberPortrait(key,face);
                ++rosterPortraitRevision_;
                emit rosterPortraitChanged();
            }
            // Keep cancelled jobs counted until they actually finish and publish
            // each successful head immediately, not after the slowest peer.
            drainRosterPortraits();
        });
        watcher->setFuture(QtConcurrent::run([nick,task,source=portraitSource_] {
            return PlayerHead::lookup(nick,*task,source);
        }));
    }
}

void WitherTime::loadPublicPortrait(const QString &nickname) {
    if(!validFriendNickname(nickname)) return;
    const auto key=nickname.toLower();
    const auto now=QDateTime::currentMSecsSinceEpoch();
    const auto saved=portraitCache_.value(key);
    if(saved.first>now) {publicPortrait_=saved.second;return;}
    auto task=publicPortraitTask_=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<QString>(this);
    connect(watcher,&QFutureWatcher<QString>::finished,this,[this,watcher,task,key,owner=owner_]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(publicPortraitTask_!=task || owner_!=owner || !trackingAllowed() || task->cancelled()) return;
        publicPortraitTask_.reset();
        if(publicFriend_.value("nick").toString().compare(key,Qt::CaseInsensitive)!=0) return;
        rememberPortrait(key,result);
        publicPortrait_=result;
        ++rosterPortraitRevision_;
        emit rosterPortraitChanged();
        emit publicFriendChanged();
    });
    watcher->setFuture(QtConcurrent::run([nickname,task,source=portraitSource_]{
        return PlayerHead::lookup(nickname,*task,source);
    }));
}

QVariantMap WitherTime::publicFriendAction() const {
    if(!publicActionOpen_ || publicFriend_.isEmpty()) return {};
    return {{"relationship",publicCandidate_.value("relationship")},{"busy",bool(publicActionTask_)},{"notice",publicActionNotice_}};
}

void WitherTime::loadPublicFriendAction(const QString &nickname,const QUuid &expected) {
    if(!friendsOpen_ || !trackingAllowed() || !validFriendNickname(nickname)) return;
    const auto account=auth_.launchIdentity();
    if(!account || nickname.compare(account->name,Qt::CaseInsensitive)==0) return;
    publicActionOpen_=true;
    if(!expected.isNull() && canReadChat(expected)) {
        publicCandidate_={{"id",expected.toString(QUuid::WithoutBraces)},{"nick",nickname},{"relationship","friend"}};
        return;
    }
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        publicActionNotice_=tr("Открой профиль снова, чтобы проверить возможность отправки заявки.");
        return;
    }
    const auto token=session_->token;
    auto task=publicActionTask_=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,nickname,expected,owner=owner_,token]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(publicActionTask_!=task || owner_!=owner || !trackingAllowed() || task->cancelled()) return;
        publicActionTask_.reset();
        const auto found=result.ok?parseFriendNickname(result.body,nickname):std::nullopt;
        if(found && (expected.isNull() || QUuid(found->value("id").toString())==expected)) publicCandidate_=*found;
        else {
            publicCandidate_.clear();
            if(result.status==401 && session_ && session_->token==token) session_.reset();
            publicActionNotice_=tr("Этому игроку сейчас нельзя отправить заявку по нику.");
        }
        emit publicFriendChanged();
    });
    watcher->setFuture(QtConcurrent::run([api=api_,nickname,token,task]{return api.findFriend(nickname,token,*task);}));
}

bool WitherTime::sendPublicFriendRequest() {
    const auto name=publicCandidate_.value("nick").toString();
    const QUuid peer(publicCandidate_.value("id").toString());
    if(!publicActionOpen_ || !friendsOpen_ || !trackingAllowed() || publicActionTask_ || nicknameSending() ||
       publicCandidate_.value("relationship")!="none" || peer.isNull() || canReadChat(peer) ||
       !validFriendNickname(name) || name.compare(publicFriend_.value("nick").toString(),Qt::CaseInsensitive)!=0) return false;
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        publicActionNotice_=tr("Обновляем сеанс Wither. Попробуй отправить ещё раз.");
        if(!task_) poll_.start(0);
        emit publicFriendChanged();
        return false;
    }
    if(!pendingNicknameRequests_.contains(peer) && pendingNicknameRequests_.size()>=128) return false;
    auto &key=pendingNicknameRequests_[peer];
    if(key.isNull()) key=QUuid::createUuid();
    const auto nonce=key;
    const auto token=session_->token;
    auto task=publicActionTask_=std::make_shared<ContentTransfer>();
    publicActionNotice_=tr("Отправляю заявку…");
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,peer,nonce,owner=owner_,token]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(publicActionTask_!=task || owner_!=owner || !trackingAllowed() || task->cancelled()) return;
        publicActionTask_.reset();
        const bool sent=result.ok && result.body["ok"].toBool();
        if(sent || result.status==409 || result.status==403 || result.status==400) {
            if(pendingNicknameRequests_.value(peer)==nonce) pendingNicknameRequests_.remove(peer);
            const auto state=sent || result.status==409?"pending":"unavailable";
            publicCandidate_["relationship"]=state;
            if(QUuid(nicknameResult_.value("id").toString())==peer) {
                nicknameResult_["relationship"]=state;
                emit nicknameChanged();
            }
            refreshRequests();
        }
        if(result.status==401 && session_ && session_->token==token) session_.reset();
        publicActionNotice_=sent ? tr("Заявка отправлена.") :
            result.status==409 ? tr("Заявка уже есть. Проверь «Заявки от игроков».") :
            result.status==403 || result.status==400 ? tr("Этому игроку сейчас нельзя отправить заявку по нику.") :
            result.status==429 ? tr("Слишком много заявок. Попробуй позже.") : tr("Отправка заявки не подтверждена.");
        emit publicFriendChanged();
    });
    watcher->setFuture(QtConcurrent::run([api=api_,peer,nonce,token,task]{return api.requestFriend(peer,nonce,token,*task);}));
    emit publicFriendChanged();
    return true;
}

namespace {
RelayUpload::Transport sendTransport(const WitherHttp::Api &api,const QByteArray &token) {
    return WitherHttp::loopback(api.configuredOrigin()) ? RelayUploadHttp::loopbackFixture(api.configuredOrigin(),token)
                                                       : RelayUploadHttp::transport(token);
}
}

void WitherTime::clearOutgoing() {
    if(shareRosterTask_) shareRosterTask_->cancel();
    if(outgoingTask_) outgoingTask_->cancel();
    shareRosterTask_.reset(); outgoingTask_.reset(); sharePrepared_.reset();
    shareFriends_.clear(); shareRosterUntil_={}; outgoingNotice_.clear();
    pendingGalleryId_.clear(); pendingGalleryPeer_=QUuid{};
    emit outgoingChanged();
}

bool WitherTime::loadShareFriends() {
    if(!trackingAllowed() || !RelayUpload::available() || outgoingBusy()) return false;
    shareFriends_.clear(); shareRosterUntil_={};
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        outgoingNotice_=tr("Обновляем сеанс Wither. Открой список друзей ещё раз.");
        if(!task_) poll_.start(0);
        emit outgoingChanged(); return false;
    }
    const auto token=session_->token;
    const auto task=shareRosterTask_=std::make_shared<ContentTransfer>();
    outgoingNotice_=tr("Загружаю друзей…");
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,owner=owner_,gen=generation_]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(shareRosterTask_!=task || !trackingAllowed() || owner_!=owner || generation_!=gen || task->cancelled()) return;
        shareRosterTask_.reset();
        const auto roster=result.ok ? parseFriendsRoster(result.body) : std::nullopt;
        if(!roster) outgoingNotice_=tr("Не удалось загрузить друзей.");
        else {
            for(const auto &item:roster->value("friends").toList()) {
                const auto row=item.toMap();
                shareFriends_.append(QVariantMap{{"id",row.value("id")},{"nick",row.value("nick")}});
            }
            std::sort(shareFriends_.begin(),shareFriends_.end(),[](const auto &a,const auto &b){
                return QString::localeAwareCompare(a.toMap().value("nick").toString().toCaseFolded(),
                                                   b.toMap().value("nick").toString().toCaseFolded())<0;
            });
            shareRosterUntil_=QDateTime::currentDateTimeUtc().addSecs(120);
            outgoingNotice_=shareFriends_.isEmpty()?tr("В списке пока нет друзей."):QString{};
        }
        emit outgoingChanged();
    });
    watcher->setFuture(QtConcurrent::run([api=api_,token,task]{ return api.read(WitherHttp::Read::Friends,token,*task); }));
    emit outgoingChanged();
    return true;
}

bool WitherTime::recipientAllowed(const QUuid &peer) const {
    if(!trackingAllowed() || peer.isNull() || peer==owner_ || shareRosterUntil_<=QDateTime::currentDateTimeUtc()) return false;
    const auto id=peer.toString(QUuid::WithoutBraces);
    return std::any_of(shareFriends_.cbegin(),shareFriends_.cend(),[&](const auto &row){ return row.toMap().value("id")==id; });
}

bool WitherTime::sendPackToFriend(const QString &recipient,const QString &pack) {
    const auto source=shareLibrary_?shareLibrary_->transferablePack(pack):std::nullopt;
    const auto peer=QUuid(recipient);
    if(!recipientAllowed(peer) || outgoingBusy()) return false;
    if(!source || (shareLibrary_ && shareLibrary_->previewPack(pack).value("id").toString()!=pack)) {
        outgoingNotice_=tr("Не удалось подготовить сборку: проверь версию загрузчика и активные операции.");
        emit outgoingChanged(); return false;
    }
    const auto title=RelayCode::clean(source->manifest["Name"].toString(),64);
    if(title.isEmpty()) return false;
    return startOutgoing(peer,tr("Поделился сборкой «%1». Открой карточку в Wither.").arg(title),
        [source=*source,title,api=api_,token=session_?session_->token:QByteArray{}](ContentTransfer &task)->UploadResult {
        QTemporaryDir stage;
        if(!stage.isValid()) return {{},QStringLiteral("Не удалось создать временную папку.")};
        const auto path=stage.filePath("share.zip");
        const auto name=PackFiles::ensureFolder(source.root,source.id,false);
        const auto error=PackShareZip::writeArchive(name,QUrl::fromLocalFile(path),source.manifest,task,PackShareZip::Layout::Share,true);
        if(!error.isEmpty()) return {{},error};
        QFile file(path);
        if(!file.open(QIODevice::ReadOnly)) return {{},QStringLiteral("Не удалось открыть подготовленный ZIP.")};
        QDir mods(QDir(name).filePath("game/mods"));
        const auto modCount=mods.entryList({"*.jar"},QDir::Files|QDir::NoSymLinks).size();
        const auto result=RelayUpload::send(file,file.size(),{{"Name",title},{"ModCount",int(modCount)}},sendTransport(api,token),task);
        return {result.code,result.error};
    });
}

void WitherTime::setShareGallery(ScreenshotGallery *gallery) {
    shareGallery_=gallery;
    if(!shareGallery_) return;
    connect(gallery,&ScreenshotGallery::sourceReady,this,[this](const QString &id,const QString &filename,const QString &,const QByteArray &bytes) {
        if(id!=pendingGalleryId_ || id.isEmpty()) return;
        const auto peer=std::exchange(pendingGalleryPeer_,QUuid{});
        pendingGalleryId_.clear();
        if(sendScreenshotToFriend(peer.toString(QUuid::WithoutBraces),filename,bytes)) return;
        outgoingNotice_=tr("Не удалось начать отправку. Обнови список друзей и повтори.");
        emit outgoingChanged();
    });
    connect(gallery,&ScreenshotGallery::sourceFailed,this,[this](const QString &id){
        if(id!=pendingGalleryId_ || id.isEmpty()) return;
        pendingGalleryId_.clear(); pendingGalleryPeer_=QUuid{};
        outgoingNotice_=tr("Файл снимка изменился или недоступен.");
        emit outgoingChanged();
    });
}

bool WitherTime::sendGalleryScreenshot(const QString &recipient,const QString &shot) {
    const auto peer=QUuid(recipient);
    if(!shareGallery_ || outgoingBusy() || sharePrepared_ || !recipientAllowed(peer) || !shareGallery_->requestSource(shot)) return false;
    pendingGalleryId_=shot; pendingGalleryPeer_=peer;
    outgoingNotice_=tr("Готовлю скриншот…");
    emit outgoingChanged();
    return true;
}

bool WitherTime::sendScreenshotToFriend(const QString &recipient,const QString &filename,QByteArray bytes) {
    const auto peer=QUuid(recipient);
    const auto title=RelayCode::clean(filename,64);
    if(!recipientAllowed(peer) || outgoingBusy() || title.isEmpty() || bytes.isEmpty() ||
       bytes.size()>RelayCode::screenshotLimit) return false;
    return startOutgoing(peer,QStringLiteral("Screenshot: ")+title,
        [bytes=std::move(bytes),title,api=api_,token=session_?session_->token:QByteArray{}](ContentTransfer &task)->UploadResult {
        QBuffer file;
        file.setData(bytes);
        if(!file.open(QIODevice::ReadOnly)) return {{},QStringLiteral("Не удалось прочитать скриншот.")};
        const auto format=bytes.startsWith(QByteArray::fromHex("89504e470d0a1a0a")) ? QByteArray("png") :
                          bytes.startsWith(QByteArray::fromHex("ffd8ff")) ? QByteArray("jpeg") : QByteArray{};
        if(format.isEmpty()) return {{},QStringLiteral("Можно отправить только PNG или JPEG.")};
        QImageReader reader(&file,format);
        reader.setAutoDetectImageFormat(false);
        const QSize dim=reader.size();
        if(!dim.isValid() || qint64(dim.width())*dim.height()>40000000 || reader.read().isNull() || !file.seek(0))
            return {{},QStringLiteral("Скриншот слишком большой или повреждён.")};
        const auto result=RelayUpload::send(file,bytes.size(),{{"Name",title},{"Kind","screenshot"}},sendTransport(api,token),task);
        return {result.code,result.error};
    });
}

bool WitherTime::startOutgoing(const QUuid &peer,const QString &caption,const UploadDevice &work) {
    if(outgoingBusy() || sharePrepared_ || !recipientAllowed(peer) || !RelayUpload::available() ||
       !session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) return false;
    const auto task=outgoingTask_=std::make_shared<ContentTransfer>();
    outgoingNotice_=tr("Готовлю и загружаю вложение…");
    auto *watcher=new QFutureWatcher<UploadResult>(this);
    connect(watcher,&QFutureWatcher<UploadResult>::finished,this,[this,watcher,task,owner=owner_,gen=generation_,peer,caption]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(outgoingTask_!=task || !trackingAllowed() || owner_!=owner || generation_!=gen) return;
        outgoingTask_.reset();
        if(task->cancelled()) outgoingNotice_=tr("Отправка остановлена. Сообщение не отправлено.");
        else if(!result.error.isEmpty()) outgoingNotice_=result.error;
        else if(!RelayCode::parse(result.code)) outgoingNotice_=tr("Сервис не подтвердил готовность вложения.");
        else {
            sharePrepared_=PendingShare{peer,QUuid::createUuid(),caption,result.code};
            if(retryShare()) return;
        }
        emit outgoingChanged();
    });
    watcher->setFuture(QtConcurrent::run([work,task]{ return work(*task); }));
    emit outgoingChanged();
    return true;
}

bool WitherTime::retryShare() {
    if(!trackingAllowed() || outgoingBusy() || !sharePrepared_) return false;
    if(!RelayCode::parse(sharePrepared_->code)) {
        sharePrepared_.reset(); outgoingNotice_=tr("Срок вложения истёк. Подготовь его снова.");
        emit outgoingChanged(); return false;
    }
    if(!recipientAllowed(sharePrepared_->peer)) {
        outgoingNotice_=tr("Обнови список друзей перед повтором.");
        emit outgoingChanged(); return false;
    }
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        if(!task_) poll_.start(0);
        outgoingNotice_=tr("Обновляем сеанс Wither. Повтори отправку чуть позже.");
        emit outgoingChanged(); return false;
    }
    const auto token=session_->token;
    const auto pending=*sharePrepared_;
    const auto task=outgoingTask_=std::make_shared<ContentTransfer>();
    outgoingNotice_=tr("Жду подтверждения сообщения…");
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,owner=owner_,gen=generation_,pending]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(outgoingTask_!=task || !trackingAllowed() || owner_!=owner || generation_!=gen) return;
        outgoingTask_.reset();
        const auto message=result.body["message"].toObject();
        const auto page=result.ok ? parseChatPage({{"messages",QJsonArray{message}},{"has_older",false}},0) : std::nullopt;
        if(page && message["mine"].toBool() && message["text"]==pending.text && message["share_code"]==pending.code) {
            sharePrepared_.reset();
            outgoingNotice_=tr("Вложение отправлено.");
            if(chatPeer_==pending.peer && canReadChat(chatPeer_) && chatLoaded_) loadChat(false);
            emit outgoingDelivered();
        } else outgoingNotice_=tr("Отправка не подтверждена. Повтор использует то же вложение и не создаёт дубликат.");
        emit outgoingChanged();
    });
    watcher->setFuture(QtConcurrent::run([api=api_,token,pending,task]{
        return api.sendChat(pending.peer,pending.nonce,pending.text,token,*task,pending.code);
    }));
    emit outgoingChanged();
    return true;
}

void WitherTime::cancelOutgoingShare() {
    if(!pendingGalleryId_.isEmpty()) {
        pendingGalleryId_.clear(); pendingGalleryPeer_=QUuid{};
        outgoingNotice_=tr("Отправка остановлена.");
        emit outgoingChanged();
        return;
    }
    if(outgoingTask_ && outgoingTask_->cancel()) {
        outgoingNotice_=tr("Останавливаю передачу…");
        emit outgoingChanged();
    } else if(!outgoingTask_ && sharePrepared_) {
        sharePrepared_.reset();
        outgoingNotice_.clear();
        emit outgoingChanged();
    }
}

struct WitherTime::ReceivedPack {
    QUuid owner,peer;
    quint64 generation=0;
    bool byCode=false;
    QString attachment,raw,root;
    QUrl origin;
    PackShareImport::Prepared prepared;
};

bool WitherTime::relayAvailable() const {return RelayReceive::available();}

QVariantMap WitherTime::relayPackReview() const {
    if(!receivedPack_) return {};
    const auto &review=*receivedPack_;
    return {{"id",review.attachment},{"peer",review.peer.toString(QUuid::WithoutBraces)},
            {"byCode",review.byCode},{"name",review.prepared.name},{"game",review.prepared.game},
            {"loader",review.prepared.loader},{"build",review.prepared.build}};
}

void WitherTime::discardChatPack() {
    if(!receivedPack_) return;
    receivedPack_.reset();
    relayNotice_=tr("Импорт отменён. Сборка не добавлена.");
    emit relayChanged();
}

bool WitherTime::prepareChatPack(const QString &peerId,const QString &attachment) {
    if(!shareLibrary_ || !relayAvailable() || relayTask_ || receivedPack_ || !chatLoaded_ ||
       chatPeer_.toString(QUuid::WithoutBraces)!=peerId || !canReadChat(chatPeer_)) return false;
    return beginPackReceive(chatAttachments_.value(attachment),attachment,chatPeer_,false);
}

void WitherTime::watchPackCode(bool open) {
    if(packCodeOpen_==open) return;
    packCodeOpen_=open;
    if(open) return;
    stopLanShare();
    if(packCodeTask_ && relayTask_) relayTask_->cancel();
    if(receivedPack_ && receivedPack_->byCode) discardChatPack();
}

struct WitherTime::LanOffer {
    QMutex gate;
    QString code;
};

bool WitherTime::lanSendAvailable() const {return PackLanSend::available();}
QStringList WitherTime::lanAddresses() const {return PackLanSend::addresses();}
QStringList WitherTime::internetShareAddresses() const {return PackLanSend::internetAddresses();}

void WitherTime::stopLanShare() {
    if(!lanSendTask_) return;
    lanSendTask_->cancel();
    lanSendCode_.clear();
    lanSendNotice_=tr("Останавливаю локальную передачу…");
    emit lanSendChanged();
}

void WitherTime::pollLanOffer(const std::shared_ptr<LanOffer> &offer,const std::shared_ptr<ContentTransfer> &task) {
    if(lanSendTask_!=task || task->cancelled()) return;
    QString code;
    { QMutexLocker lock(&offer->gate); code=offer->code; }
    if(!code.isEmpty()) {
        lanSendCode_=code;
        lanSendNotice_=tr("Передай код лично другу. Доступ действует до часа или пока ты не остановишь раздачу.");
        emit lanSendChanged();
        return;
    }
    QTimer::singleShot(140,this,[this,offer,task]{pollLanOffer(offer,task);});
}

bool WitherTime::startLanShare(const QString &pack,const QString &address) {
    return startPeerShare(pack,address,{},0,0);
}

bool WitherTime::startInternetShare(const QString &pack,const QString &bindAddress,const QString &publicAddress,
                                    int localPort,int publicPort,bool approved) {
    if(!approved || publicAddress.trimmed().isEmpty() || localPort<1024 || localPort>65535 ||
       publicPort<1024 || publicPort>65535) return false;
    return startPeerShare(pack,bindAddress,publicAddress.trimmed(),localPort,publicPort);
}

bool WitherTime::startPeerShare(const QString &pack,const QString &address,const QString &publicAddress,
                               int localPort,int publicPort) {
    if(!packCodeOpen_ || !friendsOpen_ || !trackingAllowed() || lanSendTask_ ||
       !shareLibrary_ || !lanSendAvailable()) return false;
    const bool direct=!publicAddress.isEmpty();
    const PackLanSend::InternetEndpoint endpoint{address,publicAddress,quint16(localPort),quint16(publicPort)};
    if(direct ? !PackLanSend::validInternetEndpoint(endpoint) : !lanAddresses().contains(address)) {
        lanSendNotice_=direct ? tr("Проверь публичный IP, сетевой интерфейс и порты.") : tr("Выбери доступный адрес локальной сети.");
        emit lanSendChanged();return false;
    }
    const auto source=shareLibrary_->transferablePack(pack);
    const auto title=RelayCode::clean(shareLibrary_->previewPack(pack).value("name").toString(),64);
    if(!source || title.isEmpty()) {
        lanSendNotice_=tr("Сборка недоступна для передачи. Заверши активные операции и проверь загрузчик.");
        emit lanSendChanged();return false;
    }
    const auto task=lanSendTask_=std::make_shared<ContentTransfer>();
    const auto offer=std::make_shared<LanOffer>();
    lanSendCode_.clear();
    lanSendNotice_=tr("Подготавливаю архив для локальной передачи…");
    auto *watcher=new QFutureWatcher<QString>(this);
    connect(watcher,&QFutureWatcher<QString>::finished,this,[this,task,watcher]{
        const auto error=watcher->result();
        watcher->deleteLater();
        if(lanSendTask_!=task) return;
        lanSendTask_.reset();
        lanSendCode_.clear();
        lanSendNotice_=task->cancelled()?tr("Локальная передача остановлена."):error;
        emit lanSendChanged();
    });
    watcher->setFuture(QtConcurrent::run([source=*source,title,address,direct,endpoint,task,offer]{
        QTemporaryDir stage;
        if(!stage.isValid()) return QStringLiteral("Не удалось создать временную папку.");
        const auto path=stage.filePath("share.zip");
        const auto folder=PackFiles::ensureFolder(source.root,source.id,false);
        const auto error=PackShareZip::writeArchive(folder,QUrl::fromLocalFile(path),source.manifest,*task,PackShareZip::Layout::Share,true);
        if(!error.isEmpty() || task->cancelled()) return error;
        const auto mods=QDir(QDir(folder).filePath("game/mods")).entryList({"*.jar"},QDir::Files|QDir::NoSymLinks).size();
        const auto publish=[offer](const QString &code){
            QMutexLocker lock(&offer->gate);offer->code=code;
        };
        return direct ? PackLanSend::serveInternet(endpoint,path,title,int(mods),*task,publish)
                      : PackLanSend::serve(address,path,title,int(mods),*task,publish);
    }));
    emit lanSendChanged();
    pollLanOffer(offer,task);
    return true;
}

QVariantMap WitherTime::inspectPackCode(const QString &raw) const {
    const auto code=RelayCode::parse(raw.trimmed());
    if(code && !code->screenshot) return code->preview;
    const auto lan=PackLan::decode(raw.trimmed());
    return lan && PackLan::available() ? lan->preview : QVariantMap{};
}

bool WitherTime::preparePackCode(const QString &input,bool trusted) {
    if(!trusted || !packCodeOpen_ || !friendsOpen_ || !trackingAllowed() || !chatPeer_.isNull() ||
       !shareLibrary_ || !relayAvailable() || relayTask_ || receivedPack_) return false;
    const auto raw=input.trimmed();
    const auto code=RelayCode::parse(raw);
    if(code && !code->screenshot) return beginPackReceive(raw,QString::fromLatin1(code->id),{},true);
    const auto lan=PackLan::decode(raw);
    if(!lan || !PackLan::available()) return false;
    return beginPackReceive(raw,QString::fromLatin1(lan->digest.toHex().left(32)),{},true);
}

bool WitherTime::beginPackReceive(const QString &raw,const QString &attachment,QUuid peer,bool byCode) {
    const auto code=RelayCode::parse(raw);
    const auto root=shareLibrary_->friendPackRoot();
    const auto lan=byCode && !code ? PackLan::decode(raw) : std::nullopt;
    if((!lan && (!code || code->screenshot)) || root.isEmpty()) {
        relayNotice_=root.isEmpty()?tr("Библиотека недоступна или занята. Попробуй ещё раз."):
            tr("Код сборки истёк или архив больше недоступен.");
        emit relayChanged();
        return false;
    }
    if(!lan && (!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15))) {
        if(!task_) poll_.start(0);
        relayNotice_=tr("Обновляем сеанс Wither. Попробуй скачать ещё раз.");
        emit relayChanged();
        return false;
    }
    const auto token=lan ? QByteArray{} : session_->token;
    auto task=relayTask_=std::make_shared<ContentTransfer>();
    packCodeTask_=byCode;
    relayNotice_=tr("Скачиваю и проверяю сборку…");
    using Output=std::pair<PackShareImport::Prepared,QUrl>;
    auto *watcher=new QFutureWatcher<Output>(this);
    connect(watcher,&QFutureWatcher<Output>::finished,this,
        [this,watcher,task,owner=owner_,gen=generation_,peer,attachment,raw,root,byCode] {
        auto [pack,origin]=watcher->result();
        watcher->deleteLater();
        if(relayTask_!=task) return;
        relayTask_.reset();
        packCodeTask_=false;
        const bool current=byCode ? packCodeOpen_ && friendsOpen_ && trackingAllowed() && chatPeer_.isNull() :
            chatPeer_==peer && chatLoaded_ && canReadChat(peer) && chatAttachments_.value(attachment)==raw;
        if(owner_!=owner || generation_!=gen || !current) relayNotice_.clear();
        else if(task->cancelled()) relayNotice_=tr("Загрузка отменена. Сборка не добавлена.");
        else if(!pack.error.isEmpty()) relayNotice_=pack.error;
        else {
            receivedPack_=std::make_shared<ReceivedPack>(ReceivedPack{
                owner,peer,gen,byCode,attachment,raw,root,std::move(origin),std::move(pack)});
            relayNotice_=tr("Целостность архива подтверждена. Проверь параметры и добавь сборку.");
        }
        emit relayChanged();
    });
    watcher->setFuture(QtConcurrent::run([api=api_,token,relay=code,lan,root,task]() -> Output {
        if(lan) return {PackLan::prepare(*lan,root,*task),{}};
        const auto &code=*relay;
        const auto config=api.read(WitherHttp::Read::TransferConfig,token,*task);
        if(task->cancelled()) return {{QStringLiteral("Скачивание отменено.")},{}};
        if(!config.ok) return {{QStringLiteral("Сервис обмена сборками недоступен.")},{}};
        const QUrl origin(config.body["origin"].toString(),QUrl::StrictMode);
        if(origin.isEmpty()) return {{QStringLiteral("Сервис обмена не вернул адрес.")},{}};
        return {RelayReceive::preparePack(code,root,[&](int index,qint64 size,QByteArray &out,ContentTransfer &transfer) {
            return api.relayChunk(origin,code.bearer,code.id,index,size,out,transfer);
        },*task),origin};
    }));
    emit relayChanged();
    return true;
}

bool WitherTime::importChatPack(const QString &peerId,const QString &attachment,const QString &name,int memory) {
    if(!receivedPack_ || receivedPack_->byCode || !shareLibrary_ || relayTask_ || !chatLoaded_) return false;
    const auto review=receivedPack_;
    if(review->owner!=owner_ || review->generation!=generation_ || review->peer!=chatPeer_ ||
       chatPeer_.toString(QUuid::WithoutBraces)!=peerId || review->attachment!=attachment ||
       chatAttachments_.value(attachment)!=review->raw || !canReadChat(chatPeer_)) return false;
    return commitReceivedPack(name,memory);
}

bool WitherTime::importPackCode(const QString &attachment,const QString &name,int memory) {
    const auto review=receivedPack_;
    if(!review || !review->byCode || !shareLibrary_ || relayTask_ || !packCodeOpen_ || !friendsOpen_ ||
       !trackingAllowed() || !chatPeer_.isNull() || review->owner!=owner_ || review->generation!=generation_ ||
       review->attachment!=attachment || (!RelayCode::parse(review->raw) && !PackLan::decode(review->raw))) return false;
    return commitReceivedPack(name,memory);
}

bool WitherTime::commitReceivedPack(const QString &name,int memory) {
    const auto review=receivedPack_;
    const auto id=shareLibrary_->commitFriendPack(review->root,review->prepared,name,memory);
    if(id.isEmpty()) {
        relayNotice_=shareLibrary_->jobNotice();
        emit relayChanged();
        return false;
    }
    receivedPack_.reset();
    const auto code=RelayCode::parse(review->raw);
    relayNotice_=tr("Сборка добавлена. Minecraft и загрузчик ещё не установлены.");
    emit relayChanged();
    emit friendPackImported(id);
    // The local commit is final before acknowledging. Do not retry completion against a
    // different route; expiry remains the cleanup path if this exact acknowledgement fails.
    if(!code) return true;
    const auto task=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<bool>(this);
    connect(watcher,&QFutureWatcher<bool>::finished,this,[this,watcher,review] {
        const bool removed=watcher->result();
        watcher->deleteLater();
        if(removed && owner_==review->owner && generation_==review->generation &&
           (review->byCode ? packCodeOpen_ && friendsOpen_ : chatPeer_==review->peer) &&
           !relayTask_ && !receivedPack_) {
            relayNotice_=tr("Сборка добавлена. Архив удалён с сервера.");
            emit relayChanged();
        }
    });
    watcher->setFuture(QtConcurrent::run([api=api_,origin=review->origin,code=*code,task] {
        return api.relayComplete(origin,code.bearer,code.id,*task);
    }));
    return true;
}

void WitherTime::cancelChatAttachment() {
    if(relayTask_ && relayTask_->cancel()) {
        relayNotice_=tr("Отменяю скачивание…");
        emit relayChanged();
    }
}

bool WitherTime::saveChatAttachment(const QString &peerId,const QString &attachment,const QUrl &destination) {
    if(!relayAvailable() || relayTask_ || !chatLoaded_ || chatPeer_.toString(QUuid::WithoutBraces)!=peerId || !canReadChat(chatPeer_)) return false;
    const auto code=RelayCode::parse(chatAttachments_.value(attachment));
    if(!code || code->screenshot) {
        relayNotice_=tr("Код сборки истёк или архив больше недоступен.");
        emit relayChanged();
        return false;
    }
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        if(!task_) poll_.start(0);
        relayNotice_=tr("Обновляем сеанс Wither. Попробуй скачать ещё раз.");
        emit relayChanged();
        return false;
    }
    const auto token=session_->token;
    auto task=relayTask_=std::make_shared<ContentTransfer>();
    relayNotice_=tr("Скачиваю и проверяю архив…");
    auto *watcher=new QFutureWatcher<QString>(this);
    connect(watcher,&QFutureWatcher<QString>::finished,this,[this,watcher,task,owner=owner_,peer=chatPeer_]{
        const auto error=watcher->result();
        watcher->deleteLater();
        if(relayTask_!=task) return;
        relayTask_.reset();
        if(owner_!=owner || chatPeer_!=peer || !chatLoaded_ || !canReadChat(peer)) relayNotice_.clear();
        else relayNotice_=error.isEmpty()?tr("ZIP сохранён. Его можно открыть через «Библиотека → Добавить сборку → Импорт»."):error;
        emit relayChanged();
    });
    watcher->setFuture(QtConcurrent::run([api=api_,token,code=*code,destination,task]{
        const auto config=api.read(WitherHttp::Read::TransferConfig,token,*task);
        if(task->cancelled()) return QStringLiteral("Скачивание отменено. Файл не сохранён.");
        if(!config.ok) return QStringLiteral("Сервис обмена сборками недоступен.");
        const QUrl origin(config.body["origin"].toString(),QUrl::StrictMode);
        if(origin.isEmpty()) return QStringLiteral("Сервис обмена не вернул адрес.");
        return RelayReceive::save(code,destination,[&](int index,qint64 size,QByteArray &out,ContentTransfer &transfer){
            return api.relayChunk(origin,code.bearer,code.id,index,size,out,transfer);
        },*task);
    }));
    emit relayChanged();
    return true;
}

QVariantMap WitherTime::relayPicture() const {
    if(relayPictureId_.isEmpty() || relayPicture_.source.isEmpty()) return {};
    return {{"id",relayPictureId_},{"peer",chatPeer_.toString(QUuid::WithoutBraces)},
            {"name",relayPictureName_},{"source",relayPicture_.source},{"format",relayPicture_.format}};
}

void WitherTime::forgetChatPicture() {
    if(relayPictureJob_) relayPictureJob_->cancel();
    relayPictureJob_.reset();
    relayPicture_={};
    relayPictureId_.clear(); relayPictureName_.clear();
}

void WitherTime::closeChatPicture() {
    if(relayPictureId_.isEmpty()) return;
    forgetChatPicture();
    emit relayChanged();
}

bool WitherTime::openChatPicture(const QString &peerId,const QString &attachment) {
    if(!relayAvailable() || relayTask_ || !chatLoaded_ || chatPeer_.toString(QUuid::WithoutBraces)!=peerId || !canReadChat(chatPeer_)) return false;
    const auto raw=chatAttachments_.value(attachment);
    const auto code=RelayCode::parse(raw);
    if(!code || !code->screenshot || code->bytes>RelayCode::screenshotLimit) {
        relayNotice_=tr("Скриншот больше недоступен.");
        emit relayChanged(); return false;
    }
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        if(!task_) poll_.start(0);
        relayNotice_=tr("Обновляем сеанс Wither. Открой скриншот ещё раз.");
        emit relayChanged(); return false;
    }
    forgetChatPicture();
    const auto token=session_->token;
    auto task=relayTask_=std::make_shared<ContentTransfer>();
    relayNotice_=tr("Скачиваю и проверяю скриншот…");
    auto *watcher=new QFutureWatcher<RelayReceive::Picture>(this);
    connect(watcher,&QFutureWatcher<RelayReceive::Picture>::finished,this,
        [this,watcher,task,owner=owner_,gen=generation_,peer=chatPeer_,attachment,raw,name=code->preview.value("name").toString()] {
        auto image=watcher->result();
        watcher->deleteLater();
        if(relayTask_!=task) return;
        relayTask_.reset();
        if(owner_!=owner || generation_!=gen || chatPeer_!=peer || !chatLoaded_ || !canReadChat(peer) ||
           chatAttachments_.value(attachment)!=raw) relayNotice_.clear();
        else if(task->cancelled()) relayNotice_=tr("Скачивание остановлено.");
        else if(!image.error.isEmpty()) relayNotice_=image.error;
        else {
            relayPicture_=std::move(image); relayPictureId_=attachment; relayPictureName_=name;
            relayNotice_.clear();
        }
        emit relayChanged();
    });
    watcher->setFuture(QtConcurrent::run([api=api_,token,code=*code,task]{
        const auto config=api.read(WitherHttp::Read::TransferConfig,token,*task);
        if(!config.ok || task->cancelled())
            return RelayReceive::Picture{{},{},{},QStringLiteral("Сервис обмена недоступен.")};
        const QUrl origin(config.body["origin"].toString(),QUrl::StrictMode);
        return RelayReceive::picture(code,[&](int index,qint64 size,QByteArray &out,ContentTransfer &transfer){
            return api.relayChunk(origin,code.bearer,code.id,index,size,out,transfer);
        },*task);
    }));
    emit relayChanged();
    return true;
}

bool WitherTime::saveChatPicture(const QString &peerId,const QString &attachment,const QUrl &destination) {
    if(!canReadChat(chatPeer_) || !chatLoaded_ || relayTask_ || relayPictureJob_ || relayPictureId_.isEmpty() ||
       relayPictureId_!=attachment || chatPeer_.toString(QUuid::WithoutBraces)!=peerId || relayPicture_.original.isEmpty()) return false;
    auto task=relayPictureJob_=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<QString>(this);
    connect(watcher,&QFutureWatcher<QString>::finished,this,[this,watcher,task] {
        const auto error=watcher->result();
        watcher->deleteLater();
        if(relayPictureJob_!=task) return;
        relayPictureJob_.reset();
        relayNotice_=error.isEmpty()?tr("Оригинал сохранён."):error;
        emit relayChanged();
    });
    watcher->setFuture(QtConcurrent::run([picture=relayPicture_,destination,task] {
        return RelayReceive::savePicture(picture,destination,*task);
    }));
    emit relayChanged();
    return true;
}

void WitherTime::clearChat() {
    receivedPack_.reset();
    if(relayTask_) relayTask_->cancel();
    forgetChatPicture();
    chatAttachments_.clear();
    relayNotice_.clear();
    emit relayChanged();
    chatViewing_=false;
    stopReceipt();
    if(chatTask_) chatTask_->cancel();
    chatTask_.reset();
    if(chatSendTask_) chatSendTask_->cancel();
    chatSendTask_.reset();
    const bool hadPeer=!chatPeer_.isNull();
    chatPeer_=QUuid{};
    chatLivePending_=false;
    if(hadPeer) restartUnread(true);
    const bool hadLines=!chatLines_.isEmpty();
    chatLines_.clear();
    chatCache_.clear();
    chatNotice_.clear();
    chatFirst_=chatLast_=chatIncoming_=0;
    chatAfterSession_.reset();
    chatOlder_=chatLoaded_=chatLoadingOlder_=chatHistoryExtended_=false;
    if(hadLines) emit chatLinesChanged();
    emit chatChanged();
}

bool WitherTime::canReadChat(const QUuid &peer) const {
    if(peer.isNull() || !friendsOpen_ || !trackingAllowed()) return false;
    const auto id=peer.toString(QUuid::WithoutBraces);
    for(const auto &row:friendsRoster_.value("friends").toList())
        if(row.toMap().value("id").toString()==id) return true;
    return false;
}

void WitherTime::openChat(const QString &peer) {
    const QUuid next(peer);
    if(next==chatPeer_) return;
    clearChat();
    if(!canReadChat(next)) return;
    chatPeer_=next;
    restartUnread(true);
    loadChat(false);
}

void WitherTime::loadChat(bool earlier) {
    if(!canReadChat(chatPeer_) || chatSending() || (earlier ? chatLoadingOlder_ || !chatOlder_ || !chatFirst_ : chatBusy())) return;
    if(earlier && chatTask_) {
        chatTask_->cancel();
        chatTask_.reset();
    }
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        chatAfterSession_=earlier;
        chatNotice_=tr("Обновляем сеанс Wither…");
        if(!task_) poll_.start(0);
        emit chatChanged();
        return;
    }
    chatAfterSession_.reset();
    const auto owner=owner_,peer=chatPeer_;
    const auto token=session_->token;
    const auto before=earlier?chatFirst_:0;
    const auto task=std::make_shared<ContentTransfer>();
    chatTask_=task;
    chatLoadingOlder_=earlier;
    chatNotice_.clear();
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,owner,peer,token,before]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(chatTask_!=task || owner_!=owner || chatPeer_!=peer || !canReadChat(peer) || task->cancelled()) return;
        chatTask_.reset();
        chatLoadingOlder_=false;
        const auto previous=chatLines_;
        const auto page=result.ok ? parseChatPage(result.body,before) : std::nullopt;
        if(page) {
            const auto cutoff=before ? 0 : QDateTime::currentSecsSinceEpoch()-30*86400;
            const auto full=mergeChatLines(chatCache_,chatAttachments_,*page,cutoff);
            chatLines_=chatLineRows(chatCache_);
            if(before) chatHistoryExtended_=true;
            if(chatCache_.isEmpty()) chatHistoryExtended_=false;
            chatFirst_=chatCache_.isEmpty()?0:chatCache_.firstKey();
            chatLast_=chatCache_.isEmpty()?0:chatCache_.lastKey();
            if(!before && page->latestIncoming>0) chatIncoming_=page->latestIncoming;
            if(chatCache_.isEmpty()) chatIncoming_=0;
            if(before || !chatHistoryExtended_) chatOlder_=page->hasOlder;
            if(full) chatOlder_=false;
            chatLoaded_=true;
            chatNotice_.clear();
        } else {
            if(result.status==401 && session_ && session_->token==token) session_.reset();
            if(result.status==403 || result.status==401) {
                if(relayTask_) relayTask_->cancel();
                receivedPack_.reset();
                forgetChatPicture(); emit relayChanged();
                chatAttachments_.clear();
                chatLoaded_=chatOlder_=chatHistoryExtended_=false;
                chatLines_.clear();
                chatCache_.clear();
                chatFirst_=chatLast_=chatIncoming_=0;
                stopReceipt();
            }
            chatNotice_=result.status==403 ? tr("Переписка доступна только друзьям.") :
                tr("Не удалось загрузить переписку.");
        }
        if(previous!=chatLines_) emit chatLinesChanged();
        emit chatChanged();
        scheduleReceipt();
        drainLiveChat();
    });
    emit chatChanged();
    watcher->setFuture(QtConcurrent::run([api=api_,peer,token,before,task]{
        return api.readChat(peer,before,token,*task);
    }));
}

bool WitherTime::sendChat(const QString &draft) {
    auto text=draft; text.replace("\r\n","\n").replace('\r','\n'); text=text.trimmed();
    if(text.isEmpty() || text.size()>500 || !chatCanSend()) return false;
    if(chatTask_) {
        chatTask_->cancel(); // Explicit send supersedes a routine recent-history load.
        chatTask_.reset();
    }
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        chatNotice_=tr("Обновляем сеанс Wither. Попробуй отправить ещё раз.");
        if(!task_) poll_.start(0);
        emit chatChanged();
        return false;
    }
    const auto owner=owner_,peer=chatPeer_;
    const auto token=session_->token;
    if(pendingSendOwner_!=owner) {
        pendingSends_.clear();
        pendingSendOwner_=owner;
    }
    const auto signature=QCryptographicHash::hash(peer.toRfc4122()+text.toUtf8(),QCryptographicHash::Sha256);
    if(!pendingSends_.contains(signature) && pendingSends_.size()>=128) {
        chatNotice_=tr("Слишком много неподтверждённых отправок. Дай серверу ответить и повтори неподтверждённое сообщение.");
        emit chatChanged();
        return false;
    }
    auto &key=pendingSends_[signature];
    if(key.isNull()) key=QUuid::createUuid();
    const auto nonce=key;
    const auto task=std::make_shared<ContentTransfer>();
    chatSendTask_=task;
    chatNotice_.clear();
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,owner,peer,token,signature,nonce,text]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(chatSendTask_!=task || owner_!=owner || peer!=chatPeer_ || !canReadChat(peer) || task->cancelled()) return;
        chatSendTask_.reset();
        const auto message=result.body["message"].toObject();
        const auto page=result.ok ? parseChatPage({{"messages",QJsonArray{message}},{"has_older",false}},0) : std::nullopt;
        if(page && message["mine"].toBool() && message["text"].toString()==text &&
           !page->lines.first().toMap().value("sharedPack").toBool()) {
            if(pendingSends_.value(signature)==nonce) pendingSends_.remove(signature);
            if(page->last>chatLast_) {
                if(!chatFirst_) chatFirst_=page->first;
                chatLast_=page->last;
                if(mergeChatLines(chatCache_,chatAttachments_,*page,0)) chatOlder_=false;
                chatLines_=chatLineRows(chatCache_);
                if(!chatCache_.isEmpty()) chatFirst_=chatCache_.firstKey();
                emit chatLinesChanged();
            }
            emit chatSent(peer.toString(QUuid::WithoutBraces),text);
        } else {
            if(result.status==401 && session_ && session_->token==token) {
                session_.reset();
                if(!task_) poll_.start(0);
            }
            chatNotice_=result.status==403 ? tr("Переписка доступна только друзьям.") :
                result.status==429 ? tr("Слишком много сообщений. Попробуй чуть позже.") :
                tr("Отправка не подтверждена. Текст сохранён; можно повторить.");
        }
        emit chatChanged();
        drainLiveChat();
    });
    emit chatChanged();
    watcher->setFuture(QtConcurrent::run([api=api_,peer,nonce,token,text,task]{
        return api.sendChat(peer,nonce,text,token,*task);
    }));
    return true;
}

void WitherTime::stopReceipt() {
    receiptTimer_.stop();
    if(receiptTask_) receiptTask_->cancel();
    receiptTask_.reset();
}

void WitherTime::setChatViewing(const QString &peer,bool viewing) {
    if(QUuid(peer)!=chatPeer_ || chatPeer_.isNull()) return;
    if(chatViewing_==viewing) return;
    chatViewing_=viewing;
    if(viewing) scheduleReceipt();
    else stopReceipt();
}

void WitherTime::scheduleReceipt(int delay) {
    if(chatViewing_ && chatLoaded_ && canReadChat(chatPeer_) && !receiptTask_ &&
       chatIncoming_>confirmedReceipts_.value(chatPeer_)) receiptTimer_.start(delay);
}

void WitherTime::markViewed() {
    if(!chatViewing_ || !chatLoaded_ || !canReadChat(chatPeer_) || receiptTask_ ||
       chatIncoming_<=confirmedReceipts_.value(chatPeer_)) return;
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        if(!task_) poll_.start(0);
        return;
    }
    const auto owner=owner_,peer=chatPeer_;
    const auto through=chatIncoming_;
    const auto token=session_->token;
    const auto task=std::make_shared<ContentTransfer>();
    receiptTask_=task;
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,owner,peer,through]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(receiptTask_!=task || owner_!=owner || peer!=chatPeer_ || !chatViewing_ ||
           !canReadChat(peer) || task->cancelled()) return;
        receiptTask_.reset();
        if(result.ok) {
            confirmedReceipts_[peer]=qMax(through,confirmedReceipts_.value(peer));
            restartUnread(false);
            scheduleReceipt();
        } else if(result.status==0 || result.status==408 || result.status==429 || result.status>=500) {
            scheduleReceipt(30000);
        }
    });
    watcher->setFuture(QtConcurrent::run([api=api_,peer,through,token,task]{
        return api.markChatRead(peer,through,token,*task);
    }));
}

void WitherTime::rememberPortrait(const QString &key,const QString &portrait) {
    if(portraitCache_.size()>=64 && !portraitCache_.contains(key)) {
        const auto weakest=std::min_element(portraitCache_.cbegin(),portraitCache_.cend(),
            [](const auto &a,const auto &b){return a.first<b.first;});
        if(weakest!=portraitCache_.cend()) portraitCache_.remove(weakest.key());
    }
    portraitCache_.insert(key,{QDateTime::currentMSecsSinceEpoch()+(portrait.isEmpty()?120000:3600000),portrait});
}

void WitherTime::clearNicknameMini() {
    if(nicknameMiniTask_) nicknameMiniTask_->cancel();
    if(nicknameMiniPortraitTask_) nicknameMiniPortraitTask_->cancel();
    nicknameMiniTask_.reset(); nicknameMiniPortraitTask_.reset();
    if(nicknameMini_.isEmpty()) return;
    nicknameMini_.clear();
    emit nicknameMiniChanged();
}

void WitherTime::loadNicknameMini(const QString &query,const QUuid &peer,const QByteArray &token) {
    if(!publicExtras_ || !nicknameOpen_ || !friendsOpen_ || !trackingAllowed() || query!=nicknameInput_) return;
    auto task=nicknameMiniTask_=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,query,peer,owner=owner_]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(nicknameMiniTask_!=task || !nicknameOpen_ || !friendsOpen_ || !trackingAllowed() ||
           owner_!=owner || nicknameInput_!=query || task->cancelled()) return;
        nicknameMiniTask_.reset();
        if(!peer.isNull() && QUuid(nicknameResult_.value("id").toString())!=peer) return;
        if(!result.ok) return; // Do not infer visibility or show data after 403/404/failure.
        const auto data=parseFriendPublicProfile(result.body,query,peer);
        if(!data) return;
        nicknameMini_={{"nick",data->value("nick")},{"level",data->value("level")},{"total",data->value("total")},
                       {"last",data->value("last")},{"cosmetics",data->value("cosmetics")},{"publicOnly",peer.isNull()}};
        loadNicknameMiniPortrait(query,data->value("nick").toString());
        emit nicknameMiniChanged();
    });
    watcher->setFuture(QtConcurrent::run([api=api_,peer,query,token,task]{
        return peer.isNull()?api.findPublicProfile(query,token,*task):api.viewPublicFriend(peer,token,*task);
    }));
}

void WitherTime::loadNicknameMiniPortrait(const QString &query,const QString &name) {
    if(!validFriendNickname(name)) return;
    const auto key=name.toLower();
    const auto saved=portraitCache_.value(key);
    if(saved.first>QDateTime::currentMSecsSinceEpoch()) {nicknameMini_["portrait"]=saved.second;return;}
    auto task=nicknameMiniPortraitTask_=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<QString>(this);
    connect(watcher,&QFutureWatcher<QString>::finished,this,[this,watcher,task,query,key,owner=owner_]{
        const auto portrait=watcher->result();
        watcher->deleteLater();
        if(nicknameMiniPortraitTask_!=task || !nicknameOpen_ || !friendsOpen_ || !trackingAllowed() ||
           owner_!=owner || nicknameInput_!=query || task->cancelled()) return;
        nicknameMiniPortraitTask_.reset();
        if(nicknameMini_.value("nick").toString().compare(key,Qt::CaseInsensitive)!=0) return;
        rememberPortrait(key,portrait);
        nicknameMini_["portrait"]=portrait;
        emit nicknameMiniChanged();
    });
    watcher->setFuture(QtConcurrent::run([name,task,source=portraitSource_]{
        return PlayerHead::lookup(name,*task,source);
    }));
}

void WitherTime::clearNickname() {
    clearNicknameMini();
    if(nicknameTask_) nicknameTask_->cancel();
    nicknameTask_.reset();
    nicknameSending_=false;
    nicknameResult_.clear();
    nicknameNotice_.clear();
    emit nicknameChanged();
}

void WitherTime::watchNicknameLookup(bool open) {
    if(open==nicknameOpen_) return;
    if(open && (!friendsOpen_ || !trackingAllowed())) return;
    nicknameOpen_=open;
    nicknameInput_.clear();
    clearNickname();
}

void WitherTime::editNickname(const QString &input) {
    const auto text=input.trimmed();
    if(!nicknameOpen_ || nicknameSending() || text==nicknameInput_) return;
    nicknameInput_=text;
    clearNickname();
}

bool WitherTime::findNickname() {
    if(!nicknameOpen_ || !friendsOpen_ || !trackingAllowed() || nicknameBusy() || !validFriendNickname(nicknameInput_)) return false;
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        nicknameNotice_=tr("Обновляем сеанс Wither. Попробуй ещё раз.");
        if(!task_) poll_.start(0);
        emit nicknameChanged();
        return false;
    }
    const auto owner=owner_;
    const auto query=nicknameInput_;
    const auto token=session_->token;
    const auto task=std::make_shared<ContentTransfer>();
    nicknameTask_=task;
    clearNicknameMini();
    nicknameResult_.clear();
    nicknameNotice_.clear();
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,owner,query,token,task]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(nicknameTask_!=task || !nicknameOpen_ || owner!=owner_ || query!=nicknameInput_ || task->cancelled()) return;
        nicknameTask_.reset();
        const auto found=result.ok ? parseFriendNickname(result.body,query) : std::nullopt;
        if(found) nicknameResult_=*found;
        else nicknameNotice_=result.status==404 ? tr("Игрок не найден. Проверь ник или попроси друга войти в Wither.") :
                            result.status==429 ? tr("Слишком много запросов. Попробуй чуть позже.") : tr("Не удалось найти игрока.");
        if(result.status==401 && session_ && session_->token==token) session_.reset();
        if(found || result.status==404)
            loadNicknameMini(query,found?QUuid(found->value("id").toString()):QUuid{},token);
        emit nicknameChanged();
    });
    emit nicknameChanged();
    watcher->setFuture(QtConcurrent::run([api=api_,query,token,task]{return api.findFriend(query,token,*task);}));
    return true;
}

bool WitherTime::sendNicknameRequest() {
    if(!nicknameOpen_ || !friendsOpen_ || !trackingAllowed() || nicknameBusy() || publicActionTask_ ||
       nicknameResult_.value("relationship")!="none") return false;
    const QUuid peer(nicknameResult_.value("id").toString());
    if(peer.isNull() || canReadChat(peer)) return false;
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        nicknameNotice_=tr("Обновляем сеанс Wither. Попробуй отправить ещё раз.");
        if(!task_) poll_.start(0);
        emit nicknameChanged();
        return false;
    }
    const auto owner=owner_;
    if(!pendingNicknameRequests_.contains(peer) && pendingNicknameRequests_.size()>=128) return false;
    auto &key=pendingNicknameRequests_[peer];
    if(key.isNull()) key=QUuid::createUuid();
    const auto nonce=key;
    const auto token=session_->token;
    const auto task=std::make_shared<ContentTransfer>();
    nicknameTask_=task;
    nicknameSending_=true;
    nicknameNotice_.clear();
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,owner,peer,nonce,token,task]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(nicknameTask_!=task || !nicknameOpen_ || owner!=owner_ || task->cancelled()) return;
        nicknameTask_.reset();
        nicknameSending_=false;
        if(result.ok && result.body["ok"].toBool()) {
            if(pendingNicknameRequests_.value(peer)==nonce) pendingNicknameRequests_.remove(peer);
            nicknameResult_.insert("relationship","pending");
            refreshRequests();
            nicknameNotice_=tr("Заявка отправлена игроку %1. Теперь он должен её принять.").arg(nicknameResult_.value("nick").toString());
        } else {
            if(result.status==401 && session_ && session_->token==token) session_.reset();
            nicknameNotice_=result.status==429 ? tr("Слишком много заявок. Попробуй позже.") :
                tr("Отправка заявки не подтверждена.");
        }
        emit nicknameChanged();
    });
    emit nicknameChanged();
    watcher->setFuture(QtConcurrent::run([api=api_,peer,nonce,token,task]{return api.requestFriend(peer,nonce,token,*task);}));
    return true;
}

void WitherTime::enableRequestPolling(bool background) {
    requestsEnabled_=true;
    requestsBackground_=background;
    if(background && trackingAllowed()) requestsPoll_.start(0);
}

void WitherTime::clearRequests() {
    requestsPoll_.stop();
    if(requestsTask_) requestsTask_->cancel();
    requestsTask_.reset();
    friendRequests_.clear();
    requestsNotice_.clear();
    emit requestsChanged();
}

void WitherTime::watchRequests(bool open) {
    if(requestsView_==open) return;
    requestsView_=open;
    if(open) refreshRequests();
}

void WitherTime::refreshRequests() {
    if(!requestsEnabled_ || (!friendsOpen_ && !requestsBackground_) || !trackingAllowed() || requestsTask_) return;
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        if(!task_) poll_.start(0);
        requestsPoll_.start(2500);
        return;
    }
    requestsPoll_.stop();
    const auto token=session_->token;
    const auto owner=owner_;
    const auto task=std::make_shared<ContentTransfer>();
    requestsTask_=task;
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,owner,token]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(requestsTask_!=task || (!friendsOpen_ && !requestsBackground_) || !trackingAllowed() ||
           owner_!=owner || task->cancelled()) return;
        requestsTask_.reset();
        const auto parsed=result.ok ? parseFriendRequests(result.body) : std::nullopt;
        if(parsed) {
            friendRequests_=*parsed;
            if(requestsNotice_==tr("Не удалось обновить список заявок.")) requestsNotice_.clear();
        } else {
            friendRequests_.clear();
            requestsNotice_=tr("Не удалось обновить список заявок.");
        }
        if(result.status==401 && session_ && session_->token==token) session_.reset();
        emit requestsChanged();
        requestsPoll_.start(parsed?(requestsBackground_?15000:30000):result.status==404?120000:60000);
    });
    emit requestsChanged();
    watcher->setFuture(QtConcurrent::run([api=api_,token,task]{return api.listFriendRequests(token,*task);}));
}

bool WitherTime::replyRequest(const QString &id,bool accept) {
    if(!requestsView_ || !requestsEnabled_ || !friendsOpen_ || !trackingAllowed() || requestsTask_) return false;
    const QUuid request(id);
    if(request.isNull()) return false;
    const auto incoming=friendRequests_.value("incoming").toList();
    const bool present=std::any_of(incoming.begin(),incoming.end(),[&](const QVariant &row){
        return row.toMap().value("id").toString()==request.toString(QUuid::WithoutBraces);
    });
    if(!present) return false;
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        requestsNotice_=tr("Обновляем сеанс Wither. Попробуй ещё раз.");
        if(!task_) poll_.start(0);
        emit requestsChanged();
        return false;
    }
    requestsPoll_.stop();
    const auto owner=owner_;
    const auto token=session_->token;
    const auto task=std::make_shared<ContentTransfer>();
    requestsTask_=task;
    requestsNotice_.clear();
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,owner,token,accept]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(requestsTask_!=task || owner_!=owner || (!friendsOpen_ && !requestsBackground_) ||
           !trackingAllowed() || task->cancelled()) return;
        requestsTask_.reset();
        if(result.status==401 && session_ && session_->token==token) session_.reset();
        const bool acknowledged=result.ok && result.body["ok"].toBool();
        requestsNotice_=acknowledged ? (accept ? tr("Заявка принята.") : tr("Заявка отклонена.")) :
                                      tr("Ответ не подтверждён. Проверяем список заявок.");
        refreshRequests(); // Do not infer the result from a dropped connection.
        if(accept) refreshFriends(); // The refreshed roster confirms membership.
        emit requestsChanged();
    });
    emit requestsChanged();
    watcher->setFuture(QtConcurrent::run([api=api_,request,token,accept,task]{return api.replyFriendRequest(request,accept,token,*task);}));
    return true;
}

void WitherTime::clearGameInviteSend() {
    if(gameInviteSendTask_) gameInviteSendTask_->cancel();
    gameInviteSendTask_.reset();
    gameInviteSendNotice_.clear();
    emit gameInviteSendChanged();
}

bool WitherTime::sendGameInvitation(const QString &friendId,const QString &packId) {
    const QUuid peer(friendId);
    if(!gameInvitesEnabled_ || !inviteLibrary_ || gameInviteSendTask_ || gameInvitesTask_ ||
       peer.toString(QUuid::WithoutBraces)!=friendId || rosterNickname(peer).isEmpty()) return false;
    const auto pack=inviteLibrary_->gameInvitationPack(packId);
    if(pack.isEmpty()) {
        gameInviteSendNotice_=tr("Выбери доступную сборку из своей библиотеки.");
        emit gameInviteSendChanged();
        return false;
    }
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        gameInviteSendNotice_=tr("Обновляем сеанс Wither. Попробуй ещё раз.");
        if(!task_) poll_.start(0);
        emit gameInviteSendChanged();
        return false;
    }
    const auto fingerprint=QCryptographicHash::hash(friendId.toLatin1()+packId.toLatin1()+
        QJsonDocument(pack).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256);
    if(!gameInviteNonces_.contains(fingerprint) && gameInviteNonces_.size()>=32) {
        gameInviteSendNotice_=tr("Слишком много неподтверждённых приглашений.");
        emit gameInviteSendChanged();
        return false;
    }
    auto &known=gameInviteNonces_[fingerprint];
    if(known.isNull()) known=QUuid::createUuid();
    const auto nonce=known;
    const auto token=session_->token;
    const auto task=gameInviteSendTask_=std::make_shared<ContentTransfer>();
    gameInviteSendNotice_=tr("Отправляем приглашение…");
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,owner=owner_,friendId,peer,packId,token,fingerprint]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(gameInviteSendTask_!=task || !friendsOpen_ || !trackingAllowed() || owner_!=owner || task->cancelled()) return;
        gameInviteSendTask_.reset();
        if(result.status==401 && session_ && session_->token==token) session_.reset();
        if(result.ok && result.body["ok"].toBool()) {
            gameInviteNonces_.remove(fingerprint);
            gameInviteSendNotice_=tr("Приглашение отправлено: %1.").arg(rosterNickname(peer));
            emit gameInviteSent(friendId,packId);
        } else gameInviteSendNotice_=result.status==429?
            tr("Слишком много приглашений. Подожди перед повторной отправкой."):
            tr("Отправка не подтверждена. Попробуй ещё раз.");
        emit gameInviteSendChanged();
    });
    watcher->setFuture(QtConcurrent::run([api=api_,nonce,peer,pack,token,task]{
        return api.sendGameInvite(nonce,peer,pack,token,*task);
    }));
    emit gameInviteSendChanged();
    return true;
}

void WitherTime::enableGameInvitations(Library &library,bool pinned) {
    gameInvitesEnabled_=true;
    pinnedInviteEnabled_=pinned;
    inviteLibrary_=&library;
    connect(&library,&Library::sharedImportFinished,this,[this](const QString &pack,const QString &reason){
        const auto id=std::exchange(pinnedInvite_,QString{});
        if(id.isEmpty()) return;
        if(!friendsOpen_ || !trackingAllowed()) return;
        QVariantMap invite;
        for(const auto &item:gameInvites_) {
            if(item.toMap().value("id")==id) {invite=item.toMap();break;}
        }
        if(!pack.isEmpty() && inviteLibrary_->exactInvitationPack(invite)==pack &&
           invite.value("expires").toLongLong()>QDateTime::currentSecsSinceEpoch() && finishGameInvitation(QUuid(id),true,pack)) return;
        gameInvitesNotice_=pack.isEmpty() ? reason :
             tr("Сборка установлена, но приглашение пока не подтверждено. Обнови список.");
        refreshGameInvitations();
        emit gameInvitationsChanged();
    });
}

bool WitherTime::cancelPinnedInvitation() {
    return installingGameInvite() && inviteLibrary_ && inviteLibrary_->cancelSharedImport();
}

void WitherTime::watchGameInvitations(bool open) {
    if(gameInvitesOpen_==open) return;
    gameInvitesOpen_=open;
    if(open && !gameInvitesLoaded_) refreshGameInvitations();
}

void WitherTime::clearGameInvitations() {
    gameInvitesPoll_.stop();
    if(gameInvitesTask_) gameInvitesTask_->cancel();
    gameInvitesTask_.reset();
    if(installingGameInvite()) cancelPinnedInvitation();
    pinnedInvite_.clear();
    gameInvites_.clear();
    gameInvitesNotice_.clear();
    gameInvitesLoaded_=gameInvitesWaiting_=false;
    emit gameInvitationsChanged();
}

void WitherTime::refreshGameInvitations() {
    if(!gameInvitesEnabled_ || !friendsOpen_ || !trackingAllowed() || gameInvitationsBusy()) return;
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        gameInvitesWaiting_=true;
        if(!task_) poll_.start(0);
        return;
    }
    gameInvitesWaiting_=false;
    gameInvitesPoll_.stop();
    const auto task=gameInvitesTask_=std::make_shared<ContentTransfer>();
    const auto token=session_->token;
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,owner=owner_,token]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(gameInvitesTask_!=task || !friendsOpen_ || !trackingAllowed() || owner_!=owner || task->cancelled()) return;
        gameInvitesTask_.reset();
        if(result.status==401 && session_ && session_->token==token) session_.reset();
        const auto rows=result.ok ? parseGameInvites(result.body,QDateTime::currentSecsSinceEpoch()) : std::nullopt;
        gameInvitesLoaded_=rows.has_value();
        gameInvites_=rows.value_or(QVariantList{});
        if(!rows) gameInvitesNotice_=tr("Не удалось обновить игровые приглашения.");
        else if(gameInvitesNotice_==tr("Не удалось обновить игровые приглашения.")) gameInvitesNotice_.clear();
        gameInvitesPoll_.start(rows?30000:60000);
        emit gameInvitationsChanged();
    });
    watcher->setFuture(QtConcurrent::run([api=api_,token,task]{return api.listGameInvites(token,*task);}));
    emit gameInvitationsChanged();
}

bool WitherTime::replyToGameInvitation(const QString &id,bool accept) {
    const QUuid key(id);
    if(!gameInvitesEnabled_ || !gameInvitesOpen_ || !friendsOpen_ || !trackingAllowed() ||
       !gameInvitesLoaded_ || gameInvitationsBusy() || key.isNull() || key.toString(QUuid::WithoutBraces)!=id) return false;
    for(const auto &item:gameInvites_) {
        const auto row=item.toMap();
        if(row.value("id")!=id || row.value("expires").toLongLong()<=QDateTime::currentSecsSinceEpoch()) continue;
        if(!accept || !row.value("pinned").toBool()) return finishGameInvitation(key,accept);
        if(!pinnedInviteEnabled_ || !inviteLibrary_ || inviteLibrary_->sharedImportBusy()) return false;
        const auto existing=inviteLibrary_->exactInvitationPack(row);
        if(!existing.isEmpty()) return finishGameInvitation(key,true,existing);
        pinnedInvite_=id;
        gameInvitesPoll_.stop();
        if(!inviteLibrary_->importPinnedInvite(row)) {
            pinnedInvite_.clear();
            gameInvitesNotice_=tr("Не удалось начать установку точного выпуска.");
            refreshGameInvitations();
            emit gameInvitationsChanged();
            return false;
        }
        gameInvitesNotice_=tr("Проверяем и устанавливаем точный выпуск Modrinth…");
        emit gameInvitationsChanged();
        return true;
    }
    return false;
}

bool WitherTime::finishGameInvitation(const QUuid &key,bool accept,const QString &openPack) {
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        gameInvitesNotice_=tr("Обновляем сеанс Wither. Попробуй ещё раз.");
        refreshGameInvitations();
        emit gameInvitationsChanged();
        return false;
    }
    const auto task=gameInvitesTask_=std::make_shared<ContentTransfer>();
    const auto token=session_->token;
    gameInvitesPoll_.stop();
    gameInvitesNotice_.clear();
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,owner=owner_,token,accept,openPack]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(gameInvitesTask_!=task || !friendsOpen_ || !trackingAllowed() || owner_!=owner || task->cancelled()) return;
        gameInvitesTask_.reset();
        gameInvites_.clear();
        gameInvitesLoaded_=false;
        if(result.status==401 && session_ && session_->token==token) session_.reset();
        const bool acknowledged=result.ok && result.body["ok"].toBool();
        gameInvitesNotice_=acknowledged ?
            (accept?tr("Приглашение принято. Для игры вместе нужен доступ к миру или серверу друга."):tr("Приглашение отклонено.")):
            (result.status==409 || result.status==404 ? tr("Это приглашение уже закрыто или истекло.") :
             tr("Ответ не подтверждён. Проверяем список приглашений."));
        refreshGameInvitations();
        emit gameInvitationsChanged();
        if(acknowledged && !openPack.isEmpty()) emit gameInviteOpenPack(openPack);
    });
    watcher->setFuture(QtConcurrent::run([api=api_,key,accept,token,task]{return api.replyGameInvite(key,accept,token,*task);}));
    emit gameInvitationsChanged();
    return true;
}

void WitherTime::enableUnreadPolling() {
    unreadEnabled_=true;
    if(trackingAllowed()) unreadPoll_.start(0);
}

void WitherTime::clearUnread() {
    unreadPoll_.stop();
    if(unreadTask_) unreadTask_->cancel();
    unreadTask_.reset();
    unreadCursor_.clear();
    unreadObservedCursor_.clear();
    unreadFailures_=0;
    const bool changed=unreadTotal_ || !unreadByPeer_.isEmpty() || !unreadConversations_.isEmpty() || unreadStatus_;
    unreadTotal_=0;
    unreadByPeer_.clear();
    unreadConversations_.clear();
    unreadStatus_=0;
    if(changed) emit unreadChanged();
}

void WitherTime::restartUnread(bool scopeChanged) {
    if(!unreadEnabled_ || !trackingAllowed()) return;
    if(unreadTask_) unreadTask_->cancel();
    unreadTask_.reset();
    unreadCursor_.clear();
    if(scopeChanged) unreadObservedCursor_.clear();
    unreadPoll_.start(0);
}

void WitherTime::drainLiveChat() {
    if(!chatLivePending_ || chatBusy() || !canReadChat(chatPeer_)) return;
    chatLivePending_=false;
    emit chatLiveRefreshing();
    loadChat(false);
}

void WitherTime::fetchUnread() {
    if(!unreadEnabled_ || !trackingAllowed() || unreadTask_) return;
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        if(!task_) poll_.start(0);
        unreadPoll_.start(4000);
        return;
    }
    const auto token=session_->token;
    const auto owner=owner_;
    const auto cursor=unreadCursor_;
    const auto peer=canReadChat(chatPeer_)?chatPeer_:QUuid{};
    QElapsedTimer elapsed;
    elapsed.start();
    const auto task=std::make_shared<ContentTransfer>();
    unreadTask_=task;
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,owner,token,peer,elapsed]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(unreadTask_!=task || !trackingAllowed() || owner_!=owner || task->cancelled()) return;
        unreadTask_.reset();
        const auto parsed=result.ok ? parseUnreadCounts(result.body) : std::nullopt;
        if(parsed) {
            const bool hadSummary=unreadStatus_==1;
            const auto prior=unreadByPeer_;
            const bool rowsChanged=unreadConversations_!=parsed->conversations;
            const bool chatChangedByServer=parsed->cursor.isEmpty()?rowsChanged:parsed->cursor!=unreadObservedCursor_;
            unreadObservedCursor_=unreadCursor_=parsed->cursor;
            unreadFailures_=0;
            unreadPoll_.start(!parsed->cursor.isEmpty() && elapsed.elapsed()>=750 ? 0 : 2000);
            if(unreadTotal_!=parsed->total || unreadByPeer_!=parsed->byPeer || rowsChanged || unreadStatus_!=1) {
                unreadTotal_=parsed->total;
                unreadByPeer_=parsed->byPeer;
                unreadConversations_=parsed->conversations;
                unreadStatus_=1;
                emit unreadChanged();
            }
            if(hadSummary && rowsChanged && owner_==owner && trackingAllowed())
                publishMessageNotice(prior,parsed->conversations);
            if(chatChangedByServer && owner_==owner && peer==chatPeer_ && canReadChat(peer)) {
                chatLivePending_=true;
                drainLiveChat();
            }
        } else {
            if(result.status==401 && session_ && session_->token==token) session_.reset();
            const auto failures=qMin(unreadFailures_+1,4);
            if(result.status==401 || result.status==403 || result.status==404) clearUnread();
            unreadFailures_=failures;
            if(unreadStatus_!=2) {unreadStatus_=2;emit unreadChanged();}
            if(trackingAllowed() && owner_==owner && !unreadPoll_.isActive())
                unreadPoll_.start(result.status==404?60000:(2000<<failures));
        }
    });
    watcher->setFuture(QtConcurrent::run([api=api_,cursor,token,task,peer]{
        return api.unreadChats(cursor,token,*task,peer);
    }));
}

void WitherTime::clearVerifiedProgress() {
    if(verifiedTask_) verifiedTask_->cancel();
    verifiedTask_.reset();
    verifiedProfile_.clear();
    verifiedProgressNotice_.clear();
    emit verifiedProgressChanged();
}

void WitherTime::fetchVerifiedProgress() {
    if(!verifiedEnabled_ || !trackingAllowed() || !session_ || verifiedTask_ ||
       session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) return;
    if(verifiedProfile_.isEmpty()) verifiedProgressNotice_=tr("Загрузка достижений Wither…");
    const auto token=session_->token;
    const auto task=verifiedTask_=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<VerifiedSnapshot>(this);
    connect(watcher,&QFutureWatcher<VerifiedSnapshot>::finished,this,[this,watcher,task,token,owner=owner_,gen=generation_]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(verifiedTask_!=task || !trackingAllowed() || owner_!=owner || generation_!=gen || task->cancelled()) return;
        verifiedTask_.reset();
        const bool current=session_ && session_->token==token && session_->expires>QDateTime::currentDateTimeUtc();
        const bool unauthorized=result.profile.status==401 || result.community.status==401;
        if(!current || unauthorized || !result.profile.ok || !progress_.acceptProgress(gen,result.profile.body)) {
            verifiedProfile_.clear();
            if(current && unauthorized) session_.reset();
            verifiedProgressNotice_=tr("Уровень и достижения Wither пока недоступны.");
        } else {
            if(!result.community.ok || !progress_.acceptStats(gen,result.community.body)) progress_.acceptStats(gen,{});
            auto rank=progress_.profile();
            QVariantMap dates,rarity;
            for(const auto &item:progress_.awards()) {
                const auto row=item.toMap();
                const auto id=row.value("id").toString();
                if(row.value("earned").toBool())
                    dates[id]=QDateTime::fromSecsSinceEpoch(row.value("earnedAt").toLongLong(),QTimeZone::utc()).date().toString("dd.MM.yyyy");
                const auto n=row.value("participants").toLongLong();
                if(n>=5 && row.contains("earnedCount")) rarity[id]=qRound(1000.0*row.value("earnedCount").toLongLong()/n)/10.0;
            }
            rank.remove("playerId");rank.remove("earned");
            verifiedProfile_={{"rank",rank},{"dates",dates},{"rarity",rarity}};
            verifiedProgressNotice_.clear();
        }
        emit verifiedProgressChanged();
    });
    watcher->setFuture(QtConcurrent::run([api=api_,token,task]{
        VerifiedSnapshot result;
        result.profile=api.ownProgress(token,*task);
        if(result.profile.ok && !task->cancelled()) result.community=api.publicAchievementStats(token,*task);
        return result;
    }));
    emit verifiedProgressChanged();
}

void WitherTime::watchOwnOverview(bool open) {
    if(!ownOverviewEnabled_) return;
    ownOverviewOpen_=open;
    if(open && !ownOverviewPoll_.isActive()) refreshOwnOverview();
    else if(!open) ownOverviewPoll_.stop();
}

void WitherTime::clearOwnOverview() {
    ownOverviewPoll_.stop();
    if(ownOverviewTask_) ownOverviewTask_->cancel();
    ownOverviewTask_.reset();
    ownOverview_.clear();
    ownOutfit_.clear();
    ++ownOutfitRevision_;
    ownOverviewStatus_=0;
    emit ownOverviewChanged();
}

void WitherTime::refreshOwnOverview() {
    const auto identity=auth_.launchIdentity();
    if(!ownOverviewEnabled_ || !trackingAllowed() || !identity || ownOverviewTask_ || (!ownOverviewOpen_ && !ownOverview_.isEmpty())) return;
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        if(!task_) poll_.start(0);
        return;
    }
    const auto token=session_->token;
    const auto task=ownOverviewTask_=std::make_shared<ContentTransfer>();
    ownOverviewStatus_=1;
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,task,owner=owner_,gen=generation_,nickname=identity->name,token,outfitRevision=ownOutfitRevision_]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(ownOverviewTask_!=task || !trackingAllowed() || owner_!=owner || generation_!=gen || task->cancelled()) return;
        ownOverviewTask_.reset();
        const bool current=session_ && session_->token==token && session_->expires>QDateTime::currentDateTimeUtc();
        const auto next=current && result.ok ? parseFriendPublicProfile(result.body,nickname,owner) : std::nullopt;
        if(next) {
            ownOverview_=*next;
            if(outfitRevision==ownOutfitRevision_) {
                const auto decorations=next->value("cosmetics").toMap();
                ownOutfit_={{"1",decorations.value("frame")},{"2",decorations.value("background")},
                    {"3",decorations.value("accessory")},{"4",decorations.value("effect")},{"5",decorations.value("nickname")}};
            }
            ownOverviewStatus_=2;
        } else {
            ownOverviewStatus_=3;
            if(current && result.status==401) session_.reset();
        }
        if(ownOverviewOpen_) ownOverviewPoll_.start(next ? 75000 : 12000);
        emit ownOverviewChanged();
    });
    watcher->setFuture(QtConcurrent::run([api=api_,token,task]{ return api.ownPublicPreview(token,*task); }));
    emit ownOverviewChanged();
}

void WitherTime::fetch() {
    const auto identity=auth_.launchIdentity();
    if(!trackingAllowed() || !identity || identity->id!=owner_.toString(QUuid::Id128) || task_) return;
    const auto task=std::make_shared<ContentTransfer>();
    task_=task;
    auto *watcher=new QFutureWatcher<Snapshot>(this);
    connect(watcher,&QFutureWatcher<Snapshot>::finished,this,[this,watcher,task,owner=owner_]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(task_!=task || !active_ || owner_!=owner || task->cancelled()) return;
        task_.reset();
        session_=result.session;
        if(session_ && publicExtras_ && !friendsOpen_ && !startupRosterRequested_) refreshFriends();
        if(session_ && !presenceTask_ && !presencePoll_.isActive()) scheduleBackgroundPresence(0);
        if(shopWaiting_) {
            shopWaiting_=false;
            if(shopOpen_ && session_ && session_->expires>QDateTime::currentDateTimeUtc().addSecs(15))
                requestShop(QStringLiteral("shop"),{},0,0);
            else { shopNotice_=tr("Не удалось подключиться к мастерской Wither."); emit shopChanged(); }
        }
        if(verifiedEnabled_) { if(session_) fetchVerifiedProgress(); else clearVerifiedProgress(); }
        if(session_) {
            if(!ownOverviewPoll_.isActive() && (ownOverviewOpen_ || ownOverview_.isEmpty())) refreshOwnOverview();
            scheduleReceipt();
            if(unreadEnabled_ && !unreadTask_ && !unreadPoll_.isActive()) unreadPoll_.start(0);
            if(requestsEnabled_ && (friendsOpen_ || requestsBackground_) && !requestsTask_ &&
               !requestsPoll_.isActive()) requestsPoll_.start(0);
        }
        if(ownOverviewEnabled_ && !session_ && ownOverview_.isEmpty() && ownOverviewStatus_!=3) {
            ownOverviewStatus_=3;
            emit ownOverviewChanged();
        }
        if(visibilityWaiting_) {
            visibilityWaiting_=false;
            if(session_ && session_->expires>QDateTime::currentDateTimeUtc().addSecs(15)) refreshProfileVisibility();
            else {visibilityNotice_=tr("Не удалось подключиться к Wither. Нажми «Обновить».");emit profileVisibilityChanged();}
        }
        if(gameInvitesEnabled_ && friendsOpen_ && (gameInvitesWaiting_ || !gameInvitesLoaded_) && session_ && !gameInvitesPoll_.isActive()) refreshGameInvitations();
        if(publicFriendWaiting_) {
            publicFriendWaiting_=false;
            if(session_ && session_->expires>QDateTime::currentDateTimeUtc().addSecs(15)) loadPublicFriend();
            else {publicFriendNotice_=tr("Не удалось обновить сеанс Wither.");emit publicFriendChanged();}
        }
        if(const auto pending=std::exchange(chatAfterSession_,std::nullopt); pending && canReadChat(chatPeer_)) {
            if(session_ && session_->expires>QDateTime::currentDateTimeUtc().addSecs(15)) loadChat(*pending);
            else {chatNotice_=tr("Не удалось обновить сеанс Wither.");emit chatChanged();}
        }
        if(friendsOpen_ && !friendsTask_ && friendsNeedsSession_) {
            if(session_) friendsPoll_.start(0);
            else { friendsNotice_=tr("Не удалось подключиться к центру друзей."); emit friendsChanged(); }
        }
        if(result.read.ok && progress_.acceptPlaytime(generation_,result.read.body)) {
            notice_.clear();
            emit changed();
            poll_.start(120000);
            return;
        }
        notice_=data().isEmpty() ? tr("Не удалось загрузить игровое время Wither.") :
                                  tr("Игровое время пока не обновилось.");
        emit changed();
        poll_.start(60000);
    });
    const auto interactive=std::exchange(reentry_,false);
    if(data().isEmpty()) {
        notice_=tr("Загрузка игрового времени Wither…");
        emit changed();
    }
    watcher->setFuture(QtConcurrent::run([api=api_,token=identity->minecraftBearer,session=session_,interactive,task]() mutable {
        Snapshot result;
        if(task->cancelled()) return result;
        if(!session || session->expires<=QDateTime::currentDateTimeUtc().addSecs(15))
            session=api.exchange(token,interactive,*task);
        if(!session || task->cancelled()) return result;
        result.read=api.read(WitherHttp::Read::Playtime,session->token,*task);
        if(result.read.status!=401 && result.read.status!=403) result.session=std::move(session);
        return result;
    }));
}
