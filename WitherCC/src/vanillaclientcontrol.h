#pragma once
#include "vanillaprepare.h"
#include "clientcontinue.h"
#include "vanillagameprocess.h"
#include "localserverstatus.h"
#include <QPointer>
#include <QFutureWatcher>
#include <QTimer>
#include <QElapsedTimer>
#include "installmeter.h"
#include <QSet>
#include <QHash>
#include <memory>

class Library;
class MinecraftAuthController;
class VanillaServerControl;
class VanillaClientControl final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool preparing READ preparing NOTIFY changed)
    Q_PROPERTY(QString activeId READ activeId NOTIFY changed)
    Q_PROPERTY(QString runningId READ runningId NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(double fraction READ fraction NOTIFY changed)
    Q_PROPERTY(bool progressMeasured READ progressMeasured NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
public:
    VanillaClientControl(Library &library, QString root,QObject *parent=nullptr,
                         VanillaPrepare::Source source=VanillaPrepare::official());
    ~VanillaClientControl() override;
    bool preparing() const { return preparing_; }
    bool busy() const {return bool(task_);}
    QString notice() const;
    Q_INVOKABLE QString noticeForLanguage(bool english) const;
    QString activeId() const {return activeId_;}
    QString runningId() const {return runningId_;}
    void setOfflineProfile(std::function<QString()> profile) { offlineProfile_=std::move(profile); }
    void setSkipMinecraftAccessibilityIntro(std::function<bool()> choice) { skipMinecraftAccessibilityIntro_=std::move(choice); }
    Q_INVOKABLE void selectOfflineMode(bool active) { offlineSelected_=active; }
    Q_INVOKABLE bool offlineReady(const QString &id) const;
    Q_INVOKABLE bool launchOffline(const QString &id,bool allowMetadata);
    void setAuth(MinecraftAuthController *auth);
    void enableDurableWindows();
    bool mayEditPack(const QString &id) const;
    Q_INVOKABLE bool changeLoaderBuild(const QString &id,const QString &game,const QString &loader,
                                      const QString &expectedBuild,const QString &nextBuild,QObject *catalogue);
    bool liveGame() const { return game_.alive(); }
#ifdef Q_OS_WIN
    bool stopForConfirmedUninstall();
#endif
    struct PlaytimeTarget { qint64 pid; QString owner,key; };
    std::optional<PlaytimeTarget> playtimeTarget() const;
    void setLocalServer(VanillaServerControl *server);
    Q_INVOKABLE bool launchLocal(const QString &id,const QString &profile);
    Q_INVOKABLE QVariantMap localLaunchOptions(const QString &profile) const;
    Q_INVOKABLE bool launchLocalSelected(const QString &id,const QString &profile,const QString &run,int port);
    Q_INVOKABLE bool preparedFiles(const QString &id) const;
    Q_INVOKABLE QString preparationError(const QString &id) const;
    Q_INVOKABLE bool launch(const QString &id);
    Q_INVOKABLE bool play(const QString &id,bool allowOfflineMetadata);
    Q_INVOKABLE bool answerArchiveLaunchWarning(const QString &token,bool accept);
    Q_INVOKABLE QVariantMap resumeOptions(const QString &id) const;
    Q_INVOKABLE bool resume(const QString &id,const QString &token);
    double fraction() const;
    bool progressMeasured() const;
    Q_INVOKABLE QVariantMap installationOperation(bool english=false) const;
    int revision() const {return revision_;}
    int lastCacheHits() const {return lastCacheHits_;}
    Q_INVOKABLE bool canPrepare(const QString &id) const;
    Q_INVOKABLE bool canRepairRuntime(const QString &id) const;
    Q_INVOKABLE bool suggestRuntimeRepair(const QString &id) const;
    Q_INVOKABLE QString launchError(const QString &id) const {return launchErrors_.value(id);}
    Q_INVOKABLE bool suggestArchiveFiles(const QString &id) const {return suggestedArchiveFiles_.contains(id);}
    Q_INVOKABLE bool repairRuntime(const QString &id);
    Q_INVOKABLE bool start(const QString &id);
    Q_INVOKABLE bool cancel();
signals:
    void archiveLaunchWarningRequested(const QString &token,const QString &packTitle);
    void changed();
    void revisionChanged();
    void finished(bool ok,int count,int java);
    void gameStarted(const QString &owner,const QString &key,const QString &title);
    void gameEnded();
private:
    void notifyReadinessChanged();
    void recoverWindows();
    bool canPrepareRuntime(const QString &id,bool repair) const;
    bool startRuntime(const QString &id,bool repair);
    struct PlayAfterPreparation {
        QString id, account, offlineName, instance;
        QVariantMap fingerprint;
    };
    std::optional<PlayAfterPreparation> playAfterPreparation_,repairAfterLaunchError_;
    QVariantMap playFingerprint(const QString &id) const;
    QString consentProfile() const;
    bool awaitArchiveLaunchWarning(const QString &id,std::function<bool()> resume);
    struct ArchiveLaunchWarning {
        QString id,revision,instance,profile,token;
        QVariantMap fingerprint;
        std::function<bool()> resume;
    };
    std::optional<ArchiveLaunchWarning> archiveLaunchWarning_;
    void finishPlayPreparation(const PlayAfterPreparation &intent);
    bool durableWindows_=false;
    ClientContinue::Target savedVisit(const QString &id,const QString &account) const;
    bool beginLaunch(const QString &id,const QString &profile,std::optional<LocalStatus::Session> expected={},
                     ClientContinue::Target quick={},const QString &offline={},bool allowMetadata=false,bool autoRepair=false);
    QString offlineNickname() const;
    QString offlineCache(const QString &id,const QVariantMap &pack) const;
    std::function<QString()> offlineProfile_;
    std::function<bool()> skipMinecraftAccessibilityIntro_;
    QString launchOfflineName_,launchOfflineCache_;
    QSet<QString> invalidOfflineMetadata_;
    bool runningOffline_=false,offlineSelected_=false;
    ClientContinue::Target launchTarget_;
    QVariantMap runningPack_;
    QString runningPlaytimeKey_;
    QString runningGame_,runningInstance_,quickLog_;
    QDateTime quickStarted_;
    QPointer<VanillaServerControl> server_;
    QString joinProfile_;
    std::optional<LocalStatus::Session> join_;
    Library &library_;
    VanillaPrepare::Source source_;
    QString root_,notice_,activeId_,runningId_,launchAccount_,launchVersion_,launchLoader_,launchBuild_;
    QString launchFormat_;
    int launchMemory_=0;
    QPointer<MinecraftAuthController> auth_;
    VanillaGameProcess game_;
    QFutureWatcher<VanillaLaunch::Plan> launchWatcher_;
    QTimer tick_;
    QElapsedTimer networkClock_;
    InstallMeter::NetworkRate networkRate_;
    QFutureWatcher<VanillaPrepare::Result> watcher_;
    QHash<QString,QString> preparationErrors_,launchErrors_;
    QSet<QString> suggestedRuntimeRepair_,suggestedArchiveFiles_;
    void recordLaunchError(const QString &id,const QString &message);
    std::shared_ptr<ContentTransfer> task_;
    bool preparing_=false;
    int revision_=0,lastCacheHits_=0;
};
