#pragma once
#include "accountprogress.h"
#include "minecraftauthcontroller.h"
#include "relayreceive.h"
#include "chatpage.h"
#include <QElapsedTimer>

class Library;
class ScreenshotGallery;
class WitherTime final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap verifiedProfile READ verifiedProfile NOTIFY verifiedProgressChanged)
    Q_PROPERTY(QString verifiedProgressNotice READ verifiedProgressNotice NOTIFY verifiedProgressChanged)
    Q_PROPERTY(QVariantMap data READ data NOTIFY changed)
    Q_PROPERTY(QVariantMap ownOverview READ ownOverview NOTIFY ownOverviewChanged)
    Q_PROPERTY(int ownOverviewStatus READ ownOverviewStatus NOTIFY ownOverviewChanged)
    Q_PROPERTY(QVariantMap ownOutfit READ ownOutfit NOTIFY ownOverviewChanged)
    Q_PROPERTY(QVariantMap shopState READ shopState NOTIFY shopChanged)
    Q_PROPERTY(QString shopNotice READ shopNotice NOTIFY shopChanged)
    Q_PROPERTY(bool shopBusy READ shopBusy NOTIFY shopChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QVariantMap friendsRoster READ friendsRoster NOTIFY friendsChanged)
    Q_PROPERTY(QString friendsNotice READ friendsNotice NOTIFY friendsChanged)
    Q_PROPERTY(bool friendsBusy READ friendsBusy NOTIFY friendsChanged)
    Q_PROPERTY(bool friendActionBusy READ friendActionBusy NOTIFY friendsChanged)
    Q_PROPERTY(QString friendActionNotice READ friendActionNotice NOTIFY friendsChanged)
    Q_PROPERTY(QString friendInviteCode READ friendInviteCode NOTIFY friendsChanged)
    Q_PROPERTY(QVariantList chatLines READ chatLines NOTIFY chatLinesChanged)
    Q_PROPERTY(bool chatOlder READ chatOlder NOTIFY chatChanged)
    Q_PROPERTY(bool chatBusy READ chatBusy NOTIFY chatChanged)
    Q_PROPERTY(bool chatSending READ chatSending NOTIFY chatChanged)
    Q_PROPERTY(bool chatCanSend READ chatCanSend NOTIFY chatChanged)
    Q_PROPERTY(bool chatLoaded READ chatLoaded NOTIFY chatChanged)
    Q_PROPERTY(QString chatNotice READ chatNotice NOTIFY chatChanged)
    Q_PROPERTY(bool relayAvailable READ relayAvailable CONSTANT)
    Q_PROPERTY(bool lanSendAvailable READ lanSendAvailable CONSTANT)
    Q_PROPERTY(bool lanSendBusy READ lanSendBusy NOTIFY lanSendChanged)
    Q_PROPERTY(QString lanSendCode READ lanSendCode NOTIFY lanSendChanged)
    Q_PROPERTY(QString lanSendNotice READ lanSendNotice NOTIFY lanSendChanged)
    Q_PROPERTY(QVariantMap relayPackReview READ relayPackReview NOTIFY relayChanged)
    Q_PROPERTY(bool relayBusy READ relayBusy NOTIFY relayChanged)
    Q_PROPERTY(QString relayNotice READ relayNotice NOTIFY relayChanged)
    Q_PROPERTY(QVariantMap relayPicture READ relayPicture NOTIFY relayChanged)
    Q_PROPERTY(QVariantList shareFriends READ shareFriends NOTIFY outgoingChanged)
    Q_PROPERTY(bool outgoingBusy READ outgoingBusy NOTIFY outgoingChanged)
    Q_PROPERTY(bool canRetryShare READ canRetryShare NOTIFY outgoingChanged)
    Q_PROPERTY(QString outgoingNotice READ outgoingNotice NOTIFY outgoingChanged)
    Q_PROPERTY(QVariantMap nicknameResult READ nicknameResult NOTIFY nicknameChanged)
    Q_PROPERTY(QVariantMap nicknameMini READ nicknameMini NOTIFY nicknameMiniChanged)
    Q_PROPERTY(QString nicknameNotice READ nicknameNotice NOTIFY nicknameChanged)
    Q_PROPERTY(bool nicknameBusy READ nicknameBusy NOTIFY nicknameChanged)
    Q_PROPERTY(bool nicknameSending READ nicknameSending NOTIFY nicknameChanged)
    Q_PROPERTY(QVariantMap friendRequests READ friendRequests NOTIFY requestsChanged)
    Q_PROPERTY(bool friendRequestsBusy READ friendRequestsBusy NOTIFY requestsChanged)
    Q_PROPERTY(QString friendRequestsNotice READ friendRequestsNotice NOTIFY requestsChanged)
    Q_PROPERTY(int profileVisibility READ profileVisibility NOTIFY profileVisibilityChanged)
    Q_PROPERTY(bool profileVisibilityBusy READ profileVisibilityBusy NOTIFY profileVisibilityChanged)
    Q_PROPERTY(QString profileVisibilityNotice READ profileVisibilityNotice NOTIFY profileVisibilityChanged)
    Q_PROPERTY(QVariantMap publicFriend READ publicFriend NOTIFY publicFriendChanged)
    Q_PROPERTY(QString publicFriendNotice READ publicFriendNotice NOTIFY publicFriendChanged)
    Q_PROPERTY(bool publicFriendBusy READ publicFriendBusy NOTIFY publicFriendChanged)
    Q_PROPERTY(QString publicPortrait READ publicPortrait NOTIFY publicFriendChanged)
    Q_PROPERTY(uint rosterPortraitRevision READ rosterPortraitRevision NOTIFY rosterPortraitChanged)
    Q_PROPERTY(QVariantMap publicFriendAction READ publicFriendAction NOTIFY publicFriendChanged)
    Q_PROPERTY(QVariantList gameInvitations READ gameInvitations NOTIFY gameInvitationsChanged)
    Q_PROPERTY(bool canInstallGameInvite READ canInstallGameInvite NOTIFY gameInvitationsChanged)
    Q_PROPERTY(bool installingGameInvite READ installingGameInvite NOTIFY gameInvitationsChanged)
    Q_PROPERTY(bool gameInvitationsLoaded READ gameInvitationsLoaded NOTIFY gameInvitationsChanged)
    Q_PROPERTY(bool gameInvitationsBusy READ gameInvitationsBusy NOTIFY gameInvitationsChanged)
    Q_PROPERTY(QString gameInvitationsNotice READ gameInvitationsNotice NOTIFY gameInvitationsChanged)
    Q_PROPERTY(bool gameInviteSending READ gameInviteSending NOTIFY gameInviteSendChanged)
    Q_PROPERTY(QString gameInviteSendNotice READ gameInviteSendNotice NOTIFY gameInviteSendChanged)
    Q_PROPERTY(int unreadTotal READ unreadTotal NOTIFY unreadChanged)
    Q_PROPERTY(QVariantMap unreadByPeer READ unreadByPeer NOTIFY unreadChanged)
    Q_PROPERTY(QVariantList unreadConversations READ unreadConversations NOTIFY unreadChanged)
    Q_PROPERTY(int unreadStatus READ unreadStatus NOTIFY unreadChanged)
