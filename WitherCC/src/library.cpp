#include "archivetransfernotice.h"
#include "pendingpackerase.h"
#include "localpackfolder.h"
#include "library.h"
#include "installmeter.h"
#include "packfiles.h"
#include <QDesktopServices>
#include "packcontentfiles.h"
#include "modrinthcontent.h"
#include "modrinthlocalcatalog.h"
#include "packmodreview.h"
#include "packmodinstall.h"
#include "packmodrecovery.h"
#include "packsharezip.h"
#include "packshareimport.h"
#include "packcomparison.h"
#include "packclone.h"
#include "wpflibraryimport.h"
#include "packbackup.h"
#include "packrestore.h"
#include "packhistory.h"
#include "packexternalimport.h"
#include "pinnedmodpack.h"
#include "modpackcatalog.h"
#include "packreleaseinplace.h"
#include "packpending.h"
#include "packexactrecovery.h"
#include "packcurselist.h"
#include "packgameoptions.h"
#include "packshaders.h"
#include "packreadiness.h"
#include "packshareruntime.h"
#include "packjavaselection.h"
#include "packgamerepair.h"
#include "packreadinessreport.h"
#include "packmodauditreport.h"
#include <QGuiApplication>
#include <QClipboard>
#include <QCryptographicHash>
#include <QFutureWatcher>
#include <QPointer>
#include <QThread>
#include <QDeadlineTimer>
#include <utility>
#include <QtConcurrentRun>
#include "packstorage.h"
#include <QCollator>
#include <QDateTime>
#include <QLocale>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>

QVariantMap Library::localPackHistory(const QString &id) const {
    if(fixtureMode() || readOnly() ||
       std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &pack){return pack.id==id;})) return {{"available",false}};
    return PackHistory::display(catalog_->directory(),id);
}
void Library::rememberPackAction(const QString &id,const QString &event) {
    if(fixtureMode() || readOnly()) return;
    if(PackHistory::append(catalog_->directory(),id,event)) emit packHistoryChanged(id);
}

bool Library::setOwnedPath(const QString &path) {
    if(packRemovalBusy()) return false;
    if(archiveInspectBusy() || comparisonBusy() || cloneBusy() || backupBusy() || pendingFileBusy() || sharedImportBusy() || packExportBusy() || contentImportBusy_) return false;
    clearModrinthPreview(modrinthPreviewId_,modrinthPreviewKind_);
    clearModrinthSearch(modrinthSearchId_,modrinthSearchKind_);
    recoveryId_.clear(); recoveryPath_.clear(); dailyAttempt_.clear();
    autoPrepareQueue_.clear(); dailyReleaseResults_.clear(); releaseFailures_.clear();
    if(dailyReleaseTask_) dailyReleaseTask_->cancel();
    dailyReleaseTask_.reset();
    ++packOfferRevision_; emit packOfferChanged();
    modUpdates_={};
    clearLiveModpack();
    if(releaseCheck_) releaseCheck_->cancel();
    releaseCheck_.reset(); releaseOwner_.clear(); releaseOffered_.clear();
    catalog_.emplace(path);
    if(!openLocalLibrary()) return false;
    const auto root=catalog_->directory();
    const auto instances=QDir(root).filePath("instances");
    if(QDir::isAbsolutePath(root) && PackFiles::plainDirectoryTree(root))
    {
        QStringList ids;
        for(const auto &pack:packs_) if(PackFiles::isCanonicalId(pack.id)) ids.append(pack.id);
        QThreadPool::globalInstance()->start([root,instances,ids]{
            ImportStage::recover(root,{".wither-invite-", ".wither-receive-"});
            ImportStage::recover(instances,{".withercc-import-"});
            for(const auto &id:ids) {
                const auto folder=PackFiles::instancePath(root,id);
                if(folder.isEmpty() || !PackFiles::plainDirectoryTree(folder)) continue;
                QStringList prefixes{".vanilla-"};
#ifdef Q_OS_WIN
                prefixes.append(".forge-client-");
#endif
                ImportStage::recover(folder,prefixes);
            }
        });
    }
    return true;
}

bool Library::openLocalLibrary() {
    if(!catalog_ || packRemovalBusy() || contentImportBusy_ || sharedImportBusy() || comparisonBusy() || cloneBusy() || backupBusy() || pendingFileBusy()) return false;
    external_=false;
    interruptedPackDeletionFolders_.clear();
    QJsonArray rows;
    blocked_=!catalog_->load(rows) || !loadRows(rows);
    if(blocked_) {
        catalog_->protect();
        beginResetModel(); packs_.clear(); rebuild(); endResetModel(); emit countChanged();
        announce(catalog_->error().isEmpty()?error_:catalog_->error());
    } else {
        for(const auto &pack:std::as_const(packs_)) {
            if(PackReleaseInPlace::recover(catalog_->directory(),pack.id,pack.manifestSource)) continue;
            catalog_->protect();blocked_=true;
            announce(tr("Не удалось восстановить прерванное обновление сборки %1. Резервные файлы оставлены на месте.").arg(pack.name));
            emit storageChanged();
            return false;
        }
        int restored = 0, blocked = 0, cleaned = 0;
        for (const auto &pack : std::as_const(packs_)) {
            const auto outcome = PackModInstall::recover(catalog_->directory(),pack.id);
            if (!outcome.ok()) ++blocked;
            else if (outcome.code == "cleaned") ++cleaned;
            else if (outcome.code != "clean") ++restored;
        }
        if (blocked) announce(tr("Не удалось завершить операции с модами для %1 сборок. Проверь журналы.").arg(blocked));
        else if (cleaned) announce(tr("Завершена прерванная очистка резервных копий модов в сборках (%1).").arg(cleaned));
        else if (restored) announce(tr("После прерывания проверена установка модов в сборках (%1).").arg(restored));
    }
    refreshInterruptedPackDeletions();
    emit storageChanged();
    return !blocked_;
}

bool Library::openFile(const QUrl &file) {
    if(contentImportBusy_ || packRemovalBusy() || sharedImportBusy() || comparisonBusy() || cloneBusy() || backupBusy() || pendingFileBusy() || !file.isLocalFile() || !file.host().isEmpty()) return false;
    if(!load(file.toLocalFile())) return false;
    if(!fixtureMode()) { external_=true; emit storageChanged(); emit jobsChanged(); }
    return true;
}

bool Library::isPackManifest(const QUrl &file) const {
    if(!file.isLocalFile() || !file.host().isEmpty()) return false;
    const auto path=file.toLocalFile();
    return path.endsWith(".with",Qt::CaseInsensitive) || path.endsWith(".withmine.json",Qt::CaseInsensitive);
}

bool Library::comparePacks(const QString &id,const QString &otherId,const QUrl &zip) {
    const bool archive=!zip.isEmpty();
    if(fixtureMode() || readOnly() || comparisonBusy() || cloneBusy() || backupBusy() || pendingFileBusy() || sharedImportBusy() || packExportBusy() ||
       contentImportBusy_ || !PackFiles::isCanonicalId(id) ||
       (archive?!isSharedZip(zip):id==otherId || !PackFiles::isCanonicalId(otherId)))
        return announce(tr("Выбери другую локальную сборку или ZIP Wither; дождись завершения текущего переноса."));
    const auto picked=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;});
    const auto other=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==otherId && p.stage==Idle;});
    if(picked==packs_.cend() || (!archive && other==packs_.cend())) return announce(tr("Одна из сборок больше не доступна."));
    const auto label=archive?QVariantMap{}:describe(*other);
    const auto root=catalog_->directory();
    const auto transfer=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,id,transfer]{
        const auto result=transfer->cancelled()?QVariantMap{{"error",PackComparison::cancelled()}}:watcher->result();
        watcher->deleteLater();
        comparison_.reset(); comparisonId_.clear(); emit comparisonChanged();
        announce(result.value("error",tr("Сравнение сборок завершено.")).toString());
        if(!result.contains("error")) rememberPackAction(id,"compare");
        emit comparisonFinished(id,result);
    });
    comparison_=transfer; comparisonId_=id; emit comparisonChanged();
    watcher->setFuture(QtConcurrent::run([root,archive,id,otherId,zip,label,transfer]{
        const auto game=[&](const QString &key) {
            const auto directory=PackFiles::ensureFolder(root,key,false);
            return directory.isEmpty()?QString{}:QDir(directory).filePath("game");
        };
        const auto mine=game(id);
        if(mine.isEmpty() || !PackFiles::plainDirectoryTree(mine)) return QVariantMap{{"error",
            QStringLiteral("У выбранной сборки пока нет локальной папки игры.")}};
        if(!archive) return PackComparison::run(mine,game(otherId),label,*transfer);
        const auto staged=PackShareImport::read(root,zip.toLocalFile(),{}, {},*transfer);
        if(!staged.error.isEmpty()) return QVariantMap{{"error",staged.error}};
        return PackComparison::run(mine,staged.stage->filePath("instance/game"),
            {{"name",staged.name},{"game",staged.game},{"loader",staged.loader},{"build",staged.build}},*transfer);
    }));
    return true;
}
bool Library::cancelComparison(const QString &id) {
    if(!comparison_ || comparisonId_!=id || !comparison_->cancel()) return false;
    emit comparisonChanged(); return true;
}
QVariantMap Library::comparisonStatus(const QString &id) const {
    if(!comparison_ || comparisonId_!=id) return {};
    const auto &work=*comparison_;
    const auto expected=work.expected.load(),copied=work.copied.load();
    return {{"active",true},{"cancelling",work.cancelled()},{"total",expected},
            {"fraction",expected>0?qBound(0.0,double(copied)/double(expected),1.0):0.0}};
}

bool Library::isSharedZip(const QUrl &file) const {
    return file.isLocalFile() && file.host().isEmpty() && !file.toLocalFile().startsWith("//") &&
           !file.toLocalFile().startsWith("\\\\") && QDir::isAbsolutePath(file.toLocalFile()) &&
           file.toLocalFile().endsWith(".zip",Qt::CaseInsensitive);
}
QString Library::sharedZipLabel(const QUrl &file) const {
    return isSharedZip(file)?QFileInfo(file.toLocalFile()).fileName():QString{};
}
static QVariantMap archiveTransferStatus(const ContentTransfer &t,bool english) {
    const auto expected=t.expected.load(),copied=t.copied.load();
    const auto locale=QLocale(english?QLocale::English:QLocale::Russian);
    return {{"cancelling",t.cancelled()},{"finishing",t.phase.load()==ContentTransfer::Committing},
            {"downloading",t.downloading.load()},{"verifying",t.verifying.load()},{"step",ArchiveTransferNotice::step(t,english)},
            {"progressText",InstallMeter::fraction(t)>=0?ArchiveTransferNotice::progress(copied,expected,locale,english):QString{}},
            {"label",locale.formattedDataSize(copied)},{"totalLabel",locale.formattedDataSize(expected)},
            {"networkBytes",t.networkBytes.load()},{"total",expected},
            {"fraction",expected>0?qBound(0.0,double(copied)/double(expected),1.0):0.0}};
}
QVariantMap Library::sharedImportStatus(bool english) const {
    if(sharedImport_) return archiveTransferStatus(*sharedImport_,english);
    return archiveImports_.size()==1?archiveTransferStatus(*archiveImports_.front().transfer,english):QVariantMap{};
}
QVariantList Library::archiveImportRows(bool english) const {
    QVariantList result;
    for(const auto &job:archiveImports_) {
        auto row=archiveTransferStatus(*job.transfer,english);
        row.insert("key",job.key);
        row.insert("title",job.title);
        result.append(row);
    }
    return result;
}
bool Library::cancelArchiveImport(const QString &key) {
    for(const auto &job:archiveImports_) if(job.key==key && job.transfer->cancel()) {
        emit sharedImportChanged();
        return true;
    }
    return false;
}
bool Library::cancelSharedImport() {
    // Legacy callers may cancel only when there is a single unambiguous archive.
    if(!sharedImport_) return archiveImports_.size()==1 && cancelArchiveImport(archiveImports_.front().key);
    if(!sharedImport_->cancel()) return false;
    emit sharedImportChanged(); return true;
}
bool Library::isLocalPackArchive(const QUrl &file) const {
    if(isSharedZip(file)) return true;
    const auto path=file.toLocalFile();
    return file.isLocalFile() && file.host().isEmpty() && !path.startsWith("//") && !path.startsWith("\\\\") &&
        QDir::isAbsolutePath(path) && path.endsWith(".mrpack",Qt::CaseInsensitive);
}
bool Library::importSharedZip(const QUrl &file,const QString &rename) {
    return importLocalArchive(file,rename,false);
}
QString Library::friendPackRoot() const {
    if(fixtureMode() || readOnly() || archiveInspectBusy() || sharedImportBusy() || comparisonBusy() ||
       cloneBusy() || backupBusy() || pendingFileBusy() || packExportBusy() || contentImportBusy_) return {};
    return catalog_->directory();
}
QString Library::commitFriendPack(const QString &root,const PackShareImport::Prepared &prepared,const QString &rename,int memory) {
    const auto title=rename.simplified();
    if(root.isEmpty() || friendPackRoot()!=root || !prepared.stage || !prepared.stage->isValid() ||
       !prepared.error.isEmpty() || !prepared.format.isEmpty() || prepared.pending)
        {announce(tr("Проверь, что библиотека всё ещё доступна для импорта."));return {};}
    if(title.size()>84 || title.isEmpty() || !PackFiles::plain(rename) ||
       memory<512 || memory>32768 || memory%512!=0)
        {announce(tr("Проверь название сборки и объём памяти."));return {};}
    if(std::any_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p) {
        return WorldZip::portableKey(p.name)==WorldZip::portableKey(title);
    })) {announce(tr("Сборка с таким названием уже есть. Укажи другое название."));return {};}
    const auto instances=QDir(root).filePath("instances");
    const auto stagePath=QFileInfo(prepared.stage->path());
    if(!PackFiles::plainDirectoryTree(instances) || PackFiles::redirected(stagePath) ||
       stagePath.absolutePath()!=instances || !stagePath.fileName().startsWith(".withercc-import-"))
        {announce(tr("Подготовленная папка импорта недоступна."));return {};}
    const auto id=QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto target=PackFiles::newInstancePath(root,id,title), staged=prepared.stage->filePath("instance");
    bool keepReservation=false;
    const auto abandon=qScopeGuard([&]{
        if(!keepReservation) PackFiles::abandonInstanceReservation(root,id,target);
    });
    if(target.isEmpty() || !PackFiles::bindInstanceOwner(staged,id) || !PackShareImport::directoryMove(staged,target))
        {announce(tr("Не удалось создать отдельную папку сборки."));return {};}
    auto rows=packs_;
    rows.append(Pack{id,title,prepared.game,prepared.loader,prepared.build,{},{},memory,false,0,0});
    rows.last().archiveFormat=QStringLiteral("Wither");
    rows.last().archiveOrigin=QStringLiteral("local-archive");
    rows.last().archiveRevision=id;
    if(!commitCatalog(std::move(rows))) {
        if(!PackShareImport::directoryMove(target,staged)) {
            keepReservation=true; // Preserve recoverable instance contents and their path.
            announce(tr("Сборка не добавлена в список; проверенные файлы оставлены в отдельной папке %1.").arg(id));
        }
        return {};
    }
    keepReservation=true;
    rememberPackAction(id,"share-in");
    announce(tr("Сборка друга добавлена в библиотеку."));
    return id;
}
bool Library::cancelArchiveInspection() {
    return archiveInspection_ && archiveInspection_->cancel();
}
bool Library::inspectLocalArchive(const QUrl &file,bool curseOnly) {
    if(fixtureMode() || readOnly() || archiveInspectBusy() || !canQueueArchiveImport() ||
       !isLocalPackArchive(file) || (curseOnly && !isSharedZip(file))) return false;
    const auto root=catalog_->directory();
    const auto kind=curseOnly?2:file.toLocalFile().endsWith(".mrpack",Qt::CaseInsensitive)?1:0;
    const auto transfer=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<PackShareImport::Prepared>(this);
    connect(watcher,&QFutureWatcher<PackShareImport::Prepared>::finished,this,[this,watcher,root,file,transfer]{
        const auto result=watcher->result();
        watcher->deleteLater();
        archiveInspection_.reset();
        emit archiveInspectChanged();
        if(transfer->cancelled() || fixtureMode() || readOnly() || catalog_->directory()!=root) return;
        QVariantMap data;
        if(result.error.isEmpty()) data={{"name",result.name},{"game",result.game},{"loader",result.loader},
            {"build",result.build},{"format",result.format.isEmpty()?"Wither":result.format},
            {"pending",result.pending},{"embedded",result.embedded},{"fingerprint",QString::fromLatin1(result.fingerprint)},
            {"officialModrinthDownloads",result.officialModrinthDownloads}};
        emit archiveInspected(file,data,result.error);
    });
    archiveInspection_=transfer;
    emit archiveInspectChanged();
    watcher->setFuture(QtConcurrent::run([root,path=file.toLocalFile(),kind,transfer,resolve=archiveVersionResolver_]{
        return PackExternalImport::read(root,path,{}, {},*transfer,kind,true,{},{},{},resolve);
    }));
    return true;
}
bool Library::importOfficialModrinthDrop(const QUrl &file,const QString &rename,const QString &fingerprint,int memoryMiB,int reviewToken) {
    static const QRegularExpression hex(QStringLiteral(R"(\A[0-9a-f]{64}\z)"));
    if(!hex.match(fingerprint).hasMatch() || !importSource_ || !file.isLocalFile() || !file.host().isEmpty())
        return announce(tr("Inspect the local Modrinth archive again before downloading."));
    return importLocalArchiveImpl(file,rename,false,fingerprint.toLatin1(),{},false,{},{},{},false,true,memoryMiB,false,reviewToken);
}
bool Library::importInspectedArchive(const QUrl &file,const QString &rename,bool curseOnly,const QString &fingerprint,int memoryMiB,int reviewToken) {
    static const QRegularExpression hex(QStringLiteral("\\A[0-9a-f]{64}\\z"));
    if(!hex.match(fingerprint).hasMatch()) return announce(tr("Сначала проверь архив."));
    return importLocalArchiveImpl(file,rename,curseOnly,fingerprint.toLatin1(),{},false,{},{},{},false,false,memoryMiB,false,reviewToken);
}
bool Library::importInspectedRawArchive(const QUrl &file,const QString &rename,const QString &fingerprint,
                                     const QString &game,const QString &loader,const QString &build,int memoryMiB,int reviewToken) {
    static const QRegularExpression hex(QStringLiteral("\\A[0-9a-f]{64}\\z"));
    LocalPackArchive::Selection selection{game.trimmed(),loader,build.trimmed()};
    if(!hex.match(fingerprint).hasMatch()) return announce(tr("Сначала проверь архив."));
    if(!LocalPackArchive::checked(selection)) return announce(tr("Проверь версии Minecraft и загрузчика."));
    return importLocalArchiveImpl(file,rename,false,fingerprint.toLatin1(),{},false,selection.game,selection.loader,selection.build,false,false,memoryMiB,false,reviewToken);
}
bool Library::isLocalPackFolder(const QUrl &folder) const {
    return !fixtureMode() && !readOnly() && LocalPackFolder::allowedUrl(folder);
}
QVariantMap Library::previewLocalPackFolder(const QUrl &folder) const {
    if(fixtureMode() || readOnly()) return {};
    const auto p=LocalPackFolder::preview(folder);
    if(!p.valid) return {};
    return {{"name",p.name},{"game",p.pinned.game},{"loader",p.pinned.loader},{"build",p.pinned.build},
        {"format",p.pinned.loader.isEmpty()?"LocalFolderManual":"LocalFolder"},{"fingerprint",QString::fromLatin1(p.token)}};
}
bool Library::importLocalPackFolder(const QUrl &folder,const QString &rename,const QString &fingerprint,const QString &game,
                                        const QString &loader,const QString &build,int memoryMiB,int reviewToken) {
    LocalPackArchive::Selection selection{game.trimmed(),loader,build.trimmed()};
    if(!LocalPackFolder::allowedUrl(folder) || !LocalPackArchive::checked(selection))
        return announce(tr("Choose a local Minecraft folder and confirm the exact game and loader versions."));
    return importLocalArchiveImpl(folder,rename,false,fingerprint.toLatin1(),{},false,
        selection.game,selection.loader,selection.build,false,false,memoryMiB,true,reviewToken);
}
bool Library::importLocalArchive(const QUrl &file,const QString &rename,bool curseOnly) {
    return importLocalArchiveImpl(file,rename,curseOnly,{});
}
QString Library::exactInvitationPack(const QVariantMap &invite) const {
    if(fixtureMode() || readOnly() || !invite.value("pinned").toBool()) return {};
    const auto pin=QJsonObject::fromVariantMap(invite.value("source").toMap());
    if(!PackFiles::validSource(pin)) return {};
    for(const auto &pack:packs_) {
        const auto &own=pack.manifestSource;
        const auto path=PackFiles::ensureFolder(catalog_->directory(),pack.id,false);
        if(path.isEmpty()) continue;
        if(pack.stage==Idle && !pack.pendingFiles && pack.minecraft==invite.value("game").toString() &&
           pack.loader==invite.value("loader").toString() && pack.loaderVersion==invite.value("build").toString() &&
           own["Project"]==pin["Project"] && own["Version"]==pin["Version"] &&
           own["Sha512"].toString().compare(pin["Sha512"].toString(),Qt::CaseInsensitive)==0 &&
           PackFiles::plainDirectoryTree(QDir(path).filePath("game"))) return pack.id;
    }
    return {};
}

void Library::clearLiveModpack() {
    if(liveModpackTask_) liveModpackTask_->cancel();
    liveModpackTask_.reset();
    liveModpackPins_.clear();
    liveModpackTitle_.clear();
}
bool Library::searchLiveModpacks(const QString &query,int page) {
    if(fixtureMode() || readOnly() || !pinnedMetadata_ || !importSource_ || sharedImportBusy() ||
       query.size()>100 || page<0 || page>ModpackCatalog::MaxPage) return false;
    clearLiveModpack();
    const auto task=std::make_shared<ContentTransfer>();
    task->activity=ContentTransfer::PackCatalogue;
    liveModpackTask_=task;
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,watcher,[task]{task->cancel();});
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,task]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(liveModpackTask_!=task) return;
        liveModpackTask_.reset();
        if(!task->cancelled()) emit liveModpacksFinished(result);
    });
    watcher->setFuture(QtConcurrent::run([query,page,task,source=pinnedMetadata_] {
        try { return ModpackCatalog::search(source,query,page,*task); }
        catch(...) {return ModpackCatalog::error(QStringLiteral("Не удалось загрузить каталог сборок Modrinth."));}
    }));
    return true;
}
bool Library::inspectLiveModpack(const QString &value,bool fromLink) {
    if(fixtureMode() || readOnly() || !pinnedMetadata_ || !importSource_ || sharedImportBusy()) return false;
    const auto ref=fromLink ? ModpackCatalog::link(value):
        ModrinthContent::id(value)?std::optional<ModpackCatalog::Link>{{value,{}}}:std::nullopt;
    if(!ref) return announce(tr("Нужна HTTPS-ссылка на проект Modrinth или точный ID выпуска."));
    return inspectCatalogRelease(ref->project,ref->version);
}
bool Library::inspectDiscordPack(const QString &project,const QString &release,const QString &sha512) {
    const QJsonObject pin{{"Project",project},{"Version",release},{"Sha512",sha512.toLower()}};
    if(fixtureMode() || readOnly() || !pinnedMetadata_ || !importSource_ || sharedImportBusy() ||
       !ModrinthContent::id(project) || !ModrinthContent::id(release) || !PackFiles::validSource(pin)) return false;
    for(const auto &pack:packs_) if(!pack.pendingFiles && pack.archiveFormat=="Modrinth" && pack.manifestSource==pin)
        return announce(tr("Этот выпуск уже есть в библиотеке: %1.").arg(pack.name));
    return inspectCatalogRelease(project,release,pin);
}
bool Library::inspectCatalogRelease(const QString &project,const QString &version,const QJsonObject &expected) {
    const ModpackCatalog::Link ref{project,version};
    const auto root=catalog_->directory();
    clearLiveModpack();
    const auto task=std::make_shared<ContentTransfer>();
    task->activity=ContentTransfer::PackCatalogue;
    liveModpackTask_=task;
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,watcher,[task]{task->cancel();});
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,task,expected,root]{
        auto result=watcher->result();
        watcher->deleteLater();
        if(liveModpackTask_!=task) return;
        liveModpackTask_.reset();
        if(task->cancelled() || !catalog_ || readOnly() || catalog_->directory()!=root) return;
        if(!expected.isEmpty() && !result.contains("error")) {
            QVariantList exact;
            for(const auto &row:result.value("versions").toList())
                if(QJsonObject::fromVariantMap(row.toMap().value("pin").toMap())==expected) exact.append(row);
            if(exact.size()!=1) result=ModpackCatalog::error(tr("SHA-512 выпуска не совпадает с приглашением Discord. Ничего не скачано."));
            else result["versions"]=exact;
        }
        liveModpackTitle_=result.value("name").toString();
        auto rows=result.value("versions").toList();
        for(auto &row:rows) {
            auto fields=row.toMap();
            const auto pin=fields.take("pin").toMap();
            const auto id=fields.value("id").toString();
            if(PackFiles::validSource(QJsonObject::fromVariantMap(pin)) && pin.value("Version")==id)
                liveModpackPins_.insert(id,pin);
            row=fields;
        }
        result.insert("versions",rows);
        emit liveModpackInspected(result);
    });
    watcher->setFuture(QtConcurrent::run([ref,task,source=pinnedMetadata_] {
        try { return ModpackCatalog::project(source,ref,*task); }
        catch(...) {return ModpackCatalog::error(QStringLiteral("Не удалось проверить выпуски сборки Modrinth."));}
    }));
    return true;
}
void Library::enablePackAutomation(WitherScope scope,std::function<bool()> clientIdle,
                                   std::function<bool(const QString &)> prepare) {
    if(packAutomationScope_ || scope.root.isEmpty()) return;
    packAutomationScope_=std::move(scope);
    packClientIdle_=std::move(clientIdle);
    autoPrepareStart_=std::move(prepare);
    connect(&packAutomationTimer_,&QTimer::timeout,this,&Library::pumpPackAutomation);
    connect(this,&Library::storageChanged,this,[this] {
        QTimer::singleShot(0,this,&Library::pumpPackAutomation);
    });
    connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,this,[this] {
        packAutomationTimer_.stop();
        if(dailyReleaseTask_) dailyReleaseTask_->cancel();
        autoPrepareQueue_.clear();
    });
}

