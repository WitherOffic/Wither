#pragma once
#include <QAbstractListModel>
#include <QString>
#include <QUrl>
#include <QVector>
#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QTimer>
#include "witherscope.h"
#include <QJsonArray>
#include <optional>
#include <atomic>
#include <memory>
#include "ownedpackcatalog.h"
#include "contenttransfer.h"
#include "archiveversionresolver.h"
#include "contentdownload.h"
#include "packmodgraph.h"
#include "packmodupdate.h"
#include "packmodremove.h"

namespace PackShareImport { struct Prepared; }
namespace StagedPackErase { struct Pending; }

class Library final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(uint packOfferRevision READ packOfferRevision NOTIFY packOfferChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(quint32 playtimeRevision READ playtimeRevision NOTIFY playtimeChanged)
    Q_PROPERTY(int total READ total NOTIFY countChanged)
    Q_PROPERTY(int runningJobs READ runningJobs NOTIFY jobsChanged)
    Q_PROPERTY(int queuedJobs READ queuedJobs NOTIFY jobsChanged)
    Q_PROPERTY(int cleaningJobs READ cleaningJobs NOTIFY jobsChanged)
    Q_PROPERTY(bool packRemovalBusy READ packRemovalBusy NOTIFY jobsChanged)
    Q_PROPERTY(bool stagedPackDeletionPending READ stagedPackDeletionPending NOTIFY jobsChanged)
    Q_PROPERTY(QStringList interruptedPackDeletionFolders READ interruptedPackDeletionFolders NOTIFY jobsChanged)
    Q_PROPERTY(QString jobNotice READ jobNotice NOTIFY jobsChanged)
    Q_PROPERTY(bool fixtureMode READ fixtureMode NOTIFY storageChanged)
    Q_PROPERTY(bool readOnly READ readOnly NOTIFY storageChanged)
    Q_PROPERTY(bool archiveInspectBusy READ archiveInspectBusy NOTIFY archiveInspectChanged)
    Q_PROPERTY(bool pendingFileBusy READ pendingFileBusy NOTIFY pendingFileChanged)
    Q_PROPERTY(bool backupBusy READ backupBusy NOTIFY backupChanged)
    Q_PROPERTY(bool cloneBusy READ cloneBusy NOTIFY cloneChanged)
    Q_PROPERTY(bool wpfImportRunning READ wpfImportRunning NOTIFY cloneChanged)
    Q_PROPERTY(QString wpfImportNotice READ wpfImportNotice NOTIFY wpfImportNoticeChanged)
    Q_PROPERTY(bool comparisonBusy READ comparisonBusy NOTIFY comparisonChanged)
    Q_PROPERTY(bool sharedImportBusy READ sharedImportBusy NOTIFY sharedImportChanged)
    Q_PROPERTY(bool packExportBusy READ packExportBusy NOTIFY packExportChanged)
    Q_PROPERTY(bool contentImportBusy READ contentImportBusy NOTIFY contentImportChanged)
public:
    enum Role { PackId = Qt::UserRole + 1, Name, Minecraft, Loader, LoaderVersion, Memory, Provider, Prepared, Played, Cover, JobStage, JobProgress, JobText, JobBadge, ImportKey, LastLaunch, Favorite };
    explicit Library(QObject *parent = nullptr) : QAbstractListModel(parent) {}
    bool load(const QString &path);
    bool setOwnedPath(const QString &path);
    QString playtimeKey(const QString &id) const;
    void setServerPackTimes(const QHash<QString,qint64> &times);
    quint32 playtimeRevision() const {return playtimeRevision_;}
    Q_SIGNAL void playtimeChanged();
    void enablePackAutomation(WitherScope scope, std::function<bool()> clientIdle,
                              std::function<bool(const QString &)> prepare);
    Q_INVOKABLE void configurePackAutomation(bool prepare, int updateMode);
    bool takeQueuedPreparation(const QString &id) { const auto normal=autoPrepareQueue_.removeAll(id); return approvedPrepareQueue_.removeAll(id)>0 || normal>0; }
    uint packOfferRevision() const { return packOfferRevision_; }
    Q_INVOKABLE QString dailyPackVersion(const QString &id) const;
    Q_SIGNAL void packOfferChanged();
    using PinnedMetadata=std::function<QByteArray(const QUrl &,qint64,ContentTransfer &)>;
    void setPinnedMetadata(PinnedMetadata source) { pinnedMetadata_=std::move(source); }
    bool importPinnedInvite(const QVariantMap &invite);
    QString exactInvitationPack(const QVariantMap &invite) const;
    void setArchiveVersionResolver(ArchiveVersionResolver source) { archiveVersionResolver_=std::move(source); }
    void setModrinthImportSource(ContentDownload::Source source) { importSource_=std::move(source); }
    bool setModCatalogSource(std::shared_ptr<PackModGraph::Source> metadata,ContentDownload::Source download);
    void enableModUpdates(std::function<bool(const QString &)> editable,PackModUpdate::Metadata testMetadata={}) {
        modUpdateEditable_=std::move(editable); modUpdateMetadata_=std::move(testMetadata);
    }
    Q_INVOKABLE bool canMaintainMods(const QString &id) const;
    Q_INVOKABLE void clearModMaintenance(const QString &id);
    Q_INVOKABLE bool canUpdatePack(const QString &id) const;
    Q_INVOKABLE bool requestModUpdate(const QString &id,const QString &action,const QStringList &selection);
    Q_INVOKABLE bool cancelModUpdate(const QString &id);
    Q_SIGNAL void modUpdateFinished(const QString &id,const QString &action,const QVariantMap &result);
    Q_INVOKABLE bool openLocalLibrary();
    Q_INVOKABLE bool openFile(const QUrl &file);
    Q_INVOKABLE bool comparePacks(const QString &id,const QString &otherId,const QUrl &zip);
    Q_INVOKABLE bool cancelComparison(const QString &id);
    Q_INVOKABLE QVariantMap comparisonStatus(const QString &id) const;
    bool comparisonBusy() const { return bool(comparison_); }
    Q_INVOKABLE bool isSharedZip(const QUrl &file) const;
    Q_INVOKABLE QString sharedZipLabel(const QUrl &file) const;
    Q_INVOKABLE bool isLocalPackArchive(const QUrl &file) const;
    Q_INVOKABLE bool inspectLocalArchive(const QUrl &file,bool curseOnly);
    Q_INVOKABLE bool cancelArchiveInspection();
    Q_INVOKABLE bool importOfficialModrinthDrop(const QUrl &file,const QString &rename,const QString &fingerprint,int memoryMiB=4096,int reviewToken=0);
    Q_INVOKABLE bool importInspectedArchive(const QUrl &file,const QString &rename,bool curseOnly,const QString &fingerprint,int memoryMiB=4096,int reviewToken=0);
    Q_INVOKABLE bool importInspectedRawArchive(const QUrl &file,const QString &rename,const QString &fingerprint,
        const QString &game,const QString &loader,const QString &build,int memoryMiB=4096,int reviewToken=0);
    Q_INVOKABLE bool isLocalPackFolder(const QUrl &folder) const;
    Q_INVOKABLE QVariantMap previewLocalPackFolder(const QUrl &folder) const;
    Q_INVOKABLE bool importLocalPackFolder(const QUrl &folder,const QString &rename,const QString &fingerprint,const QString &game,
        const QString &loader,const QString &build,int memoryMiB,int reviewToken=0);
    bool archiveInspectBusy() const { return bool(archiveInspection_); }
    Q_SIGNAL void archiveInspectChanged();
    Q_SIGNAL void archiveInspected(const QUrl &file,const QVariantMap &data,const QString &error);
    Q_INVOKABLE bool importLocalArchive(const QUrl &file,const QString &rename,bool curseOnly);
    Q_INVOKABLE bool importSharedZip(const QUrl &file,const QString &rename);
    QString friendPackRoot() const;
    QString commitFriendPack(const QString &root,const PackShareImport::Prepared &,const QString &rename,int memory);
    Q_INVOKABLE QVariantMap sharedImportStatus(bool english=false) const;
    Q_INVOKABLE bool cancelSharedImport();
    Q_PROPERTY(bool archiveImportSlot READ canQueueArchiveImport NOTIFY sharedImportChanged)
    Q_INVOKABLE bool canQueueArchiveImport() const { return !sharedImport_ && archiveImports_.size() < 2; }
    Q_INVOKABLE QVariantList archiveImportRows(bool english=false) const;
    Q_INVOKABLE bool cancelArchiveImport(const QString &key);
    Q_INVOKABLE bool answerDependencyConsent(const QString &id,bool install);
    bool sharedImportBusy() const { return bool(sharedImport_) || !archiveImports_.isEmpty(); }
    Q_INVOKABLE bool isPackManifest(const QUrl &file) const;
    Q_INVOKABLE QVariantMap inspectManifest(const QUrl &file);
    Q_INVOKABLE QString importManifest(const QUrl &file, const QString &fingerprint, const QString &name,int memoryMiB=4096);
    Q_INVOKABLE QUrl suggestedManifestFile(const QString &id) const;
    Q_INVOKABLE bool exportPackZip(const QString &id,const QUrl &file);
    struct ShareSource { QString root,id; QJsonObject manifest; };
    std::optional<ShareSource> transferablePack(const QString &id) const;
    Q_INVOKABLE QVariantMap packExportStatus(const QString &id) const;
    Q_INVOKABLE bool cancelPackExport(const QString &id);
    bool packExportBusy() const { return bool(packExport_); }
    Q_INVOKABLE bool exportManifest(const QString &id,const QUrl &file);
    Q_INVOKABLE bool openPackFolder(const QString &id);
    Q_INVOKABLE bool auditPackMods(const QString &id);
    Q_INVOKABLE QString packModAuditReport(const QString &id,bool includeFiles) const;
    Q_INVOKABLE bool copyPackModAuditReport(const QString &id,bool includeFiles);
    Q_INVOKABLE bool savePackModAuditReport(const QString &id,bool includeFiles,const QUrl &file);
    Q_INVOKABLE bool cancelPackModAudit(const QString &id);
    Q_SIGNAL void packModAuditFinished(const QString &id,const QVariantMap &result);
    Q_INVOKABLE QVariantMap scanPackContent(const QString &id,int kind);
    Q_INVOKABLE QVariantList orderPackContent(const QVariantList &rows,int kind,int sort) const;
    Q_INVOKABLE QVariantMap inspectLocalJava(const QUrl &folder,int required) const;
    Q_INVOKABLE QVariantMap packJavaSelection(const QString &id) const;
    Q_INVOKABLE bool setPackJavaSelection(const QString &id,const QUrl &folder);
    Q_INVOKABLE QString packReadinessReport(const QString &id) const;
    Q_INVOKABLE bool copyPackReadinessReport(const QString &id);
    Q_INVOKABLE bool savePackReadinessReport(const QString &id,const QUrl &file);
    Q_INVOKABLE bool inspectPackReadiness(const QString &id);
    Q_INVOKABLE bool cancelPackReadiness(const QString &id);
    Q_INVOKABLE QVariantList gameFileRescues(const QString &id) const;
    Q_INVOKABLE bool undoGameFileReplacement(const QString &id,const QString &point);
    Q_INVOKABLE bool replaceDamagedGameFile(const QString &id,const QString &key,const QUrl &source);
    bool runGameFileJob(const QString &id,const QString &key,const QUrl &source,bool replace);
    Q_INVOKABLE bool copyMissingGameFile(const QString &id,const QString &key,const QUrl &source);
    Q_INVOKABLE bool copyMissingGameFolder(const QString &id,const QStringList &keys,const QUrl &folder);
    Q_SIGNAL void packReadinessFolderFinished(const QString &id,const QVariantMap &result);
    Q_SIGNAL void packReadinessFileFinished(const QString &id,bool ok,const QString &message);
    Q_SIGNAL void packReadinessFinished(const QString &id,const QVariantMap &result);
    Q_INVOKABLE QVariantMap packShaderOptions(const QString &id,const QString &kind) const;
    Q_INVOKABLE bool savePackShaderOptions(const QString &id,const QString &kind,const QString &revision,const QString &name);
    Q_INVOKABLE QVariantMap packGameOptions(const QString &id) const;
    Q_INVOKABLE bool savePackResourceOptions(const QString &id,const QString &revision,const QString &filesRevision,const QStringList &selected);
    Q_INVOKABLE bool restorePackGameOptions(const QString &id,const QString &currentRevision,const QString &backupRevision);
    Q_INVOKABLE bool savePackAdvancedOptions(const QString &id,const QString &revision,const QVariantMap &changes);
    Q_INVOKABLE bool savePackGameOptions(const QString &id,const QString &revision,const QVariantMap &changes);
    Q_INVOKABLE quint32 requestContentLabels(const QString &id,int kind);
    Q_INVOKABLE bool togglePackMod(const QString &id,const QString &fileName);
    Q_INVOKABLE bool openPackContentFolder(const QString &id,int kind);
    Q_INVOKABLE bool openPackContentArchive(const QString &id,int kind);
    Q_INVOKABLE bool openPackWorldFolder(const QString &id,const QString &name);
    Q_INVOKABLE QVariantList scanContentArchive(const QString &id,int kind);
    Q_INVOKABLE bool movePackContent(const QString &id,int kind,const QString &name,bool restore);
    Q_INVOKABLE QVariantList scanWorldArchive(const QString &id);
    Q_INVOKABLE bool movePackWorld(const QString &id,const QString &name,bool restore);
    Q_INVOKABLE bool importPackContent(const QString &id,int kind,const QUrl &file);
    Q_INVOKABLE bool searchModrinthContent(const QString &id,int kind,const QString &query,int page);
    Q_INVOKABLE bool searchCachedMods(const QString &id,const QString &query,int page);
    Q_INVOKABLE void clearModrinthSearch(const QString &id,int kind);
    Q_SIGNAL void modrinthSearchFinished(const QString &id,int kind,const QVariantMap &result);
    Q_SIGNAL void modrinthThumbnailsFinished(const QString &id,int kind,const QVariantMap &images);
    Q_INVOKABLE bool beginModrinthPreview(const QString &id,int kind,const QString &url);
    Q_INVOKABLE bool beginCachedModPreview(const QString &id,const QString &project,const QString &version,const QString &digest);
    Q_INVOKABLE void clearModrinthPreview(const QString &id,int kind);
    Q_INVOKABLE bool loadModrinthImage(const QString &id,int kind,int index);
    Q_SIGNAL void modrinthImageFinished(const QString &id,int kind,int index,const QString &image);
    Q_INVOKABLE bool installModrinthPreview(const QString &id,int kind,const QString &version);
    Q_SIGNAL void modrinthPreviewFinished(const QString &id,int kind,const QVariantMap &result);
    Q_INVOKABLE bool beginModrinthModReview(const QString &id,const QString &version);
    Q_INVOKABLE void clearModrinthModReview();
    Q_SIGNAL void modrinthModReviewFinished(const QString &id,const QString &version,const QVariantMap &result);
    Q_INVOKABLE bool importModrinthContent(const QString &id,int kind,const QString &link);
    Q_INVOKABLE bool importWorldFromGitHub(const QString &id,const QString &link);
    Q_INVOKABLE bool importPackFolder(const QString &id,int kind,const QUrl &folder);
    Q_INVOKABLE bool beginWorldZipPreview(const QString &id,const QUrl &file);
    Q_INVOKABLE void clearWorldZipPreview(const QString &id);
    Q_INVOKABLE bool installPreviewedWorldZip(const QString &id);
    Q_SIGNAL void worldZipPreviewFinished(const QString &id,const QVariantMap &result);
    Q_INVOKABLE QVariantMap contentTransferStatus(const QString &id,int kind) const;
    Q_INVOKABLE bool cancelContentImport(const QString &id,int kind);
    bool contentImportBusy() const { return contentImportBusy_; }
    QString ensurePackFolder(const QString &id);
    bool fixtureMode() const { return !catalog_.has_value(); }
    bool readOnly() const { return !fixtureMode() && (external_ || blocked_); }
    Q_INVOKABLE QVariantMap cursePackFiles(const QString &id) const;
    Q_INVOKABLE bool copyCursePackFiles(const QString &id,int project,int file);
    Q_INVOKABLE bool openCurseProject(const QString &id,int project,int file);
    Q_INVOKABLE QVariantMap pendingPackFiles(const QString &id) const;
    Q_INVOKABLE QVariantList pendingRepairPoints(const QString &id) const;
    Q_INVOKABLE bool rollbackPendingRepair(const QString &id,const QString &point);
    Q_INVOKABLE bool repairPendingFile(const QString &id,const QString &key,const QUrl &file);
    Q_INVOKABLE bool verifyInstalledPendingFiles(const QString &id);
    Q_INVOKABLE bool installPendingFolder(const QString &id,const QUrl &folder);
    Q_INVOKABLE bool downloadPendingModrinth(const QString &id);
    Q_INVOKABLE bool installPendingFile(const QString &id,const QString &key,const QUrl &file);
    Q_INVOKABLE bool cancelPendingFile(const QString &id);
    bool pendingFileBusy() const { return bool(pending_); }
    Q_SIGNAL void pendingFileChanged();
    Q_SIGNAL void pendingFileFinished(const QString &id,bool ok,const QString &message);
    Q_INVOKABLE QVariantMap localPackHistory(const QString &id) const;
    Q_SIGNAL void packHistoryChanged(const QString &id);
    Q_INVOKABLE void runDailyBackups();
    Q_INVOKABLE bool savePackSettingsWithBackups(const QString &id,const QString &name,int memory,int days);
    Q_INVOKABLE bool savePackSettings(const QString &id,const QString &name,int memory);
    bool replacePackLoaderBuild(const QString &id,const QString &game,const QString &loader,
                                const QString &expectedBuild,const QString &nextBuild);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    QString error() const { return error_; }
    int count() const { return static_cast<int>(visible_.size()); }
    int total() const { return static_cast<int>(packs_.size()); }
    Q_INVOKABLE void setFilter(int mode);
    Q_INVOKABLE void setSort(int mode);
    void recordClientLaunch(const QString &id);
    Q_INVOKABLE bool setFavorite(const QString &id,bool favorite);
    Q_INVOKABLE QVariantMap recentPreview() const;
    Q_INVOKABLE QVariantMap activePack(const QString &id) const;
    QJsonObject gameInvitationPack(const QString &id) const;
    Q_INVOKABLE QVariantMap previewPack(const QString &id) const;
    QString archiveLaunchWarningRevision(const QString &id) const;
    bool acceptArchiveLaunchWarning(const QString &id,const QString &revision);
    Q_INVOKABLE QVariantList previewPacksExcept(const QString &id) const;
    Q_INVOKABLE QVariantList backupList(const QString &id) const;
    Q_INVOKABLE bool openBackupFolder(const QString &id);
    Q_INVOKABLE bool recoveryAvailable(const QString &id) const { return id==recoveryId_ && !recoveryPath_.isEmpty() && !readOnly(); }
    Q_INVOKABLE bool openRecoveryFolder(const QString &id);
    Q_INVOKABLE bool restoreBackup(const QString &id,const QString &key);
    Q_INVOKABLE bool manageBackup(const QString &id,const QString &key);
    Q_INVOKABLE bool cancelBackup(const QString &id);
    Q_INVOKABLE QVariantMap backupStatus(const QString &id) const;
    bool backupBusy() const { return bool(backup_); }
    Q_SIGNAL void backupChanged();
    Q_SIGNAL void backupFinished(const QString &id,bool ok,const QString &message);
    Q_INVOKABLE QString suggestCloneName(const QString &id) const;
    Q_INVOKABLE bool clonePack(const QString &id,const QString &name,bool worlds);
    Q_INVOKABLE bool cancelClone(const QString &id);
    Q_INVOKABLE QVariantMap cloneStatus(const QString &id) const;
    QVariantMap wpfLibraryPreview(const QString &source) const;
    bool importWpfLibrary(const QString &source,const QString &token);
    void startWpfUpgradeImport(const QString &source);
    bool wpfImportRunning() const { return clone_ && cloneId_ == "wpf-migration"; }
    QString wpfImportNotice() const { return wpfImportNotice_; }
    Q_INVOKABLE QString wpfImportStatus() const;
    Q_INVOKABLE bool cancelWpfImport() { return cancelClone(QStringLiteral("wpf-migration")); }
    Q_SIGNAL void wpfImportNoticeChanged();
    Q_SIGNAL void wpfLibraryImported(bool ok,int count,const QString &message);
    bool cloneBusy() const { return bool(clone_); }
    Q_SIGNAL void cloneChanged();
    Q_SIGNAL void cloneFinished(const QString &id,const QString &cloneId,const QString &message);
    Q_INVOKABLE QString clonePreview(const QString &id, const QString &name);
    Q_INVOKABLE bool removePreview(const QString &id, bool deleteFiles=false);
    Q_INVOKABLE bool canTrashPackFiles(const QString &id) const;
    Q_INVOKABLE QStringList packRemovalPaths(const QString &id) const;
    Q_INVOKABLE bool scanPackStorage(const QString &id);
    Q_INVOKABLE bool cleanPackStorage(const QString &id, const QVariantList &confirmed);
    Q_INVOKABLE bool removePackPermanently(const QString &id, const QStringList &expected);
    Q_INVOKABLE QString trashPackPath(const QString &id) const;
    Q_INVOKABLE bool coverPreview(const QString &id, const QString &cover);
    Q_INVOKABLE void search(const QString &query);
    Q_INVOKABLE QString addPreviewPack(const QString &name, const QString &game, const QString &loader,
                                       const QString &build, const QString &provider, bool prepare);
    Q_INVOKABLE QString createPackWithMemory(const QString &name,const QString &game,const QString &loader,
                                             const QString &build,int memoryMiB,bool prepare);
    Q_INVOKABLE bool preparePreview(const QString &id);
    Q_INVOKABLE bool cancelPreview(const QString &id);
    Q_INVOKABLE void advancePreview();
    Q_INVOKABLE QString previewArchiveName(const QUrl &file, bool curseOnly) const;
    Q_INVOKABLE QString previewModrinthProject(const QString &url) const;
    Q_INVOKABLE bool searchLiveModpacks(const QString &query,int page);
    Q_INVOKABLE bool inspectLiveModpack(const QString &value,bool fromLink);
    Q_INVOKABLE bool inspectDiscordPack(const QString &project,const QString &release,const QString &sha512);
    Q_INVOKABLE bool installLiveModpack(const QString &version,const QString &rename);
    Q_INVOKABLE bool canCheckPackRelease(const QString &id) const;
    Q_INVOKABLE bool checkPackRelease(const QString &id);
    Q_INVOKABLE bool cancelPackRelease(const QString &id);
    Q_INVOKABLE bool installPackRelease(const QString &id,const QString &version,const QString &rename);
    Q_INVOKABLE bool replacePackRelease(const QString &id,const QString &version);
    Q_SIGNAL void packReleaseChecked(const QString &id,const QVariantMap &result);
    Q_INVOKABLE void clearLiveModpack();
    Q_SIGNAL void liveModpacksFinished(const QVariantMap &result);
    Q_SIGNAL void liveModpackInspected(const QVariantMap &result);
    Q_INVOKABLE QVariantList installationOperations(bool english=false) const;
    int runningJobs() const;
    int queuedJobs() const;
    int cleaningJobs() const;
    bool stagedPackDeletionPending() const;
    QStringList interruptedPackDeletionFolders() const;
    Q_INVOKABLE bool retryStagedPackDeletion();
    bool packRemovalBusy() const { return bool(removalProgress_); }
    QString jobNotice() const { return jobNotice_; }
signals:
    void packStorageScanned(const QString &id,const QVariantMap &report);
    void errorChanged();
    void countChanged();
    void jobsChanged();
    void storageChanged();
    void contentImportChanged();
    void comparisonChanged();
    void comparisonFinished(const QString &id,const QVariantMap &result);
    void sharedImportChanged();
    void sharedImportFinished(const QString &id,const QString &message);
    void reviewedArchiveFinished(int reviewToken,bool success);
    void dependencyConsentRequested(const QString &id,const QString &pack,const QStringList &mods);
    void dependencyConsentClosed(const QString &id);
    void packExportChanged();
    void packExportFinished(const QString &id,bool ok,const QString &message);
    void contentLabelsReady(const QString &id,quint32 revision,const QVariantMap &labels);
    void contentImportFinished(const QString &id,int kind,bool ok,const QString &message);
private:
    QString addPackRecord(const QString &name,const QString &game,const QString &loader,const QString &build,
                          const QString &provider,int memoryMiB,bool prepare);
    enum Stage { Idle, Queued, Preparing, Cancelling, Cleaning, Removing };
    struct Pack {
        QString id, name, minecraft, loader, loaderVersion, provider, cover;
        int memory; bool prepared; qint64 lastLaunch, played;
        Stage stage = Idle;
        int progress = 0;
        quint64 ticket = 0;
        bool temporary = false;
        QString destination;
        QJsonObject manifestSource;
        int backupDays=0;
        QString archiveFormat;
        QString archiveOrigin,archiveRevision,acceptedArchiveRevision;
        bool favorite=false;
        int pendingFiles=0;
        bool switchedRuntime=false;
    };
    std::optional<OwnedPackCatalog> catalog_;
    std::shared_ptr<ContentTransfer> removalProgress_;
    QString removalId_,removalTitle_;
    std::shared_ptr<StagedPackErase::Pending> stagedDeletion_;
    void scheduleStagedPackDeletion();
    void refreshInterruptedPackDeletions();
    QStringList interruptedPackDeletionFolders_;
    bool external_=false, blocked_=false, contentImportBusy_=false;
    struct ModUpdateState {
        PackModUpdate::Scope scope;
        PackModUpdate::Scan scan;
        PackModUpdate::Ticket ticket;
        PackModUpdate::RollbackTicket rollback;
        PackModUpdate::CleanupTicket cleanup;
        PackModRemove::Ticket removal;
        PackModRemove::RestoreTicket restoreRemoved;
        QStringList maintenanceSelection;
        QStringList selected;
    };
    ModUpdateState modUpdates_;
    std::shared_ptr<ContentTransfer> modUpdateTask_;
    std::function<bool(const QString &)> modUpdateEditable_;
    PackModUpdate::Metadata modUpdateMetadata_;
    quint32 modLabelRevision_=0;
    bool commitPackGameOptions(const QString &id,const QString &revision,const QVariantMap &changes,const QStringList *selected=nullptr,const QString &filesRevision={},bool advanced=false);
    std::shared_ptr<ContentTransfer> readiness_;
    QString readinessId_;
    std::shared_ptr<ContentTransfer> modAudit_;
    QString modAuditId_;
    QString modReportId_,modReport_,modReportWithFiles_;
    std::shared_ptr<ContentTransfer> worldZipPreview_;
    QString worldZipPreviewId_;
    QUrl worldZipPreviewFile_;
    QByteArray worldZipPreviewDigest_;
    QString readinessReportId_,readinessReport_;
    QString pendingModId_, pendingModRoot_;
    int pendingLabelKind_=0;
    std::shared_ptr<std::atomic_bool> activeModLabels_;
    std::shared_ptr<ContentTransfer> comparison_;
    QString comparisonId_;
    std::shared_ptr<ContentTransfer> clone_;
    QString cloneId_;
    std::shared_ptr<ContentTransfer> backup_;
    QString backupId_;
    std::shared_ptr<ContentTransfer> archiveInspection_;
    static void assignDefaultCovers(QVector<Pack> &packs);
    bool importLocalArchiveImpl(const QUrl &file,const QString &rename,bool curseOnly,const QByteArray &fingerprint,const QVariantMap &invite={},bool catalogue=false,
        const QString &rawGame={},const QString &rawLoader={},const QString &rawBuild={},bool exclusive=false,bool officialDrop=false,int memoryMiB=4096,bool folder=false,int reviewToken=0);
    std::shared_ptr<ContentTransfer> pending_;
    QString pendingId_;
    bool runPendingFileJob(const QString &id,const QString &key,const QUrl &file,bool verify,bool repair=false,bool rollback=false,bool downloadExact=false);
    QHash<QString,QDateTime> dailyAttempt_;
    QString recoveryId_, recoveryPath_;
    void pumpPackAutomation();
    QString packCheckKey(const Pack &pack) const;
    std::optional<WitherScope> packAutomationScope_;
    std::function<bool()> packClientIdle_;
    std::function<bool(const QString &)> autoPrepareStart_;
    QTimer packAutomationTimer_;
    QStringList autoPrepareQueue_, approvedPrepareQueue_;
    QHash<QString,qint64> releaseFailures_;
    QHash<QString,QVariantMap> dailyReleaseResults_;
    std::shared_ptr<ContentTransfer> dailyReleaseTask_;
    bool autoPrepareOn_=false, dailyReleaseOn_=false;
    uint packOfferRevision_=0;
    bool inspectCatalogRelease(const QString &project,const QString &version,const QJsonObject &expected={});
    PinnedMetadata pinnedMetadata_;
    std::shared_ptr<ContentTransfer> liveModpackTask_;
    QHash<QString,QVariantMap> liveModpackPins_;
    QString liveModpackTitle_;
    std::shared_ptr<ContentTransfer> releaseCheck_;
    QString releaseOwner_,releaseGame_,releaseLoader_;
    QJsonObject releaseInstalled_;
    QVariantMap releaseOffered_;
    std::shared_ptr<ContentTransfer> sharedImport_;
    struct ArchiveImportJob { QString key, title; std::shared_ptr<ContentTransfer> transfer; };
    QList<ArchiveImportJob> archiveImports_;
    QHash<QString,std::shared_ptr<std::atomic_int>> dependencyConsents_;
    ContentDownload::Source importSource_;
    ArchiveVersionResolver archiveVersionResolver_;
    QString packExportId_;
    std::shared_ptr<ContentTransfer> packExport_;
    std::shared_ptr<ContentTransfer> modrinthSearch_;
    QString modrinthSearchId_;
    int modrinthSearchKind_=0;
    void startModrinthThumbnails();
    bool previewModrinth(const QString &id,int kind,const QString &url,const QByteArray &cachedDigest);
    std::shared_ptr<ContentTransfer> modrinthThumbnails_;
    QVariantMap modrinthThumbnailQueue_;
    QSet<QString> modrinthThumbnailSeen_;
    std::shared_ptr<ContentTransfer> modrinthPreview_;
    QString modrinthPreviewId_,modrinthPreviewKey_,modrinthPreviewGame_,modrinthPreviewLoader_;
    std::shared_ptr<ContentTransfer> modrinthModReview_;
    std::shared_ptr<PackModGraph::Source> catalogSource_;
    ContentDownload::Source modDownload_;
    PackModGraph::Ticket modTicket_;
    QString reviewedVersion_;
    int modrinthPreviewKind_=0;
    QVariantList modrinthPreviewRows_,modrinthGallery_;
    std::shared_ptr<ContentTransfer> modrinthImage_;
    QString contentImportId_;
    int contentImportKind_=0;
    std::shared_ptr<ContentTransfer> contentTransfer_;
    QString curseInstance(const QString &id) const;
    void startModLabels();
    void rememberPackAction(const QString &id,const QString &event);
    bool installReviewedMod(const QString &id,const QString &version);
    enum class ContentSource { Local, GitHubWorld, Modrinth };
    bool startContentImport(const QString &id,int kind,const QUrl &file,bool directory,const QByteArray &previewDigest={},ContentSource source=ContentSource::Local);
    bool loadRows(const QJsonArray &rows);
    bool commitCatalog(QVector<Pack> next,bool autoPrepare=true);
    bool announce(QString message);
    QVariantMap describe(const Pack &p) const;
    static QString playtimeKey(const Pack &p);
    qint64 played(const Pack &p) const;
    QHash<QString,qint64> serverPackTimes_;
    quint32 playtimeRevision_=0;
    void fillSlots();
    void notifyRows();
    QString jobNotice_;
    QString wpfImportNotice_;
    quint64 wpfNoticeRevision_=0;
    void showWpfImportNotice(QString message);
    quint64 nextTicket_ = 0;
    bool fail(QString reason);
    void rebuild();
    QVector<Pack> packs_;
    QVector<int> visible_;
    QString query_, error_;
    int filter_ = 0, sort_ = 0;
};