public:
    explicit WitherTime(MinecraftAuthController &auth,WitherHttp::Api api=WitherHttp::Api{},QObject *parent=nullptr);
    ~WitherTime() override;
    void enableOwnOverview() { ownOverviewEnabled_=true; }
    void enableVerifiedProgress() { verifiedEnabled_=true; }
    QVariantMap ownOverview() const { return ownOverview_; }
    QVariantMap ownOutfit() const { return ownOutfit_; }
    int ownOverviewStatus() const { return ownOverviewStatus_; }
    Q_INVOKABLE void watchOwnOverview(bool open);
    QVariantMap verifiedProfile() const { return verifiedProfile_; }
    QString verifiedProgressNotice() const { return verifiedProgressNotice_; }
    QVariantMap data() const { return progress_.playtime(); }
    const QHash<QString,qint64> &packTimes() const {return progress_.packTimes();}
    std::optional<qint64> confirmedPackSeconds(const QString &owner,const QString &key) const;
    QString notice() const { return notice_; }
    QVariantMap shopState() const { return shopState_; }
    QString shopNotice() const { return shopNotice_; }
    bool shopBusy() const { return shopWaiting_ || bool(shopTask_); }
    Q_INVOKABLE void watchShop(bool open);
    Q_INVOKABLE bool buyShopItem(const QString &id,int price);
    Q_INVOKABLE bool setShopItem(int slot,const QString &id);
    Q_INVOKABLE void setActive(bool active);
    Q_INVOKABLE void watchFriends(bool open);
    Q_INVOKABLE void refreshFriends();
    Q_INVOKABLE bool runFriendAction(const QString &action,const QString &value);
    bool friendActionBusy() const { return bool(friendActionTask_); }
    QString friendActionNotice() const { return friendActionNotice_; }
    QString friendInviteCode() const { return friendInviteCode_; }
    Q_INVOKABLE void openChat(const QString &peer);
    Q_INVOKABLE void loadChat(bool earlier);
    Q_INVOKABLE bool sendChat(const QString &text);
    Q_INVOKABLE void setChatViewing(const QString &peer,bool viewing);
    QVariantList chatLines() const {return chatLines_;}
    bool chatOlder() const {return chatOlder_;}
    bool chatBusy() const {return bool(chatTask_) || chatSending();}
    bool chatSending() const {return bool(chatSendTask_);}
    bool chatLoaded() const {return chatLoaded_;}
    bool chatCanSend() const {return chatLoaded_ && !chatSending() && !chatLoadingOlder_ && canReadChat(chatPeer_); }
    QString chatNotice() const {return chatNotice_;}
    bool relayAvailable() const;
    bool relayBusy() const {return bool(relayTask_);}
    QString relayNotice() const {return relayNotice_;}
    Q_INVOKABLE bool saveChatAttachment(const QString &peer,const QString &attachment,const QUrl &destination);
    Q_INVOKABLE void cancelChatAttachment();
    QVariantMap relayPackReview() const;
    Q_INVOKABLE bool prepareChatPack(const QString &peer,const QString &attachment);
    Q_INVOKABLE void watchPackCode(bool open);
    bool lanSendAvailable() const;
    bool lanSendBusy() const { return bool(lanSendTask_); }
    QString lanSendCode() const { return lanSendCode_; }
    QString lanSendNotice() const { return lanSendNotice_; }
    Q_INVOKABLE QStringList lanAddresses() const;
    Q_INVOKABLE QStringList internetShareAddresses() const;
    Q_INVOKABLE bool startInternetShare(const QString &pack,const QString &bindAddress,const QString &publicAddress,int localPort,int publicPort,bool approved);
    Q_INVOKABLE bool startLanShare(const QString &pack,const QString &address);
    Q_INVOKABLE void stopLanShare();
    Q_INVOKABLE QVariantMap inspectPackCode(const QString &raw) const;
    Q_INVOKABLE bool preparePackCode(const QString &raw,bool trusted);
    Q_INVOKABLE bool importPackCode(const QString &id,const QString &name,int memory);
    Q_INVOKABLE bool importChatPack(const QString &peer,const QString &attachment,const QString &name,int memory);
    Q_INVOKABLE void discardChatPack();
    Q_SIGNAL void friendPackImported(const QString &id);
    QVariantMap relayPicture() const;
    Q_INVOKABLE bool openChatPicture(const QString &peer,const QString &attachment);
    Q_INVOKABLE bool saveChatPicture(const QString &peer,const QString &attachment,const QUrl &destination);
    Q_INVOKABLE void closeChatPicture();
    void setShareLibrary(Library *library) { shareLibrary_=library; }
    QVariantList shareFriends() const { return shareFriends_; }
    QString outgoingNotice() const { return outgoingNotice_; }
    bool outgoingBusy() const { return bool(shareRosterTask_) || bool(outgoingTask_) || !pendingGalleryId_.isEmpty(); }
    bool canRetryShare() const { return !outgoingBusy() && sharePrepared_.has_value(); }
    Q_INVOKABLE bool loadShareFriends();
    Q_INVOKABLE bool sendPackToFriend(const QString &peer,const QString &pack);
    Q_INVOKABLE bool sendGalleryScreenshot(const QString &peer,const QString &shot);
    void setShareGallery(ScreenshotGallery *gallery);
    Q_INVOKABLE bool retryShare();
    Q_INVOKABLE void cancelOutgoingShare();
    bool sendScreenshotToFriend(const QString &peer,const QString &filename,QByteArray bytes);
    QVariantMap friendsRoster() const {return friendsRoster_;}
    QString friendsNotice() const {return friendsNotice_;}
    bool friendsBusy() const {return bool(friendsTask_);}
    Q_INVOKABLE void watchNicknameLookup(bool open);
    Q_INVOKABLE void editNickname(const QString &input);
    Q_INVOKABLE bool findNickname();
    Q_INVOKABLE bool sendNicknameRequest();
    QVariantMap nicknameResult() const {return nicknameResult_;}
    QVariantMap nicknameMini() const {return nicknameMini_;}
    QString nicknameNotice() const {return nicknameNotice_;}
    bool nicknameBusy() const {return bool(nicknameTask_);}
    bool nicknameSending() const {return nicknameBusy() && nicknameSending_;}
    void enableRequestPolling(bool background=false);
    void enableFriendsPulse() { friendsPulseEnabled_=true; }
    void enableRosterProgress() { rosterProgressEnabled_=true; }
    Q_INVOKABLE void watchRequests(bool open);
    Q_INVOKABLE void refreshRequests();
    Q_INVOKABLE bool replyRequest(const QString &id,bool accept);
    QVariantMap friendRequests() const {return friendRequests_;}
    bool friendRequestsBusy() const {return bool(requestsTask_);}
    QString friendRequestsNotice() const {return requestsNotice_;}
    Q_INVOKABLE bool openOwnPublicPreview();
    Q_INVOKABLE void watchProfileVisibility(bool open);
    Q_INVOKABLE bool refreshProfileVisibility();
    Q_INVOKABLE bool saveProfileVisibility(bool enabled);
    int profileVisibility() const { return visibility_; }
    bool profileVisibilityBusy() const { return visibilityWaiting_ || bool(visibilityTask_); }
    QString profileVisibilityNotice() const { return visibilityNotice_; }
    Q_INVOKABLE bool openPublicFriend(const QString &id);
    Q_INVOKABLE bool openRequestProfile(const QString &requestId);
    Q_INVOKABLE bool openPublicNickname(const QString &input);
    Q_INVOKABLE bool openDiscordNickname(const QString &nickname);
    Q_INVOKABLE bool retryPublicProfile();
    using PortraitSource=std::function<QByteArray(const QUrl &,qint64,ContentTransfer &)>;
    void enablePublicProfileExtras(PortraitSource fixture={}) { publicExtras_=true; portraitSource_=std::move(fixture); }
    QString publicPortrait() const { return publicPortrait_; }
    uint rosterPortraitRevision() const { return rosterPortraitRevision_; }
    Q_INVOKABLE QString rosterPortrait(const QString &peer) const;
    Q_INVOKABLE void watchRosterPortraits(const QStringList &peers);
    QVariantMap publicFriendAction() const;
    Q_INVOKABLE bool sendPublicFriendRequest();
    bool publicFriendBusy() const { return bool(publicFriendTask_) || publicFriendWaiting_; }
    Q_INVOKABLE void closePublicFriend();
    QVariantMap publicFriend() const { return publicFriend_; }
    QString publicFriendNotice() const { return publicFriendNotice_; }
    void enableGameInvitations(Library &library,bool pinned=false);
    bool canInstallGameInvite() const { return pinnedInviteEnabled_; }
    bool installingGameInvite() const { return !pinnedInvite_.isEmpty(); }
    Q_INVOKABLE bool cancelPinnedInvitation();
    Q_INVOKABLE bool sendGameInvitation(const QString &peer,const QString &pack);
    bool gameInviteSending() const { return bool(gameInviteSendTask_); }
    QString gameInviteSendNotice() const { return gameInviteSendNotice_; }
    Q_INVOKABLE void watchGameInvitations(bool open);
    Q_INVOKABLE void refreshGameInvitations();
    Q_INVOKABLE bool replyToGameInvitation(const QString &id,bool accept);
    QVariantList gameInvitations() const { return gameInvites_; }
    bool gameInvitationsLoaded() const { return gameInvitesLoaded_; }
    bool gameInvitationsBusy() const { return installingGameInvite() || bool(gameInvitesTask_); }
    QString gameInvitationsNotice() const { return gameInvitesNotice_; }
    int unreadTotal() const {return unreadTotal_;}
    QVariantMap unreadByPeer() const {return unreadByPeer_;}
    QVariantList unreadConversations() const {return unreadConversations_;}
    int unreadStatus() const {return unreadStatus_;}
    Q_INVOKABLE void refreshUnreadNotifications() {fetchUnread();}
    void enableUnreadPolling();
    Q_INVOKABLE QString claimMessageNotice(const QString &peer);
    Q_INVOKABLE void dismissMessageNotice(const QString &ticket);
    Q_INVOKABLE bool replyToMessageNotice(const QString &ticket,const QString &draft);
    Q_INVOKABLE bool messageNoticeMayShow(bool initial) const;
    Q_INVOKABLE bool bedrockActiveForNotice() const;
    Q_INVOKABLE void placeMessageNotice(QObject *popup,QObject *owner,bool prepare) const;
    Q_INVOKABLE void playMessageNoticeSound();
    Q_INVOKABLE void postMacMessageNotice(bool english,bool sound);
    void setMessageNoticeFixtureForeground(bool allowed) {noticeFixtureForeground_=allowed;}
    bool trackingAllowed() const { return active_ && !owner_.isNull(); }
    std::optional<WitherHttp::Session> gameToken(const QString &owner) const;
    bool mayReportGameTitle(const QString &owner) const;
    void refreshAfterGame(const QString &owner);