void Library::configurePackAutomation(bool prepare,int updateMode) {
    if(!packAutomationScope_) return;
    const bool daily=updateMode==2;
    if(autoPrepareOn_==prepare && dailyReleaseOn_==daily) return;
    autoPrepareOn_=prepare;
    if(!prepare) autoPrepareQueue_.clear();
    if(dailyReleaseOn_!=daily) {
        dailyReleaseOn_=daily;
        if(!daily && dailyReleaseTask_) {
            dailyReleaseTask_->cancel(); dailyReleaseTask_.reset();
        }
        ++packOfferRevision_; emit packOfferChanged();
    }
    if(!daily && autoPrepareQueue_.isEmpty() && approvedPrepareQueue_.isEmpty()) packAutomationTimer_.stop();
    QTimer::singleShot(0,this,&Library::pumpPackAutomation);
}

QString Library::packCheckKey(const Pack &p) const {
    // Identify the exact source, not a mutable display name.
    const auto data=QJsonDocument(QJsonObject{{"source",p.manifestSource},{"game",p.minecraft},{"loader",p.loader}}).toJson(QJsonDocument::Compact);
    return p.id+"/"+QString::fromLatin1(QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex());
}

QString Library::dailyPackVersion(const QString &id) const {
    if(!dailyReleaseOn_ || !packAutomationScope_ || !canCheckPackRelease(id) ||
       QDir::cleanPath(catalog_->directory())!=QDir::cleanPath(packAutomationScope_->root)) return {};
    for(const auto &p:packs_) if(p.id==id) {
        const auto key=packCheckKey(p);
        auto result=dailyReleaseResults_.value(key);
        if(result.isEmpty()) result=packAutomationScope_->settings().value("packAutoCheck/"+p.id).toMap();
        const auto now=QDateTime::currentMSecsSinceEpoch();
        const auto time=result.value("time").toLongLong();
        if(result.value("key").toString()!=key || time<=0 || time>now || now-time>=86400000) return {};
        const auto version=result.value("offer").toString();
        const auto offered=QJsonObject::fromVariantMap(result.value("pin").toMap());
        if(!PackFiles::validSource(offered) || offered.value("Version").toString()!=version) return {};
        for(const auto &other:packs_) if(other.archiveFormat=="Modrinth" && !other.pendingFiles &&
            other.minecraft==p.minecraft && other.loader==p.loader && other.manifestSource==offered) return {};
        return version;
    }
    return {};
}

void Library::pumpPackAutomation() {
    if(!packAutomationScope_) return;
    const bool owned=!fixtureMode() && !readOnly() &&
        QDir::cleanPath(catalog_->directory())==QDir::cleanPath(packAutomationScope_->root);
    const int interval=(!autoPrepareQueue_.isEmpty() || !approvedPrepareQueue_.isEmpty()) ? 1000 : dailyReleaseOn_ ? 60000 : 0;
    if(!owned || !interval) {packAutomationTimer_.stop();return;}
    if(!packAutomationTimer_.isActive() || packAutomationTimer_.interval()!=interval) packAutomationTimer_.start(interval);
    if(!packClientIdle_ || !packClientIdle_() || sharedImportBusy() || archiveInspectBusy() ||
       comparisonBusy() || cloneBusy() || backupBusy() || pendingFileBusy() || packExportBusy() ||
       contentImportBusy() || releaseCheck_) return;
    while(!approvedPrepareQueue_.isEmpty()) {
        const auto id=approvedPrepareQueue_.takeFirst();
        if(autoPrepareStart_ && autoPrepareStart_(id)) return;
    }
    while(autoPrepareOn_ && !autoPrepareQueue_.isEmpty()) {
        const auto id=autoPrepareQueue_.takeFirst();
        if(autoPrepareStart_ && autoPrepareStart_(id)) return;
    }
    if(!dailyReleaseOn_ || dailyReleaseTask_ || !pinnedMetadata_) return;
    const auto now=QDateTime::currentMSecsSinceEpoch();
    auto prefs=packAutomationScope_->settings();
    for(const auto &pack:packs_) {
        if(!canCheckPackRelease(pack.id) || !ModrinthContent::id(pack.manifestSource.value("Project").toString()) ||
           !ModrinthContent::id(pack.manifestSource.value("Version").toString())) continue;
        const auto key=packCheckKey(pack);
        if(releaseFailures_.value(key)>now) continue;
        auto previous=dailyReleaseResults_.value(key);
        if(previous.isEmpty()) previous=prefs.value("packAutoCheck/"+pack.id).toMap();
        const auto time=previous.value("time").toLongLong();
        if(previous.value("key").toString()==key && time>0 && time<=now && now-time<86400000) continue;
        const auto id=pack.id, game=pack.minecraft, loader=pack.loader;
        const auto pin=pack.manifestSource;
        auto task=dailyReleaseTask_=std::make_shared<ContentTransfer>();
        auto *watcher=new QFutureWatcher<QVariantMap>(this);
        connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,task,id,key]{
            const auto checked=watcher->result();
            watcher->deleteLater();
            if(dailyReleaseTask_!=task) return;
            dailyReleaseTask_.reset();
            if(!dailyReleaseOn_ || task->cancelled() || !canCheckPackRelease(id)) return;
            const auto current=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id;});
            if(current==packs_.cend() || packCheckKey(*current)!=key) return;
            const auto completed=QDateTime::currentMSecsSinceEpoch();
            if(checked.isEmpty() || checked.contains("error")) {
                if(releaseFailures_.size()>=512) releaseFailures_.clear();
                releaseFailures_.insert(key,completed+1200000);
            } else {
                const auto next=checked.value("next").toMap();
                const auto offered=next.value("pin").toMap();
                QVariantMap record{{"key",key},{"time",completed}};
                if(PackFiles::validSource(QJsonObject::fromVariantMap(offered))){
                    record["offer"]=offered.value("Version");
                    record["pin"]=offered;
                }
                if(dailyReleaseResults_.size()>=512) dailyReleaseResults_.clear();
                dailyReleaseResults_.insert(key,record);
                auto storage=packAutomationScope_->settings();
                storage.setValue("packAutoCheck/"+id,record);
                storage.sync();
                ++packOfferRevision_; emit packOfferChanged();
            }
            QTimer::singleShot(500,this,&Library::pumpPackAutomation);
        });
        watcher->setFuture(QtConcurrent::run([task,pin,game,loader,doc=pinnedMetadata_] {
            try {return ModpackCatalog::newer(doc,pin,game,loader,*task);}
            catch(...) {return QVariantMap{};}
        }));
        return;
    }
}

bool Library::canCheckPackRelease(const QString &id) const {
    if(fixtureMode() || readOnly() || !pinnedMetadata_ || !importSource_) return false;
    for(const auto &p:packs_) if(p.id==id)
        return p.stage==Idle && p.archiveFormat=="Modrinth" && !p.pendingFiles &&
               !ModrinthContent::clientLoader(p.loader).isEmpty() && PackFiles::validSource(p.manifestSource);
    return false;
}
bool Library::cancelPackRelease(const QString &id) {
    if(id!=releaseOwner_) return false;
    releaseOffered_.clear();
    return releaseCheck_ && releaseCheck_->cancel();
}
bool Library::checkPackRelease(const QString &id) {
    if(!canCheckPackRelease(id) || sharedImportBusy()) return announce(tr("У этой сборки нет проверенного выпуска Modrinth."));
    const auto it=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id;});
    if(it==packs_.cend()) return false;
    if(releaseCheck_) releaseCheck_->cancel();
    releaseOwner_=id;releaseInstalled_=it->manifestSource;releaseGame_=it->minecraft;releaseLoader_=it->loader;releaseOffered_.clear();
    const auto pin=releaseInstalled_;
    const auto game=releaseGame_,loader=releaseLoader_;
    const auto root=catalog_->directory();
    const auto task=std::make_shared<ContentTransfer>();
    releaseCheck_=task;
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,watcher,[task]{task->cancel();});
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,task,id,pin,game,loader,root]{
        auto result=watcher->result();
        watcher->deleteLater();
        if(releaseCheck_!=task) return;
        releaseCheck_.reset();
        const auto p=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &row){return row.id==id;});
        if(task->cancelled()) result={{"error",tr("Проверка отменена.")}};
        else if(!catalog_ || root!=catalog_->directory() || p==packs_.cend() || p->manifestSource!=pin ||
                p->minecraft!=game || p->loader!=loader || p->stage!=Idle)
            result={{"error",tr("Сборка изменилась. Проверь выпуск заново.")}};
        if(result.isEmpty()) result={{"error",tr("Не удалось сверить выпуск Modrinth.")}};
        if(!result.contains("error")) {
            auto next=result.value("next").toMap();
            releaseOffered_=next.take("pin").toMap();
            if(PackFiles::validSource(QJsonObject::fromVariantMap(releaseOffered_))) {
                for(const auto &row:packs_) if(row.manifestSource==QJsonObject::fromVariantMap(releaseOffered_) &&
                   row.minecraft==game && row.loader==loader && row.archiveFormat=="Modrinth" && !row.pendingFiles) {
                    result.insert("already",row.name);break;
                }
                next.insert("suggested",p->name.left(58)+QStringLiteral(" · ")+next.value("id").toString());
            } else releaseOffered_.clear();
            result.insert("next",next);
        }
        emit packReleaseChecked(id,result);
    });
    watcher->setFuture(QtConcurrent::run([task,pin,game,loader,document=pinnedMetadata_] {
        try {return ModpackCatalog::newer(document,pin,game,loader,*task);}
        catch(...) {return ModpackCatalog::error(QStringLiteral("Не удалось сверить выпуск Modrinth."));}
    }));
    return true;
}
bool Library::installPackRelease(const QString &id,const QString &version,const QString &rename) {
    if(!canCheckPackRelease(id) || releaseCheck_ || id!=releaseOwner_ ||
       releaseOffered_.value("Version")!=version || !PackFiles::validSource(QJsonObject::fromVariantMap(releaseOffered_)))
        return announce(tr("Сначала проверь новый выпуск."));
    const auto p=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &row){return row.id==id;});
    const auto next=QJsonObject::fromVariantMap(releaseOffered_);
    if(p==packs_.cend() || p->manifestSource!=releaseInstalled_ || p->minecraft!=releaseGame_ || p->loader!=releaseLoader_ ||
       std::any_of(packs_.cbegin(),packs_.cend(),[&](const Pack &row){
           return row.manifestSource==next && row.archiveFormat=="Modrinth" && !row.pendingFiles;
       })) return announce(tr("Список сборок изменился или выпуск уже добавлен. Проверь его снова."));
    if(rename.simplified().isEmpty()) return announce(tr("Укажи название новой сборки."));
    return importLocalArchiveImpl({},rename,false,{},QVariantMap{{"source",releaseOffered_},{"game",releaseGame_},{"loader",releaseLoader_}},true,{},{},{},true);
}
bool Library::replacePackRelease(const QString &id,const QString &version) {
    const auto next=QJsonObject::fromVariantMap(releaseOffered_);
    if(!canCheckPackRelease(id) || !canUpdatePack(id) || releaseCheck_ || id!=releaseOwner_ ||
       next["Version"]!=version || !PackFiles::validSource(next) ||
       archiveInspectBusy() || sharedImportBusy() || comparisonBusy() || cloneBusy() || backupBusy() ||
       pendingFileBusy() || packExportBusy() || contentImportBusy_)
        return announce(tr("Сначала проверь обновления. Закрой игру и дождись других операций."));
    const auto p=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &row){return row.id==id;});
    if(p==packs_.cend() || p->manifestSource!=releaseInstalled_ || p->minecraft!=releaseGame_ ||
       p->loader!=releaseLoader_ || next["Project"]!=p->manifestSource["Project"] || next==p->manifestSource)
        return announce(tr("Сборка изменилась. Проверь обновление заново."));
    const auto root=catalog_->directory(), game=p->minecraft, loader=p->loader, title=p->name;
    const auto old=p->manifestSource;
    if(PackReleaseInPlace::present(PackReleaseInPlace::transaction(root,id)))
        return announce(tr("Обновление этой сборки нужно восстановить. Перезапусти Wither."));
    const auto transfer=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<PackReleaseInPlace::Prepared>(this);
    connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,watcher,[transfer]{transfer->cancel();});
    connect(watcher,&QFutureWatcher<PackReleaseInPlace::Prepared>::finished,this,[this,watcher,root,id,game,loader,old,next,transfer]{
        const auto ready=watcher->result();
        watcher->deleteLater();
        QString message=ready.error;
        bool done=false;
        if(transfer->cancelled()) message=ContentTransfer::cancelMessage();
        else if(message.isEmpty()) {
            const auto row=std::find_if(packs_.begin(),packs_.end(),[&](const Pack &p){return p.id==id;});
            if(!catalog_ || root!=catalog_->directory() || !canCheckPackRelease(id) || !canUpdatePack(id) ||
               row==packs_.end() || row->manifestSource!=old || row->minecraft!=game || row->loader!=loader)
                message=tr("Сборка изменилась или занята. Ничего не заменено.");
            else {
                const auto ix=row-packs_.begin();
                message=PackReleaseInPlace::commit(root,id,old,next,ready,*transfer,[&]{
                    auto rows=packs_;auto &updated=rows[ix];
                    updated.manifestSource=next;updated.loaderVersion=ready.build;
                    updated.pendingFiles=0;updated.prepared=false;
                    return commitCatalog(std::move(rows),false);
                });
                done=message.isEmpty();
                if(done) {
                    message=tr("Сборка обновлена на месте. Миры и настройки сохранены, предыдущая версия оставлена в резерве.");
                    releaseOffered_.clear();
                    rememberPackAction(id,"external-in");
                } else if(PackReleaseInPlace::present(PackReleaseInPlace::transaction(root,id))) {
                    catalog_->protect();
                    blocked_=true;
                    emit storageChanged();
                    message=tr("Обновление не удалось завершить. Перезапусти Wither для восстановления; не удаляй резервную папку.");
                }
            }
        }
        sharedImport_.reset();emit sharedImportChanged();
        announce(message);
        emit sharedImportFinished(done?id:QString{},message);
    });
    sharedImport_=transfer;emit sharedImportChanged();
    watcher->setFuture(QtConcurrent::run([root,id,game,loader,title,old,next,transfer,document=pinnedMetadata_,source=importSource_]{
        try {
            const auto prior=PinnedModpack::prepare(root,title,{},old,{},*transfer,document,source,true);
            if(!prior.error.isEmpty()) return PackReleaseInPlace::Prepared{prior.error};
            if(!prior.stage || prior.game!=game || prior.loader!=loader)
                return PackReleaseInPlace::Prepared{PackReleaseInPlace::failure()};
            const auto fresh=PinnedModpack::prepare(root,title,{},next,{{"game",game},{"loader",loader}},*transfer,document,source,true);
            if(!fresh.error.isEmpty()) return PackReleaseInPlace::Prepared{fresh.error};
            if(!fresh.stage) return PackReleaseInPlace::Prepared{PackReleaseInPlace::failure()};
            return PackReleaseInPlace::merge(root,id,prior.stage->filePath("instance"),fresh.stage->filePath("instance"),fresh.build,*transfer);
        } catch(...) {return PackReleaseInPlace::Prepared{PackReleaseInPlace::failure()};}
    }));
    return true;
}

bool Library::installLiveModpack(const QString &version,const QString &rename) {
    if(liveModpackTask_ || !liveModpackPins_.contains(version) || liveModpackTitle_.isEmpty())
        return announce(tr("Сначала выбери точный выпуск из каталога."));
    const auto pin=liveModpackPins_.value(version);
    const auto title=rename.trimmed().isEmpty()?liveModpackTitle_:rename;
    return importLocalArchiveImpl({},title,false,{},QVariantMap{{"source",pin}},true);
}
bool Library::importPinnedInvite(const QVariantMap &invite) {
    const auto pin=QJsonObject::fromVariantMap(invite.value("source").toMap());
    if(!pinnedMetadata_ || !importSource_ || !PackFiles::validSource(pin)) return announce(tr("Ссылка на точный выпуск недоступна."));
    return importLocalArchiveImpl({},invite.value("pack").toString().simplified().left(84),false,{},invite);
}

bool Library::answerDependencyConsent(const QString &id,bool install) {
    const auto answer=dependencyConsents_.value(id);
    if(!answer) return false;
    int pending=0;
    return answer->compare_exchange_strong(pending,install?1:2);
}

bool Library::importLocalArchiveImpl(const QUrl &file,const QString &rename,bool curseOnly,const QByteArray &fingerprint,const QVariantMap &invite,bool catalogue,
                                     const QString &rawGame,const QString &rawLoader,const QString &rawBuild,bool exclusive,bool officialDrop,int memoryMiB,bool folder,int reviewToken) {
    if(memoryMiB<512 || memoryMiB>32768) return announce(tr("Выбери объём памяти от 512 МБ до 32 ГБ."));
    const auto pin=QJsonObject::fromVariantMap(invite.value("source").toMap());
    const bool pinned=PackFiles::validSource(pin);
    if(fixtureMode() || readOnly() || (!pinned && !(folder?LocalPackFolder::allowedUrl(file):isLocalPackArchive(file))) || (curseOnly && !isSharedZip(file)) || archiveInspectBusy() || (exclusive?sharedImportBusy():!canQueueArchiveImport()) || comparisonBusy() || cloneBusy() || backupBusy() || pendingFileBusy() || packExportBusy() || contentImportBusy_)
        return announce(tr("Сейчас нельзя импортировать сборку. Выбери локальный архив и дождись других операций."));
    if(!PackFiles::plain(rename) || rename.simplified().size()>84)
        return announce(tr("Укажи название длиной до 84 символов или оставь название из архива."));
    const auto root=catalog_->directory();
    if(!QDir().mkpath(root) || !PackFiles::plainDirectoryTree(root))
        return announce(tr("Папка библиотеки недоступна."));
    const QFileInfo local(file.toLocalFile());
    auto archivePath=local.canonicalFilePath();
    if(archivePath.isEmpty()) archivePath=local.absoluteFilePath();
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    archivePath=archivePath.toCaseFolded();
#endif
    const auto key=pinned
        ? QStringLiteral("modrinth:")+pin.value("Project").toString()+"/"+pin.value("Version").toString()
        : (folder?QStringLiteral("folder:"):QStringLiteral("archive:"))+archivePath;
    const auto title=rename.simplified().isEmpty()?(folder?local.fileName():local.completeBaseName()):rename.simplified();
    const auto titleKey=WorldZip::portableKey(title);
    for(const auto &job:archiveImports_) if(job.key==key ||
       (!titleKey.isEmpty() && WorldZip::portableKey(job.title)==titleKey))
        return announce(tr("Эта сборка уже импортируется."));
    const auto transfer=std::make_shared<ContentTransfer>();
    transfer->activity=pinned?ContentTransfer::PackCatalogue:folder?ContentTransfer::PackFolder:ContentTransfer::PackArchive;
    auto *watcher=new QFutureWatcher<PackShareImport::Prepared>(this);
    connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,watcher,[transfer]{transfer->cancel();});
    const auto dependencyId=QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto dependencyAnswer=std::make_shared<std::atomic_int>(0);
    connect(watcher,&QFutureWatcher<PackShareImport::Prepared>::finished,this,[this,watcher,root,rename,transfer,pin,pinned,folder,catalogue,exclusive,dependencyId,dependencyAnswer,memoryMiB,reviewToken]{
        if(dependencyConsents_.remove(dependencyId)) emit dependencyConsentClosed(dependencyId);
        const auto prepared=watcher->result();
        watcher->deleteLater();
        QString id;
        QString message=prepared.error;
        const auto title=rename.simplified().isEmpty()?prepared.name:rename.simplified();
        const auto publish=[&]() -> QString {
            if(fixtureMode() || readOnly() || catalog_->directory()!=root || !prepared.stage)
                return tr("Библиотека изменилась во время импорта.");
            if(std::any_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){
                return WorldZip::portableKey(p.name)==WorldZip::portableKey(title);
            })) return tr("Сборка с таким названием уже есть. Укажи другое название.");
            if(!transfer->beginCommit()) return tr("Импорт ZIP отменён. Сборка не добавлена.");
            const auto key=QUuid::createUuid().toString(QUuid::WithoutBraces);
            const auto target=PackFiles::newInstancePath(root,key,title);
            const auto staged=prepared.stage->filePath("instance");
            bool keepReservation=false;
            const auto abandon=qScopeGuard([&]{
                if(!keepReservation) PackFiles::abandonInstanceReservation(root,key,target);
            });
            if(target.isEmpty() || !PackFiles::bindInstanceOwner(staged,key) || !PackShareImport::directoryMove(staged,target)) return tr("Не удалось создать отдельную папку сборки.");
            auto rows=packs_;
            rows.append(Pack{key,title,prepared.game,prepared.loader,prepared.build,{},{},memoryMiB,false,0,0});
            rows.last().archiveFormat=prepared.format.isEmpty()?QStringLiteral("Wither"):prepared.format;
            rows.last().pendingFiles=prepared.pending;
            if(catalogue) rows.last().provider="Modrinth";
            rows.last().manifestSource=pin;
            // The launcher chooses this from the actual route, never from the archive manifest.
            rows.last().archiveOrigin=pinned?QStringLiteral("verified-catalogue"):folder?QStringLiteral("local-folder"):QStringLiteral("local-archive");
            if(!pinned && !folder) rows.last().archiveRevision=key;
            if(!commitCatalog(std::move(rows),dependencyAnswer->load()==0)) {
                if(!PackShareImport::directoryMove(target,staged)) {
                    keepReservation=true; // Preserve recoverable instance contents and their path.
                    return tr("Сборка не добавлена в список. Проверенные файлы оставлены в отдельной папке %1.").arg(key);
                }
                return jobNotice_;
            }
            keepReservation=true;
            id=key;
            if(!prepared.unresolvedMods.isEmpty())
                return tr("Сборка «%1» сохранена, но не удалось подобрать обязательные моды: %2.").arg(title,prepared.unresolvedMods.join(", "));
            if(!prepared.versionConflicts.isEmpty())
                return tr("Сборка «%1» сохранена. Несовместимые версии уже установленных модов: %2. Файлы не заменены.").arg(title,prepared.versionConflicts.join(", "));
            if(prepared.pending>0)
                return tr("Сборка «%1» импортирована. Осталось файлов для скачивания: %2.").arg(title).arg(prepared.pending);
            return tr("Сборка «%1» импортирована.").arg(title);
        };
        if(transfer->cancelled()) message=tr("Импорт ZIP отменён. Сборка не добавлена.");
        else if(message.isEmpty()) message=publish();
        if(!id.isEmpty()) rememberPackAction(id,prepared.format.isEmpty()?"share-in":"external-in");
        if(!id.isEmpty() && dependencyAnswer->load()==1 && prepared.unresolvedMods.isEmpty() && prepared.versionConflicts.isEmpty() && !approvedPrepareQueue_.contains(id))
            { approvedPrepareQueue_.append(id); QTimer::singleShot(0,this,&Library::pumpPackAutomation); }
        if(exclusive) sharedImport_.reset();
        else {
            const auto completed=std::find_if(archiveImports_.cbegin(),archiveImports_.cend(),
                [&](const ArchiveImportJob &job){return job.transfer==transfer;});
            if(completed!=archiveImports_.cend()) {
                const auto offset=completed-archiveImports_.cbegin();
                const int row=count()+int(offset);
                beginRemoveRows({},row,row);
                archiveImports_.removeAt(offset);
                endRemoveRows();
            }
        }
        emit sharedImportChanged();
        announce(message);
        emit sharedImportFinished(id,message);
        if(reviewToken>0) emit reviewedArchiveFinished(reviewToken,!id.isEmpty());
    });
    QSet<QString> names;
    for(const auto &pack:packs_) names.insert(WorldZip::portableKey(pack.name));
    if(exclusive) sharedImport_=transfer;
    else {
        const int row=rowCount();
        beginInsertRows({},row,row);
        archiveImports_.append(ArchiveImportJob{key,title,transfer});
        endInsertRows();
    }
    emit sharedImportChanged();
    const int kind=curseOnly?2:file.toLocalFile().endsWith(".mrpack",Qt::CaseInsensitive)?1:0;
    watcher->setFuture(QtConcurrent::run([root,path=file.toLocalFile(),rename=rename.simplified(),names=std::move(names),transfer,kind,fingerprint,source=importSource_,document=pinnedMetadata_,invite,pin,pinned,catalogue,raw=LocalPackArchive::Selection{rawGame,rawLoader,rawBuild},resolve=archiveVersionResolver_,officialDrop,dependencyId,dependencyAnswer,owner=QPointer<Library>(this),folder]{
        try {
            if(pinned) return PinnedModpack::prepare(root,rename,names,pin,invite,*transfer,document,source,catalogue);
            if(folder) return LocalPackFolder::read(root,QUrl::fromLocalFile(path),raw,*transfer,fingerprint);
            const auto actualSource=officialDrop?WitherHttp::downloadPackFiles(MrpackFiles::officialArtifact):source;
            const auto ask=[owner,dependencyId,dependencyAnswer,transfer](const QString &pack,const QStringList &mods) {
                auto *app=QCoreApplication::instance();
                if(!app || transfer->cancelled()) return false;
                QMetaObject::invokeMethod(app,[owner,dependencyId,dependencyAnswer,transfer,pack,mods] {
                    if(!owner || transfer->cancelled() || dependencyAnswer->load()!=0) return;
                    owner->dependencyConsents_.insert(dependencyId,dependencyAnswer);
                    emit owner->dependencyConsentRequested(dependencyId,pack,mods);
                },Qt::QueuedConnection);
                QDeadlineTimer deadline(180000);
                while(dependencyAnswer->load()==0 && !transfer->cancelled() && !deadline.hasExpired())
                    QThread::msleep(50);
                int pending=0;
                dependencyAnswer->compare_exchange_strong(pending,2); // timeout, shutdown: never install
                return !transfer->cancelled() && dependencyAnswer->load()==1;
            };
            return PackExternalImport::read(root,path,rename,names,*transfer,officialDrop?1:kind,false,fingerprint,actualSource,raw,resolve,officialDrop,ask);
        } catch(...) {
            PackShareImport::Prepared failed;
            failed.error=tr("Could not import this pack.");
            return failed;
        }
    }));
    return true;
}

QVariantMap Library::inspectManifest(const QUrl &file) {
    if(fixtureMode() || readOnly()) return {};
    QString reason;
    if(isPackManifest(file)) {
        const auto manifest=PackFiles::readManifest(file.toLocalFile(),reason);
        if(!manifest.isEmpty()) return manifest.toVariantMap();
    } else reason=tr("Выбери манифест Wither (.with или .withmine.json).");
    announce(reason); return {};
}

