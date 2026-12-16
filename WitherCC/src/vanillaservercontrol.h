#pragma once
#include "serverruntime.h"
#include "serverbackup.h"
#include "serverrestore.h"
#include "vanillaprepare.h"
#include "paperserver.h"
#include "servermodrinthoffer.h"
#include "serveraddoncatalog.h"
#include "servercurseforge.h"
#include <QVariantMap>

class VanillaServerControl final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool preparing READ preparing NOTIFY changed)
    Q_PROPERTY(bool installed READ installed NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(QVariantMap localStatus READ localStatus NOTIFY changed)
    Q_PROPERTY(QVariantMap playerAccess READ playerAccess NOTIFY playerAccessChanged)
    Q_PROPERTY(QVariantMap serverBackup READ serverBackup NOTIFY backupChanged)
    Q_PROPERTY(QVariantMap serverRestore READ serverRestore NOTIFY restoreChanged)
    Q_PROPERTY(bool accepted READ accepted NOTIFY changed)
    Q_PROPERTY(bool mayStartWithoutPrompt READ mayStartWithoutPrompt NOTIFY changed)
    Q_PROPERTY(QString loader READ loader NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QVariantMap modrinthOffer READ modrinthOffer NOTIFY changed)
    Q_PROPERTY(QString journal READ journal NOTIFY changed)
    Q_PROPERTY(QVariantMap addonImport READ addonImport NOTIFY addonImportChanged)
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY changed)
    Q_PROPERTY(QString selectedProfile READ selectedProfile NOTIFY changed)