signals:
    void changed();
    void shopChanged();
    void trackingChanged();
    void verifiedProgressChanged();
    void ownOverviewChanged();
    void friendsChanged();
    void chatChanged();
    void relayChanged();
    void lanSendChanged();
    void outgoingChanged();
    void outgoingDelivered();
    void chatLinesChanged();
    void chatSent(const QString &peer,const QString &text);
    void chatAccountCleared();
    void unreadChanged();
    void chatLiveRefreshing();
    void messageNoticeOffered(const QString &peer,const QString &label);
    void messageNoticeReplyFinished(const QString &ticket,bool confirmed);
    void nicknameChanged();
    void nicknameMiniChanged();
    void requestsChanged();
    void gameInvitationsChanged();
    void gameInviteSendChanged();
    void gameInviteOpenPack(const QString &pack);
    void gameInviteSent(const QString &peer,const QString &pack);
    void publicFriendChanged();
    void rosterPortraitChanged();
    void profileVisibilityChanged();
private:
    bool requestShop(const QString &action,const QString &id,int slot,int price);
    bool friendsPulseEnabled_=false,rosterProgressEnabled_=false;
    std::shared_ptr<ContentTransfer> friendActionTask_;
    QString friendActionNotice_,friendInviteCode_;
    bool shopOpen_=false,shopWaiting_=false;
    std::shared_ptr<ContentTransfer> shopTask_;
    QVariantMap shopState_;
    QString shopNotice_;
    QHash<QString,QUuid> shopNonces_;
    void reset();
    void fetch();
    void fetchVerifiedProgress();
    void clearVerifiedProgress();
    void clearChat();
    bool canReadChat(const QUuid &peer) const;
    void scheduleReceipt(int delay=180);
    void markViewed();
    void stopReceipt();
    void clearUnread();
    void clearNickname();
    void clearNicknameMini();
    void loadNicknameMini(const QString &query,const QUuid &peer,const QByteArray &token);
    void loadNicknameMiniPortrait(const QString &query,const QString &name);
    void rememberPortrait(const QString &key,const QString &portrait);
    void clearRequests();
    void clearGameInvitations();
    bool finishGameInvitation(const QUuid &id,bool accept,const QString &openPack={});
    void clearGameInviteSend();
    void loadPublicFriend();
    void loadPublicPortrait(const QString &nickname);
    QString rosterPortraitName(const QUuid &peer) const;
    void drainRosterPortraits();
    void loadPublicFriendAction(const QString &nickname,const QUuid &expected);
    void clearPublicExtras();
    QString viewedPublicNickname() const;
    bool requestProfileVisibility(std::optional<bool> enabled);
    void clearProfileVisibility();
    QString rosterNickname(const QUuid &peer) const;
    void fetchUnread();
    void restartUnread(bool scopeChanged);
    void drainLiveChat();
    void publishMessageNotice(const QVariantMap &before,const QVariantList &after);
    void clearMessageNotice();
    MinecraftAuthController &auth_;
    WitherHttp::Api api_;
    AccountProgress progress_;
    void scheduleBackgroundPresence(int delayMs);
    void pulseBackgroundPresence();
    QTimer poll_,friendsPoll_,unreadPoll_,presencePoll_;
    QDateTime presenceUnsupportedUntil_;
    std::shared_ptr<ContentTransfer> presenceTask_;
    bool unreadEnabled_=false;
    bool verifiedEnabled_=false;
    QVariantMap verifiedProfile_;
    QString verifiedProgressNotice_;
    std::shared_ptr<ContentTransfer> verifiedTask_, ownOverviewTask_;
    QTimer ownOverviewPoll_;
    QVariantMap ownOverview_, ownOutfit_;
    quint64 ownOutfitRevision_=0;
    bool ownOverviewOpen_=false, ownOverviewEnabled_=false;
    int ownOverviewStatus_=0;
    void refreshOwnOverview();
    void clearOwnOverview();
    bool nicknameOpen_=false,nicknameSending_=false;
    bool requestsEnabled_=false,requestsView_=false,requestsBackground_=false;
    QTimer requestsPoll_,gameInvitesPoll_;
    bool gameInvitesEnabled_=false,gameInvitesOpen_=false,gameInvitesLoaded_=false,gameInvitesWaiting_=false;
    QVariantList gameInvites_;
    QString gameInvitesNotice_,gameInviteSendNotice_,pinnedInvite_;
    bool pinnedInviteEnabled_=false;
    Library *inviteLibrary_=nullptr;
    QHash<QByteArray,QUuid> gameInviteNonces_;
    std::shared_ptr<ContentTransfer> gameInviteSendTask_;
    std::shared_ptr<ContentTransfer> gameInvitesTask_;
    QVariantMap friendRequests_,publicFriend_;
    QUuid publicFriendPeer_;
    QString publicFriendNotice_,publicLookupNick_;
    bool publicExtras_=false,publicActionOpen_=false;
    PortraitSource portraitSource_;
    QString publicPortrait_,publicActionNotice_;
    QVariantMap publicCandidate_;
    QHash<QString,QPair<qint64,QString>> portraitCache_;
    QList<QUuid> wantedRosterPortraits_;
    QHash<QUuid,std::shared_ptr<ContentTransfer>> rosterPortraitTasks_;
    uint rosterPortraitRevision_=0;
    std::shared_ptr<ContentTransfer> publicPortraitTask_,publicActionTask_;
    bool publicFriendWaiting_=false,publicSelf_=false;
    bool visibilityOpen_=false,visibilityWaiting_=false;
    int visibility_=-1;
    QString visibilityNotice_;
    std::shared_ptr<ContentTransfer> visibilityTask_;
    std::shared_ptr<ContentTransfer> publicFriendTask_;
    QString requestsNotice_;
    std::shared_ptr<ContentTransfer> requestsTask_;
    QVariantMap nicknameResult_,nicknameMini_;
    std::shared_ptr<ContentTransfer> nicknameMiniTask_,nicknameMiniPortraitTask_;
    QString nicknameInput_,nicknameNotice_;
    std::shared_ptr<ContentTransfer> nicknameTask_;
    QHash<QUuid,QUuid> pendingNicknameRequests_;
    int unreadTotal_=0;
    QVariantMap unreadByPeer_;
    QVariantList unreadConversations_;
    int unreadStatus_=0;
    QString unreadCursor_,unreadObservedCursor_;
    int unreadFailures_=0;
    bool chatLivePending_=false;
    std::optional<bool> noticeFixtureForeground_;
    QUuid noticeTicket_,noticePeer_;
    QString noticeCandidate_;
    bool noticeOfferActive_=false;
    std::shared_ptr<ContentTransfer> noticeReply_;
    mutable qint64 noticeBedrockChecked_=-1;
    mutable bool noticeBedrockLast_=false;
    qint64 noticeLastSound_=-1;
    std::shared_ptr<ContentTransfer> unreadTask_;
    bool friendsOpen_=false,friendsNeedsSession_=false, startupRosterRequested_=false;
    QDateTime friendsSharingConfirmedUntil_;
    QVariantMap friendsRoster_;
    QElapsedTimer friendsRosterAge_;
    QTimer friendsRosterExpiry_;
    QString friendsNotice_;
    QUuid chatPeer_;
    QVariantList chatLines_;
    ChatLineCache chatCache_;
    QHash<QString,QString> chatAttachments_;
    std::shared_ptr<ContentTransfer> relayTask_;
    struct ReceivedPack;
    bool packCodeOpen_=false, packCodeTask_=false;
    std::shared_ptr<ContentTransfer> lanSendTask_;
    struct LanOffer;
    bool startPeerShare(const QString &pack,const QString &address,const QString &publicAddress,int localPort,int publicPort);
    void pollLanOffer(const std::shared_ptr<LanOffer> &,const std::shared_ptr<ContentTransfer> &);
    QString lanSendCode_,lanSendNotice_;
    bool beginPackReceive(const QString &raw,const QString &id,QUuid peer,bool byCode);
    bool commitReceivedPack(const QString &name,int memory);
    std::shared_ptr<ReceivedPack> receivedPack_;
    QString relayNotice_;
    RelayReceive::Picture relayPicture_;
    QString relayPictureId_,relayPictureName_;
    std::shared_ptr<ContentTransfer> relayPictureJob_;
    void forgetChatPicture();
    Library *shareLibrary_=nullptr;
    ScreenshotGallery *shareGallery_=nullptr;
    QString pendingGalleryId_;
    QUuid pendingGalleryPeer_;
    QVariantList shareFriends_;
    QDateTime shareRosterUntil_;
    QString outgoingNotice_;
    std::shared_ptr<ContentTransfer> shareRosterTask_,outgoingTask_;
    struct PendingShare { QUuid peer,nonce; QString text,code; };
    std::optional<PendingShare> sharePrepared_;
    bool recipientAllowed(const QUuid &peer) const;
    struct UploadResult { QString code,error; };
    using UploadDevice = std::function<UploadResult(ContentTransfer &)>;
    bool startOutgoing(const QUuid &peer,const QString &caption,const UploadDevice &work);
    void clearOutgoing();
    QString chatNotice_;
    qint64 chatFirst_=0,chatLast_=0,chatIncoming_=0;
    bool chatViewing_=false;
    QTimer receiptTimer_;
    QHash<QUuid,qint64> confirmedReceipts_;
    std::shared_ptr<ContentTransfer> receiptTask_;
    QHash<QByteArray,QUuid> pendingSends_;
    QUuid pendingSendOwner_;
    std::shared_ptr<ContentTransfer> chatSendTask_;
    bool chatOlder_=false,chatLoaded_=false,chatLoadingOlder_=false,chatHistoryExtended_=false;
    std::optional<bool> chatAfterSession_;
    std::shared_ptr<ContentTransfer> chatTask_;
    std::shared_ptr<ContentTransfer> friendsTask_;
    QString notice_;
    QUuid owner_;
    quint64 generation_=0;
    std::shared_ptr<ContentTransfer> task_;
    std::optional<WitherHttp::Session> session_;
    bool active_=false, reentry_=false;
};