QString Library::importManifest(const QUrl &file,const QString &fingerprint,const QString &name,int memoryMiB) {
    if(memoryMiB<512 || memoryMiB>32768) { announce(tr("Выбери объём памяти от 512 МБ до 32 ГБ.")); return {}; }
    const auto manifest=inspectManifest(file);
    if(manifest.isEmpty()) return {};
    if(fingerprint.isEmpty() || manifest.value("fingerprint").toString()!=fingerprint) {
        announce(tr("Манифест изменился после проверки. Выбери файл заново.")); return {};
    }
    const auto title=name.simplified();
    if(title.size()>84 || title.isEmpty() || !PackFiles::plain(name)) {
        announce(tr("Укажи название сборки длиной от 1 до 84 символов.")); return {};
    }
    if(std::any_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.name.compare(title,Qt::CaseInsensitive)==0;})) {
        announce(tr("В библиотеке уже есть сборка с таким названием.")); return {};
    }
    const auto id=QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto next=packs_;
    next.append(Pack{id,title,manifest.value("game").toString(),manifest.value("loader").toString(),
        manifest.value("build").toString(),{},{},memoryMiB,false,0,0});
    next.last().manifestSource=QJsonObject::fromVariantMap(manifest.value("source").toMap());
    const auto target=PackFiles::newInstancePath(catalog_->directory(),id,title);
    if(target.isEmpty()) return {};
    if(!QDir().mkdir(target) || !PackFiles::bindInstanceOwner(target,id) || !commitCatalog(std::move(next))) {
        PackFiles::abandonInstanceReservation(catalog_->directory(),id,target); return {};
    }
    rememberPackAction(id,"manifest-in");
    announce(tr("Манифест импортирован. Файлы игры не установлены."));
    return id;
}

QUrl Library::suggestedManifestFile(const QString &id) const {
    if(fixtureMode() || readOnly()) return {};
    for(const auto &pack:packs_) if(pack.id==id) {
        auto name=PackFiles::suggestedManifestName(pack.name);
        const auto dir=QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        return QDir::isAbsolutePath(dir) ? QUrl::fromLocalFile(QDir(dir).filePath(name)) : QUrl{};
    }
    return {};
}

bool Library::exportManifest(const QString &id,const QUrl &file) {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id))
        return announce(tr("Манифест можно сохранить только из своей библиотеки."));
    for(const auto &p:packs_) if(p.id==id) {
        if(!PackFiles::validManifestFields(p.name,p.minecraft,p.loader,p.loaderVersion))
            return announce(tr("У сборки некорректное название, версия или загрузчик."));
        QJsonObject source;
        if(PackFiles::validSource(p.manifestSource))
            for(const auto *key:{"Project","Version","Sha512"}) source.insert(key,p.manifestSource.value(key));
        QJsonObject manifest={{"Format",source.isEmpty()?1:2},{"Name",p.name},{"Minecraft",p.minecraft},
            {"Loader",p.loader},{"LoaderVersion",p.loaderVersion.isEmpty()?QJsonValue(QJsonValue::Null):QJsonValue(p.loaderVersion)},
            {"Source",source.isEmpty()?QJsonValue(QJsonValue::Null):QJsonValue(source)}};
        const auto error=PackFiles::writeManifest(file,manifest);
        if(!error.isEmpty()) return announce(error);
        rememberPackAction(id,"manifest-out");
        announce(tr("Манифест .with сохранён. Файлы модов и миры в него не входят."));
        return true;
    }
    return announce(tr("Эта сборка больше не доступна."));
}

std::optional<Library::ShareSource> Library::transferablePack(const QString &id) const {
    if(!catalog_ || fixtureMode() || readOnly() || packExportBusy() || contentImportBusy_ || sharedImportBusy() ||
       comparisonBusy() || cloneBusy() || backupBusy() || pendingFileBusy() || !PackFiles::isCanonicalId(id)) return {};
    for(const auto &p:packs_) if(p.id==id && p.stage==Idle) {
        if(!PackFiles::validManifestFields(p.name,p.minecraft,p.loader,p.loaderVersion) ||
           !PackShareZip::validateVersions(p.minecraft,p.loader,p.loaderVersion).isEmpty()) return {};
        return ShareSource{catalog_->directory(),id,{{"Format",3},{"Name",p.name},{"Minecraft",p.minecraft},{"Loader",p.loader},
            {"LoaderVersion",p.loaderVersion.isEmpty()?QJsonValue(QJsonValue::Null):QJsonValue(p.loaderVersion)},
            {"Source",QJsonValue(QJsonValue::Null)}}};
    }
    return {};
}

bool Library::exportPackZip(const QString &id,const QUrl &file) {
    if(fixtureMode() || readOnly() || packExportBusy() || contentImportBusy_ || sharedImportBusy() || comparisonBusy() || cloneBusy() || backupBusy() || pendingFileBusy() ||
       !PackFiles::isCanonicalId(id) || !file.isLocalFile() || !file.host().isEmpty())
        return announce(tr("Сборка или путь недоступны для сохранения ZIP."));
    for(const auto &p:packs_) if(p.id==id && p.stage==Idle) {
        if(!PackFiles::validManifestFields(p.name,p.minecraft,p.loader,p.loaderVersion))
            return announce(tr("У сборки некорректное название, версия или загрузчик."));
        const auto invalid=PackShareZip::validateVersions(p.minecraft,p.loader,p.loaderVersion);
        if(!invalid.isEmpty()) return announce(invalid);
        const QJsonObject manifest={{"Format",3},{"Name",p.name},{"Minecraft",p.minecraft},{"Loader",p.loader},
            {"LoaderVersion",p.loaderVersion.isEmpty()?QJsonValue(QJsonValue::Null):QJsonValue(p.loaderVersion)},
            {"Source",QJsonValue(QJsonValue::Null)}};
        const auto root=catalog_->directory();
        const auto transfer=std::make_shared<ContentTransfer>();
        auto *watcher=new QFutureWatcher<QString>(this);
        connect(watcher,&QFutureWatcher<QString>::finished,this,[this,watcher,id,transfer]{
            const auto err=transfer->cancelled()?tr("Сохранение ZIP отменено. Архив не создан."):watcher->result();
            watcher->deleteLater();
            packExport_.reset(); packExportId_.clear(); emit packExportChanged();
            const auto message=err.isEmpty()?tr("ZIP сборки сохранён. Миры и профили не включены."):err;
            announce(message);
            if(err.isEmpty()) rememberPackAction(id,"share-out");
            emit packExportFinished(id,err.isEmpty(),message);
        });
        packExport_=transfer; packExportId_=id; emit packExportChanged();
        watcher->setFuture(QtConcurrent::run([root,id,file,manifest,transfer]{
            return PackShareZip::write(PackFiles::ensureFolder(root,id,false),file,manifest,*transfer);
        }));
        return true;
    }
    return announce(tr("Эта сборка больше не доступна."));
}
QVariantMap Library::packExportStatus(const QString &id) const {
    if(!packExport_ || packExportId_!=id) return {};
    const auto &t=*packExport_;
    const auto expected=t.expected.load(), copied=t.copied.load();
    return {{"active",true},{"cancelling",t.cancelled()},{"finishing",t.phase.load()==ContentTransfer::Committing},
            {"label",QLocale().formattedDataSize(copied)},
            {"fraction",expected>0?qBound(0.0,double(copied)/double(expected),1.0):0.0},{"total",expected}};
}
bool Library::cancelPackExport(const QString &id) {
    if(!packExport_ || packExportId_!=id || !packExport_->cancel()) return false;
    emit packExportChanged(); return true;
}

static QString recoverPackIfNeeded(const QString &instance) {
    if(instance.isEmpty()) return {};
    const QFileInfo journal(PackRestore::markerPath(instance));
    if(!journal.exists() && !PackFiles::redirected(journal)) return {};
    if(PackFiles::redirected(QFileInfo(PackRestore::lockPath(instance))))
        return QStringLiteral("Блокировка восстановления недоступна.");
    QLockFile lock(PackRestore::lockPath(instance));
    if(!lock.tryLock(0)) return QStringLiteral("Восстановление уже выполняется.");
    return PackRestore::recover(instance);
}
QString Library::ensurePackFolder(const QString &id) {
    if((packRemovalBusy() && id==removalId_) || fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) ||
        std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id;})) return {};
    const auto instance=PackFiles::ensureFolder(catalog_->directory(),id);
    if(!backupBusy()) {
        const auto error=recoverPackIfNeeded(instance);
        if(!error.isEmpty()) { announce(error); return {}; }
    }
    return instance;
}

bool Library::openPackFolder(const QString &id) {
    const auto path=ensurePackFolder(id);
    if(path.isEmpty()) return announce(tr("Не удалось открыть папку сборки Wither."));
    if(!QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
        return announce(tr("Не удалось открыть папку в файловом менеджере."));
    return true;
}

QVariantMap Library::inspectLocalJava(const QUrl &folder,int required) const {
    return LocalJava::inspect(folder,required);
}
QVariantMap Library::packJavaSelection(const QString &id) const {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) ||
       std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;})) return {};
    return PackJava::read(PackFiles::ensureFolder(catalog_->directory(),id,false));
}
bool Library::setPackJavaSelection(const QString &id,const QUrl &folder) {
    if(fixtureMode() || readOnly() || readiness_ || backupBusy() || sharedImportBusy() || !PackFiles::isCanonicalId(id))
        return announce(tr("Настройка Java сейчас недоступна."));
    const auto row=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;});
    if(row==packs_.cend()) return announce(tr("Сборка недоступна."));
    const auto error=PackJava::change(PackFiles::ensureFolder(catalog_->directory(),id,false),row->minecraft,row->loader,row->loaderVersion,folder);
    if(!error.isEmpty()) return announce(error);
    return true;
}
QString Library::packReadinessReport(const QString &id) const {
    return !fixtureMode() && !readOnly() && !readiness_ && id==readinessReportId_?readinessReport_:QString{};
}
bool Library::copyPackReadinessReport(const QString &id) {
    const auto report=packReadinessReport(id);
    if(report.isEmpty() || !QGuiApplication::clipboard()) return announce(tr("Отчёт ещё не готов."));
    QGuiApplication::clipboard()->setText(report);
    return true;
}
bool Library::savePackReadinessReport(const QString &id,const QUrl &file) {
    const auto report=packReadinessReport(id);
    if(report.isEmpty()) return announce(tr("Отчёт ещё не готов."));
    const auto error=PackReadinessReport::save(file,report);
    return error.isEmpty()?true:announce(error);
}
bool Library::inspectPackReadiness(const QString &id) {
    if(fixtureMode() || readOnly() || readiness_ || backupBusy() || sharedImportBusy() ||
       !PackFiles::isCanonicalId(id)) return announce(tr("Проверка сейчас недоступна."));
    const auto row=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;});
    if(row==packs_.cend()) return announce(tr("Сборка недоступна."));
    const auto instance=PackFiles::ensureFolder(catalog_->directory(),id,false);
    const auto loader=row->loader,version=row->minecraft,build=row->loaderVersion;
    const auto meter=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,id,meter,version,loader]{
        const auto result=meter->cancelled()?QVariantMap{{"notice",tr("Проверка отменена.")}}:watcher->result();
        readinessReport_=PackReadinessReport::render(result,version,loader);
        readinessReportId_=readinessReport_.isEmpty()?QString{}:id;
        watcher->deleteLater(); readiness_.reset(); readinessId_.clear();
        emit packReadinessFinished(id,result);
    });
    readinessReportId_.clear(); readinessReport_.clear();
    readiness_=meter; readinessId_=id;
    const auto shared=(row->switchedRuntime || PackShareRuntime::separateArchiveRuntime(row->archiveFormat));
    const auto runtime=shared?PackShareRuntime::path(instance,version,loader,build,row->archiveFormat):QString{};
    watcher->setFuture(QtConcurrent::run([instance,version,loader,build,meter,runtime,shared]{
        if(shared && runtime.isEmpty()) return QVariantMap{{"notice",tr("Не удалось определить папку локального Minecraft для этой сборки.")}};
        return PackReadiness::scan(instance,version,loader,build,*meter,runtime);
    }));
    return true;
}
bool Library::copyMissingGameFile(const QString &id,const QString &key,const QUrl &source) {
    return runGameFileJob(id,key,source,false);
}
bool Library::replaceDamagedGameFile(const QString &id,const QString &key,const QUrl &source) {
    return runGameFileJob(id,key,source,true);
}
bool Library::runGameFileJob(const QString &id,const QString &key,const QUrl &source,bool replace) {
    if(fixtureMode() || readOnly() || readiness_ || backupBusy() || sharedImportBusy() || pendingFileBusy() ||
       !PackFiles::isCanonicalId(id) || (key!="client" && key!="assetIndex" && !PackReadiness::safeRelative(key)))
        return announce(tr("Восстановление файла сейчас недоступно."));
    const auto row=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;});
    if(row==packs_.cend()) return announce(tr("Сборка недоступна."));
    const auto instance=PackFiles::ensureFolder(catalog_->directory(),id,false);
    const auto loader=row->loader,version=row->minecraft,build=row->loaderVersion;
    const bool split=(row->switchedRuntime || PackShareRuntime::separateArchiveRuntime(row->archiveFormat));
    const auto runtime=split?PackShareRuntime::path(instance,version,loader,build,row->archiveFormat):QString{};
    if(split && runtime.isEmpty()) return announce(tr("Не удалось определить папку локального Minecraft."));
    const auto meter=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<QString>(this);
    connect(watcher,&QFutureWatcher<QString>::finished,this,[this,watcher,id,meter,replace]{
        const auto error=meter->cancelled()?PackGameRepair::cancelled():watcher->result();
        watcher->deleteLater(); readiness_.reset(); readinessId_.clear();
        emit packReadinessFileFinished(id,error.isEmpty(),error.isEmpty()?(replace?tr("Файл заменён. Прежняя версия сохранена в game-file-rescues."):tr("Файл восстановлен из локальной копии.")):error);
    });
    readiness_=meter; readinessId_=id;
    watcher->setFuture(QtConcurrent::run([instance,version,loader,build,key,source,meter,replace,runtime]{
        return PackGameRepair::copyMissing(instance,version,loader,build,key,source,*meter,nullptr,replace,runtime);
    }));
    return true;
}
QVariantList Library::gameFileRescues(const QString &id) const {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id)) return {};
    const auto row=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;});
    if(row==packs_.cend()) return {};
    const auto instance=PackFiles::ensureFolder(catalog_->directory(),id,false);
    const auto scope=(row->switchedRuntime || PackShareRuntime::separateArchiveRuntime(row->archiveFormat))
        ?PackShareRuntime::path(instance,row->minecraft,row->loader,row->loaderVersion,row->archiveFormat):instance;
    return PackGameRepair::listRescues(scope);
}
bool Library::undoGameFileReplacement(const QString &id,const QString &point) {
    if(fixtureMode() || readOnly() || readiness_ || backupBusy() || sharedImportBusy() || pendingFileBusy() ||
       !PackFiles::isCanonicalId(id) || point.size()!=13)
        return announce(tr("Откат сейчас недоступен."));
    const auto row=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;});
    if(row==packs_.cend()) return announce(tr("Сборка недоступна."));
    const auto instance=PackFiles::ensureFolder(catalog_->directory(),id,false);
    const auto loader=row->loader,version=row->minecraft,build=row->loaderVersion;
    const bool split=(row->switchedRuntime || PackShareRuntime::separateArchiveRuntime(row->archiveFormat));
    const auto runtime=split?PackShareRuntime::path(instance,version,loader,build,row->archiveFormat):QString{};
    if(split && runtime.isEmpty()) return announce(tr("Не удалось определить папку локального Minecraft."));
    const auto meter=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<QString>(this);
    connect(watcher,&QFutureWatcher<QString>::finished,this,[this,watcher,id,meter]{
        const auto error=meter->cancelled()?PackGameRepair::cancelled():watcher->result();
        watcher->deleteLater(); readiness_.reset(); readinessId_.clear();
        emit packReadinessFileFinished(id,error.isEmpty(),error.isEmpty()?tr("Прежний файл возвращён. Копия файла до отката сохранена."):error);
    });
    readiness_=meter; readinessId_=id;
    watcher->setFuture(QtConcurrent::run([instance,version,loader,build,point,meter,runtime]{
        return PackGameRepair::undoReplacement(instance,version,loader,build,point,*meter,runtime);
    }));
    return true;
}
bool Library::copyMissingGameFolder(const QString &id,const QStringList &keys,const QUrl &folder) {
    if(fixtureMode() || readOnly() || readiness_ || backupBusy() || sharedImportBusy() || pendingFileBusy() ||
       !PackFiles::isCanonicalId(id) || keys.isEmpty() || keys.size()>62)
        return announce(tr("Копирование из папки сейчас недоступно."));
    const auto row=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;});
    if(row==packs_.cend()) return announce(tr("Сборка недоступна."));
    const auto instance=PackFiles::ensureFolder(catalog_->directory(),id,false);
    const auto loader=row->loader,version=row->minecraft,build=row->loaderVersion;
    const bool split=(row->switchedRuntime || PackShareRuntime::separateArchiveRuntime(row->archiveFormat));
    const auto runtime=split?PackShareRuntime::path(instance,version,loader,build,row->archiveFormat):QString{};
    if(split && runtime.isEmpty()) return announce(tr("Не удалось определить папку локального Minecraft."));
    const auto meter=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,id]{
        const auto result=watcher->result();
        watcher->deleteLater(); readiness_.reset(); readinessId_.clear();
        emit packReadinessFolderFinished(id,result);
    });
    readiness_=meter; readinessId_=id;
    watcher->setFuture(QtConcurrent::run([instance,version,loader,build,keys,folder,meter,runtime]{
        return PackGameRepair::copyFolder(instance,version,loader,build,keys,folder,*meter,runtime);
    }));
    return true;
}
bool Library::cancelPackReadiness(const QString &id) {
    return readiness_ && readinessId_==id && readiness_->cancel();
}
QVariantMap Library::packShaderOptions(const QString &id,const QString &kind) const {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) ||
       std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;})) return {{"available",false}};
    return PackShaders::display(PackFiles::ensureFolder(catalog_->directory(),id,false),kind);
}
bool Library::savePackShaderOptions(const QString &id,const QString &kind,const QString &revision,const QString &name) {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) || backupBusy() ||
       pendingFileBusy() || contentImportBusy_ || cloneBusy() || sharedImportBusy() || packExportBusy() ||
       std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;}))
        return announce(tr("Настройки шейдеров сейчас недоступны."));
    const auto path=PackFiles::ensureFolder(catalog_->directory(),id,false);
    if(path.isEmpty() || !recoverPackIfNeeded(path).isEmpty()) return announce(tr("Папка сборки недоступна."));
    const auto lockfile=PackRestore::lockPath(path);
    if(PackFiles::redirected(QFileInfo(lockfile))) return announce(tr("Папка сборки недоступна."));
    QLockFile lock(lockfile);
    if(!lock.tryLock(0)) return announce(tr("Сборка занята. Повтори сохранение позже."));
    const auto error=PackShaders::save(path,kind,revision,name);
    if(!error.isEmpty()) return announce(error);
    rememberPackAction(id,"shader-options");
    announce(tr("Настройки шейдеров сохранены в этой сборке."));
    return true;
}
QVariantMap Library::packGameOptions(const QString &id) const {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id)) return {{"available",false}};
    const auto row=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;});
    if(row==packs_.cend()) return {{"available",false}};
    const auto root=catalog_->directory();
    const auto instance=PackFiles::ensureFolder(root,id,false);
    if(instance.isEmpty()) {
        const auto path=PackFiles::instancePath(root,id);
        if(path.isEmpty()) return {{"available",false}};
        const QFileInfo next(path);
        if(next.exists() || PackFiles::redirected(next) || PackFiles::redirected(QFileInfo(QDir(root).filePath("instances"))))
            return {{"available",false}};
        auto reply=PackGameOptions::display({true,{},"missing",{}},row->minecraft);
        reply.insert("resources",PackGameOptions::resources({true,{},"missing",{}},{}));
        return reply;
    }
    const auto snapshot=PackGameOptions::read(instance);
    auto reply=PackGameOptions::display(snapshot,row->minecraft);
    if(snapshot.valid) {
        reply.insert("resources",PackGameOptions::resources(snapshot,instance));
        reply.insert("backup",PackGameOptions::backupInfo(instance,snapshot));
    }
    return reply;
}
bool Library::restorePackGameOptions(const QString &id,const QString &currentRevision,const QString &backupRevision) {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) || backupBusy() ||
       pendingFileBusy() || contentImportBusy_ || cloneBusy() || sharedImportBusy() || packExportBusy() ||
       std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;}))
        return announce(tr("Настройки сборки сейчас недоступны."));
    const auto path=PackFiles::ensureFolder(catalog_->directory(),id,false);
    if(path.isEmpty()) return announce(tr("Папка сборки недоступна."));
    const QFileInfo journal(PackRestore::markerPath(path));
    const auto lockfile=PackRestore::lockPath(path);
    if(journal.exists() || PackFiles::redirected(journal) || PackFiles::redirected(QFileInfo(lockfile)))
        return announce(tr("Сначала заверши восстановление файлов сборки."));
    QLockFile lock(lockfile);
    if(!lock.tryLock(0)) return announce(tr("Сборка занята. Повтори восстановление позже."));
    const auto result=PackGameOptions::restore(path,currentRevision,backupRevision);
    if(!result.error.isEmpty()) return announce(result.error);
    rememberPackAction(id,"restored-options");
    announce(result.rescue.isEmpty()?tr("Настройки Minecraft восстановлены."):
        tr("Настройки Minecraft восстановлены. Копия заменённого файла: %1.").arg(result.rescue));
    return true;
}
bool Library::savePackAdvancedOptions(const QString &id,const QString &revision,const QVariantMap &changes) {
    return commitPackGameOptions(id,revision,changes,nullptr,{},true);
}
bool Library::savePackGameOptions(const QString &id,const QString &revision,const QVariantMap &changes) {
    return commitPackGameOptions(id,revision,changes);
}
bool Library::savePackResourceOptions(const QString &id,const QString &revision,const QString &filesRevision,const QStringList &selected) {
    return commitPackGameOptions(id,revision,{},&selected,filesRevision);
}
bool Library::commitPackGameOptions(const QString &id,const QString &revision,const QVariantMap &changes,const QStringList *selected,const QString &filesRevision,bool advanced) {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) || backupBusy() ||
       pendingFileBusy() || contentImportBusy_ || cloneBusy() || sharedImportBusy() || packExportBusy())
        return announce(tr("Настройки сборки сейчас недоступны."));
    const auto row=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;});
    if(row==packs_.cend()) return announce(tr("Настройки сборки сейчас недоступны."));
    const auto path=ensurePackFolder(id);
    if(path.isEmpty()) return announce(tr("Папка сборки недоступна."));
    const auto lockfile=PackRestore::lockPath(path);
    if(PackFiles::redirected(QFileInfo(lockfile))) return announce(tr("Папка сборки недоступна."));
    QLockFile lock(lockfile);
    if(!lock.tryLock(0)) return announce(tr("Сборка занята. Повтори сохранение позже."));
    const auto error=PackGameOptions::save(path,row->minecraft,revision,changes,selected,filesRevision,advanced);
    if(!error.isEmpty()) return announce(error);
    rememberPackAction(id,selected?"active-resources":"game-options");
    announce(selected?tr("Порядок ресурспаков сохранён."):tr("Настройки Minecraft сохранены в этой сборке."));
    return true;
}
quint32 Library::requestContentLabels(const QString &id,int kind) {
    if((kind<1 || kind>4) || fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) ||
       std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id;})) return 0;
    if(++modLabelRevision_==0) ++modLabelRevision_;
    pendingModId_=id;
    pendingLabelKind_=kind;
    pendingModRoot_=catalog_->directory();
    if(activeModLabels_) activeModLabels_->store(true);
    else startModLabels();
    return modLabelRevision_;
}

void Library::startModLabels() {
    if(pendingModId_.isEmpty()) return;
    const auto id=std::exchange(pendingModId_,QString{});
    const auto root=std::exchange(pendingModRoot_,QString{});
    const auto kind=std::exchange(pendingLabelKind_,0);
    const auto loader=previewPack(id).value("loader").toString();
    const auto revision=modLabelRevision_;
    const auto obsolete=std::make_shared<std::atomic_bool>(false);
    activeModLabels_=obsolete;
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,root,id,revision,obsolete]{
        activeModLabels_.reset();
        if(!obsolete->load() && !fixtureMode() && !readOnly() && catalog_->directory()==root)
            emit contentLabelsReady(id,revision,watcher->result());
        watcher->deleteLater();
        if(!activeModLabels_) startModLabels();
    });
    watcher->setFuture(QtConcurrent::run([root,id,kind,obsolete,loader]{ return PackContentFiles::contentLabels(root,id,kind,*obsolete,loader); }));
}