public:
    explicit VanillaServerControl(QString root,QObject *parent=nullptr,VanillaPrepare::Source source=VanillaPrepare::official(),
                                  LocalStatus::Source statusSource=LocalStatus::nativeConnection);
    std::optional<LocalStatus::Session> localJoinSession(const QString &profile,QString &error) const;
    bool matchesJoinPack(const QVariantMap &pack,QString &error) const;
    std::optional<LocalStatus::Session> joinTarget(const QString &profile,const QVariantMap &pack,QString &error) const;
    ~VanillaServerControl() override;
    Q_INVOKABLE QVariantList installationOperations() const;
    bool preparing() const { return bool(task_) && !pendingDir_.isEmpty(); }
    bool busy() const { return bool(task_) || bool(backup_.task) || bool(restore_.task); }
    QVariantMap serverRestore() const;
    Q_INVOKABLE QVariantMap serverRestoreHistory(const QString &profile) const;
    Q_INVOKABLE bool startServerRestore(const QString &profile,const QString &name,const QString &sha256);
    Q_INVOKABLE bool cancelServerRestore();
    QVariantMap serverBackup() const;
    Q_INVOKABLE QVariantMap serverBackups(const QString &profile) const;
    bool setSnapshotSource(ServerBackup::Capture source);
    Q_INVOKABLE bool startServerBackup(const QString &profile,const QString &run);
    Q_INVOKABLE bool cancelServerBackup();
    bool installed() const { return !version_.isEmpty(); }
    bool running() const { return runtime_.running(); }
    bool ready() const { return runtime_.ready(); }
    QVariantMap localStatus() const { return runtime_.localStatus(); }
    QVariantMap playerAccess() const;
    Q_INVOKABLE QVariantMap refreshPlayers(const QString &profile,const QString &run);
    Q_INVOKABLE QVariantMap setPlayerGameMode(const QString &profile,const QString &run,const QString &revision,
                                             const QString &name,const QString &mode);
    Q_INVOKABLE QVariantMap saveRunningWorld(const QString &profile,const QString &run);
    Q_INVOKABLE QVariantMap playerAction(const QString &profile,const QString &run,const QString &revision,
                                        const QString &action,const QString &name);
    bool accepted() const;
    Q_INVOKABLE bool openServerFolder();
    Q_INVOKABLE QVariantMap serverConfigPreview(const QString &profile,const QString &file) const;
    QVariantMap addonImport() const;
    Q_PROPERTY(QVariantMap addonCatalog READ addonCatalog NOTIFY addonCatalogChanged)
    QVariantMap addonCatalog() const;
    Q_PROPERTY(QVariantMap curseForge READ curseForge NOTIFY curseForgeChanged)
    QVariantMap curseForge() const;
    Q_INVOKABLE bool queryCurseForge(const QString &profile,const QString &action,const QString &query,int project,int release);
    Q_INVOKABLE bool prepareCurseForge(const QString &profile,const QUrl &folder);
    Q_INVOKABLE void clearCurseForge();
    void setCurseForgeTestSource(ServerCurseForge::Read read) {cfRead_=std::move(read);emit curseForgeChanged();}
    Q_INVOKABLE bool cancelAddonCatalogInstall();
    void setAddonCatalogTestSources(ServerAddonCatalog::Read read,ContentDownload::Source download) {
        addonRead_=std::move(read); addonDownload_=std::move(download);
    }
    Q_INVOKABLE bool searchAddonCatalog(const QString &profile,const QString &query);
    Q_INVOKABLE bool planAddonCatalog(const QString &profile,const QString &project);
    Q_INVOKABLE bool installAddonCatalog(const QString &profile,const QString &project);
    Q_INVOKABLE void clearAddonCatalog();
    Q_INVOKABLE bool prepareAddonImport(const QString &profile,const QList<QUrl> &paths);
    Q_INVOKABLE bool confirmAddonImport(const QString &profile,bool disabled);
    Q_INVOKABLE bool dismissAddonImport();
    Q_INVOKABLE QVariantMap serverAddons(const QString &profile) const;
    Q_INVOKABLE bool setServerAddonEnabled(const QString &profile,const QString &folder,const QString &name,const QString &revision,bool enabled);
    Q_INVOKABLE bool openServerJournal();
    Q_INVOKABLE QVariantMap serverJournalTail(const QString &profile) const;
    Q_INVOKABLE int configuredLocalPort() const { return installed() ? ServerRuntime::configuredLoopbackPort(dir_) : 0; }
    bool mayStartWithoutPrompt() const;
    QString loader() const { return !paper_.isEmpty()?PaperServer::title(paperFamily_):!forge_.isEmpty()?forgeFamily_:profileBuild_.isEmpty()?QStringLiteral("Vanilla"):profileFamily_; }
    QString name() const {return name_;}
    QString notice() const {return notice_;}
    QVariantMap modrinthOffer() const;
    QString journal() const;
    QVariantList profiles() const;
    QString selectedProfile() const {return selected_;}
    Q_INVOKABLE QVariantMap launchSettings() const;
    Q_INVOKABLE bool saveLaunchSettings(const QString &profile,const QString &revision,int java,int min,int max,int threads);
    Q_INVOKABLE QVariantMap worldSettings() const;
    Q_INVOKABLE bool saveWorldSettings(const QString &profile,const QString &revision,const QVariantMap &patch);
    Q_INVOKABLE bool selectProfile(const QString &id);
    ServerConsole *console(){return runtime_.console();}
    Q_INVOKABLE bool prepare(const QString &label,const QString &version,const QString &family,const QString &build);
    Q_INVOKABLE QVariantMap inspectPrism(const QUrl &folder) const;
    Q_INVOKABLE bool preparePrism(const QUrl &folder,const QString &label,bool unknown,bool config);
    Q_INVOKABLE bool importModrinth(const QUrl &archive);
    Q_INVOKABLE bool prepareContentZip(const QUrl &archive,const QString &label,const QString &version,const QString &family,const QString &build,bool unknown,bool config,bool trustedKubeJs);
    Q_INVOKABLE QVariantMap inspectServerPackCreator(const QUrl &folder) const;
    Q_INVOKABLE bool checkModrinthLink(const QString &url);
    Q_INVOKABLE bool importModrinthLink(const QString &url);
    Q_INVOKABLE void clearModrinthLink();
    Q_INVOKABLE bool cancel();
    Q_INVOKABLE bool start(bool explicitEula);
    Q_INVOKABLE bool rememberEula();
    Q_INVOKABLE bool stop();
signals:
    void addonImportChanged();
    void addonCatalogChanged();
    void curseForgeChanged();
    void restoreChanged();
    void backupChanged();
    void playerAccessChanged();
    void changed();
