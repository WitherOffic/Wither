#pragma once
#include "launcherupdatetrust.h"
#include "launcherupdatestage.h"
#include <QObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QVariantMap>
#include <functional>

class QTemporaryDir;
class QFile;
#ifdef Q_OS_WIN
namespace WitherInstalledUpdate::FullInstaller { struct Verified; }
#endif

class LauncherUpdateCheck final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int state READ state NOTIFY changed)
    Q_PROPERTY(QString availableVersion READ availableVersion NOTIFY changed)
    Q_PROPERTY(quint32 offerRevision READ offerRevision NOTIFY changed)
    Q_PROPERTY(bool hasVerifiedOffer READ hasVerifiedOffer NOTIFY changed)
    Q_PROPERTY(bool configured READ configured NOTIFY changed)
    Q_PROPERTY(bool stagingSupported READ stagingSupported NOTIFY changed)
public:
    // States 0-5: manifest; 6-8: file check; 9-12: staging, ready, rejected, cancelled.
    explicit LauncherUpdateCheck(bool networkAllowed,QObject *parent=nullptr);
#ifdef WITHER_UPDATE_SERVICE_TEST
    LauncherUpdateCheck(LauncherUpdateTrust::Policy policy,QNetworkAccessManager &transport,QObject *parent=nullptr);
    QString verifiedStageForTest() const {
        return state_==10 && staged_ && LauncherUpdateStage::intact(*staged_)?LauncherUpdateStage::runtimePath(*staged_):QString{};
    }
#endif
    // Native-only bridge boundary. Taking a stage does not start a worker or close the launcher.
    enum class RestartBlock { None, Game, Server, Draft, Other };
    enum class HandoffResult { NotAuthorized, Blocked, Changed, Ready };
    struct OnlineHandoff {
        HandoffResult result=HandoffResult::NotAuthorized;
        RestartBlock block=RestartBlock::None;
        // Hold the owned temporary tree until the isolated worker has copied it.
        std::shared_ptr<const LauncherUpdateStage::Prepared> lease;
        QByteArray signedManifest;
        std::shared_ptr<const QTemporaryDir> download;
        QUrl archive;
        LauncherUpdateTrust::Release release;
    };
    void bindRestartGate(std::function<RestartBlock()> gate) {
        if(!restartGate_) restartGate_=std::move(gate);
    }
    RestartBlock restartBlock() const { return restartGate_ ? restartGate_() : RestartBlock::Other; }
    OnlineHandoff takeOnlineHandoff(quint32 revision) { return takeUsingGate(revision,restartGate_); }
#ifdef WITHER_UPDATE_SERVICE_TEST
    OnlineHandoff takeOnlineHandoff(quint32 revision,const std::function<RestartBlock()> &testGate) {
        return takeUsingGate(revision,testGate);
    }
#endif
#ifdef Q_OS_WIN
    struct WindowsInstallerHandoff {
        HandoffResult result=HandoffResult::NotAuthorized;
        RestartBlock block=RestartBlock::None;
        // Hold both the download and the pinned signed EXE. These do not authorize execution.
        std::shared_ptr<const QTemporaryDir> download;
        std::shared_ptr<const WitherInstalledUpdate::FullInstaller::Verified> media;
        QByteArray signedManifest;
        LauncherUpdateTrust::Release release;
        bool github=false;
    };
    WindowsInstallerHandoff takeWindowsInstallerHandoff(quint32 revision);
    // Native startup may call this only after a registered, authenticated Bootstrap peer is attached.
    bool useGitHubWindowsInstallerUpdates();
#endif
    ~LauncherUpdateCheck() override;
    int state() const {return state_;}
    QString availableVersion() const {return availableVersion_;}
    quint32 offerRevision() const {return offerRevision_;}
    bool configured() const;
    const LauncherUpdateTrust::Policy &trustedPolicy() const { return policy_; }
    void disableUnownedFeed() { if(state_==0) { policy_={}; windowsGitHub_=false; githubZip_.clear(); } }
    bool useGitHubZipUpdates(const QString &running,const QString &platform,const QString &asset);
    bool hasVerifiedOffer() const {
        return configured() && (state_==4 || (state_>=6 && state_<=14)) &&
            !availableVersion_.isEmpty() && verifiedRelease_.sha256.size()==32;
    }
    bool stagingSupported() const;
    void resetFailedHandoff() { if(state_==15) {state_=11; emit changed();} }
    void setLocalActivationAllowed(bool allowed) { if(state_==0) localActivationAllowed_=allowed; }
    Q_INVOKABLE QVariantMap installationOperation() const;
    Q_INVOKABLE void check();
    Q_INVOKABLE bool beginOnlineUpdate(quint32 revision);
    Q_INVOKABLE void verifyLocalPackage(const QUrl &selectedFile);
    Q_INVOKABLE bool prepareFromConfirmedOffer(const QUrl &selectedFile,quint32 offerRevision);
    Q_INVOKABLE void prepareVerifiedPackage();
    Q_INVOKABLE void cancelPreparation();
    Q_INVOKABLE void discardPreparedPackage();
signals:
    void changed();
private:
    OnlineHandoff takeUsingGate(quint32 revision,const std::function<RestartBlock()> &gate);
    std::function<RestartBlock()> restartGate_;
    bool localActivationAllowed_=true;

    bool verifySelection(const QUrl &selectedFile,bool stageAfterVerification,bool confirmedOnline=false);
    bool downloadVerifiedOffer(quint32 revision,const QUrl &url,bool redirected,
                               const std::shared_ptr<QTemporaryDir> &home,const std::shared_ptr<QFile> &file);
    QString githubZip_;
    bool windowsGitHub_=false;
    bool networkAllowed_=false;
    LauncherUpdateTrust::Policy policy_;
    QNetworkAccessManager net_;
#ifdef WITHER_UPDATE_SERVICE_TEST
    QNetworkAccessManager *testTransport_=nullptr;
#endif
    QPointer<QNetworkReply> active_;
    LauncherUpdateTrust::Release verifiedRelease_;
    QByteArray verifiedManifest_;
    QString availableVersion_;
    QUrl verifiedFile_;
    std::shared_ptr<QTemporaryDir> downloadFolder_;
#ifdef Q_OS_WIN
    std::shared_ptr<const WitherInstalledUpdate::FullInstaller::Verified> windowsInstaller_;
#endif
    std::shared_ptr<const LauncherUpdateStage::Prepared> staged_;
    std::shared_ptr<ContentTransfer> stageTransfer_;
    qint64 onlineBytes_=0;
    bool confirmedOnline_=false;
    int state_=0;
    quint32 offerRevision_=0;
};