QString Library::packModAuditReport(const QString &id,bool includeFiles) const {
    if(fixtureMode() || readOnly() || modAudit_ || id.isEmpty() || id!=modReportId_) return {};
    return includeFiles?modReportWithFiles_:modReport_;
}
bool Library::copyPackModAuditReport(const QString &id,bool includeFiles) {
    const auto report=packModAuditReport(id,includeFiles);
    if(report.isEmpty() || !QGuiApplication::clipboard()) return announce(tr("Отчёт ещё не готов."));
    QGuiApplication::clipboard()->setText(report);
    return true;
}
bool Library::savePackModAuditReport(const QString &id,bool includeFiles,const QUrl &file) {
    const auto report=packModAuditReport(id,includeFiles);
    if(report.isEmpty()) return announce(tr("Отчёт ещё не готов."));
    const auto error=PackReadinessReport::save(file,report);
    return error.isEmpty()?true:announce(error);
}
bool Library::auditPackMods(const QString &id) {
    if(fixtureMode() || readOnly() || modAudit_ || contentImportBusy_ || !PackFiles::isCanonicalId(id))
        return announce(tr("Проверка модов сейчас недоступна."));
    const auto row=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;});
    if(row==packs_.cend()) return announce(tr("Сборка недоступна."));
    const auto instance=PackFiles::ensureFolder(catalog_->directory(),id,false);
    const auto loader=row->loader;
    const auto meter=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,id,meter,loader]{
        const auto result=meter->cancelled()?QVariantMap{{"notice",tr("Проверка отменена.")}}:watcher->result();
        const auto stamp=QDateTime::currentDateTimeUtc();
        modReport_=PackModAuditReport::render(result,loader,stamp,false);
        modReportWithFiles_=PackModAuditReport::render(result,loader,stamp,true);
        modReportId_=modReport_.isEmpty()?QString{}:id;
        watcher->deleteLater(); modAudit_.reset(); modAuditId_.clear();
        emit packModAuditFinished(id,result);
    });
    modReportId_.clear(); modReport_.clear(); modReportWithFiles_.clear();
    modAudit_=meter; modAuditId_=id;
    watcher->setFuture(QtConcurrent::run([instance,loader,meter]{return PackModAudit::scan(instance,loader,*meter);}));
    return true;
}
bool Library::cancelPackModAudit(const QString &id) {
    return modAudit_ && modAuditId_==id && modAudit_->cancel();
}
QVariantList Library::orderPackContent(const QVariantList &rows,int kind,int sort) const {
    // Match WPF's culture-aware, case-insensitive title order, with an ordinal file tie-break.
    struct Indexed { QVariant raw; QString name, file; qint64 modified=0; bool enabled=false; };
    QList<Indexed> entries;
    entries.reserve(qMin<qsizetype>(rows.size(),4096));
    for(qsizetype i=0;i<rows.size() && i<4096;++i) {
        const auto row=rows[i].toMap();
        const auto file=row.value("file").toString();
        entries.append(Indexed{rows[i],kind==1?row.value("name").toString():file,file,
            row.value("modified").toLongLong(),row.value("enabled").toBool()});
    }
    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setIgnorePunctuation(false);
    collator.setNumericMode(false);
    std::stable_sort(entries.begin(),entries.end(),[&](const Indexed &a,const Indexed &b){
        if(sort==1 && a.modified!=b.modified) return a.modified>b.modified;
        if(kind==1 && (sort==2 || sort==3) && a.enabled!=b.enabled) return sort==2?a.enabled:!a.enabled;
        int title=0;
#ifdef Q_OS_WIN
        // NLS word sort places a hyphenated archive after a dotted one; mirror
        // the WPF list's observed punctuation order with string-sort weights.
        const auto order=CompareStringEx(LOCALE_NAME_USER_DEFAULT,NORM_IGNORECASE|SORT_STRINGSORT,
            reinterpret_cast<LPCWCH>(a.name.utf16()),int(a.name.size()),
            reinterpret_cast<LPCWCH>(b.name.utf16()),int(b.name.size()),nullptr,nullptr,0);
        title=order ? order-CSTR_EQUAL : collator.compare(a.name,b.name);
#else
        title=collator.compare(a.name,b.name);
#endif
        if(title!=0) return title<0;
        const auto file=a.file.compare(b.file,Qt::CaseInsensitive);
        return file!=0?file<0:a.file.compare(b.file,Qt::CaseSensitive)<0;
    });
    QVariantList ordered;
    ordered.reserve(entries.size());
    for(const auto &item:entries) ordered.append(item.raw);
    return ordered;
}

QVariantMap Library::scanPackContent(const QString &id,int kind) {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) ||
        std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id;})) return {};
    if(!backupBusy()) {
        const auto error=recoverPackIfNeeded(PackFiles::ensureFolder(catalog_->directory(),id,false));
        if(!error.isEmpty()) { announce(error); return {}; }
    }
    return PackContentFiles::scan(catalog_->directory(),id,kind);
}

QVariantList Library::scanWorldArchive(const QString &id) { return scanContentArchive(id,4); }
bool Library::movePackWorld(const QString &id,const QString &name,bool restore) {
    return movePackContent(id,4,name,restore);
}

QVariantList Library::scanContentArchive(const QString &id,int kind) {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) ||
        std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id;})) return {};
    return PackContentFiles::archivedContent(PackFiles::ensureFolder(catalog_->directory(),id,false),kind);
}

bool Library::movePackContent(const QString &id,int kind,const QString &name,bool restore) {
    if(packExportBusy() || contentImportBusy_ || comparisonBusy() || cloneBusy() || backupBusy() || pendingFileBusy() || fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) ||
        std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id;}))
        return announce(tr("Сборка сейчас недоступна для изменений."));
    const auto instance=PackFiles::ensureFolder(catalog_->directory(),id,false);
    const auto result=PackContentFiles::moveContent(instance,kind,name,restore);
    if(!result.isEmpty()) return announce(result);
    rememberPackAction(id,restore?"content-recover":"content-archive");
    return true;
}

bool Library::openPackContentFolder(const QString &id,int kind) {
    const auto instance=ensurePackFolder(id);
    const auto path=PackContentFiles::folder(instance,kind,true);
    if(path.isEmpty()) return announce(tr("Папка содержимого недоступна."));
    if(!QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
        return announce(tr("Не удалось открыть папку в файловом менеджере."));
    return true;
}

bool Library::openPackContentArchive(const QString &id,int kind) {
    if(kind<1 || kind>4 || contentImportBusy_ || backupBusy()) return announce(tr("Архив сейчас недоступен."));
    const auto path=PackContentFiles::archiveFolder(ensurePackFolder(id),kind,true);
    if(path.isEmpty()) return announce(tr("Папка архива недоступна."));
    if(!QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
        return announce(tr("Не удалось открыть папку архива в файловом менеджере."));
    return true;
}
bool Library::openPackWorldFolder(const QString &id,const QString &name) {
    if(!PackContentFiles::validLeaf(name) || contentImportBusy_ || backupBusy())
        return announce(tr("Папка мира сейчас недоступна."));
    const auto path=PackContentFiles::folder(ensurePackFolder(id),4,false);
    if(path.isEmpty()) return announce(tr("Папка мира недоступна."));
    const QFileInfo target(QDir(path).filePath(name));
    if(!PackContentFiles::supportedArchiveItem(target,4) || !PackFiles::plainDirectoryTree(target.absoluteFilePath()))
        return announce(tr("Мир не найден в этой сборке."));
    if(!QDesktopServices::openUrl(QUrl::fromLocalFile(target.absoluteFilePath())))
        return announce(tr("Не удалось открыть папку мира в файловом менеджере."));
    return true;
}

bool Library::beginWorldZipPreview(const QString &id,const QUrl &file) {
    if(fixtureMode() || readOnly() || worldZipPreview_ || contentImportBusy_ ||
       !file.isLocalFile() || !file.host().isEmpty() || !QDir::isAbsolutePath(file.toLocalFile()) ||
       !PackFiles::isCanonicalId(id) || std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id;}))
        return announce(tr("Проверка ZIP сейчас недоступна."));
    worldZipPreviewId_=id; worldZipPreviewFile_=QUrl{}; worldZipPreviewDigest_.clear();
    const auto meter=std::make_shared<ContentTransfer>();
    worldZipPreview_=meter;
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,id,file,meter,watcher]{
        auto result=meter->cancelled()?QVariantMap{{"notice",tr("Предпросмотр отменён.")}}:watcher->result();
        worldZipPreview_.reset();
        worldZipPreviewDigest_=result.take("digest").toByteArray();
        if(!worldZipPreviewDigest_.isEmpty()) worldZipPreviewFile_=file;
        watcher->deleteLater();
        emit worldZipPreviewFinished(id,result);
    });
    const auto path=file.toLocalFile();
    const auto root=catalog_->directory();
    watcher->setFuture(QtConcurrent::run([path,meter,root,id]{
        auto result=PackContentFiles::previewWorldZip(path,*meter);
        const auto name=result.value("name").toString();
        if(!name.isEmpty() && PackContentFiles::worldNameOccupied(
            PackContentFiles::folder(PackFiles::ensureFolder(root,id,false),4,false),name)) {
            result.remove("digest");
            result.insert("occupied",true);
            result.insert("notice",QStringLiteral("Мир с таким именем уже есть в сборке. Он не будет заменён."));
        }
        return result;
    }));
    return true;
}
void Library::clearWorldZipPreview(const QString &id) {
    if(worldZipPreviewId_!=id) return;
    if(worldZipPreview_) worldZipPreview_->cancel();
    worldZipPreviewFile_=QUrl{}; worldZipPreviewDigest_.clear();
}
bool Library::installPreviewedWorldZip(const QString &id) {
    if(worldZipPreview_ || worldZipPreviewId_!=id || worldZipPreviewDigest_.isEmpty())
        return announce(tr("Сначала проверь ZIP."));
    if(!startContentImport(id,4,worldZipPreviewFile_,false,worldZipPreviewDigest_)) return false;
    clearWorldZipPreview(id);
    return true;
}
bool Library::importPackContent(const QString &id,int kind,const QUrl &file) {
    return startContentImport(id,kind,file,false);
}
bool Library::importWorldFromGitHub(const QString &id,const QString &link) {
    const auto parsed=GitHubWorld::parseLink(link);
    if(!parsed) return announce(tr("Вставь прямую HTTPS-ссылку на ZIP из публичного релиза GitHub."));
    return startContentImport(id,4,parsed->publicUrl,false,{},ContentSource::GitHubWorld);
}
bool Library::cancelModUpdate(const QString &id) {
    return contentImportId_==id && modUpdateTask_ && modUpdateTask_->cancel();
}
bool Library::canUpdatePack(const QString &id) const {
    const auto pack=previewPack(id);
    return !readOnly() && !pack.isEmpty() && pack.value("stage").toInt()==0 &&
           (fixtureMode() || (modUpdateEditable_ ? modUpdateEditable_(id) : canCheckPackRelease(id)));
}
bool Library::canMaintainMods(const QString &id) const {
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    return !fixtureMode() && bool(modUpdateEditable_) && canUpdatePack(id) &&
           !ModrinthContent::clientLoader(previewPack(id).value("loader").toString()).isEmpty();
#else
    Q_UNUSED(id)
    return false;
#endif
}
void Library::clearModMaintenance(const QString &id) {
    if(modUpdates_.scope.pack!=id || modUpdateTask_) return;
    modUpdates_.removal.reset(); modUpdates_.restoreRemoved.reset(); modUpdates_.maintenanceSelection.clear();
    modUpdates_.cleanup.reset();
}
bool Library::requestModUpdate(const QString &id,const QString &action,const QStringList &selection) {
    const auto pack=previewPack(id);
    if(!catalog_ || fixtureMode() || readOnly() || !modUpdateEditable_ || !modUpdateEditable_(id) ||
       !PackFiles::isCanonicalId(id) || pack.isEmpty() || pack.value("stage").toInt()!=0 || contentImportBusy_ ||
       packExportBusy() || sharedImportBusy() || comparisonBusy() || cloneBusy() || backupBusy() || pendingFileBusy() ||
       packRemovalBusy() || archiveInspectBusy() || readiness_ || releaseCheck_ || dailyReleaseTask_)
        return announce(tr("Сначала закрой игру и дождись завершения операций со сборкой."));
    const PackModUpdate::Scope scope{catalog_->directory(),id,pack.value("game").toString(),
                                    ModrinthContent::clientLoader(pack.value("loader").toString())};
    if(scope.loader.isEmpty() || !ModrinthContent::token(scope.game))
        return announce(tr("Для обновления модов нужен Fabric, Forge, NeoForge или Quilt."));
    const bool removal=action=="reviewRemoval" || action=="removeMods";
    const bool restoreRemoved=action=="reviewRestore" || action=="restoreMods";
    const bool cleanup=action=="reviewCleanup" || action=="cleanupBackups";
    const bool maintenance=removal || restoreRemoved || action=="removalBackups" || cleanup;
    if(cleanup && !selection.isEmpty()) return false;
    if(!maintenance && !QStringList{"scan","review","apply","backups","reviewRollback","rollback"}.contains(action)) return false;
    if(maintenance && !canMaintainMods(id)) return announce(tr("Работа с удалёнными модами недоступна."));
    if(removal && (selection.isEmpty() || selection.size()>64 ||
       std::any_of(selection.cbegin(),selection.cend(),[](const QString &name){
           return !WorldZip::safeName(name) || !PackContentFiles::isMod(name);
       }))) return announce(tr("Выбери от 1 до 64 модов из этой сборки."));
    static const QRegularExpression removedName(R"(\A\.withercc-mod-removal-[a-zA-Z0-9]{6}\z)");
    if(restoreRemoved && (selection.size()!=1 || !removedName.match(selection.first()).hasMatch()))
        return announce(tr("Выбери резервную копию этой сборки."));
    if((action=="review" || action=="apply") && (selection.isEmpty() || selection.size()>12 ||
       std::any_of(selection.cbegin(),selection.cend(),[](const QString &s){return !ModrinthContent::id(s);}))) return false;
    static const QRegularExpression backupName(R"(\A\.withercc-mod-backup-[a-zA-Z0-9]{6}\z)");
    if(action=="reviewRollback" && (selection.size()!=1 || !backupName.match(selection.first()).hasMatch())) return false;
    if(modUpdates_.scope!=scope) {modUpdates_={};modUpdates_.scope=scope;}
    if(action=="cleanupBackups" && !modUpdates_.cleanup)
        return announce(tr("Сначала проверь, какие резервные копии можно удалить."));
    if((action=="removeMods" && (!modUpdates_.removal || selection!=modUpdates_.maintenanceSelection)) ||
       (action=="restoreMods" && (!modUpdates_.restoreRemoved || selection!=modUpdates_.maintenanceSelection)))
        return announce(tr("Сначала проверь выбранные файлы и подтверди действие."));
    if((action=="review" && !modUpdates_.scan) ||
       (action=="apply" && (!modUpdates_.ticket || selection!=modUpdates_.selected)) ||
       (action=="rollback" && (!modUpdates_.rollback || selection!=modUpdates_.selected)))
        return announce(tr("Проверь выбранные файлы заново перед применением."));
    struct Work { ModUpdateState state; QVariantMap result; };
    const auto task=std::make_shared<ContentTransfer>();
    modUpdateTask_=task;contentTransfer_=task;contentImportId_=id;contentImportKind_=1;contentImportBusy_=true;
    emit contentImportChanged();
    auto *watcher=new QFutureWatcher<Work>(this);
    connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,watcher,[task]{task->cancel();});
    connect(watcher,&QFutureWatcher<Work>::finished,this,[this,watcher,task,id,action]{
        auto work=watcher->result();
        watcher->deleteLater();
        if(modUpdateTask_!=task) return;
        modUpdateTask_.reset();contentTransfer_.reset();contentImportId_.clear();contentImportKind_=0;contentImportBusy_=false;
        modUpdates_=std::move(work.state);
        if(task->cancelled() && !work.result.value("needsRecovery").toBool()) {
            if(action=="reviewCleanup") modUpdates_.cleanup.reset();
            work.result={{"error","cancelled"}};
        }
        if(!work.result.value("done").toBool() && (action=="removeMods" || action=="restoreMods"))
            emit contentImportFinished(id,1,false,work.result.value("needsRecovery").toBool()?
                tr("Операция прервана. Копии сохранены, проверь состояние сборки после перезапуска."):
                tr("Операция с модами не выполнена."));
        if(work.result.value("done").toBool() && action!="cleanupBackups") {
            const bool removed=action=="removeMods", recovered=action=="restoreMods";
            rememberPackAction(id,removed?"mods-removed":recovered?"mods-returned":action=="apply"?"mods-updated":"mods-restored");
            emit contentImportFinished(id,1,true,removed?tr("Моды сохранены в резервной копии."):
                recovered?tr("Моды возвращены из резервной копии."):
                action=="apply"?tr("Моды обновлены. Предыдущие файлы сохранены."):tr("Предыдущие файлы модов восстановлены."));
        }
        emit contentImportChanged();
        emit modUpdateFinished(id,action,work.result);
    });
    watcher->setFuture(QtConcurrent::run([task,scope,action,selection,maintenance,overrideMetadata=modUpdateMetadata_,state=modUpdates_] () mutable -> Work {
        const auto metadata=[&](const QString &route,const QJsonObject &body,ContentTransfer &meter) {
            if(overrideMetadata) return overrideMetadata(route,body,meter);
            QStringList hashes;
            for(const auto &item:body.value("hashes").toArray()) {
                const auto hash=item.toString();
                if(ModrinthLocalCatalog::knownHash(scope.root,hash)) hashes.append(hash);
            }
            if(route=="version_files") return WitherHttp::lookupPublicModrinthHashes(hashes,meter);
            if(route=="version_files/update") return WitherHttp::lookupPublicModrinthHashes(hashes,meter,scope.game,scope.loader);
            return QJsonDocument{};
        };
        QVariantMap result;
        if(maintenance) {
            state.scan.reset(); state.ticket.reset(); state.rollback.reset(); state.selected.clear();
            const auto instance=PackFiles::ensureFolder(scope.root,scope.pack,false);
            const auto allowed=[&]{return !task->cancelled();};
            if(action!="cleanupBackups") state.cleanup.reset();
            if(action=="reviewCleanup") {
                state.removal.reset(); state.restoreRemoved.reset(); state.maintenanceSelection.clear();
                constexpr int minimumAgeDays=30;
                result=PackModUpdate::reviewCleanup(scope,minimumAgeDays,metadata,*task,state.cleanup);
                auto rows=result.value("rows").toList();
                for(auto &row:rows) {
                    const auto fields=row.toMap();
                    row=QVariantMap{{"saved",fields.value("saved")},{"count",fields.value("projects").toStringList().size()},
                                    {"bytes",fields.value("bytes")},{"reason",fields.value("reason")},
                                    {"remove",fields.value("remove")}};
                }
                std::stable_sort(rows.begin(),rows.end(),[](const QVariant &a,const QVariant &b){
                    const auto x=a.toMap(), y=b.toMap();
                    if(x.value("remove")!=y.value("remove")) return x.value("remove").toBool();
                    return x.value("saved").toDateTime()>y.value("saved").toDateTime();
                });
                result.insert("rows",rows);
                result.insert("days",minimumAgeDays);
            } else if(action=="cleanupBackups") {
                const auto changed=PackModUpdate::cleanup(state.cleanup,scope,metadata,*task,allowed);
                state.cleanup.reset();
                result={{"done",changed.ok()},{"count",changed.removed.size()},{"bytes",changed.bytes},
                        {"error",changed.ok()?QString{}:changed.code},
                        {"needsRecovery",changed.code=="incomplete"}};
            } else if(action=="reviewRemoval") {
                state.restoreRemoved.reset(); state.maintenanceSelection=selection;
                result=PackModRemove::review(scope,selection,metadata,*task,state.removal);
            } else if(action=="reviewRestore") {
                state.removal.reset(); state.restoreRemoved.reset(); state.maintenanceSelection=selection;
                result=instance.isEmpty()?QVariantMap{{"error","path"}}:
                    PackModRemove::reviewRestore(scope,QDir(instance).filePath(selection.first()),metadata,*task,state.restoreRemoved);
                result.remove("backupPath");
            } else if(action=="removalBackups") {
                state.removal.reset(); state.restoreRemoved.reset(); state.maintenanceSelection.clear();
                result=PackModRemove::backups(scope);
                auto rows=result.value("rows").toList();
                std::sort(rows.begin(),rows.end(),[](const QVariant &a,const QVariant &b){
                    return a.toMap().value("saved").toDateTime()>b.toMap().value("saved").toDateTime();
                });
                for(auto &row:rows) {
                    auto fields=row.toMap();
                    fields.insert("key",QFileInfo(fields.take("backupPath").toString()).fileName());
                    const auto saved=fields.take("saved").toDateTime();
                    if(saved.isValid()) fields.insert("savedLabel",QLocale().toString(saved.toLocalTime(),QLocale::ShortFormat));
                    row=fields;
                }
                result.insert("rows",rows);
            } else {
                if(action=="removeMods") {
                    const auto changed=PackModRemove::apply(state.removal,scope,metadata,*task,allowed);
                    result={{"done",changed.ok()},{"count",changed.removed},{"error",changed.ok()?QString{}:changed.code},
                            {"file",changed.file},{"needsRecovery",!changed.rollbackFailed.isEmpty()}};
                } else {
                    const auto changed=PackModRemove::restore(state.restoreRemoved,scope,metadata,*task,allowed);
                    result={{"done",changed.ok()},{"count",changed.restored},{"error",changed.ok()?QString{}:changed.code},
                            {"file",changed.file},{"needsRecovery",!changed.rollbackFailed.isEmpty()}};
                }
                state.removal.reset(); state.restoreRemoved.reset(); state.maintenanceSelection.clear();
            }
            return {std::move(state),std::move(result)};
        }
        state.removal.reset(); state.restoreRemoved.reset(); state.maintenanceSelection.clear(); state.cleanup.reset();
        if(action=="scan") {
            state.ticket.reset();state.rollback.reset();state.selected.clear();
            const auto instance=PackFiles::ensureFolder(scope.root,scope.pack,false);
            if(instance.isEmpty()) {state.scan.reset();result={{"rows",QVariantList{}},{"unknown",QStringList{}}};}
            else result=PackModUpdate::scan(scope,metadata,*task,state.scan);
        } else if(action=="review") {
            state.rollback.reset();state.selected=selection;
            result=PackModUpdate::review(state.scan,selection,state.ticket);
        } else if(action=="backups") {
            state.ticket.reset();state.rollback.reset();state.selected.clear();
            result=PackModUpdate::backups(scope);
            auto rows=result.value("rows").toList();
            std::sort(rows.begin(),rows.end(),[](const QVariant &a,const QVariant &b){
                return a.toMap().value("saved").toDateTime()>b.toMap().value("saved").toDateTime();
            });
            for(auto &row:rows) {
                auto fields=row.toMap();
                fields.insert("key",QFileInfo(fields.take("backupPath").toString()).fileName());
                row=fields;
            }
            result.insert("rows",rows);
        } else if(action=="reviewRollback") {
            state.ticket.reset();state.selected=selection;
            const auto instance=PackFiles::ensureFolder(scope.root,scope.pack,false);
            result=instance.isEmpty()?QVariantMap{{"error","path"}}:
                PackModUpdate::reviewRollback(scope,QDir(instance).filePath(selection.first()),metadata,*task,state.rollback);
            result.remove("backupPath");
        } else {
            // Game launch and other disk work are excluded by the UI-thread
            // guard before busy was published; new launches honour contentImportBusy.
            const auto allowed=[&]{return !task->cancelled();};
            const auto changed=action=="apply"?
                PackModUpdate::apply(state.ticket,scope,WitherHttp::download(ModJarCache::official),*task,allowed,{},true):
                PackModUpdate::rollback(state.rollback,scope,*task,allowed);
            result={{"done",changed.ok()},{"count",changed.updated},{"error",changed.ok()?QString{}:changed.code},{"file",changed.file}};
            state.scan.reset();state.ticket.reset();state.rollback.reset();state.selected.clear();
        }
        return {std::move(state),std::move(result)};
    }));
    return true;
}
bool Library::setModCatalogSource(std::shared_ptr<PackModGraph::Source> metadata,ContentDownload::Source download) {
    if(contentImportBusy_ || (download && !metadata)) return false;
    clearModrinthSearch(modrinthSearchId_,modrinthSearchKind_);
    clearModrinthPreview(modrinthPreviewId_,modrinthPreviewKind_);
    catalogSource_=std::move(metadata);
    modDownload_=std::move(download);
    return true;
}
bool Library::searchModrinthContent(const QString &id,int kind,const QString &query,int page) {
    const auto pack=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id;});
    if(fixtureMode() || readOnly() || contentImportBusy_ || !PackFiles::isCanonicalId(id) || pack==packs_.cend())
        return announce(tr("Поиск недоступен для этой сборки."));
    const auto game=pack->minecraft;
    const auto loader=kind==1?ModrinthContent::clientLoader(pack->loader):QString{};
    if(ModrinthContent::searchUrl(kind,game,query,page,loader).isEmpty()) return announce(tr("Некорректный запрос Modrinth."));
    if(page==0 || modrinthSearchId_!=id || modrinthSearchKind_!=kind)
        clearModrinthSearch(modrinthSearchId_,modrinthSearchKind_);
    if(modrinthSearch_) modrinthSearch_->cancel();
    modrinthSearchId_=id; modrinthSearchKind_=kind;
    const auto task=std::make_shared<ContentTransfer>();
    modrinthSearch_=task;
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    if(QCoreApplication::instance())
        connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,watcher,[task]{task->cancel();});
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,task,id,kind,game,loader]{
        auto result=watcher->result();
        watcher->deleteLater();
        if(modrinthSearch_!=task) return;
        modrinthSearch_.reset();
        const auto scope=previewPack(id);
        if(task->cancelled() || scope.value("game").toString()!=game ||
           (kind==1 && ModrinthContent::clientLoader(scope.value("loader").toString())!=loader)) return;
        const auto artwork=result.take("artwork").toMap();
        for(auto it=artwork.cbegin();it!=artwork.cend() && modrinthThumbnailQueue_.size()<40;++it) {
            if(modrinthThumbnailSeen_.contains(it.key())) continue;
            modrinthThumbnailQueue_.insert(it.key(),it.value());
            modrinthThumbnailSeen_.insert(it.key());
        }
        startModrinthThumbnails();
        emit modrinthSearchFinished(id,kind,result);
    });
    watcher->setFuture(QtConcurrent::run([kind,game,query,page,task,loader,source=catalogSource_]{
        QNetworkAccessManager net;
        auto result=ModrinthContent::search(net,kind,game,query,page,*task,loader,source.get());
        if(source && !source->liveMedia()) result.remove("artwork");
        return result;
    }));
    return true;
}
bool Library::searchCachedMods(const QString &id,const QString &query,int page) {
    const auto pack=previewPack(id);
    const auto game=pack.value("game").toString();
    const auto loader=ModrinthContent::clientLoader(pack.value("loader").toString());
    if(!catalog_ || fixtureMode() || readOnly() || contentImportBusy_ || !PackFiles::isCanonicalId(id) ||
       loader.isEmpty() || !ModrinthContent::token(game) || query.size()>120 || page<0 || page>249)
        return announce(tr("Библиотека модов недоступна для этой сборки."));
    clearModrinthSearch(modrinthSearchId_,modrinthSearchKind_);
    modrinthSearchId_=id; modrinthSearchKind_=1;
    const auto root=catalog_->directory();
    const auto source=catalogSource_;
    const auto task=std::make_shared<ContentTransfer>();
    modrinthSearch_=task;
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    if(QCoreApplication::instance())
        connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,watcher,[task]{task->cancel();});
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,task,id,game,loader,root]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(modrinthSearch_!=task) return;
        modrinthSearch_.reset();
        const auto pack=previewPack(id);
        if(!task->cancelled() && catalog_ && catalog_->directory()==root && pack.value("game").toString()==game &&
           ModrinthContent::clientLoader(pack.value("loader").toString())==loader)
            emit modrinthSearchFinished(id,1,result);
    });
    watcher->setFuture(QtConcurrent::run([root,game,loader,query,page,task,source]{
        ModrinthLocalCatalog::PublicSource live(root);
        try { return ModrinthLocalCatalog::page(root,game,loader,query,page,source?*source:live,*task); }
        catch(...) {return QVariantMap{{"error",QStringLiteral("Не удалось прочитать библиотеку модов.")}};}
    }));
    return true;
}
void Library::clearModrinthSearch(const QString &id,int kind) {
    if(modrinthSearchId_!=id || modrinthSearchKind_!=kind) return;
    if(modrinthSearch_) modrinthSearch_->cancel();
    modrinthSearch_.reset();
    modrinthSearchId_.clear(); modrinthSearchKind_=0;
    if(modrinthThumbnails_) modrinthThumbnails_->cancel();
    modrinthThumbnails_.reset();
    modrinthThumbnailQueue_.clear();
    modrinthThumbnailSeen_.clear();
}
void Library::startModrinthThumbnails() {
    if(modrinthThumbnails_ || modrinthThumbnailQueue_.isEmpty() || modrinthSearchId_.isEmpty()) return;
    QVariantMap batch;
    while(!modrinthThumbnailQueue_.isEmpty() && batch.size()<ModrinthContent::SearchPageSize) {
        const auto item=modrinthThumbnailQueue_.begin();
        batch.insert(item.key(),item.value());
        modrinthThumbnailQueue_.erase(item);
    }
    const auto task=std::make_shared<ContentTransfer>();
    modrinthThumbnails_=task;
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    if(QCoreApplication::instance())
        connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,watcher,[task]{task->cancel();});
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,task]{
        const auto images=watcher->result();
        watcher->deleteLater();
        if(modrinthThumbnails_!=task) return;
        modrinthThumbnails_.reset();
        if(task->cancelled()) return;
        if(!images.isEmpty()) emit modrinthThumbnailsFinished(modrinthSearchId_,modrinthSearchKind_,images);
        startModrinthThumbnails();
    });
    watcher->setFuture(QtConcurrent::run([batch,task]{
        QNetworkAccessManager net;
        return ModrinthContent::thumbnails(net,batch,*task);
    }));
}
bool Library::beginModrinthPreview(const QString &id,int kind,const QString &url) {
    return previewModrinth(id,kind,url,{});
}
bool Library::beginCachedModPreview(const QString &id,const QString &project,const QString &version,const QString &digest) {
    if(!catalog_ || !ModrinthContent::id(project) || !ModrinthContent::id(version) ||
       !ModrinthLocalCatalog::knownHash(catalog_->directory(),digest))
        return announce(tr("Этот файл больше не найден в библиотеке модов."));
    return previewModrinth(id,1,"https://modrinth.com/mod/"+project+"/version/"+version,QByteArray::fromHex(digest.toLatin1()));
}
bool Library::previewModrinth(const QString &id,int kind,const QString &url,const QByteArray &cachedDigest) {
    const auto link=ModrinthContent::parseLink(kind,url);
    if(!link) return announce(tr("Вставь HTTPS-ссылку на проект или версию нужного типа на Modrinth."));
    const auto pack=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id;});
    if(modrinthPreview_ || contentImportBusy_ || fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) ||
       pack==packs_.cend() || pack->minecraft.trimmed().isEmpty())
        return announce(tr("Просмотр проекта сейчас недоступен для этой сборки."));
    const auto loader=kind==1?ModrinthContent::clientLoader(pack->loader):QString{};
    if(kind==1 && loader.isEmpty()) return announce(tr("Для модов нужен Fabric, Quilt, Forge или NeoForge."));
    clearModrinthModReview();
    modrinthPreviewKey_.clear();
    modrinthPreviewId_=id;
    modrinthPreviewKind_=kind;
    modrinthPreviewGame_=pack->minecraft;
    modrinthPreviewLoader_=loader;
    modrinthPreviewRows_.clear(); modrinthGallery_.clear();
    const auto game=modrinthPreviewGame_;
    const auto task=std::make_shared<ContentTransfer>();
    modrinthPreview_=task;
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    if(QCoreApplication::instance())
        connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,watcher,[task]{task->cancel();});
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,task,id,kind,game,loader]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(modrinthPreview_!=task) return;
        modrinthPreview_.reset();
        const auto scope=previewPack(id);
        if(task->cancelled() || scope.value("game").toString()!=game ||
           (kind==1 && ModrinthContent::clientLoader(scope.value("loader").toString())!=loader)) return;
        modrinthPreviewKey_=result.value("project").toString();
        modrinthPreviewRows_=result.value("versions").toList();
        auto visible=result;
        modrinthGallery_=visible.take("gallery").toList();
        QVariantList captions;
        for(const auto &photo:modrinthGallery_) captions.append(photo.toMap().value("caption"));
        visible.insert("captions",captions);
        QVariantList rows;
        for(const auto &row:modrinthPreviewRows_) {
            auto fields=row.toMap(); fields.remove("digest"); fields.remove("bytes"); fields.remove("declarations"); rows.append(fields);
        }
        visible.insert("versions",rows);
        emit modrinthPreviewFinished(id,kind,visible);
    });
    watcher->setFuture(QtConcurrent::run([link,game,task,loader,cachedDigest,source=catalogSource_]{
        QNetworkAccessManager net;
        auto result=ModrinthContent::preview(net,*link,game,*task,loader,source.get());
        if(!cachedDigest.isEmpty()) {
            const auto versions=result.value("versions").toList();
            if(result.value("error").toString().isEmpty() && (versions.size()!=1 ||
               versions.first().toMap().value("digest").toByteArray()!=cachedDigest))
                return QVariantMap{{"error",QStringLiteral("Версия Modrinth больше не совпадает с сохранённым файлом.")}};
        }
        if(source && !source->liveMedia()) result.remove("gallery");
        return result;
    }));
    return true;
}
bool Library::loadModrinthImage(const QString &id,int kind,int index) {
    if(modrinthPreview_ || modrinthPreviewId_!=id || modrinthPreviewKind_!=kind || index<0 || index>=modrinthGallery_.size())
        return false;
    if(modrinthImage_) modrinthImage_->cancel();
    const auto task=std::make_shared<ContentTransfer>();
    modrinthImage_=task;
    auto *watcher=new QFutureWatcher<QString>(this);
    if(QCoreApplication::instance())
        connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,watcher,[task]{task->cancel();});
    connect(watcher,&QFutureWatcher<QString>::finished,this,[this,watcher,task,id,kind,index]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(modrinthImage_!=task) return;
        modrinthImage_.reset();
        if(!task->cancelled()) emit modrinthImageFinished(id,kind,index,result);
    });
    const auto url=modrinthGallery_[index].toMap().value("url").toUrl();
    watcher->setFuture(QtConcurrent::run([url,task]{
        QNetworkAccessManager net;
        return ModrinthContent::media(net,url,*task);
    }));
    return true;
}
void Library::clearModrinthPreview(const QString &id,int kind) {
    if(modrinthPreviewId_!=id || modrinthPreviewKind_!=kind) return;
    if(kind==1) clearModrinthModReview();
    if(modrinthPreview_) modrinthPreview_->cancel();
    modrinthPreview_.reset();
    if(modrinthImage_) modrinthImage_->cancel();
    modrinthImage_.reset(); modrinthGallery_.clear();
    modrinthPreviewId_.clear(); modrinthPreviewKey_.clear(); modrinthPreviewGame_.clear(); modrinthPreviewLoader_.clear(); modrinthPreviewRows_.clear();
}
void Library::clearModrinthModReview() {
    modTicket_.reset();
    reviewedVersion_.clear();
    if(modrinthModReview_) modrinthModReview_->cancel();
    modrinthModReview_.reset();
}
bool Library::beginModrinthModReview(const QString &id,const QString &version) {
    const auto scope=previewPack(id);
    if(fixtureMode() || readOnly() || !catalog_ || contentImportBusy_ || modrinthPreview_ || modrinthPreviewKind_!=1 ||
       (catalogSource_ && (sharedImportBusy() || packExportBusy() || comparisonBusy() || cloneBusy() || backupBusy() || pendingFileBusy())) ||
       id!=modrinthPreviewId_ || !ModrinthContent::id(modrinthPreviewKey_) || !ModrinthContent::id(version) ||
       scope.value("game").toString()!=modrinthPreviewGame_ ||
       ModrinthContent::clientLoader(scope.value("loader").toString())!=modrinthPreviewLoader_)
        return announce(tr("Сначала выбери версию мода для текущей сборки."));
    const auto it=std::find_if(modrinthPreviewRows_.cbegin(),modrinthPreviewRows_.cend(),
        [&](const QVariant &candidate){return candidate.toMap().value("id").toString()==version;});
    if(it==modrinthPreviewRows_.cend()) return announce(tr("Эта версия больше не выбрана."));
    clearModrinthModReview();
    auto offer=it->toMap();
    offer.insert("title",offer.value("file"));
    const auto root=catalog_->directory(), project=modrinthPreviewKey_, game=modrinthPreviewGame_, loader=modrinthPreviewLoader_;
    const auto task=std::make_shared<ContentTransfer>();
    modrinthModReview_=task;
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    if(QCoreApplication::instance())
        connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,watcher,[task]{task->cancel();});
    auto ticket=std::make_shared<PackModGraph::Ticket>();
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,task,id,version,game,loader,ticket,root]{
        auto result=watcher->result();
        watcher->deleteLater();
        if(modrinthModReview_!=task) return;
        modrinthModReview_.reset();
        const auto current=previewPack(id);
        if(!task->cancelled() && catalog_ && catalog_->directory()==root && current.value("game").toString()==game &&
           ModrinthContent::clientLoader(current.value("loader").toString())==loader) {
            modTicket_=std::move(*ticket);
            reviewedVersion_=version;
            result.insert("canInstall",bool(modTicket_) && bool(modDownload_));
            emit modrinthModReviewFinished(id,version,result);
        }
    });
    watcher->setFuture(QtConcurrent::run([task,offer,root,project,game,loader,id,ticket,source=catalogSource_]{
        if(source) {
            try { return PackModGraph::review(*source,offer,project,game,loader,root,id,*task,ticket.get()); }
            catch(...) {return QVariantMap{{"verified",false},{"error",QStringLiteral("Ошибка источника данных о модах.")}};}
        }
        QNetworkAccessManager net;
        return PackModReview::plan(net,offer,project,game,loader,root,id,*task);
    }));
    return true;
}
bool Library::installReviewedMod(const QString &id,const QString &version) {
    if(!modTicket_ || !modDownload_ || version!=reviewedVersion_ || id!=modrinthPreviewId_ ||
       modrinthPreviewKind_!=1 || !catalog_ || fixtureMode() || readOnly())
        return announce(tr("Сначала проверь версию мода и зависимости для выбранной сборки."));
    if(contentImportBusy_ || packExportBusy() || sharedImportBusy() || comparisonBusy() || cloneBusy() ||
       backupBusy() || pendingFileBusy()) return announce(tr("Дождись завершения переноса файлов сборки."));
    const auto pack=previewPack(id);
    if(pack.isEmpty() || pack["stage"].toInt()!=Idle) return announce(tr("Сборка сейчас недоступна."));
    const PackModInstall::Scope scope{catalog_->directory(),id,pack["game"].toString(),pack["loader"].toString(),
                                      modrinthPreviewKey_,version};
    auto ticket=std::move(modTicket_);
    const auto task=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<PackModInstall::Result>(this);
    connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,watcher,[task]{task->cancel();});
    connect(watcher,&QFutureWatcher<PackModInstall::Result>::finished,this,[this,watcher,id]{
        const auto result=watcher->result();
        watcher->deleteLater();
        contentTransfer_.reset();
        contentImportId_.clear();
        contentImportKind_=0;
        contentImportBusy_=false;
        QString message;
        if(result.ok()) {
            rememberPackAction(id,"mods-in");
            message=tr("Установлено файлов модов и зависимостей — %1.").arg(result.installed);
        } else if(result.code=="cancelled") message=tr("Установка модов отменена.");
        else if(result.code=="sha512") message=tr("Не совпала SHA-512 файла %1.").arg(result.file);
        else message=tr("Установка не выполнена (%1). Проверь сборку и зависимости заново.").arg(result.code);
        if(!result.recoveryPath.isEmpty()) message+=tr(" Проверь журнал восстановления в %1.").arg(result.recoveryPath);
        emit contentImportChanged();
        announce(message);
        emit contentImportFinished(id,1,result.ok(),message);
    });
    contentTransfer_=task;
    contentImportBusy_=true;
    contentImportId_=id;
    contentImportKind_=1;
    emit contentImportChanged();
    watcher->setFuture(QtConcurrent::run([task,scope,ticket,download=modDownload_]{
        return PackModInstall::install(ticket,scope,download,*task,{},true);
    }));
    return true;
}
bool Library::installModrinthPreview(const QString &id,int kind,const QString &version) {
    if(kind==1) return installReviewedMod(id,version);
    if(kind!=2 && kind!=3) return announce(tr("Установка модов из каталога ещё не подключена."));
    if(modrinthPreview_ || modrinthPreviewId_!=id || modrinthPreviewKind_!=kind || !ModrinthContent::id(modrinthPreviewKey_) ||
       !ModrinthContent::id(version) || previewPack(id).value("game").toString()!=modrinthPreviewGame_ ||
       std::none_of(modrinthPreviewRows_.cbegin(),modrinthPreviewRows_.cend(),
                    [&](const QVariant &row){return row.toMap().value("id").toString()==version;}))
        return announce(tr("Эта версия больше не выбрана. Открой проект заново."));
    const auto url=QUrl(QStringLiteral("https://modrinth.com/")+
        (kind==2?"resourcepack/":"shader/")+modrinthPreviewKey_+"/version/"+version);
    const auto selected=std::find_if(modrinthPreviewRows_.cbegin(),modrinthPreviewRows_.cend(),
        [&](const QVariant &row){return row.toMap().value("id").toString()==version;});
    const auto digest=selected->toMap().value("digest").toByteArray();
    if(digest.size()!=64 || !startContentImport(id,kind,url,false,digest,ContentSource::Modrinth)) return false;
    clearModrinthPreview(id,kind);
    return true;
}