private:
    ServerRestore::State restore_;
    void setupRestore();
    void recoverRestores();
    ServerBackup::State backup_;
    void setupBackup();
    void backupReply(const QString &line,bool afterWrite);
    void backupTick();
    void backupWorkerDone();
    bool sendBackupCommand(PlayerAdmin::Command cmd,const QString &phase);
    void resumeSaving(const QString &problem={});
    void archiveBackup();
    void finishBackup(const QString &code,const QString &message);
    void setupPlayers();
    QVariantMap dispatchPlayer(const QString &profile,const QString &run,const QString &revision,
                               PlayerAdmin::Command cmd,const QString &action,const QString &name);
    void resetPlayers();
    void playerOutput(const QString &line,bool afterWrite);
    void checkPlayers();
    bool supportsPlayers() const;
    void finishPlayers(const QString &state,const QString &code);
    PlayerAdmin::State players_;
    struct Profile {
        QString id,dir,name,profileBuild,profileFamily,forge,forgeFamily,paper;
        PaperServer::Family paperFamily=PaperServer::Family::Paper;
        QByteArray metadata;
        QJsonObject version;
        QString error;
        QString loader() const { return !paper.isEmpty()?PaperServer::title(paperFamily):!forge.isEmpty()?forgeFamily:profileBuild.isEmpty()?QStringLiteral("Vanilla"):profileFamily; }
    };
    void load();
    void refreshProfiles();
    Profile readProfile(const QString &id) const;
    void activate(const Profile &profile);
    QString newProfilePath();
    bool saveSelection(const QString &id) const;
    bool rememberedEula() const;
    bool report(const QString &text);
    struct LaunchTrust { QString error; std::optional<FabricProfile::Profile> profile; std::optional<PaperServer::Release> paper; bool forgeVerified=false; };
    bool startVerified(bool explicitEula,const std::optional<FabricProfile::Profile> &fabric,
                       const std::optional<PaperServer::Release> &paper={});
    QString root_,dir_,pendingDir_,pendingName_,selected_,name_,notice_,profileBuild_,profileFamily_,forge_,forgeFamily_,paper_;
    QList<Profile> profiles_;
    VanillaPrepare::Source source_;
    PaperServer::Family paperFamily_=PaperServer::Family::Paper;
    QByteArray metadata_;
    bool consent_=false;
    ServerAddonCatalog::Read addonRead_;
    ContentDownload::Source addonDownload_;
    QFutureWatcher<ServerAddonCatalog::Result> addonCatalogWatcher_;
    std::shared_ptr<ContentTransfer> addonCatalogTask_;
    ServerAddonCatalog::Target addonCatalogTarget() const;
    ServerAddonCatalog::Target addonCatalogScope_;
    QString addonCatalogProfile_,addonCatalogProject_,addonCatalogState_,addonCatalogError_;
    QList<ServerAddonCatalog::Release> addonCatalogPlan_;
    QVariantList addonCatalogRows_;
    QFutureWatcher<ServerAddonImport::Result> addonWatcher_;
    ServerCurseForge::Read cfRead_;
    QFutureWatcher<ServerCurseForge::Result> cfWatcher_;
    std::shared_ptr<ContentTransfer> cfTask_;
    ServerCurseForge::Target cfScope_;
    QString cfProfile_,cfPhase_,cfError_;
    int cfProject_=0;
    QVariantList cfProjects_;
    QList<ServerCurseForge::File> cfReleases_,cfPlan_;
    std::shared_ptr<ServerAddonImport::Batch> addonBatch_;
    bool addonInstalling_=false, addonCatalogInstalling_=false;
    QFutureWatcher<LaunchTrust> launchWatcher_;
    QFutureWatcher<ServerModrinth::Offer> linkWatcher_;
    ServerModrinth::Offer linkOffer_;
    QJsonObject version_;
    QFutureWatcher<VanillaPrepare::Result> watcher_;
    std::shared_ptr<ContentTransfer> task_;
    std::unique_ptr<QLockFile> launchLock_;
    ServerRuntime runtime_;
};