bool Library::importModrinthContent(const QString &id,int kind,const QString &link) {
    const auto parsed=ModrinthContent::parseLink(kind,link);
    if(!parsed) return announce(tr("Вставь HTTPS-ссылку на проект или версию нужного типа на Modrinth."));
    return startContentImport(id,kind,parsed->publicUrl,false,{},ContentSource::Modrinth);
}
bool Library::importPackFolder(const QString &id,int kind,const QUrl &folder) {
    return startContentImport(id,kind,folder,true);
}
QVariantMap Library::contentTransferStatus(const QString &id,int kind) const {
    if(!contentTransfer_ || contentImportId_!=id || contentImportKind_!=kind) return {};
    const auto &t=*contentTransfer_;
    const auto state=t.phase.load();
    const auto expected=t.expected.load();
    const auto copied=t.copied.load();
    return {{"active",true},{"cancelling",state==ContentTransfer::Cancelled},
            {"finishing",state==ContentTransfer::Committing},{"verifying",t.verifying.load()},{"downloading",t.downloading.load()},{"copied",copied},{"total",expected},
            {"copiedLabel",QLocale().formattedDataSize(copied)},
            {"fraction",expected>0?qBound(0.0,double(copied)/double(expected),1.0):0.0}};
}
bool Library::cancelContentImport(const QString &id,int kind) {
    if(!contentTransfer_ || contentImportId_!=id || contentImportKind_!=kind ||
       !contentTransfer_->cancel()) return false;
    emit contentImportChanged();
    return true;
}
bool Library::startContentImport(const QString &id,int kind,const QUrl &file,bool directory,const QByteArray &previewDigest,ContentSource source) {
    const bool githubWorld=source==ContentSource::GitHubWorld;
    const bool modrinth=source==ContentSource::Modrinth;
    const bool online=source!=ContentSource::Local;
    const auto pack=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id;});
    if(contentImportBusy_ || packExportBusy() || sharedImportBusy() || comparisonBusy() || cloneBusy() || backupBusy() || pendingFileBusy()) return announce(tr("Дождись завершения переноса файлов сборки."));
    if(fixtureMode() || readOnly() || (directory?(kind<2 || kind>4):(kind<1 || kind>4)) ||
        (!online && (!file.isLocalFile() || !file.host().isEmpty() || !QDir::isAbsolutePath(file.toLocalFile()))) ||
        (githubWorld && (kind!=4 || directory || !GitHubWorld::allowedDownloadHop(file,0))) ||
        (modrinth && ((kind!=2 && kind!=3) || directory || !ModrinthContent::parseLink(kind,file.toString(QUrl::FullyEncoded)))) ||
        !PackFiles::isCanonicalId(id) || pack==packs_.cend())
        return announce(tr("Эта сборка или файл недоступны для импорта."));
    const auto game=pack->minecraft;
    if(modrinth && game.trimmed().isEmpty()) return announce(tr("В сборке не указана версия Minecraft."));
    const auto path=directory?QDir::cleanPath(file.toLocalFile()):file.toLocalFile();
    const auto root=catalog_->directory();
    const auto transfer=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<QString>(this);
    if(online && QCoreApplication::instance())
        connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,watcher,[transfer]{transfer->cancel();});
    connect(watcher,&QFutureWatcher<QString>::finished,this,[this,watcher,id,kind,directory,transfer]{
        const auto error=transfer->cancelled()?ContentTransfer::cancelMessage():watcher->result();
        watcher->deleteLater();
        contentTransfer_.reset();
        contentImportId_.clear();
        contentImportKind_=0;
        contentImportBusy_=false;
        emit contentImportChanged();
        const auto message=error.isEmpty()?(kind==4?tr("Мир добавлен в сборку."):(directory?tr("Папка добавлена в сборку."):tr("Файл добавлен в сборку."))):error;
        announce(message);
        if(error.isEmpty()) {
            const QString keys[]={"","mods-in","resources-in","shaders-in","world-in"};
            rememberPackAction(id,keys[kind]);
        }
        emit contentImportFinished(id,kind,error.isEmpty(),message);
    });
    transfer->downloading.store(online);
    contentTransfer_=transfer;
    contentImportId_=id;
    contentImportKind_=kind;
    contentImportBusy_=true;
    emit contentImportChanged();
    watcher->setFuture(QtConcurrent::run([root,id,kind,path,directory,transfer,previewDigest,githubWorld,modrinth,file,game]{
        if(modrinth) {
            QNetworkAccessManager net;
            const auto link=ModrinthContent::parseLink(kind,file.toString(QUrl::FullyEncoded));
            if(!link) return QStringLiteral("Нужна ссылка на проект Modrinth.");
            return ModrinthContent::import(net,*link,game,root,id,kind,*transfer,previewDigest);
        }
        if(githubWorld) {
            QNetworkAccessManager net;
            const auto link=GitHubWorld::parseLink(file.toString(QUrl::FullyEncoded));
            if(!link) return QStringLiteral("Нужна прямая ссылка на ZIP из релиза GitHub.");
            return GitHubWorld::downloadAndImport(net,*link,root,id,*transfer);
        }
        if(kind==4 && !directory) return PackContentFiles::importWorldZip(root,id,path,*transfer,previewDigest);
        return directory?PackContentFiles::importDirectory(root,id,kind,path,*transfer):PackContentFiles::importFile(root,id,kind,path,*transfer);
    }));
    return true;
}

bool Library::togglePackMod(const QString &id,const QString &fileName) {
    if(contentImportBusy_ || packExportBusy() || sharedImportBusy() || comparisonBusy() || cloneBusy() || backupBusy() || pendingFileBusy()) return announce(tr("Дождись завершения переноса файлов сборки."));
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) ||
        std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id;}))
        return announce(tr("Эта сборка недоступна для изменений."));
    const auto instance=PackFiles::ensureFolder(catalog_->directory(),id,false);
    const auto mods=PackContentFiles::folder(instance,1,false);
    if(mods.isEmpty() || !PackContentFiles::toggleMod(mods,fileName))
        return announce(tr("Не удалось изменить состояние мода. Проверь файл и возможный дубликат."));
    rememberPackAction(id,fileName.endsWith(".disabled",Qt::CaseInsensitive)?"mod-enabled":"mod-disabled");
    return true;
}

bool Library::announce(QString message) {
    jobNotice_=std::move(message); emit jobsChanged(); return false;
}

void Library::assignDefaultCovers(QVector<Pack> &packs) {
    // Match the built-in choices in ServerCoverData.js. Count explicitly chosen covers too,
    // but never replace them or reshuffle existing cards when another pack is added.
    static const QStringList choices{"mountains","ruins","pines","desert","snow",
                                     "mushrooms","coast","swamp","cherry","islands"};
    QHash<QString,int> used;
    for(const auto &pack:packs)
        if(!pack.cover.isEmpty()) ++used[pack.cover];
    for(auto &pack:packs) {
        if(!pack.cover.isEmpty()) continue;
        auto best=choices.cbegin();
        for(auto it=std::next(best);it!=choices.cend();++it)
            if(used.value(*it)<used.value(*best)) best=it;
        pack.cover=*best;
        ++used[pack.cover];
    }
}

bool Library::commitCatalog(QVector<Pack> next,bool autoPrepare) {
    if(readOnly()) return announce(tr("Этот список открыт только для чтения."));
    if(catalog_){
        assignDefaultCovers(next);
        QJsonArray rows;
        for(const auto &p:next)
            rows.append(QJsonObject{{"Id",p.id},{"Name",p.name},{"Minecraft",p.minecraft},{"Loader",p.loader},
                {"LoaderVersion",p.loaderVersion},{"Provider",p.provider},{"CoverId",p.cover},{"MemoryMiB",p.memory},{"ManifestSource",p.manifestSource},{"BackupDays",p.backupDays},{"ArchiveFormat",p.archiveFormat},{"ArchiveOrigin",p.archiveOrigin},{"ArchiveRevision",p.archiveRevision},{"AcceptedArchiveRevision",p.acceptedArchiveRevision},{"PendingFiles",p.pendingFiles},{"LastLaunchMs",p.lastLaunch},{"SwitchedRuntime",p.switchedRuntime},{"Favorite",p.favorite}});
        if(!catalog_->save(rows)) return announce(catalog_->error());
    }
    if(autoPrepare && autoPrepareOn_ && packAutomationScope_ && catalog_ &&
       QDir::cleanPath(catalog_->directory())==QDir::cleanPath(packAutomationScope_->root)) {
        QSet<QString> existing;
        for(const auto &p:packs_) existing.insert(p.id);
        for(const auto &p:next) if(!existing.contains(p.id) && !p.prepared && autoPrepareQueue_.size()<24)
            autoPrepareQueue_.append(p.id);
    }
    beginResetModel(); packs_=std::move(next); rebuild(); endResetModel(); emit countChanged();
    if(!autoPrepareQueue_.isEmpty()) QTimer::singleShot(0,this,&Library::pumpPackAutomation);
    return true;
}

bool Library::load(const QString &path) {
    if(packRemovalBusy()) return false;
    constexpr qint64 limit = 8 * 1024 * 1024;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return fail(tr("Не удалось открыть список сборок."));
    const auto bytes = file.read(limit + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() > limit)
        return fail(tr("Не удалось прочитать список сборок или файл слишком большой."));
    QJsonParseError parse;
    const auto doc = QJsonDocument::fromJson(bytes, &parse);
    if (parse.error != QJsonParseError::NoError || !doc.isArray())
        return fail(tr("Ожидался JSON-массив сборок Wither."));
    return loadRows(doc.array());
}

bool Library::loadRows(const QJsonArray &array) {
    QVector<Pack> next;
    QSet<QString> ids;
    next.reserve(array.size());
    for (const auto &entry : array) {
        const auto row = entry.toObject();
        const auto uuid = QUuid::fromString(row.value("Id").toString());
        const auto id = uuid.toString(QUuid::WithoutBraces);
        const auto name = row.value("Name").toString().trimmed();
        const auto game = row.value("Minecraft").toString().trimmed();
        const auto loader = row.value("Loader").toString().trimmed();
        if (uuid.isNull() || ids.contains(id) || name.isEmpty() || game.isEmpty() || loader.isEmpty())
            return fail(tr("В списке есть неполная сборка или повторяющийся ID."));
        ids.insert(id);
        // Read presentation state only from explicitly synthetic preview data.
        const auto preview = fixtureMode() ? row.value("Preview").toObject() : QJsonObject{};
        const auto last = QDateTime::fromString(preview.value("LastLaunch").toString(), Qt::ISODate);
        const auto cover = row.value("CoverId").toString();
        static const QSet<QString> covers{"mountains","ruins","pines","desert","snow","mushrooms","coast","swamp","cherry","islands"};
        next.append({id, name, game, loader, row.value("LoaderVersion").toString(),
                     row.value("Provider").toString(), covers.contains(cover) ? cover : QString{}, std::clamp(row.value("MemoryMiB").toInt(2048),512,32768),
                     preview.value("Prepared").toBool(), fixtureMode() ? (last.isValid() ? last.toMSecsSinceEpoch() : 0) : std::clamp<qint64>(row.value("LastLaunchMs").toInteger(),0,QDateTime::currentMSecsSinceEpoch()),
                     std::max<qint64>(0, preview.value("PlayedSeconds").toInteger())});
        const auto days=row.value("BackupDays").toInt(0);
        next.last().backupDays=(days>=0 && days<=7)?days:0;
        next.last().switchedRuntime=row.value("SwitchedRuntime").toBool();
        next.last().favorite=row.value("Favorite").toBool();
        const auto format=row.value("ArchiveFormat").toString();
        if(format=="Modrinth" || format=="CurseForge" || PackShareRuntime::splitArchive(format)) {
            next.last().archiveFormat=format;
            next.last().pendingFiles=std::clamp(row.value("PendingFiles").toInt(),0,15000);
        }
        const auto source = row.value("ManifestSource").toObject();
        if (PackFiles::validSource(source)) next.last().manifestSource=source;
        auto &record=next.last();
        const auto origin=row.value("ArchiveOrigin").toString();
        if(origin=="local-archive" || origin=="local-folder" ||
           (origin=="verified-catalogue" && PackFiles::validSource(record.manifestSource))) record.archiveOrigin=origin;
        // Older catalogue imports kept the pins actually used by the launcher; an archive
        // did not populate ManifestSource from its own contents. Provider/name never count.
        if(record.archiveOrigin.isEmpty() && !record.archiveFormat.isEmpty() &&
           record.archiveFormat!="LocalFolder" && record.archiveFormat!="WpfContent") {
            record.archiveOrigin=record.archiveFormat=="Modrinth" && PackFiles::validSource(record.manifestSource)
                ?QStringLiteral("verified-catalogue"):QStringLiteral("local-archive");
        }
        if(record.archiveOrigin=="local-archive") {
            const auto revision=row.value("ArchiveRevision").toString();
            record.archiveRevision=PackFiles::isCanonicalId(revision)?revision:id;
            if(row.value("AcceptedArchiveRevision").toString()==record.archiveRevision)
                record.acceptedArchiveRevision=record.archiveRevision;
        }
        next.last().destination = preview.value("Destination").toString().simplified().left(160);
    }
    if(!fixtureMode()) assignDefaultCovers(next);
    beginResetModel();
    packs_ = std::move(next);
    rebuild();
    endResetModel();
    if (!error_.isEmpty()) { error_.clear(); emit errorChanged(); }
    jobNotice_.clear();
    emit countChanged(); emit jobsChanged();
    return true;
}
bool Library::fail(QString reason) { error_ = std::move(reason); emit errorChanged(); return false; }
int Library::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : count()+static_cast<int>(archiveImports_.size()); }
QVariant Library::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.column() != 0 || index.row() < 0 || index.row() >= rowCount()) return {};
    if(index.row()>=count()) {
        const auto &job=archiveImports_.at(index.row()-count());
        switch(role) {
        case ImportKey: return job.key;
        case Qt::DisplayRole: case Name: return job.title;
        case PackId: case Minecraft: case Loader: case LoaderVersion: case Provider: case Cover: case JobText: case JobBadge:
            return QString{};
        case JobStage: return Preparing;
        case Memory: case Played: case JobProgress: case LastLaunch: return 0;
        case Prepared: case Favorite: return false;
        default: return {};
        }
    }
    const auto &p = packs_.at(visible_.at(index.row()));
    switch (role) {
        case ImportKey: return QString{};
        case Qt::DisplayRole: case Name: return p.name;
        case PackId: return p.id;
        case Minecraft: return p.minecraft;
        case Loader: return p.loader;
        case LoaderVersion: return p.loaderVersion;
        case Memory: return p.memory;
        case Provider: return p.provider;
        case Prepared: return p.prepared;
        case Played: return played(p);
        case LastLaunch: return p.lastLaunch;
        case Favorite: return p.favorite;
        case Cover: return p.cover;
        case JobStage: return p.stage;
        case JobProgress: return p.progress;
        case JobBadge:
            if(p.stage==Removing) return tr("Удаление");
            return p.stage == Queued ? tr("В очереди") : p.stage == Cancelling ? tr("Отмена") :
                p.stage == Cleaning ? tr("Очистка") : QString::number(p.progress) + "%";
        case JobText:
            if (p.stage == Removing) return tr("Подготовка к удалению сборки…");
            if (p.stage == Queued) return tr("В очереди на установку");
            if (p.stage == Cancelling) return tr("Отменяем…");
            if (p.stage == Cleaning) return tr("Удаляем временные файлы…");
            if (p.stage == Preparing) return p.progress < 28 ? tr("Подготавливаем библиотеки…") :
                p.progress < 70 ? tr("Подготавливаем файлы сборки…") : tr("Проверяем сборку…");
            return QString{};
        default: return {};
    }
}
QString Library::playtimeKey(const QString &id) const {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id)) return {};
    for(const auto &pack:packs_) if(pack.id==id) return playtimeKey(pack);
    return {};
}

QString Library::playtimeKey(const Pack &p) {
    const auto project=p.manifestSource.value("Project").toString();
    return project.isEmpty() ? QStringLiteral("local:")+QUuid(p.id).toString(QUuid::Id128)
                             : QStringLiteral("modrinth:")+project;
}

qint64 Library::played(const Pack &p) const {
    if(fixtureMode() && !external_) return p.played;
    if(readOnly() || p.stage!=Idle) return 0;
    return serverPackTimes_.value(playtimeKey(p).toLower());
}

void Library::setServerPackTimes(const QHash<QString,qint64> &times) {
    if(serverPackTimes_==times) return;
    auto previous=std::exchange(serverPackTimes_,times);
    bool visibleChanged=false;
    for(const int packIndex:visible_) {
        const auto &pack=packs_.at(packIndex);
        if(played(pack)!=previous.value(playtimeKey(pack).toLower())) {visibleChanged=true;break;}
    }
    if(!fixtureMode() && !readOnly() && visibleChanged && !visible_.isEmpty()) {
        if(sort_==2) {
            // Preserve persistent model indexes on reordering; the selected pack is keyed by ID.
            emit layoutAboutToBeChanged({},QAbstractItemModel::VerticalSortHint);
            const auto prior=persistentIndexList();
            const auto oldOrder=visible_;
            rebuild();
            QHash<int,int> rowForPack;
            for(int i=0;i<visible_.size();++i) rowForPack.insert(visible_[i],i);
            QModelIndexList after;
            for(const auto &old:prior)
                after.append(old.row()>=oldOrder.size()?index(old.row(),0):index(rowForPack.value(oldOrder.at(old.row()),-1),0));
            changePersistentIndexList(prior,after);
            emit layoutChanged({},QAbstractItemModel::VerticalSortHint);
        }
        emit dataChanged(index(0,0),index(visible_.size()-1,0),{Played});
    }
    ++playtimeRevision_;
    emit playtimeChanged();
}

QHash<int, QByteArray> Library::roleNames() const {
    return {{PackId, "packId"}, {Name, "packName"}, {Minecraft, "minecraft"}, {Loader, "loader"},
            {LoaderVersion, "loaderVersion"}, {Memory, "memoryMiB"}, {Provider, "provider"},
            {Prepared, "packPrepared"}, {Played, "packPlayed"}, {Cover,"packCover"},{JobStage,"packJobStage"}, {JobProgress,"packJobProgress"},
            {JobText,"packJobText"},{JobBadge,"packJobBadge"},{ImportKey,"packImportKey"},{LastLaunch,"packLastLaunch"},{Favorite,"favorite"}};
}
void Library::search(const QString &query) {
    const auto trimmed = query.trimmed();
    if (query_ == trimmed) return;
    beginResetModel();
    query_ = trimmed;
    rebuild();
    endResetModel();
    emit countChanged();
}
void Library::setFilter(int mode) {
    if (mode < 0 || mode > 3 || mode == filter_) return;
    beginResetModel(); filter_ = mode; rebuild(); endResetModel(); emit countChanged();
}
void Library::setSort(int mode) {
    if (mode < 0 || mode > 2 || mode == sort_) return;
    beginResetModel(); sort_ = mode; rebuild(); endResetModel(); emit countChanged();
}
bool Library::setFavorite(const QString &id,bool favorite) {
    if(readOnly() || id.isEmpty()) return false;
    auto next=packs_;
    const auto pack=std::find_if(next.begin(),next.end(),[&](const Pack &p){return p.id==id;});
    if(pack==next.end()) return false;
    if(pack->favorite==favorite) return true;
    pack->favorite=favorite;
    if(fixtureMode()) {
        beginResetModel(); packs_=std::move(next); rebuild(); endResetModel(); emit countChanged();
        return true;
    }
    return commitCatalog(std::move(next));
}
void Library::recordClientLaunch(const QString &id) {
    if(fixtureMode() || readOnly()) return;
    auto next=packs_;
    const auto chosen=std::find_if(next.begin(),next.end(),[&](const Pack &pack){return pack.id==id;});
    if(chosen==next.end()) return;
    chosen->lastLaunch=QDateTime::currentMSecsSinceEpoch();
    commitCatalog(std::move(next));
}
QVariantMap Library::recentPreview() const {
    const Pack *latest = nullptr;
    for (const auto &pack : packs_)
        if (pack.stage == Idle && pack.lastLaunch > 0 && (!latest || pack.lastLaunch > latest->lastLaunch)) latest = &pack;
    return latest ? describe(*latest) : QVariantMap{};
}
QVariantMap Library::activePack(const QString &id) const {
    if (id.isEmpty()) return {};
    for (const int index : visible_) {
        const auto &p = packs_.at(index);
        if (p.id == id) return describe(p);
    }
    return {};
}
void Library::rebuild() {
    visible_.clear();
    for (int i = 0; i < packs_.size(); ++i) {
        const auto &p = packs_[i];
        if (filter_ == 3 && !p.favorite) continue;
        if (p.stage == Idle && ((filter_ == 1 && !p.prepared) || (filter_ == 2 && p.prepared))) continue;
        if (query_.isEmpty() || p.name.contains(query_, Qt::CaseInsensitive) ||
            p.minecraft.contains(query_, Qt::CaseInsensitive) ||
            p.loader.contains(query_, Qt::CaseInsensitive)) visible_.append(i);
    }
    QCollator collator{QLocale(QLocale::Russian)};
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    std::sort(visible_.begin(), visible_.end(), [&](int a, int b) {
        const auto &l = packs_[a], &r = packs_[b];
        if ((l.stage != Idle) != (r.stage != Idle)) return l.stage != Idle;
        if (l.stage != Idle && r.stage != Idle && l.ticket != r.ticket) return l.ticket < r.ticket;
        if (sort_ == 1 && l.lastLaunch != r.lastLaunch) return l.lastLaunch > r.lastLaunch;
        if (sort_ == 2 && played(l) != played(r)) return played(l) > played(r);
        const int cmp = collator.compare(l.name, r.name);
        return cmp ? cmp < 0 : l.id < r.id;
    });
}

QVariantList Library::installationOperations(bool english) const {
    QVariantList result;
    for(const auto &pack:packs_) {
        if(pack.stage==Idle || pack.stage==Removing) continue;
        const auto phase=pack.stage==Queued?tr("В очереди"):
            pack.stage==Cancelling?tr("Отмена…"):pack.stage==Cleaning?tr("Очистка временных файлов…"):
            tr("Установка сборки");
        result.append(InstallMeter::row("queue:"+pack.id,pack.name,phase,
            pack.stage==Preparing?pack.progress/100.:-1.,pack.stage!=Queued));
    }
    const auto add=[&](const QString &key,const QString &title,const QString &action,const std::shared_ptr<ContentTransfer> &meter) {
        if(!meter) return;
        const auto phase=meter->cancelled()?tr("Отмена…"):meter->verifying.load()?tr("Проверка файлов…"):
            meter->phase.load()==ContentTransfer::Committing?tr("Сохраняем изменения…"):
            meter->downloading.load()?tr("Скачивание…"):action;
        result.append(InstallMeter::row(key,title,phase,InstallMeter::fraction(*meter)));
    };
    const auto packName=[this](const QString &id,const QString &fallback) {
        for(const auto &p:packs_) if(p.id==id) return p.name;
        return fallback;
    };
    const auto addImport=[&](const QString &key,const QString &title,const std::shared_ptr<ContentTransfer> &meter) {
        if(!meter) return;
        const auto status=archiveTransferStatus(*meter,english);
        auto phase=status.value("step").toString();
        const auto progress=status.value("progressText").toString();
        if(!progress.isEmpty()) phase+=QStringLiteral(" · ")+progress;
        result.append(InstallMeter::row(key,title,phase,InstallMeter::fraction(*meter)));
    };
    addImport("catalogue",liveModpackTitle_.isEmpty()?(english?QStringLiteral("Catalogue modpack"):tr("Сборка из каталога")):liveModpackTitle_,liveModpackTask_);
    for(const auto &job:archiveImports_) addImport(job.key,job.title,job.transfer);
    addImport("shared",english?QStringLiteral("Modpack import"):tr("Импорт сборки"),sharedImport_);
    add("component",packName(contentImportId_,tr("Компоненты сборки")),
        modUpdateTask_?tr("Обновление модов…"):tr("Установка компонентов…"),contentTransfer_);
    add("missing",packName(pendingId_,tr("Файлы сборки")),tr("Подготовка файлов…"),pending_);
    if(removalProgress_) result.append(InstallMeter::row("remove:"+removalId_,removalTitle_,
        removalProgress_->expected.load()>0 ? tr("Удаление файлов сборки…") : tr("Подготовка к удалению…"),
        InstallMeter::fraction(*removalProgress_)));
    if(wpfImportRunning()) result.append(InstallMeter::row("wpf",tr("Перенос из WPF"),wpfImportStatus(),
        InstallMeter::fraction(*clone_)));
    return result;
}

int Library::runningJobs() const {
    return static_cast<int>(std::count_if(packs_.begin(), packs_.end(),
        [](const Pack &p) { return p.stage == Preparing || p.stage == Cancelling; }));
}
int Library::queuedJobs() const {
    return static_cast<int>(std::count_if(packs_.begin(), packs_.end(), [](const Pack &p) { return p.stage == Queued; }));
}
int Library::cleaningJobs() const {
    return static_cast<int>(std::count_if(packs_.begin(), packs_.end(), [](const Pack &p) { return p.stage == Cleaning; }));
}
void Library::fillSlots() {
    constexpr int parallelLimit = 3;
    int available = parallelLimit - runningJobs() - cleaningJobs();
    while (available > 0) {
        Pack *oldest = nullptr;
        for (auto &p : packs_) if (p.stage == Queued && (!oldest || p.ticket < oldest->ticket)) oldest = &p;
        if (!oldest) return;
        oldest->stage = Preparing;
        --available;
    }
}
void Library::notifyRows() {
    if (rowCount()) emit dataChanged(index(0),index(rowCount()-1),{JobStage,JobProgress,JobText,JobBadge});
    emit jobsChanged();
}
QString Library::addPreviewPack(const QString &name, const QString &game, const QString &loader,
                                const QString &build, const QString &provider, bool prepare) {
    return addPackRecord(name,game,loader,build,provider,4096,prepare);
}
QString Library::createPackWithMemory(const QString &name,const QString &game,const QString &loader,
                                      const QString &build,int memoryMiB,bool prepare) {
    if(memoryMiB<512 || memoryMiB>32768 || memoryMiB%512!=0) return {};
    return addPackRecord(name,game,loader,build,{},memoryMiB,prepare);
}
QString Library::addPackRecord(const QString &name,const QString &game,const QString &loader,const QString &build,
                               const QString &provider,int memoryMiB,bool prepare) {
    const auto title = name.simplified();
    if (title.isEmpty() || title.size() > 84 || game.isEmpty() || loader.isEmpty()
        || runningJobs()+queuedJobs()+cleaningJobs() >= 24) return {};
    if(!fixtureMode()){
        if(readOnly() || prepare || !provider.isEmpty()){ announce(tr("Можно создать только локальную запись без установки.")); return {}; }
        if(std::any_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.name.compare(title,Qt::CaseInsensitive)==0;})){
            announce(tr("В библиотеке уже есть сборка с таким названием.")); return {};
        }
        const auto id=QUuid::createUuid().toString(QUuid::WithoutBraces);
        auto next=packs_;
        next.append(Pack{id,title,game,loader,build,{}, {},memoryMiB,false,0,0});
        const auto target=PackFiles::newInstancePath(catalog_->directory(),id,title);
        if(target.isEmpty()) return {};
        if(!QDir().mkdir(target) || !PackFiles::bindInstanceOwner(target,id) || !commitCatalog(std::move(next))) {
            PackFiles::abandonInstanceReservation(catalog_->directory(),id,target); return {};
        }
        rememberPackAction(id,"created");
        announce(tr("Запись сборки сохранена. Файлы игры не установлены."));
        return id;
    }
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    beginResetModel();
    Pack next{id,title,game,loader,build,provider,{},memoryMiB,false,0,0};
    next.temporary = prepare;
    if (prepare) { next.stage = Queued; next.ticket = ++nextTicket_; }
    packs_.append(next);
    fillSlots();
    rebuild();
    endResetModel();
    jobNotice_ = prepare ? tr("Сборка добавлена в очередь предпросмотра.") : tr("Сборка добавлена в библиотеку предпросмотра.");
    emit countChanged(); emit jobsChanged();
    return id;
}
bool Library::preparePreview(const QString &id) {
    if(!fixtureMode()) return announce(tr("Установка Minecraft пока не подключена."));
    for (auto &p : packs_) if (p.id == id) {
        if (p.stage != Idle || p.prepared || runningJobs()+queuedJobs()+cleaningJobs() >= 24) return false;
        beginResetModel();
        p.stage = Queued; p.progress = 0; p.ticket = ++nextTicket_;
        fillSlots(); rebuild(); endResetModel();
        jobNotice_.clear();
        emit countChanged(); emit jobsChanged();
        return true;
    }
    return false;
}
bool Library::cancelPreview(const QString &id) {
    for (auto &p : packs_) if (p.id == id) {
        if (p.stage != Preparing && p.stage != Queued) return false;
        if (p.stage == Queued) {
            beginResetModel();
            if (p.temporary) {
                const auto row = static_cast<qsizetype>(&p - packs_.data());
                packs_.removeAt(row);
            } else p.stage = Idle;
            fillSlots(); rebuild(); endResetModel();
            jobNotice_ = tr("Задание снято с очереди.");
            emit countChanged(); emit jobsChanged();
        } else {
            p.stage = Cancelling;
            jobNotice_ = tr("Отмена тестовой операции…");
            notifyRows();
        }
        return true;
    }
    return false;
}
void Library::advancePreview() {
    if (!runningJobs() && !queuedJobs() && !cleaningJobs()) return;
    bool changesLibrary = false;
    for (const auto &p : packs_) {
        if (p.stage == Cleaning || (p.stage == Preparing && p.progress >= 84)) { changesLibrary = true; break; }
    }
    if (changesLibrary) beginResetModel();
    for (int i = packs_.size()-1; i >= 0; --i) {
        auto &p = packs_[i];
        switch (p.stage) {
            case Preparing:
                p.progress = std::min(p.progress+16,100);
                if (p.progress >= 100) {
                    p.stage = Idle; p.prepared = true; p.temporary = false;
                    jobNotice_ = tr("Тестовая подготовка завершена. Файлы не изменены.");
                }
                break;
            case Cancelling:
                p.stage = Cleaning;
                jobNotice_ = tr("Очистка тестовой операции…");
                break;
            case Cleaning:
                if (p.temporary) packs_.removeAt(i);
                else { p.stage = Idle; p.progress = 0; }
                jobNotice_ = tr("Тестовая операция отменена.");
                break;
            default: break;
        }
    }
    fillSlots();
    if (changesLibrary) { rebuild(); endResetModel(); emit countChanged(); emit jobsChanged(); }
    else notifyRows();
}
QString Library::previewArchiveName(const QUrl &file, bool curseOnly) const {
    // Name validation only. Never open, inspect, extract, or move this path.
    if (!file.isLocalFile() || !file.host().isEmpty()) return {};
    const QFileInfo path(file.toLocalFile());
    const auto type = path.suffix().toLower();
    if (curseOnly ? type != "zip" : (type != "zip" && type != "mrpack" && type != "with" && type != "json")) return {};
    const auto base = path.completeBaseName().simplified().left(84);
    return base.trimmed();
}
QString Library::previewModrinthProject(const QString &text) const {
    const QUrl url(text.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != "https" || url.host() != "modrinth.com" ||
        !url.userInfo().isEmpty() || url.port() != -1) return {};
    static const QRegularExpression project(R"(^/modpack/([a-zA-Z0-9_-]{1,64})(?:/version/[a-zA-Z0-9_.-]{1,64})?/?$)");
    return project.match(url.path(QUrl::FullyEncoded)).captured(1).toLower();
}

QVariantMap Library::describe(const Pack &p) const {
    return {{"id",p.id},{"name",p.name},{"game",p.minecraft},{"loader",p.loader},{"build",p.loaderVersion},
        {"memory",p.memory},{"prepared",p.prepared},{"played",played(p)},{"cover",p.cover},{"stage",int(p.stage)},{"provider",p.provider},{"destination",p.destination},{"backupDays",p.backupDays},{"archiveFormat",p.archiveFormat},{"pendingFiles",p.pendingFiles},{"switchedRuntime",p.switchedRuntime}};
}
QJsonObject Library::gameInvitationPack(const QString &id) const {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id)) return {};
    for(const auto &pack:packs_) {
        if(pack.id!=id || pack.stage!=Idle) continue;
        const auto name=pack.name.simplified();
        if(!PackFiles::validManifestFields(name,pack.minecraft,pack.loader,pack.loaderVersion) ||
           pack.minecraft.size()>64 || pack.loaderVersion.size()>64) return {};
        const auto &source=pack.manifestSource;
        const bool pinned=PackFiles::validSource(source);
        return {{"name",name},{"minecraft",pack.minecraft},{"loader",pack.loader},
            {"loader_version",pack.loaderVersion.isEmpty()?QJsonValue(QJsonValue::Null):QJsonValue(pack.loaderVersion)},
            {"pack_version",QJsonValue(QJsonValue::Null)},
            {"project",pinned?source["Project"]:QJsonValue(QJsonValue::Null)},
            {"release",pinned?source["Version"]:QJsonValue(QJsonValue::Null)},
            {"sha512",pinned?QJsonValue(source["Sha512"].toString().toLower()):QJsonValue(QJsonValue::Null)}};
    }
    return {};
}

QVariantMap Library::previewPack(const QString &id) const {
    for (const auto &pack : packs_) if (pack.id == id) return describe(pack);
    return {};
}
QVariantList Library::previewPacksExcept(const QString &id) const {
    QVariantList list;
    for (const auto &p : packs_) if (p.id != id && p.stage == Idle) list.append(describe(p));
    return list;
}
QString Library::curseInstance(const QString &id) const {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) ||
       std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.archiveFormat=="CurseForge";})) return {};
    return PackFiles::ensureFolder(catalog_->directory(),id,false);
}
QVariantMap Library::cursePackFiles(const QString &id) const {
    return PackCurseList::display(curseInstance(id));
}
bool Library::copyCursePackFiles(const QString &id,int project,int file) {
    const auto all=PackCurseList::load(curseInstance(id));
    QString value;
    if(all.valid && project==0 && file==0) value=PackCurseList::plainText(all);
    else if(all.valid && std::any_of(all.required.cbegin(),all.required.cend(),[&](const auto &row) {
        return row.project==project && row.file==file;
    })) value=PackCurseList::label({project,file})+QStringLiteral(" — ")+PackCurseList::projectUrl(project).toString();
    if(value.isEmpty() || !QGuiApplication::clipboard()) return announce(tr("Список CurseForge недоступен."));
    QGuiApplication::clipboard()->setText(value);
    return true;
}
bool Library::openCurseProject(const QString &id,int project,int file) {
    const auto all=PackCurseList::load(curseInstance(id));
    if(!all.valid || !std::any_of(all.required.cbegin(),all.required.cend(),[&](const auto &row){
        return row.project==project && row.file==file;
    })) return announce(tr("Эта запись не найдена в манифесте CurseForge."));
    return QDesktopServices::openUrl(PackCurseList::projectUrl(project));
}

QVariantMap Library::pendingPackFiles(const QString &id) const {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) ||
       std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.archiveFormat=="Modrinth";}))
        return {{"available",false}};
    return PackPending::display(PackFiles::ensureFolder(catalog_->directory(),id,false),id);
}
bool Library::cancelPendingFile(const QString &id) {
    if(!pending_ || pendingId_!=id || !pending_->cancel()) return false;
    emit pendingFileChanged(); return true;
}
bool Library::installPendingFolder(const QString &id,const QUrl &folder) {
    return installPendingFile(id,{},folder);
}
QVariantList Library::pendingRepairPoints(const QString &id) const {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) ||
       std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.archiveFormat=="Modrinth";})) return {};
    return PackPending::repairPoints(PackFiles::ensureFolder(catalog_->directory(),id,false));
}
bool Library::rollbackPendingRepair(const QString &id,const QString &point) {
    return runPendingFileJob(id,point,{},false,true,true);
}
bool Library::repairPendingFile(const QString &id,const QString &key,const QUrl &file) {
    if(key.isEmpty()) return announce(tr("Выбери файл сборки для замены."));
    return runPendingFileJob(id,key,file,false,true);
}
bool Library::verifyInstalledPendingFiles(const QString &id) {
    return runPendingFileJob(id,{},{},true);
}
bool Library::installPendingFile(const QString &id,const QString &key,const QUrl &file) {
    return runPendingFileJob(id,key,file,false);
}
bool Library::downloadPendingModrinth(const QString &id) {
    return runPendingFileJob(id,{},{},false,false,false,true);
}
bool Library::runPendingFileJob(const QString &id,const QString &key,const QUrl &file,bool verify,bool repair,bool rollback,bool downloadExact) {
    if(downloadExact && (!modUpdateEditable_ || !modUpdateEditable_(id) || packRemovalBusy() || archiveInspectBusy()))
        return announce(tr("Close the game or wait for the other pack activity before downloading missing mods."));
    if(fixtureMode() || readOnly() || pendingFileBusy() || contentImportBusy_ || sharedImportBusy() ||
       comparisonBusy() || cloneBusy() || backupBusy() || packExportBusy() || !PackFiles::isCanonicalId(id) ||
       std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle && p.archiveFormat=="Modrinth";}))
        return announce(tr("Проверка файлов сборки сейчас недоступна."));
    const auto instance=PackFiles::ensureFolder(catalog_->directory(),id,false);
    if(instance.isEmpty()) return announce(tr("Папка сборки недоступна."));
    const QFileInfo restoreMarker(PackRestore::markerPath(instance));
    if(verify && (restoreMarker.exists() || PackFiles::redirected(restoreMarker)))
        return announce(tr("Сначала заверши восстановление сборки."));
    if(!verify && !recoverPackIfNeeded(instance).isEmpty()) return announce(tr("Папка сборки недоступна."));
    const auto transfer=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<PackPending::Result>(this);
    connect(watcher,&QFutureWatcher<PackPending::Result>::finished,this,[this,watcher,id,key,transfer,verify,repair,rollback]{
        const auto result=watcher->result();
        watcher->deleteLater();
        const auto error=transfer->cancelled()?tr("Проверка отменена. Сборка не изменена."):result.error;
        QString message=error;
        if(error.isEmpty()) {
            auto next=packs_;
            for(auto &p:next) if(p.id==id) p.pendingFiles=result.remaining;
            const auto current=previewPack(id).value("pendingFiles").toInt();
            const auto saved=current==result.remaining || commitCatalog(std::move(next));
            const auto summary=verify?tr("Совпали: %1. Нет файлов: %2. Не совпали или не читаются: %3.").arg(result.added).arg(result.missing).arg(result.conflicts):
                rollback?tr("Прежний файл возвращён. Копия заменённого файла: %1. Осталось проверить: %2.").arg(result.rescue).arg(result.remaining):
                repair?tr("Файл заменён. Копия прежнего в папке сборки: %1. Осталось файлов: %2.").arg(result.rescue).arg(result.remaining):
                key.isEmpty()?tr("Проверено и принято: %1. Конфликтов: %2. Осталось файлов: %3.").arg(result.added).arg(result.conflicts).arg(result.remaining):
                tr("Файл проверен. Осталось файлов: %1.").arg(result.remaining);
            message=saved?summary:summary+tr(" Не удалось обновить счётчик на карточке.");
            if(!verify && result.added>0) rememberPackAction(id,rollback?"pending-rollback":repair?"pending-repaired":"pending-verified");
        }
        pending_.reset(); pendingId_.clear(); emit pendingFileChanged();
        announce(message);
        emit pendingFileFinished(id,error.isEmpty(),message);
    });
    pending_=transfer; pendingId_=id; emit pendingFileChanged();
    watcher->setFuture(QtConcurrent::run([instance,id,key,file,transfer,verify,repair,rollback,downloadExact]{
        if(downloadExact) return PackExactRecovery::download(instance,id,
            [](const QStringList &hashes,ContentTransfer &task){return WitherHttp::lookupPublicModrinthHashes(hashes,task);},
            WitherHttp::download(ModJarCache::official),*transfer);
        return verify?PackPending::verifyInstalled(instance,*transfer,id):repair?PackPending::repair(instance,key,file,*transfer,rollback,id):key.isEmpty()?PackPending::addFolder(instance,file,*transfer,id):PackPending::add(instance,key,file,*transfer,id);}));
    return true;
}

QVariantList Library::backupList(const QString &id) const {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) ||
       std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id;})) return {};
    return PackBackup::list(catalog_->directory(),id);
}
bool Library::openBackupFolder(const QString &id) {
    if(fixtureMode() || readOnly() || std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id;})) return false;
    const auto home=PackBackup::location(catalog_->directory(),id);
    return !home.isEmpty() && QDesktopServices::openUrl(QUrl::fromLocalFile(home));
}
QVariantMap Library::backupStatus(const QString &id) const {
    if(!backup_ || backupId_!=id) return {};
    const auto total=backup_->expected.load(), count=backup_->copied.load();
    return {{"active",true},{"cancelling",backup_->cancelled()},{"total",total},{"label",QLocale().formattedDataSize(count)},
        {"fraction",total>0?qBound(0.0,double(count)/double(total),1.0):0.0}};
}
bool Library::cancelBackup(const QString &id) {
    if(!backup_ || backupId_!=id || !backup_->cancel()) return false;
    emit backupChanged(); return true;
}
bool Library::openRecoveryFolder(const QString &id) {
    if(id!=recoveryId_ || fixtureMode() || readOnly() || recoveryPath_.isEmpty() ||
       !PackFiles::plainDirectoryTree(recoveryPath_)) return false;
    const auto instance=PackFiles::ensureFolder(catalog_->directory(),id,false);
    return !instance.isEmpty() && QFileInfo(recoveryPath_).absolutePath()==instance &&
        QDesktopServices::openUrl(QUrl::fromLocalFile(recoveryPath_));
}
QString Library::archiveLaunchWarningRevision(const QString &id) const {
    if(fixtureMode()) return {};
    for(const auto &pack:packs_) {
        if(pack.id==id && pack.archiveOrigin=="local-archive" &&
           !pack.archiveRevision.isEmpty() && pack.archiveRevision!=pack.acceptedArchiveRevision)
            return pack.archiveRevision;
    }
    return {};
}
bool Library::acceptArchiveLaunchWarning(const QString &id,const QString &revision) {
    if(!catalog_ || readOnly() || revision.isEmpty() || revision!=archiveLaunchWarningRevision(id)) return false;
    auto next=packs_;
    for(auto &pack:next) if(pack.id==id && pack.stage==Idle) {
        pack.acceptedArchiveRevision=revision;
        return commitCatalog(std::move(next),false);
    }
    return false;
}
bool Library::restoreBackup(const QString &id,const QString &key) {
    if(fixtureMode() || readOnly() || backupBusy() || pendingFileBusy() || cloneBusy() || comparisonBusy() || sharedImportBusy() ||
       packExportBusy() || contentImportBusy_ || !PackFiles::isCanonicalId(id) || !PackBackup::validPoint(key))
        return announce(tr("Сборка недоступна для восстановления. Дождись завершения текущего переноса."));
    const auto found=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;});
    if(found==packs_.cend()) return announce(tr("Сборка больше не доступна."));
    if(found->archiveOrigin=="local-archive") {
        auto rows=packs_;
        auto &record=rows[qsizetype(found-packs_.cbegin())];
        record.archiveRevision=QUuid::createUuid().toString(QUuid::WithoutBraces);
        record.acceptedArchiveRevision.clear();
        if(!commitCatalog(std::move(rows),false)) return false;
    }
    const auto root=catalog_->directory();
    const auto transfer=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<PackRestore::Result>(this);
    connect(watcher,&QFutureWatcher<PackRestore::Result>::finished,this,[this,watcher,id,transfer]{
        const auto result=watcher->result();
        watcher->deleteLater();
        const auto error=transfer->cancelled()?PackBackup::cancelled():result.error;
        if(error.isEmpty()) { recoveryId_=id; recoveryPath_=result.rescue; rememberPackAction(id,"backup-restore"); }
        backup_.reset(); backupId_.clear(); emit backupChanged();
        const auto message=!error.isEmpty()?error:result.rescue.isEmpty()?tr("Файлы сборки восстановлены."):
            tr("Файлы сборки восстановлены. Прежняя папка: %1").arg(QDir::toNativeSeparators(result.rescue));
        announce(message);
        emit backupFinished(id,error.isEmpty(),message);
    });
    backup_=transfer; backupId_=id; emit backupChanged();
    watcher->setFuture(QtConcurrent::run([root,id,key,transfer]{return PackRestore::run(root,id,key,*transfer);}));
    return true;
}
bool Library::manageBackup(const QString &id,const QString &key) {
    if(fixtureMode() || readOnly() || backupBusy() || pendingFileBusy() || cloneBusy() || comparisonBusy() || sharedImportBusy() ||
       packExportBusy() || contentImportBusy_ || !PackFiles::isCanonicalId(id) || (!key.isEmpty() && !PackBackup::validPoint(key)))
        return announce(tr("Сборка недоступна для резервного копирования. Дождись завершения текущего переноса."));
    const auto found=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;});
    if(found==packs_.cend()) return announce(tr("Сборка больше не доступна."));
    const auto root=catalog_->directory();
    const auto transfer=std::make_shared<ContentTransfer>();
    const QJsonObject data={{"Name",found->name},{"Minecraft",found->minecraft},{"Loader",found->loader},
        {"LoaderVersion",found->loaderVersion},{"MemoryMiB",found->memory},{"CoverId",found->cover}};
    auto *watcher=new QFutureWatcher<QString>(this);
    connect(watcher,&QFutureWatcher<QString>::finished,this,[this,watcher,id,key,transfer]{
        const auto error=transfer->cancelled()?PackBackup::cancelled():watcher->result();
        watcher->deleteLater();
        backup_.reset(); backupId_.clear(); emit backupChanged();
        const auto result=error.isEmpty()?(key.isEmpty()?tr("Резервная копия создана."):tr("ZIP совпадает с сохранённой контрольной суммой.")):error;
        announce(result);
        if(error.isEmpty()) rememberPackAction(id,key.isEmpty()?"backup-manual":"backup-verified");
        emit backupFinished(id,error.isEmpty(),result);
    });
    backup_=transfer; backupId_=id; emit backupChanged();
    watcher->setFuture(QtConcurrent::run([root,id,key,data,transfer]{
        return key.isEmpty()?PackBackup::create(root,id,data,*transfer):PackBackup::verify(root,id,key,*transfer);
    }));
    return true;
}

QString Library::suggestCloneName(const QString &id) const {
    QString name;
    QSet<QString> existing;
    for(const auto &pack:packs_) {
        existing.insert(WorldZip::portableKey(pack.name));
        if(pack.id==id) name=pack.name;
    }
    if(name.isEmpty()) return {};
    for(int number=1;number<=packs_.size()+1;++number) {
        const auto suffix=number==1?tr(" (тестовая копия)"):tr(" (тестовая копия %1)").arg(number);
        auto stem=name.left(70-suffix.size());
        if(!stem.isEmpty() && stem.back().isHighSurrogate()) stem.chop(1);
        const auto result=stem.trimmed()+suffix;
        if(!existing.contains(WorldZip::portableKey(result))) return result;
    }
    return {};
}
QVariantMap Library::cloneStatus(const QString &id) const {
    if(!clone_ || cloneId_!=id) return {};
    const auto copied=clone_->copied.load(), total=clone_->expected.load();
    return {{"active",true},{"cancelling",clone_->cancelled()},{"total",total},
            {"label",QLocale().formattedDataSize(copied)},
            {"fraction",total>0?qBound(0.0,double(copied)/double(total),1.0):0.0}};
}
bool Library::cancelClone(const QString &id) {
    if(!clone_ || cloneId_!=id || !clone_->cancel()) return false;
    emit cloneChanged(); return true;
}
QVariantMap Library::wpfLibraryPreview(const QString &source) const {
    if(fixtureMode() || readOnly() || QFileInfo::exists(QDir(catalog_->directory()).filePath(".wpf-migration-dismissed"))) return {};
    QSet<QString> ids;
    for(const auto &pack:packs_) ids.insert(pack.id);
    const auto plan=WpfLibraryImport::inspect(source,ids);
    QVariantList list;
    for(const auto &p:plan.rows) list.append(QVariantMap{{"name",p.name},{"game",p.game},{"loader",p.loader}});
    return {{"packs",list},{"count",list.size()},{"skipped",plan.skipped},{"unavailable",plan.unavailable},{"token",QString::fromLatin1(plan.token)},{"error",plan.error}};
}

QString Library::wpfImportStatus() const {
    if(!wpfImportRunning()) return {};
    if(clone_->cancelled()) return tr("Останавливаем перенос WPF…");
    const int count=clone_->migrationTotal.load(), pack=clone_->migrationPack.load();
    if(pack<=0) return tr("Проверяем список сборок WPF…");
    const auto at=tr("Сборка %1 из %2").arg(pack).arg(count);
    if(clone_->verifying.load())
        return tr("%1: проверено файлов %2").arg(at).arg(clone_->verifiedFiles.load());
    const auto bytes=clone_->expected.load();
    if(bytes>0)
        return tr("%1: %2 из %3").arg(at,QLocale().formattedDataSize(qMin(clone_->copied.load(),bytes)),
                                        QLocale().formattedDataSize(bytes));
    return tr("%1: просмотрено файлов и папок %2").arg(at).arg(clone_->scannedFiles.load());
}
void Library::showWpfImportNotice(QString message) {
    wpfImportNotice_=std::move(message);
    const auto revision=++wpfNoticeRevision_;
    emit wpfImportNoticeChanged();
    if(wpfImportNotice_.isEmpty()) return;
    QTimer::singleShot(6500,this,[this,revision] {
        if(wpfNoticeRevision_!=revision) return;
        wpfImportNotice_.clear();
        emit wpfImportNoticeChanged();
    });
}

void Library::startWpfUpgradeImport(const QString &source) {
    if(source.isEmpty()) return;
    // Old imports had no durable marker. Reconcile only an exact row observed
    // in the actual WPF source, with an untouched local content-only layout.
    // Unknown/missing sources and existing native runtimes are left untouched.
    if(!fixtureMode() && !readOnly() && !cloneBusy() && !backupBusy() && !sharedImportBusy() &&
       !pendingFileBusy() && !comparisonBusy() && !packExportBusy() && !contentImportBusy_) {
        const auto evidence=WpfLibraryImport::inspect(source,{});
        const QString root=catalog_->directory();
        if(evidence.error.isEmpty() && PackFiles::plainDirectoryTree(root) &&
           QFileInfo(root).canonicalFilePath()!=QFileInfo(source).canonicalFilePath() &&
           !QFileInfo::exists(QDir(root).filePath(".wpf-migration-dismissed"))) {
            QHash<QString,WpfLibraryImport::Pack> candidates;
            for(const auto &row:evidence.rows) candidates.insert(row.id,row);
            auto next=packs_;
            bool changed=false;
            for(auto &row:next) {
                if(row.stage!=Idle || row.prepared || row.lastLaunch || !row.archiveFormat.isEmpty() ||
                   !row.provider.isEmpty() || !row.manifestSource.isEmpty()) continue;
                const auto old=candidates.constFind(row.id);
                if(old==candidates.cend() || old->game!=row.minecraft || old->loader!=row.loader || old->build!=row.loaderVersion) continue;
                const auto at=PackFiles::instancePath(root,row.id);
                if(at.isEmpty()) continue;
                const auto content=QDir(at).filePath("game");
                const auto rt=PackShareRuntime::path(at,row.minecraft,row.loader,row.loaderVersion);
                const QFileInfo versions(QDir(content).filePath("versions")), stage(rt);
                if(rt.isEmpty() || !PackFiles::plainDirectoryTree(content) ||
                   versions.exists() || PackFiles::redirected(versions) || stage.exists() || PackFiles::redirected(stage)) continue;
                row.archiveFormat=QStringLiteral("WpfContent");
                changed=true;
            }
            if(changed && !commitCatalog(std::move(next),false)) {
                showWpfImportNotice(tr("Could not save legacy pack preparation information. Pack files were not changed."));
                return;
            }
        }
    }
    const auto review=wpfLibraryPreview(source);
    if(!review.value("error").toString().isEmpty()) {
        showWpfImportNotice(tr("Сборки WPF не удалось прочитать. Оригиналы на месте."));
        return;
    }
    if(review.value("count").toInt()<=0) {
        const auto unavailable=review.value("unavailable").toInt();
        if(unavailable>0) showWpfImportNotice(tr("Сборок WPF не перенесено: %1. Оригиналы на месте.").arg(unavailable));
        return;
    }
    if(!importWpfLibrary(source,review.value("token").toString()))
        showWpfImportNotice(tr("Сборки WPF пока не перенесены. Оригиналы не изменены."));
}

bool Library::importWpfLibrary(const QString &source,const QString &token) {
    if(fixtureMode() || readOnly() || cloneBusy() || backupBusy() || pendingFileBusy() || sharedImportBusy() ||
       comparisonBusy() || packExportBusy() || contentImportBusy_) return false;
    QSet<QString> ids;
    for(const auto &pack:packs_) ids.insert(pack.id);
    const auto plan=WpfLibraryImport::inspect(source,ids);
    if(!plan.error.isEmpty() || plan.rows.isEmpty() || plan.token!=token.toLatin1() ||
       packs_.size()+plan.rows.size()>5000) return false;
    const auto root=catalog_->directory();
    if(!PackFiles::plainDirectoryTree(root) || QFileInfo(source).canonicalFilePath()==QFileInfo(root).canonicalFilePath()) return false;
    auto transfer=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<WpfLibraryImport::Ready>(this);
    transfer->migrationTotal=int(plan.rows.size());
    showWpfImportNotice({});
    clone_=transfer; cloneId_="wpf-migration";emit cloneChanged();
    connect(watcher,&QFutureWatcher<WpfLibraryImport::Ready>::finished,this,[this,watcher,root,plan,transfer] {
        const auto ready=watcher->result();
        watcher->deleteLater();
        QString message=ready.error;
        QVector<QPair<QString,QString>> moved;
        const auto activate=[&]() {
            if(fixtureMode() || readOnly() || catalog_->directory()!=root || ready.packs.size()!=plan.rows.size() ||
               !transfer->beginCommit()) return false;
            auto next=packs_;
            QSet<QString> ids,names;
            for(const auto &pack:next) {ids.insert(pack.id);names.insert(WorldZip::portableKey(pack.name));}
            const auto instances=QDir(root).filePath("instances");
            if(!PackFiles::plainDirectoryTree(instances)) return false;
            for(qsizetype i=0;i<plan.rows.size();++i) {
                const auto &p=plan.rows[i];
                if(ids.contains(p.id)) return false;
                const auto target=QDir(instances).filePath(p.id);
                const auto from=ready.packs[i].directory->filePath("instance");
                if(!PackShareImport::directoryMove(from,target)) return false;
                moved.append({target,from});
                QString title=p.name;
                for(int n=2;names.contains(WorldZip::portableKey(title));++n) {
                    const auto suffix=QStringLiteral(" (WPF %1)").arg(n);
                    title=p.name.left(84-suffix.size()).trimmed()+suffix;
                }
                names.insert(WorldZip::portableKey(title));
                next.append(Pack{p.id,title,p.game,p.loader,p.build,{},{},p.memory,false,0,0});
                next.last().archiveFormat=QStringLiteral("WpfContent");
            }
            return commitCatalog(std::move(next),false);
        };
        const bool ok=message.isEmpty() && !transfer->cancelled() && activate();
        if(!ok) {
            for(auto i=moved.crbegin();i!=moved.crend();++i)
                if(!PackShareImport::directoryMove(i->first,i->second))
                    message=tr("Оригиналы WPF сохранены. В папке Wither осталась незарегистрированная копия.");
            if(message.isEmpty()) message=transfer->cancelled()?PackClone::cancelled():
                tr("Не удалось добавить сборки. Оригиналы WPF сохранены.");
        } else if(plan.unavailable>0) {
            message=tr("Из WPF перенесено сборок: %1. Не перенесено: %2. Оригиналы на месте.").arg(plan.rows.size()).arg(plan.unavailable);
        } else message=tr("Из WPF перенесено сборок: %1. Подготовь их перед первым запуском.").arg(plan.rows.size());
        clone_.reset();cloneId_.clear();emit cloneChanged();
        showWpfImportNotice(message);
        emit wpfLibraryImported(ok,ok?int(plan.rows.size()):0,message);
    });
    watcher->setFuture(QtConcurrent::run([root,source,plan,ids,transfer]{
        return WpfLibraryImport::copy(root,source,plan,ids,*transfer);
    }));
    return true;
}

bool Library::clonePack(const QString &id,const QString &name,bool worlds) {
    if(fixtureMode() || readOnly() || cloneBusy() || backupBusy() || pendingFileBusy() || sharedImportBusy() || comparisonBusy() || packExportBusy() ||
       contentImportBusy_ || !PackFiles::isCanonicalId(id))
        return announce(tr("Сборка недоступна для копирования. Дождись завершения текущего переноса."));
    const auto title=name.simplified();
    if(title.isEmpty() || title.size()>70 || !PackFiles::plain(name))
        return announce(tr("Укажи название копии длиной от 1 до 70 символов."));
    const auto exists=[&]{
        return std::any_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p) {
            return WorldZip::portableKey(p.name)==WorldZip::portableKey(title);
        });
    };
    if(exists()) return announce(tr("Сборка с таким названием уже есть. Укажи другое название."));
    const auto source=std::find_if(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;});
    if(source==packs_.cend()) return announce(tr("Исходная сборка больше не доступна."));
    auto copy=*source;
    copy.id=QUuid::createUuid().toString(QUuid::WithoutBraces);
    if(copy.archiveOrigin=="local-archive") { copy.archiveRevision=copy.id; copy.acceptedArchiveRevision.clear(); }
    copy.name=title; copy.ticket=0; copy.progress=0; copy.temporary=false;
    copy.lastLaunch=0; copy.played=0; copy.destination.clear(); copy.prepared=false;
    copy.provider.clear(); copy.manifestSource={}; copy.backupDays=0;
    if(!PackShareRuntime::splitArchive(copy.archiveFormat)) copy.archiveFormat.clear();
    copy.pendingFiles=0;
    const auto root=catalog_->directory();
    if(!QDir().mkpath(root) || !PackFiles::plainDirectoryTree(root))
        return announce(tr("Папка библиотеки недоступна."));
    const auto transfer=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<PackClone::Stage>(this);
    connect(watcher,&QFutureWatcher<PackClone::Stage>::finished,this,[this,watcher,root,id,copy,transfer,worlds]{
        const auto result=watcher->result();
        watcher->deleteLater();
        QString newId, message=result.error;
        const auto publish=[&]() -> QString {
            if(fixtureMode() || readOnly() || catalog_->directory()!=root || !result.directory ||
               std::none_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id==id && p.stage==Idle;}))
                return tr("Библиотека изменилась во время копирования.");
            if(std::any_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){
                return WorldZip::portableKey(p.name)==WorldZip::portableKey(copy.name);
            })) return tr("Сборка с таким названием уже есть. Укажи другое название.");
            if(!transfer->beginCommit()) return PackClone::cancelled();
            const auto target=PackFiles::newInstancePath(root,copy.id,copy.name);
            bool keepReservation=false;
            const auto abandon=qScopeGuard([&]{
                if(!keepReservation) PackFiles::abandonInstanceReservation(root,copy.id,target);
            });
            const auto staged=result.directory->filePath("instance");
            if(target.isEmpty() || !PackFiles::bindInstanceOwner(staged,copy.id) || !PackShareImport::directoryMove(staged,target)) return tr("Не удалось создать отдельную папку сборки.");
            auto rows=packs_; rows.append(copy);
            if(!commitCatalog(std::move(rows))) {
                if(!PackShareImport::directoryMove(target,staged)) {
                    keepReservation=true; // Preserve any recovered files and their location.
                    return tr("Копия не добавлена в список. Файлы оставлены в отдельной папке %1.").arg(copy.id);
                }
                return jobNotice_;
            }
            keepReservation=true;
            newId=copy.id;
            if(!result.files) return tr("«%1» создана. У оригинала нет файлов для копирования.").arg(copy.name);
            return worlds?tr("«%1» создана. Скопированы файлы сборки, включая доступные миры и их копии.").arg(copy.name):
                          tr("«%1» создана. Моды и настройки скопированы без миров.").arg(copy.name);
        };
        if(transfer->cancelled()) message=PackClone::cancelled();
        else if(message.isEmpty()) message=publish();
        clone_.reset(); cloneId_.clear(); emit cloneChanged();
        announce(message);
        if(!newId.isEmpty()) { rememberPackAction(newId,"clone-new"); rememberPackAction(id,"clone-source"); }
        emit cloneFinished(id,newId,message);
    });
    clone_=transfer; cloneId_=id; emit cloneChanged();
    watcher->setFuture(QtConcurrent::run([root,id,worlds,transfer]{
        return PackClone::prepare(root,id,worlds,*transfer);
    }));
    return true;
}

QString Library::clonePreview(const QString &id, const QString &name) {
    const auto title = name.simplified();
    if (title.isEmpty() || title.size() > 84) return {};
    Pack copy{};
    for (const auto &p : packs_) {
        if (p.name.compare(title,Qt::CaseInsensitive) == 0) return {};
        if (p.id == id && p.stage == Idle) copy = p;
    }
    if (copy.id.isEmpty()) return {};
    copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    copy.name = title; copy.ticket = 0; copy.progress = 0; copy.temporary = false;
    copy.lastLaunch = 0; copy.played = 0; copy.destination.clear();
    if(!fixtureMode()) copy.prepared=false;
    auto next=packs_; next.append(copy);
    if(!commitCatalog(std::move(next))) return {};
    jobNotice_ = fixtureMode() ? tr("Добавлена карточка копии. Файлы не изменены.") : tr("Создана копия настроек. Файлы игры не скопированы.");
    emit countChanged(); emit jobsChanged();
    return copy.id;
}
QString Library::trashPackPath(const QString &id) const {
    if(fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) ||
       std::none_of(packs_.cbegin(), packs_.cend(), [&](const auto &pack){ return pack.id==id && pack.stage==Idle; })) return {};
    return PackFiles::ensureFolder(catalog_->directory(),id,false);
}
bool Library::canTrashPackFiles(const QString &id) const {
    return !trashPackPath(id).isEmpty();
}

bool Library::removePreview(const QString &id, bool deleteFiles) {
    if(readOnly() || readiness_ || releaseCheck_ || dailyReleaseTask_) return announce(tr("Заверши текущую операцию со сборкой."));
    QString instance;
    if(deleteFiles) {
        if(!canTrashPackFiles(id)) return announce(tr("Локальная папка сборки отсутствует или не принадлежит Wither."));
        instance=PackFiles::ensureFolder(catalog_->directory(),id,false);
    }
    if(contentImportBusy_ || packExportBusy() || sharedImportBusy() || comparisonBusy() || cloneBusy() || backupBusy() || pendingFileBusy()) return announce(tr("Дождись завершения переноса файлов сборки."));
    for (qsizetype i=0;i<packs_.size();++i) if (packs_[i].id == id && packs_[i].stage == Idle) {
        auto previous=packs_; auto next=previous; next.removeAt(i);
        if(!commitCatalog(std::move(next))) return false;
        if(deleteFiles && (PackFiles::ensureFolder(catalog_->directory(),id,false)!=instance || !QFile::moveToTrash(instance))) {
            if(!commitCatalog(std::move(previous)))
                return announce(tr("Файлы не удалены. Запись не удалось вернуть; папка осталась на диске."));
            emit countChanged(); emit jobsChanged();
            return announce(tr("Не удалось переместить папку в корзину. Запись и файлы сохранены."));
        }
        jobNotice_ = deleteFiles ? tr("Папка сборки перемещена в корзину.") : fixtureMode() ? tr("Карточка удалена из предпросмотра. Файлы не изменены.") : tr("Запись удалена из библиотеки. Файлы игры не изменены.");
        emit countChanged(); emit jobsChanged(); return true;
    }
    return false;
}


static bool removableBackupContents(const QString &path,const QString &id) {
    if(!PackFiles::plainDirectoryTree(path)) return false;
    QDirIterator entries(path,QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
    int seen=0;
    while(entries.hasNext()) {
        entries.next();
        const auto info=entries.fileInfo();
        if(++seen>1024 || !info.isDir() || PackFiles::redirected(info) ||
           PackBackup::seal(info.absoluteFilePath(),id,info.fileName()).isEmpty() ||
           QDir(info.absoluteFilePath()).entryList(QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot,QDir::Name)
                !=QStringList{"backup.zip","seal.json"}) return false;
    }
    return true;
}

QStringList Library::packRemovalPaths(const QString &id) const {
    const auto instance=trashPackPath(id);
    if(instance.isEmpty()) return {};
    QStringList paths{instance};
    const QDir catalog(catalog_->directory());
    const QFileInfo backupBase(catalog.filePath("instance-backups"));
    const QFileInfo historyBase(catalog.filePath("pack-history"));
    if(PackFiles::redirected(backupBase) || PackFiles::redirected(historyBase) ||
       (backupBase.exists() && !PackFiles::plainDirectoryTree(backupBase.absoluteFilePath())) ||
       (historyBase.exists() && !PackFiles::plainDirectoryTree(historyBase.absoluteFilePath()))) return {};
    const QFileInfo backups(QDir(backupBase.absoluteFilePath()).filePath(id));
    if(PackFiles::redirected(backups)) return {};
    if(backups.exists()) {
        const auto path=PackBackup::location(catalog.path(),id);
        if(path.isEmpty() || !removableBackupContents(path,id)) return {};
        paths.append(path);
    }
    const QFileInfo history(QDir(historyBase.absoluteFilePath()).filePath(id+".json"));
    const QFileInfo lock(history.absoluteFilePath()+".lock");
    if(PackFiles::redirected(history) || PackFiles::redirected(lock) || lock.exists()) return {};
    if(history.exists()) {
        QJsonArray rows;
        if(!PackHistory::read(history.absoluteFilePath(),rows)) return {};
        paths.append(history.absoluteFilePath());
    }
    return paths;
}

namespace {
struct LocalRemovalEntry { QString path; bool directory; };
bool collectRemovable(const QString &path,QList<LocalRemovalEntry> &entries) {
    const QFileInfo top(path);
    if(!PackFiles::plainDirectoryTree(top.absolutePath()) || PackFiles::redirected(top)) return false;
    if(top.isFile()) { entries.append({path,false}); return true; }
    if(!PackFiles::plainDirectoryTree(path)) return false;
    entries.append({path,true});
    QDirIterator it(path,QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot,QDirIterator::Subdirectories);
    const auto boundary=path+"/";
    while(it.hasNext()) {
        it.next();
        const auto entry=it.fileInfo();
        if(entries.size()>=250000 || !entry.absoluteFilePath().startsWith(boundary) ||
           PackFiles::redirected(entry) || (!entry.isDir() && !entry.isFile())) return false;
        entries.append({entry.absoluteFilePath(),entry.isDir()});
    }
    return true;
}
bool moveRemovalEntry(const QString &from,const QString &to) {
    const QFileInfo source(from),target(to);
    if(PackFiles::redirected(source) || PackFiles::redirected(target) || target.exists() ||
       !PackFiles::plainDirectoryTree(source.absolutePath()) || !PackFiles::plainDirectoryTree(target.absolutePath())) return false;
    if(source.isDir()) return PackShareImport::directoryMove(from,to);
    if(!source.isFile()) return false;
#ifdef Q_OS_WIN
    return MoveFileExW(QDir::toNativeSeparators(from).toStdWString().c_str(),
        QDir::toNativeSeparators(to).toStdWString().c_str(),0);
#else
    return QDir().rename(from,to);
#endif
}
}


bool Library::scanPackStorage(const QString &id) {
    if(!catalog_ || fixtureMode()) return false;
    const auto root=catalog_->directory();
    const auto instance=PackFiles::instancePath(root,id);
    if(instance.isEmpty() || !PackFiles::plainDirectoryTree(instance) || previewPack(id).isEmpty()) return false;
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,id]{
        const auto report=watcher->result();
        watcher->deleteLater();
        emit packStorageScanned(id,report);
    });
    watcher->setFuture(QtConcurrent::run([root,instance]{
        bool partial=false;
        QVariantMap result;
        for(const auto &key:QStringList{"saves","mods","screenshots","cache"})
            result.insert(key,PackStorage::measure(instance+"/game/"+key,partial));
        QVariantList candidates;
        for(const auto &name:PackStorage::allowed()) {
            const auto entry=PackStorage::candidate(root,name);
            if(!entry.isEmpty()) candidates.append(entry);
        }
        result.insert("partial",partial);
        result.insert("candidates",candidates);
        return result;
    }));
    return true;
}
bool Library::cleanPackStorage(const QString &id,const QVariantList &confirmed) {
    if(!catalog_ || fixtureMode() || readOnly() || !packClientIdle_ || !packClientIdle_() ||
       !modUpdateEditable_ || !modUpdateEditable_(id) || packRemovalBusy() || sharedImportBusy() ||
       archiveInspectBusy() || readiness_ || releaseCheck_ || dailyReleaseTask_ || cloneBusy() || backupBusy() ||
       pendingFileBusy() || confirmed.isEmpty() || confirmed.size()>PackStorage::allowed().size()) return false;
    if(PackFiles::instancePath(catalog_->directory(),id).isEmpty() || previewPack(id).isEmpty()) return false;
    QSet<QString> seen;
    for(const auto &entry:confirmed) {
        const auto row=entry.toMap();
        const auto name=row.value("name").toString();
        if(seen.contains(name) || !PackStorage::allowed().contains(name)) return false;
        seen.insert(name);
    }
    int removed=0;
    for(const auto &entry:confirmed)
        if(PackStorage::removeCandidate(catalog_->directory(),entry.toMap())) ++removed;
    announce(tr("Old catalogue files removed: %1. Skipped: %2.").arg(removed).arg(confirmed.size()-removed));
    return true;
}
bool Library::stagedPackDeletionPending() const {
    return stagedDeletion_ && !readOnly() && catalog_ && stagedDeletion_->catalog==catalog_->path();
}

QStringList Library::interruptedPackDeletionFolders() const {
    return !readOnly() && !packRemovalBusy() ? interruptedPackDeletionFolders_ : QStringList{};
}

void Library::refreshInterruptedPackDeletions() {
    QStringList folders;
    if(!readOnly() && catalog_) {
        const auto base=QDir(catalog_->directory()).filePath("instances");
        if(PackFiles::plainDirectoryTree(base)) {
            QDirIterator candidates(base,{".wither-delete-*"},
                QDir::Dirs|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
            static const QRegularExpression name(QStringLiteral("\\A\\.wither-delete-[A-Za-z0-9]{6}\\z"));
            for(int scanned=0;scanned<256 && candidates.hasNext() && folders.size()<32;++scanned) {
                candidates.next();
                const auto entry=candidates.fileInfo();
                const auto path=entry.absoluteFilePath();
                if(!name.match(entry.fileName()).hasMatch() || entry.absolutePath()!=base ||
                    !PackFiles::plainDirectoryTree(path) ||
                    (stagedDeletion_ && stagedDeletion_->stage==path)) continue;
                // Discovery only. A receipt on disk cannot authorize moving or deleting files.
                folders.append(QDir::toNativeSeparators(path));
            }
        }
    }
    folders.sort(Qt::CaseInsensitive);
    interruptedPackDeletionFolders_=std::move(folders);
    emit jobsChanged();
}

void Library::scheduleStagedPackDeletion() {
    const auto pending=stagedDeletion_;
    if(!pending || !pending->autoEligible || pending->autoQueued || !pending->autoDelay()) return;
    const int delay=pending->autoDelay();
    pending->autoQueued=true;
    QTimer::singleShot(delay,this,[this,pending] {
        if(stagedDeletion_!=pending) return;
        pending->autoQueued=false;
        ++pending->autoAttempts;
        if(!retryStagedPackDeletion()) scheduleStagedPackDeletion();
    });
}

bool Library::retryStagedPackDeletion() {
    const auto pending=stagedDeletion_;
    if(!pending || !catalog_ || pending->catalog!=catalog_->path() || readOnly() || packRemovalBusy()) return false;
    const auto meter=removalProgress_=std::make_shared<ContentTransfer>();
    removalTitle_=pending->title;
    auto *watcher=new QFutureWatcher<StagedPackErase::Result>(this);
    connect(watcher,&QFutureWatcher<StagedPackErase::Result>::finished,this,[this,pending,watcher]{
        const auto result=watcher->result();
        watcher->deleteLater();
        removalProgress_.reset(); removalId_.clear(); removalTitle_.clear();
        if(result.complete) {
            stagedDeletion_.reset();
            jobNotice_=tr("Пакет и все его подтверждённые файлы удалены.");
            refreshInterruptedPackDeletions();
        } else {
            pending->autoEligible=result.systemError==32 || (pending->awaitingUnlink && result.systemError==5);
            jobNotice_=result.systemError
                ? tr("Удаление не завершено (Windows: %1). Закройте программу, которая держит файл, или проверьте доступ и нажмите «Повторить удаление», не закрывая Wither.").arg(result.systemError)
                : tr("Не удалось подтвердить, что оставшиеся файлы принадлежат этому удалению. Они сохранены, автоматически их не удаляю.");
            scheduleStagedPackDeletion();
        }
        notifyRows();
    });
    jobNotice_=tr("Повторное удаление подтверждённых файлов…");
    watcher->setFuture(QtConcurrent::run([pending,meter]{return pending->run(*meter);}));
    notifyRows();
    return true;
}

bool Library::removePackPermanently(const QString &id,const QStringList &expected) {
    if(stagedDeletion_) return announce(tr("Сначала завершите начатое удаление. Нажмите «Повторить удаление»."));
    const auto refused=tr("Не удалось подтвердить безопасное удаление. Файлы сборки не удалены.");
    if(readOnly() || packRemovalBusy() || readiness_ || releaseCheck_ || dailyReleaseTask_ ||
       contentImportBusy_ || packExportBusy() || sharedImportBusy() || comparisonBusy() || cloneBusy() || backupBusy() || pendingFileBusy() ||
       (modUpdateEditable_ && !modUpdateEditable_(id)))
        return announce(tr("Сначала заверши текущую операцию или закрой игру этой сборки."));
    const auto paths=packRemovalPaths(id);
    if(paths.isEmpty() || paths!=expected) return announce(refused);
    const auto row=std::find_if(packs_.begin(),packs_.end(),[&](const auto &pack){return pack.id==id && pack.stage==Idle;});
    if(row==packs_.end()) return announce(refused);
    const auto original=*row;
    const auto catalogPath=catalog_->path(),catalogRoot=catalog_->directory();
    struct PreparedRemoval {
        QString stage, receipt, error;
        QByteArray receiptData;
        QStringList moved;
        QList<LocalRemovalEntry> entries;
    };
    const auto withResidue=[](const QString &path) {
        return tr("Удаление не завершилось. Оставшиеся файлы: %1").arg(QDir::toNativeSeparators(path));
    };
    const auto cleanup=[](const PreparedRemoval &p) {
        if(!PackFiles::plainDirectoryTree(p.stage) || PackFiles::redirected(QFileInfo(p.receipt))) return false;
        const auto remaining=QDir(p.stage).entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System);
        if(remaining!=QStringList{QFileInfo(p.receipt).fileName()}) return false;
        return QFile::remove(p.receipt) && QDir().rmdir(p.stage);
    };
    const auto restore=[paths,cleanup](const PreparedRemoval &p) {
        bool ok=true;
        for(qsizetype i=p.moved.size();i>0;--i)
            if(!moveRemovalEntry(p.moved.at(i-1),paths.at(i-1))) ok=false;
        return ok && cleanup(p);
    };
    const auto meter=removalProgress_=std::make_shared<ContentTransfer>();
    removalId_=id;removalTitle_=original.name;
    row->stage=Removing;
    jobNotice_=tr("Подготовка к удалению сборки…");
    auto *stageJob=new QFutureWatcher<PreparedRemoval>(this);
    connect(stageJob,&QFutureWatcher<PreparedRemoval>::finished,this,
        [this,stageJob,meter,catalogPath,catalogRoot,id,paths,original,refused,withResidue,cleanup,restore]{
        const auto phase=stageJob->future().takeResult();
        stageJob->deleteLater();
        const auto finish=[this](const QString &message){
            removalProgress_.reset();removalId_.clear();removalTitle_.clear();
            jobNotice_=message;
            refreshInterruptedPackDeletions();
            notifyRows();
        };
        if(!phase.error.isEmpty()) {
            for(auto &row:packs_) if(row.id==id && row.stage==Removing) row.stage=Idle;
            finish(phase.error);
            return;
        }
        auto next=packs_;
        const auto at=std::find_if(next.begin(),next.end(),[&](const auto &p){return p.id==id && p.stage==Removing;});
        const bool current=catalog_ && catalog_->path()==catalogPath && at!=next.end();
        if(current) next.erase(at);
        const bool committed=current && commitCatalog(std::move(next),false);
        struct EraseResult {bool complete=false,restored=false; quint32 native=0; QString entry; std::shared_ptr<StagedPackErase::Pending> pending;};
        auto *eraseJob=new QFutureWatcher<EraseResult>(this);
        connect(eraseJob,&QFutureWatcher<EraseResult>::finished,this,
            [this,eraseJob,catalogRoot,paths,id,original,committed,finish,withResidue,refused,stagingPath=phase.stage]{
            const auto outcome=eraseJob->result();
            eraseJob->deleteLater();
            if(outcome.complete) {
                PackFiles::abandonInstanceReservation(catalogRoot,id,paths.first());
                dailyAttempt_.remove(id);
                if(recoveryId_==id) { recoveryId_.clear(); recoveryPath_.clear(); }
                finish(tr("Сборка и её файлы удалены."));
                return;
            }
            if(!committed) {
                for(auto &row:packs_) if(row.id==id && row.stage==Removing) row.stage=Idle;
            } else if(outcome.restored) {
                auto restored=packs_;
                restored.append(original);
                if(!commitCatalog(std::move(restored),false)) {
                    finish(tr("Файлы возвращены, но не удалось записать сборку в каталог: %1")
                        .arg(QDir::toNativeSeparators(paths.first())));
                    return;
                }
            }
            if(outcome.pending) { stagedDeletion_=outcome.pending; scheduleStagedPackDeletion(); }
            const auto message=outcome.restored?refused:withResidue(stagingPath);
            if(outcome.native && !outcome.entry.isEmpty()) {
                finish(message+tr(" Файл: %1. Код Windows: %2. %3")
                    .arg(QDir::toNativeSeparators(outcome.entry)).arg(outcome.native)
                    .arg(outcome.native==32?tr("Файл занят другим процессом. Закройте игру или программу, которая держит файл."):
                         tr("Проверьте доступ к файлу. Не удаляйте заново созданную сборку.")));
            } else finish(message);
        });
        eraseJob->setFuture(QtConcurrent::run([phase,meter,committed,cleanup,restore,catalogPath,title=original.name]() -> EraseResult {
            if(!committed) return {false,restore(phase)};
#ifdef Q_OS_WIN
            auto pending=std::make_shared<StagedPackErase::Pending>();
            pending->stage=phase.stage; pending->receipt=phase.receipt; pending->catalog=catalogPath; pending->title=title;
            QFile receipt(phase.receipt);
            if(!receipt.open(QIODevice::ReadOnly)) return {false,restore(phase)};
            pending->receiptBytes=receipt.read(phase.receiptData.size()+1); receipt.close();
            if(pending->receiptBytes!=phase.receiptData) return {false,restore(phase)};
            for(auto it=phase.entries.crbegin();it!=phase.entries.crend();++it) {
                const auto identity=StagedPackErase::capture(it->path,it->directory);
                if(!identity) return {false,restore(phase)};
                pending->entries.append({it->path,it->directory,*identity});
            }
            const auto receiptId=StagedPackErase::capture(phase.receipt,false);
            const auto stageId=StagedPackErase::capture(phase.stage,true);
            if(!receiptId || !stageId) return {false,restore(phase)};
            pending->entries.append({phase.receipt,false,*receiptId});
            pending->entries.append({phase.stage,true,*stageId});
            const auto r=pending->run(*meter);
            if(r.complete) return {true,false};
            // A permanent refusal before the first unlink must leave the pack
            // usable. A sharing violation stays queued, and a partial erase
            // cannot be rolled back to a complete pack.
            if(!r.changed && pending->next==0 && !pending->awaitingUnlink &&
               (r.systemError==ERROR_ACCESS_DENIED || r.systemError==ERROR_WRITE_PROTECT)) {
                const bool intact=std::all_of(pending->entries.cbegin(),pending->entries.cend(),[](const auto &entry) {
                    return StagedPackErase::capture(entry.path,entry.directory)==entry.identity;
                });
                QFile receipt(phase.receipt);
                const bool receiptIntact=intact && receipt.open(QIODevice::ReadOnly) &&
                    receipt.read(phase.receiptData.size()+1)==phase.receiptData;
                receipt.close();
                if(receiptIntact && restore(phase))
                    return {false,true,r.systemError,pending->detail.mid(phase.stage.size()+1),{}};
            }
            pending->autoEligible=r.systemError==32 || (pending->awaitingUnlink && r.systemError==5);
            return {false,false,r.systemError,pending->detail.mid(phase.stage.size()+1),pending};
#else
            meter->expected=phase.entries.size();
            QElapsedTimer retryBudget;
            for(auto it=phase.entries.crbegin();it!=phase.entries.crend();++it) {
                const auto erased=StagedPackErase::exactEntry(phase.stage,it->path,it->directory,retryBudget);
                if(!erased.complete) return {false,!erased.changed && meter->copied.load()==0 && restore(phase),
                    erased.systemError,it->path.mid(phase.stage.size()+1)};
                meter->copied.fetch_add(1);
            }
            return {cleanup(phase),false};
#endif
        }));
    });
    stageJob->setFuture(QtConcurrent::run([paths,id,refused,withResidue,restore]() -> PreparedRemoval {
        PreparedRemoval p;
        const auto stop=[&](const QString &message) {
            p.error=message;
            return p;
        };
        const QFileInfo marker(PackRestore::markerPath(paths.first()));
        const QFileInfo lock(PackRestore::lockPath(paths.first()));
        if(marker.exists() || PackFiles::redirected(marker) || lock.exists() || PackFiles::redirected(lock))
            return stop(refused);
        {
            QList<LocalRemovalEntry> preflight;
            for(const auto &path:paths) if(!collectRemovable(path,preflight)) return stop(refused);
        }
        const auto parent=QFileInfo(paths.first()).absolutePath();
        if(!PackFiles::plainDirectoryTree(parent)) return stop(refused);
        QTemporaryDir stage(QDir(parent).filePath(".wither-delete-XXXXXX"));
        if(!stage.isValid() || QFileInfo(stage.path()).absolutePath()!=parent ||
           !PackFiles::plainDirectoryTree(stage.path())) return stop(refused);
        stage.setAutoRemove(false);
        p.stage=stage.path();
        p.receipt=stage.filePath("delete-receipt.json");
        QJsonArray targets;
        for(qsizetype i=0;i<paths.size();++i)
            targets.append(QJsonObject{{"Original",paths.at(i)},{"Staged",QStringLiteral("item-%1").arg(i)}});
        const auto bytes=QJsonDocument(QJsonObject{{"Format",1},{"PackId",id},{"Targets",targets}}).toJson();
        p.receiptData=bytes;
        {
            QFile note(p.receipt);
            if(!note.open(QIODevice::WriteOnly|QIODevice::NewOnly) || note.write(bytes)!=bytes.size() || !note.flush()) {
                note.close();
                if(!PackFiles::redirected(QFileInfo(p.receipt))) QFile::remove(p.receipt);
                QDir().rmdir(p.stage);
                return stop(refused);
            }
        }
        for(qsizetype i=0;i<paths.size();++i) {
            const auto dest=stage.filePath(QStringLiteral("item-%1").arg(i));
            if(!moveRemovalEntry(paths.at(i),dest)) return stop(restore(p)?refused:withResidue(p.stage));
            p.moved.append(dest);
        }
        for(const auto &path:p.moved)
            if(!collectRemovable(path,p.entries)) return stop(restore(p)?refused:withResidue(p.stage));
        return p;
    }));
    notifyRows();
    return true;
}

void Library::runDailyBackups() {
    if(packRemovalBusy() || fixtureMode() || readOnly() || backupBusy() || pendingFileBusy() || cloneBusy() || comparisonBusy() ||
       sharedImportBusy() || packExportBusy() || contentImportBusy_) return;
    const auto now=QDateTime::currentDateTime();
    const auto root=catalog_->directory(), index=catalog_->path();
    for(const auto &pack:packs_) {
        if(pack.backupDays==0 || pack.stage!=Idle || !PackFiles::isCanonicalId(pack.id)) continue;
        const auto prior=dailyAttempt_.value(pack.id);
        if(prior.isValid() && prior.date()==now.date() && prior>now) continue;
        const auto retry=now.addSecs(900);
        dailyAttempt_.insert(pack.id,retry.date()==now.date()?retry:QDateTime(now.date(),QTime(23,59,59,999)));
        const auto instance=PackFiles::ensureFolder(root,pack.id,false);
        if(instance.isEmpty() || !PackFiles::plainDirectoryTree(QDir(instance).filePath("game")) ||
           QFileInfo::exists(PackRestore::markerPath(instance)) ||
           PackFiles::redirected(QFileInfo(PackRestore::markerPath(instance)))) continue;
        const auto id=pack.id;
        const auto days=pack.backupDays;
        const QJsonObject data={{"Name",pack.name},{"Minecraft",pack.minecraft},{"Loader",pack.loader},
            {"LoaderVersion",pack.loaderVersion},{"MemoryMiB",pack.memory},{"CoverId",pack.cover}};
        const auto transfer=std::make_shared<ContentTransfer>();
        auto *watcher=new QFutureWatcher<PackBackup::DailyResult>(this);
        connect(watcher,&QFutureWatcher<PackBackup::DailyResult>::finished,this,[this,watcher,id,now,transfer]{
            const auto outcome=watcher->result();
            watcher->deleteLater();
            if(outcome.taken) dailyAttempt_.insert(id,QDateTime(now.date(),QTime(23,59,59,999)));
            backup_.reset(); backupId_.clear(); emit backupChanged();
            if(transfer->cancelled()) return;
            if(outcome.taken) rememberPackAction(id,"backup-daily");
            if(outcome.taken) emit backupFinished(id,true,outcome.error.isEmpty()?tr("Ежедневная копия создана."):outcome.error);
            else if(!outcome.error.isEmpty()) emit backupFinished(id,false,outcome.error);
        });
        backup_=transfer; backupId_=id; emit backupChanged();
        watcher->setFuture(QtConcurrent::run([root,index,id,data,days,now,transfer]{
            if(QDate::currentDate()!=now.date()) return PackBackup::DailyResult{};
            const auto stillEnabled=[&] {
                QJsonArray rows;
                OwnedPackCatalog unchanged(index);
                if(!unchanged.load(rows)) return false;
                for(const auto &entry:rows) {
                    const auto row=entry.toObject();
                    if(row["Id"].toString()==id) return row["BackupDays"].toInt()==days;
                }
                return false;
            };
            return PackBackup::captureDaily(root,id,data,days,now,*transfer,stillEnabled);
        }));
        return;
    }
}

bool Library::savePackSettings(const QString &id,const QString &name,int memory) {
    return savePackSettingsWithBackups(id,name,memory,-1);
}
bool Library::savePackSettingsWithBackups(const QString &id,const QString &name,int memory,int days) {
    if(days < -1 || days > 7 || (backupBusy() && backupId_==id))
        return announce(tr("Проверь срок хранения и дождись завершения копирования."));
    const auto title=name.simplified();
    if(title.isEmpty() || title.size()>84 || memory<512 || memory>32768)
        return announce(tr("Проверьте название и память сборки."));
    if(std::any_of(packs_.cbegin(),packs_.cend(),[&](const Pack &p){return p.id!=id && p.name.compare(title,Qt::CaseInsensitive)==0;}))
        return announce(tr("В библиотеке уже есть сборка с таким названием."));
    auto next=packs_;
    for(auto &p:next) if(p.id==id && p.stage==Idle){
        const bool changed=days>=0 && p.backupDays!=days;
        const bool changedAnything=changed || p.memory!=memory || p.name!=title;
        p.name=title; p.memory=memory;
        if(days>=0) p.backupDays=days;
        if(!commitCatalog(std::move(next))) return false;
        if(changed) dailyAttempt_.remove(id);
        if(changedAnything) rememberPackAction(id,"settings");
        announce(fixtureMode()?tr("Настройки сохранены в предпросмотре."):tr("Настройки сборки сохранены."));
        return true;
    }
    return announce(tr("Сборка сейчас недоступна."));
}

bool Library::replacePackLoaderBuild(const QString &id,const QString &game,const QString &loader,
                                    const QString &expectedBuild,const QString &nextBuild) {
    if(!catalog_ || fixtureMode() || readOnly() || !PackFiles::isCanonicalId(id) ||
       sharedImportBusy() || pendingFileBusy() || contentImportBusy() || packExportBusy() ||
       comparisonBusy() || cloneBusy() || backupBusy() || packRemovalBusy() || nextBuild==expectedBuild ||
       nextBuild.isEmpty() || (loader!="Forge" && loader!="NeoForge" && loader!="Fabric" && loader!="Quilt"))
        return announce(tr("Сборку пока нельзя изменить."));
    auto next=packs_;
    for(auto &row:next) if(row.id==id && row.stage==Idle && row.pendingFiles==0 &&
                           row.minecraft==game && row.loader==loader && row.loaderVersion==expectedBuild) {
        if(!PackFiles::validManifestFields(row.name,game,loader,nextBuild) ||
           (!row.archiveFormat.isEmpty() && !PackShareRuntime::separateArchiveRuntime(row.archiveFormat)))
            return announce(tr("Этот формат сборки пока не поддерживает смену загрузчика."));
        const auto instance=ensurePackFolder(id);
        if(instance.isEmpty()) return announce(tr("Папка сборки недоступна."));
        const QDir folder(instance);
        const auto gameFolder=folder.filePath("game");
        const QFileInfo target(gameFolder);
        if(PackFiles::redirected(target) || (!target.exists() && !folder.mkdir("game")) ||
           !PackFiles::plainDirectoryTree(gameFolder)) return announce(tr("Папка игры недоступна."));
        row.loaderVersion=nextBuild; row.prepared=false;
        if(row.archiveFormat.isEmpty()) row.switchedRuntime=true;
        if(!commitCatalog(std::move(next),false)) return false;
        takeQueuedPreparation(id);
        rememberPackAction(id,"loader");
        announce(tr("Версия загрузчика сохранена. Wither подготовит её при следующем запуске."));
        return true;
    }
    return announce(tr("Сборка изменилась. Открой настройки заново."));
}

bool Library::coverPreview(const QString &id, const QString &cover) {
    static const QSet<QString> covers{"mountains","ruins","pines","desert","snow","mushrooms","coast","swamp","cherry","islands"};
    if (!covers.contains(cover)) return false;
    if(!fixtureMode()) {
        auto next=packs_;
        for(auto &p:next) if(p.id==id && p.stage==Idle) {
            if(p.cover==cover) return true;
            p.cover=cover;
            if(!commitCatalog(std::move(next))) return false;
            rememberPackAction(id,"cover");
            return true;
        }
        return false;
    }
    for (auto &p : packs_) if (p.id == id && p.stage == Idle) {
        p.cover = cover;
        for (int row = 0; row < count(); ++row) {
            if (packs_[visible_[row]].id == id) { emit dataChanged(index(row),index(row),{Cover}); break; }
        }
        emit countChanged();
        return true;
    }
    return false;
}
