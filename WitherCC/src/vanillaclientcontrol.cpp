#include "vanillaclientcontrol.h"
#include "managedjava.h"
#include "installmeter.h"
#include "launchermemory.h"
#include "vanillaservercontrol.h"
#include "fabricprofile.h"
#include "forgeserverprep.h"
#include "library.h"
#include "packfiles.h"
#include "packshareruntime.h"
#include "packshareimport.h"
#include "packmodpresence.h"
#include "minecraftauthcontroller.h"
#include "worldzip.h"
#include "offlinelaunch.h"
#include "minecraftaccessibilityintro.h"
#include "creationversions.h"
#include "officialclientmetadata.h"
#include <QtConcurrentRun>
#include <utility>
#include <QCryptographicHash>
#include <QTemporaryDir>
#include <QLockFile>
#include <QUuid>
#include "gamepreparationnotice.h"
#ifdef Q_OS_WIN
#include "durableclientwin.h"
#endif

namespace {
bool profileLoader(const QString &loader) {return loader=="Fabric" || loader=="Quilt";}
FabricProfile::Family profileFamily(const QString &loader) {
    return loader=="Quilt" ? FabricProfile::Family::Quilt : FabricProfile::Family::Fabric;
}
bool importedRuntime(const QVariantMap &p) {
    const auto format=p.value("archiveFormat").toString();
    const bool separated=PackShareRuntime::separateArchiveRuntime(format) || (format.isEmpty() && p.value("switchedRuntime").toBool());
    if(!separated || p.value("pendingFiles",-1).toInt()!=0) return false;
    const auto loader=p.value("loader").toString();
    const auto game=p.value("game").toString();
    const auto build=p.value("build").toString();
    // The format guard above also admits Minecraft-only Modrinth packs.
    return (loader=="Vanilla" && build.isEmpty()) ||
           (profileLoader(loader) && FabricProfile::safeVersion(build)) ||
           ((loader=="Forge" || loader=="NeoForge") && ForgeClientPrep::launchSupported(game,build,loader));
}
QString runtimeFolder(const QString &instance,const QVariantMap &p) {
    const QDir root(instance);
    if(!importedRuntime(p)) return root.filePath("game");
    const auto version=p.value("game").toString(),loader=p.value("loader").toString(),build=p.value("build").toString();
    return PackShareRuntime::path(instance,version,loader,build,p.value("archiveFormat").toString());
}
}

VanillaClientControl::VanillaClientControl(Library &library,QString root,QObject *parent,VanillaPrepare::Source source)
    :QObject(parent),library_(library),source_(std::move(source)),root_(std::move(root)) {
    tick_.setInterval(160);
    connect(&library_,&Library::pendingFileFinished,this,[this](const QString &id,bool ok,const QString &){
        if(!ok || !suggestedArchiveFiles_.remove(id)) return;
        launchErrors_.remove(id);
        notifyReadinessChanged();
    });
    networkClock_.start();
    connect(&tick_,&QTimer::timeout,this,[this]{
        if(task_)
            networkRate_.sample(task_->downloading.load() && !task_->cancelled() && !task_->verifying.load() &&
                                task_->phase.load()==ContentTransfer::Copying,task_->networkBytes.load(),networkClock_.elapsed());
        else networkRate_.reset();
        emit changed();
    });
    connect(&watcher_,&QFutureWatcher<VanillaPrepare::Result>::finished,this,[this]{
        const auto result=watcher_.result();
        const auto intent=std::exchange(playAfterPreparation_,std::nullopt);
        const auto id=activeId_;
        const auto loader=library_.previewPack(id).value("loader").toString();
        const bool cancelled=task_ && task_->cancelled();
        if(!id.isEmpty() && !cancelled && !result.error.isEmpty()) {
            if(!preparationErrors_.contains(id) && preparationErrors_.size()>=64)
                preparationErrors_.erase(preparationErrors_.begin());
            preparationErrors_.insert(id,result.error);
        }
        tick_.stop();task_.reset();activeId_.clear();preparing_=false;
        notice_=result.error;
        lastCacheHits_=result.cacheFiles;
        if(!cancelled && result.error.isEmpty()) { launchErrors_.remove(id); suggestedRuntimeRepair_.remove(id); }
        if(notice_.isEmpty()) notice_=tr("Файлы %1 готовы: %2. Для запуска нужна Java %3.").arg(loader).arg(result.files).arg(result.java);
        notifyReadinessChanged();
        const bool ok=!cancelled && result.error.isEmpty();
        if(ok && intent && intent->id==id)
            finishPlayPreparation(*intent);
        emit finished(ok,result.files,result.java);
    });
    connect(&game_,&VanillaGameProcess::started,this,[this]{
        notice_=runningOffline_?tr("Игра запущена локально. Часы и достижения не начисляются."):tr("Игра запущена.");
        quickStarted_=QDateTime::currentDateTimeUtc();
        library_.recordClientLaunch(runningId_);
        if(!runningOffline_) {
            runningPlaytimeKey_=library_.playtimeKey(runningId_);
            emit gameStarted(launchAccount_,runningPlaytimeKey_,library_.previewPack(runningId_).value("name").toString());
        }
        emit changed();
    });
    connect(&game_,&VanillaGameProcess::finished,this,[this](int exit,const QString &error){
        const auto ended=QDateTime::currentDateTimeUtc();
        const auto completedPack=runningId_;
        if(!runningOffline_ && quickStarted_.isValid() && !runningGame_.isEmpty()) {
            auto target=ClientContinue::readLog(runningGame_,quickLog_,quickStarted_,ended);
            if(target.kind.isEmpty() && exit==0) target=ClientContinue::inferWorld(runningGame_,quickStarted_,ended);
            if(!target.kind.isEmpty()) ClientContinue::saveVisit(runningInstance_,runningPack_,launchAccount_,target);
            if(ClientContinue::validLog(quickLog_)) {
                const auto path=QDir(runningGame_).filePath(quickLog_);
                const QFileInfo f(path);
                if(f.isFile() && !PackFiles::redirected(f) && PackFiles::plainDirectoryTree(f.absolutePath())) QFile::remove(path);
            }
        }
        quickStarted_={}; runningGame_.clear(); runningInstance_.clear(); runningPack_.clear(); quickLog_.clear();
        runningId_.clear(); runningPlaytimeKey_.clear();
        if(!std::exchange(runningOffline_,false)) emit gameEnded();
        // A QProcess can start successfully but fail before Minecraft reaches its menu.
        // Keep the reason on that pack, not only in the transient launcher notice.
        if(!completedPack.isEmpty() && !error.isEmpty()) recordLaunchError(completedPack,error);
        notice_=error.isEmpty()?tr("Minecraft завершил работу."):error;
        if(!game_.journal().isEmpty()) notice_+=tr(" Журнал: %1").arg(game_.journal());
        notifyReadinessChanged();
    });
    connect(&launchWatcher_,&QFutureWatcher<VanillaLaunch::Plan>::finished,this,[this]{
        auto plan=launchWatcher_.result();
        const bool cancelled=task_ && task_->cancelled();
        task_.reset();tick_.stop();
        const auto id=std::exchange(activeId_,QString{});
        const auto join=std::exchange(join_,std::nullopt);
        const auto target=std::exchange(launchTarget_,{});
        const auto quick=join ? ClientContinue::Target{"server",QStringLiteral("127.0.0.1:%1").arg(join->port),{}, {}} : target;
        const auto serverProfile=std::exchange(joinProfile_,QString{});
        const auto profile=auth_?auth_->launchIdentity():std::nullopt;
        const auto offline=std::exchange(launchOfflineName_,QString{});
        const auto offlinePath=std::exchange(launchOfflineCache_,QString{});
        const auto repairIntent=std::exchange(repairAfterLaunchError_,std::nullopt);
        if(!cancelled && !offlinePath.isEmpty()) {
            if(plan.offlineMetadataInvalid) invalidOfflineMetadata_.insert(offlinePath);
            else if(plan.error.isEmpty()) invalidOfflineMetadata_.remove(offlinePath);
        }
        const auto instance=PackFiles::ensureFolder(root_,id,false);
        const auto p=library_.previewPack(id);
        if(!cancelled && !id.isEmpty() && !plan.error.isEmpty()) {
            recordLaunchError(id,plan.error);
            if(plan.damagedManagedFiles && importedRuntime(p)) suggestedRuntimeRepair_.insert(id);
            if(plan.missingArchiveFiles && p.value("archiveFormat").toString()=="Modrinth") suggestedArchiveFiles_.insert(id);
        }
        // Only a user Play action can authorize this single retry. The repair
        // path can replace only an imported managed runtime, never the game or
        // world directory. Recheck that the original launch is still current.
        const bool archiveNeedsConfirmation=!library_.archiveLaunchWarningRevision(id).isEmpty();
        if(!cancelled && !archiveNeedsConfirmation && repairIntent && repairIntent->id==id && plan.damagedManagedFiles &&
           repairIntent->fingerprint==playFingerprint(id) && repairIntent->instance==instance &&
           (offline.isEmpty() ? !offlineSelected_ && profile && profile->id==repairIntent->account
                              : offlineNickname()==repairIntent->offlineName) &&
           canPrepareRuntime(id,true)) {
            playAfterPreparation_=*repairIntent;
            if(startRuntime(id,true)) {
                notice_=tr("Восстанавливаю файлы Minecraft, затем запущу игру.");
                notifyReadinessChanged();
                return;
            }
            playAfterPreparation_.reset();
        }
        if(cancelled) notice_=tr("Запуск отменён.");
        else if(archiveNeedsConfirmation) notice_=tr("Pack archive changed. Press Play to review it before launch.");
        else if(!plan.error.isEmpty()) notice_=plan.error;
        else if(!offline.isEmpty() && (offlineNickname()!=offline || !plan.localOnly))
            notice_=tr("Локальный профиль изменился. Повтори запуск.");
        else if(offline.isEmpty() && (offlineSelected_ || !profile || profile->id!=launchAccount_))
            notice_=tr("Аккаунт Microsoft изменился. Повтори запуск.");
        else if(p.value("game")!=launchVersion_ || p.value("loader")!=launchLoader_ || p.value("build")!=launchBuild_ ||
                p.value("memory").toInt()!=launchMemory_ || p.value("archiveFormat").toString()!=launchFormat_ ||
                instance.isEmpty() || QDir::cleanPath(plan.workingDirectory)!=QDir::cleanPath(QDir(instance).filePath("game")) ||
                !preparedFiles(id) || library_.sharedImportBusy() || library_.pendingFileBusy() || library_.backupBusy() || library_.contentImportBusy())
            notice_=tr("Сборка изменилась. Повтори запуск.");
        else if(join && (!server_ || server_->joinTarget(serverProfile,p,notice_)!=join))
            notice_=tr("Локальный сервер или его порт изменился. Подключение отменено.");
        else {
            QString log;
            if(offline.isEmpty() && plan.logQuickPlay && PackFiles::plainDirectoryTree(plan.workingDirectory)) {
                const QDir game(plan.workingDirectory);
                const auto folder=game.filePath(".wither-quickplay");
                if(!PackFiles::redirected(QFileInfo(folder)) &&
                   (QFileInfo(folder).isDir() || game.mkdir(".wither-quickplay")) &&
                   PackFiles::plainDirectoryTree(folder))
                    log=".wither-quickplay/"+QUuid::createUuid().toString(QUuid::Id128)+".json";
            }
            const bool quickOk=(log.isEmpty() && quick.kind.isEmpty()) || plan.appendQuickPlay(quick.kind,quick.id,log);
            if(!quickOk) log.clear();
            if(!quickOk && !quick.kind.isEmpty())
                notice_=tr("Последний мир или сервер недоступен для быстрого запуска. Открой сборку обычным способом.");
            else {
                if(skipMinecraftAccessibilityIntro_ && skipMinecraftAccessibilityIntro_())
                    MinecraftAccessibilityIntro::applyToNewProfile(plan.workingDirectory,launchVersion_,true);
                runningId_=id;
                runningGame_=plan.workingDirectory;
                runningInstance_=instance;
                runningPack_=p; quickLog_=log; quickStarted_={};
                const VanillaGameProcess::Scope scope=durableWindows_
                    ? VanillaGameProcess::Scope{root_,id,library_.playtimeKey(id)} : VanillaGameProcess::Scope{};
                runningOffline_=!offline.isEmpty();
                runningPlaytimeKey_.clear();
                const bool started=runningOffline_ ? game_.startOffline(std::move(plan),offline) : game_.start(std::move(plan),*profile,scope);
                if(started) {if(!runningId_.isEmpty() && !game_.alive()) notice_=tr("Запускаю Minecraft…");}
                else {
                    runningOffline_=false;runningId_.clear();runningGame_.clear();runningInstance_.clear();
                    runningPack_.clear();quickLog_.clear();quickStarted_={};
                    notice_=game_.error();
                    if(notice_.isEmpty()) notice_=tr("Не удалось запустить Minecraft.");
                    recordLaunchError(id,notice_);
                }
            }
        }
        notifyReadinessChanged();
    });
}
void VanillaClientControl::notifyReadinessChanged() {
    // Download ticks only notify progress, not the per-pack filesystem probes in QML.
    ++revision_;
    emit revisionChanged();
    emit changed();
}
void VanillaClientControl::setAuth(MinecraftAuthController *auth) {
    if(auth_==auth) return;
    if(auth_) disconnect(auth_,nullptr,this,nullptr);
    auth_=auth;
    if(auth_) connect(auth_,&MinecraftAuthController::changed,this,&VanillaClientControl::recoverWindows);
}
void VanillaClientControl::enableDurableWindows() {
#ifdef Q_OS_WIN
    if(!root_.isEmpty() && !library_.readOnly() && !library_.fixtureMode()) {
        const auto scope=QFileInfo(root_).canonicalFilePath();
        if(!scope.isEmpty() && PackFiles::plainDirectoryTree(root_)) {
            root_=scope;
            durableWindows_=true;
            recoverWindows();
        }
    }
#endif
}
bool VanillaClientControl::mayEditPack(const QString &id) const {
    if(busy() || (!runningId_.isEmpty() && runningId_==id)) return false;
#ifdef Q_OS_WIN
    if(durableWindows_ && runningId_.isEmpty() && DurableClient::occupancy(root_)!=DurableClient::Occupancy::Idle)
        return false;
#endif
    return true;
}
void VanillaClientControl::recoverWindows() {
#ifdef Q_OS_WIN
    if(!durableWindows_ || busy() || !runningId_.isEmpty() || game_.running() ||
       DurableClient::occupancy(root_)!=DurableClient::Occupancy::Busy) return;
    const auto identity=auth_?auth_->launchIdentity():std::nullopt;
    if(!identity) return;
    auto receipt=PlaytimeProof::recoverForOwner(root_,identity->id,[this](const QString &id){return library_.playtimeKey(id);});
    if(!receipt || !game_.adopt(std::move(receipt->process))) return;
    runningId_=receipt->packId;
    launchAccount_=receipt->owner;
    runningGame_.clear();runningInstance_.clear();runningPack_.clear();quickLog_.clear();quickStarted_={};
    notice_=tr("Minecraft уже запущен.");
    runningPlaytimeKey_=receipt->packKey;
    emit gameStarted(launchAccount_,runningPlaytimeKey_,library_.previewPack(runningId_).value("name").toString());
    notifyReadinessChanged();
#endif
}
#ifdef Q_OS_WIN
bool VanillaClientControl::stopForConfirmedUninstall() {
    if(busy()) return false;
    if(!game_.running() && durableWindows_ && DurableClient::occupancy(root_)!=DurableClient::Occupancy::Idle)
        return false;
    return game_.stopForConfirmedUninstall();
}
#endif
std::optional<VanillaClientControl::PlaytimeTarget> VanillaClientControl::playtimeTarget() const {
    if(runningOffline_ || runningId_.isEmpty() || runningPlaytimeKey_.isEmpty() || !auth_) return {};
    const auto identity=auth_->launchIdentity();
    const auto pid=game_.livePid();
    if(!identity || identity->id!=launchAccount_ || pid<=0) return {};
    return PlaytimeTarget{pid,launchAccount_,runningPlaytimeKey_};
}
bool VanillaClientControl::changeLoaderBuild(const QString &id,const QString &game,const QString &loader,
                                              const QString &expectedBuild,const QString &nextBuild,QObject *catalogue) {
    const auto *versions=qobject_cast<CreationVersions *>(catalogue);
    const bool known=(profileLoader(loader) && FabricProfile::safeVersion(nextBuild)) ||
        ((loader=="Forge" || loader=="NeoForge") && ForgeClientPrep::launchSupported(game,nextBuild,loader));
    const auto existing=loader=="Forge" && expectedBuild.startsWith(game+"-") ? expectedBuild.sliced(game.size()+1) : expectedBuild;
    if(!mayEditPack(id) || existing==nextBuild || !known || !versions || versions->loader()!=loader || versions->game()!=game ||
       !versions->canInstallBuild(nextBuild)) {
        notice_=tr("Выбранная версия загрузчика недоступна или сборка сейчас занята.");
        emit changed();
        return false;
    }
    if(!library_.replacePackLoaderBuild(id,game,loader,expectedBuild,nextBuild)) {
        notice_=library_.jobNotice();
        emit changed();
        return false;
    }
    preparationErrors_.remove(id); launchErrors_.remove(id); suggestedRuntimeRepair_.remove(id);
    notice_=library_.jobNotice();
    notifyReadinessChanged();
    return true;
}
bool VanillaClientControl::preparedFiles(const QString &id) const {
    if(root_.isEmpty() || library_.fixtureMode() || library_.readOnly() || !PackFiles::isCanonicalId(id)) return false;
    const auto p=library_.previewPack(id);
    const auto version=p.value("game").toString();
    const auto loader=p.value("loader").toString();
    const auto build=p.value("build").toString();
    const bool forge=(loader=="Forge" || loader=="NeoForge") && ForgeClientPrep::launchSupported(version,build,loader);
    if((loader!="Vanilla" && !(profileLoader(loader) && FabricProfile::safeVersion(build)) && !forge) || p.value("stage").toInt()!=0 ||
       (!p.value("archiveFormat").toString().isEmpty() && !importedRuntime(p)) || !WorldZip::safeName(version)) return false;
    const auto instance=PackFiles::instancePath(root_,id);
    if(instance.isEmpty() || (importedRuntime(p) && !PackFiles::plainDirectoryTree(QDir(instance).filePath("game")))) return false;
    const auto localRuntime=runtimeFolder(instance,p);
    if(localRuntime.isEmpty()) return false;
    const QDir game(localRuntime);
    const QFileInfo metadata(game.filePath("versions/"+version+"/"+version+".json"));
    if(profileLoader(loader) || forge){
        const QFileInfo marker(game.filePath(forge ? (loader=="NeoForge" ? "wither-neoforge-client.json" : "wither-forge-client.json") : (loader=="Quilt" ? "wither-quilt.json" : "wither-fabric.json")));
        if(!marker.isFile() || PackFiles::redirected(marker)) return false;
    }
    return metadata.isFile() && !PackFiles::redirected(metadata) && PackFiles::plainDirectoryTree(metadata.absolutePath()) &&
        PackFiles::plainDirectoryTree(game.filePath("assets/objects"));
}
void VanillaClientControl::setLocalServer(VanillaServerControl *server) {server_=server;}
bool VanillaClientControl::launchLocal(const QString &id,const QString &profile) {
    if(!server_ || profile.isEmpty()) {
        notice_=tr("Выбери запущенный локальный сервер.");emit changed();return false;
    }
    return beginLaunch(id,profile);
}
bool VanillaClientControl::launch(const QString &id) {return beginLaunch(id,{});}
QVariantMap VanillaClientControl::playFingerprint(const QString &id) const {
    const auto pack=library_.previewPack(id);
    QVariantMap result;
    for(const auto *key:{"id","game","loader","build","memory","stage","archiveFormat","pendingFiles"})
        result.insert(key,pack.value(key));
    return result;
}
QString VanillaClientControl::consentProfile() const {
    if(offlineSelected_) return QStringLiteral("offline:")+offlineNickname();
    const auto profile=auth_?auth_->launchIdentity():std::nullopt;
    return profile?QStringLiteral("account:")+profile->id:QString{};
}
bool VanillaClientControl::awaitArchiveLaunchWarning(const QString &id,std::function<bool()> resume) {
    const auto revision=library_.archiveLaunchWarningRevision(id);
    const auto pack=library_.previewPack(id);
    const auto instance=PackFiles::instancePath(root_,id);
    const auto profile=consentProfile();
    if(revision.isEmpty() || !mayEditPack(id) || !runningId_.isEmpty() || instance.isEmpty() || profile.isEmpty()) return false;
    if(archiveLaunchWarning_) return true; // one dialog, one selected launch; never silently retarget
    const auto token=QUuid::createUuid().toString(QUuid::WithoutBraces);
    archiveLaunchWarning_=ArchiveLaunchWarning{id,revision,instance,profile,token,playFingerprint(id),std::move(resume)};
    emit archiveLaunchWarningRequested(token,pack.value("name").toString());
    return true;
}
bool VanillaClientControl::answerArchiveLaunchWarning(const QString &token,bool accept) {
    if(!archiveLaunchWarning_ || token!=archiveLaunchWarning_->token) return false;
    auto pending=std::move(*archiveLaunchWarning_);
    archiveLaunchWarning_.reset();
    if(!accept) return true;
    if(pending.profile!=consentProfile() || pending.fingerprint!=playFingerprint(pending.id) ||
       pending.instance!=PackFiles::instancePath(root_,pending.id) || !mayEditPack(pending.id) || !runningId_.isEmpty() ||
       !library_.acceptArchiveLaunchWarning(pending.id,pending.revision)) {
        notice_=tr("Launch approval expired or could not be saved. Press Play again.");
        emit changed();return false;
    }
    return pending.resume();
}
bool VanillaClientControl::play(const QString &id,bool allowOfflineMetadata) {
    if(!library_.archiveLaunchWarningRevision(id).isEmpty())
        return awaitArchiveLaunchWarning(id,[this,id,allowOfflineMetadata]{return play(id,allowOfflineMetadata);});
    const bool local=offlineSelected_;
    const auto nickname=local?offlineNickname():QString{};
    const auto account=!local && auth_?auth_->launchIdentity():std::nullopt;
    const auto direct=[&] {
        if(local && nickname.isEmpty()) return launchOffline(id,allowOfflineMetadata);
        return local ? beginLaunch(id,{},std::nullopt,{},nickname,allowOfflineMetadata,allowOfflineMetadata)
                     : beginLaunch(id,{},std::nullopt,{},{},false,true);
    };
    if((local && nickname.isEmpty()) || (!local && !account) || preparedFiles(id) || !canPrepare(id))
        return direct();
    if(local && !allowOfflineMetadata) {
        notice_=tr("This pack needs files that are not available offline.");
        recordLaunchError(id,notice_);
        notifyReadinessChanged();
        return false;
    }
    const auto instance=PackFiles::instancePath(root_,id);
    if(instance.isEmpty()) return direct();

    // Capture only the authorized account ID or local name, never a session token.
    // A preparation can consume this intent once and cannot schedule a retry.
    playAfterPreparation_=PlayAfterPreparation{id,account?account->id:QString{},nickname,instance,playFingerprint(id)};
    if(start(id)) return true;
    playAfterPreparation_.reset();
    return false;
}
void VanillaClientControl::finishPlayPreparation(const PlayAfterPreparation &intent) {
    const auto profile=auth_?auth_->launchIdentity():std::nullopt;
    const bool local=!intent.offlineName.isEmpty();
    const bool sameProfile=local?offlineNickname()==intent.offlineName
        : !offlineSelected_ && profile && profile->id==intent.account;
    if(!sameProfile || playFingerprint(intent.id)!=intent.fingerprint ||
       PackFiles::instancePath(root_,intent.id)!=intent.instance || !preparedFiles(intent.id)) {
        notice_=tr("Preparation finished. Press Play again after checking the pack and selected profile.");
        notifyReadinessChanged();
        return;
    }
    // Preparation recorded the official metadata. An offline continuation must
    // use that cache, never fall back to fetching it with a different policy.
    beginLaunch(intent.id,{},std::nullopt,{},intent.offlineName,false);
}
QVariantMap VanillaClientControl::localLaunchOptions(const QString &profile) const {
    const auto fail=[](const QString &message){return QVariantMap{{"ok",false},{"message",message}};};
    if(!server_) return fail(tr("Выбери запущенный локальный сервер."));
    if(!auth_ || !auth_->launchIdentity()) return fail(tr("Для запуска войди в Microsoft."));
    if(busy() || !runningId_.isEmpty()) return fail(tr("Дождись завершения запуска или закрой игру."));
    QString error;
    const auto target=server_->localJoinSession(profile,error);
    if(!target) return fail(error);
    QVariantList options;
    for(const auto &candidate:library_.previewPacksExcept({})) {
        const auto pack=candidate.toMap();
        const auto id=pack.value("id").toString();
        if(!server_->matchesJoinPack(pack,error) || !preparedFiles(id)) continue;
        options.append(QVariantMap{{"id",id},{"name",pack.value("name")},{"game",pack.value("game")},
            {"loader",pack.value("loader")},{"build",pack.value("build")}});
    }
    return {{"ok",true},{"profile",profile},{"name",server_->name()},{"run",target->run.toString(QUuid::WithoutBraces)},
        {"port",target->port},{"items",options}};
}
bool VanillaClientControl::launchLocalSelected(const QString &id,const QString &profile,const QString &run,int port) {
    const QUuid uuid=QUuid::fromString(run);
    if(!server_ || profile.isEmpty() || uuid.isNull() || port<1 || port>65535) {
        notice_=tr("Выбранный запуск сервера больше недоступен.");emit changed();return false;
    }
    return beginLaunch(id,profile,LocalStatus::Session{uuid,quint16(port)});
}
ClientContinue::Target VanillaClientControl::savedVisit(const QString &id,const QString &account) const {
    if(!preparedFiles(id)) return {};
    const auto pack=library_.previewPack(id);
    const auto instance=PackFiles::instancePath(root_,id);
    if(instance.isEmpty()) return {};
    return ClientContinue::loadVisit(instance,QDir(instance).filePath("game"),pack,account);
}
QVariantMap VanillaClientControl::resumeOptions(const QString &id) const {
    const auto profile=auth_?auth_->launchIdentity():std::nullopt;
    if(!profile || busy() || !runningId_.isEmpty()) return {};
    const auto target=savedVisit(id,profile->id);
    if(target.kind.isEmpty()) return {};
    const auto key=QCryptographicHash::hash((profile->id+"|"+id+"|"+target.kind+"|"+target.id).toUtf8(),QCryptographicHash::Sha256);
    return {{"kind",target.kind},{"name",target.name},{"token",QString::fromLatin1(key.toHex())}};
}
bool VanillaClientControl::resume(const QString &id,const QString &token) {
    const auto profile=auth_?auth_->launchIdentity():std::nullopt;
    if(!profile || token.isEmpty() || resumeOptions(id).value("token").toString()!=token) return false;
    const auto target=savedVisit(id,profile->id);
    const auto key=QCryptographicHash::hash((profile->id+"|"+id+"|"+target.kind+"|"+target.id).toUtf8(),QCryptographicHash::Sha256);
    if(target.kind.isEmpty() || token!=QString::fromLatin1(key.toHex())) return false;
    if(target.kind=="server" && ClientContinue::loopback(target.id)) {
        const auto pack=library_.previewPack(id);
        const auto serverProfile=server_?server_->selectedProfile():QString{};
        const auto local=server_?server_->joinTarget(serverProfile,pack,notice_):std::nullopt;
        if(!local || target.id!=QStringLiteral("127.0.0.1:%1").arg(local->port)) {
            notice_=tr("Прежний локальный сервер не подтверждён. Открой его через вкладку «Серверы».");
            emit changed();return false;
        }
        return beginLaunch(id,serverProfile,local);
    }
    return beginLaunch(id,{},std::nullopt,target);
}
QString VanillaClientControl::offlineNickname() const {
    if(!offlineSelected_ || !offlineProfile_ || (auth_ && auth_->busy())) return {};
    return offlineProfile_();
}
QString VanillaClientControl::offlineCache(const QString &id,const QVariantMap &p) const {
    const auto key=QStringList{id,p.value("game").toString(),p.value("loader").toString(),p.value("build").toString()}.join('|');
    return QDir(root_).filePath("offline-launch-v1/"+QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(),QCryptographicHash::Sha256).toHex())+".json");
}
bool VanillaClientControl::offlineReady(const QString &id) const {
    if(!preparedFiles(id)) return false;
    const auto p=library_.previewPack(id);
    const auto loader=p.value("loader").toString();
    if(loader=="Forge" || loader=="NeoForge") {
        const auto instance=PackFiles::instancePath(root_,id);
        if(instance.isEmpty() || !ForgeClientPrep::cachedInstallerPresent(runtimeFolder(instance,p),
               p.value("game").toString(),p.value("build").toString(),loader)) return false;
    }
    const auto path=offlineCache(id,p);
    if(invalidOfflineMetadata_.contains(path)) return false;
    const QFileInfo f(path);
    return f.isFile() && !PackFiles::redirected(f) && PackFiles::plainDirectoryTree(f.absolutePath());
}
bool VanillaClientControl::launchOffline(const QString &id,bool allowMetadata) {
    const auto nick=offlineNickname();
    if(nick.isEmpty()) {notice_=tr("Сначала выбери локальный профиль.");emit changed();return false;}
    return beginLaunch(id,{},std::nullopt,{},nick,allowMetadata);
}
void VanillaClientControl::recordLaunchError(const QString &id,const QString &message) {
    if(!launchErrors_.contains(id) && launchErrors_.size()>=64) {
        const auto oldest=launchErrors_.begin();
        suggestedRuntimeRepair_.remove(oldest.key());
        suggestedArchiveFiles_.remove(oldest.key());
        launchErrors_.erase(oldest);
    }
    launchErrors_.insert(id,message);
}
bool VanillaClientControl::beginLaunch(const QString &id,const QString &serverProfile,std::optional<LocalStatus::Session> expected,
                                      ClientContinue::Target quick,const QString &offline,bool allowMetadata,bool autoRepair) {
    const auto profile=auth_?auth_->launchIdentity():std::nullopt;
    const bool local=!offline.isEmpty();
    if((!local && (!profile || offlineSelected_)) || (local && (offlineNickname()!=offline || !serverProfile.isEmpty() || !quick.kind.isEmpty())) ||
       !mayEditPack(id) || !runningId_.isEmpty() || !preparedFiles(id) || library_.sharedImportBusy() ||
       library_.pendingFileBusy() || library_.backupBusy() || library_.contentImportBusy()) {
        notice_=!local && !profile?tr("Для запуска войди в Microsoft."):tr("Запуск недоступен: проверь файлы и активные операции.");
        emit changed();return false;
    }
    if(!library_.archiveLaunchWarningRevision(id).isEmpty())
        return awaitArchiveLaunchWarning(id,[this,id,serverProfile,expected,quick,offline,allowMetadata,autoRepair]{
            return beginLaunch(id,serverProfile,expected,quick,offline,allowMetadata,autoRepair);
        });
    const auto data=library_.previewPack(id);
    if(!serverProfile.isEmpty()) {
        join_=server_->joinTarget(serverProfile,data,notice_);
        if(!join_) {emit changed();return false;}
        if(expected && *expected!=*join_) {
            join_.reset();notice_=tr("Запуск сервера изменился. Выбери сборку заново.");emit changed();return false;
        }
    } else join_.reset();
    joinProfile_=serverProfile;
    launchTarget_=std::move(quick);
    const auto version=data.value("game").toString();
    const auto configuredMemory=data.value("memory").toInt();
    const auto memory=LauncherMemory::forClientLaunch(configuredMemory);
    const auto instance=PackFiles::instancePath(root_,id);
    if(instance.isEmpty()) {
        notice_=tr("Папка сборки недоступна. Проверьте её расположение.");
        emit changed();return false;
    }
    const auto gameRoot=runtimeFolder(instance,data);
    const auto instanceGame=importedRuntime(data)?QDir(instance).filePath("game"):QString{};
    repairAfterLaunchError_.reset();
    if(autoRepair && (!local || allowMetadata) && importedRuntime(data))
        repairAfterLaunchError_=PlayAfterPreparation{id,local?QString{}:profile->id,offline,instance,playFingerprint(id)};
    auto task=std::make_shared<ContentTransfer>();
    networkRate_.reset();
    launchErrors_.remove(id);suggestedRuntimeRepair_.remove(id);suggestedArchiveFiles_.remove(id);
    task_=task;activeId_=id;launchOfflineName_=offline;launchAccount_=local?QString{}:profile->id;launchVersion_=version;launchMemory_=configuredMemory;
    launchLoader_=data.value("loader").toString();launchBuild_=data.value("build").toString();
    launchFormat_=data.value("archiveFormat").toString();
    const auto fabric=profileLoader(launchLoader_)?launchBuild_:QString{};
    const auto family=launchLoader_;
    const auto forge=(family=="Forge" || family=="NeoForge")?launchBuild_:QString{};
    const auto cache=offlineCache(id,data);
    const auto javaCache=QDir(root_).filePath("managed-java-v1");
    launchOfflineCache_=local?cache:QString{};
    notice_=local && allowMetadata?tr("Подготавливаю данные для первого офлайн-запуска…"):tr("Проверяем версию Minecraft…");tick_.start(); notifyReadinessChanged();
    const bool checkArchive=launchFormat_=="Modrinth";
    launchWatcher_.setFuture(QtConcurrent::run([gameRoot,instanceGame,instance,id,checkArchive,version,memory,task,source=source_,fabric,forge,family,cache,javaCache,local,allowMetadata]{
        if(checkArchive && !task->cancelled()) {
            task->activity=ContentTransfer::GameModCheck;
            // Inspect the receipt history off the UI thread, before any metadata request.
            const auto required=PackModPresence::missing(instance,id);
            if(!required.isEmpty()) {
                VanillaLaunch::Plan plan;
                plan.missingArchiveFiles=true;
                plan.error=tr("В сборке Modrinth отсутствует обязательный файл: %1. Верните файл или откройте «Проверить файлы» в библиотеке.").arg(required);
                return plan;
            }
        }
        if(task->cancelled()) return VanillaLaunch::Plan{};
        OfflineLaunch::Documents docs;
        const bool cacheOnly=local && !allowMetadata;
        auto localSource=docs.forLaunch(cache,source,local,allowMetadata);
        if(!cacheOnly && localSource.document) {
            localSource.document=[read=std::move(localSource.document)](const QUrl &url,qint64 maximum,ContentTransfer &meter) {
                if(meter.cancelled()) return QByteArray{};
                return GamePreparationNotice::networkRead(meter,[&]{return read(url,maximum,meter);});
            };
        }
        const auto metadataFailure=[&](const QString &detail){
            VanillaLaunch::Plan p;p.offlineMetadataInvalid=cacheOnly;
            p.error=cacheOnly ? tr("Данные офлайн-запуска недоступны или повреждены. Подключись к интернету и нажми «Подготовить офлайн».") : detail;
            return p;
        };
        if(!localSource.document) return metadataFailure(tr("Источник данных Minecraft недоступен."));
        QString error;
        task->activity=ContentTransfer::GameMetadata;
        const auto metadata=VanillaPrepare::versionMetadata(version,localSource,*task,error);
        if(metadata.isEmpty()) return metadataFailure(error);
        // A launcher-owned version JSON can be stale even with the remaining
        // runtime ready. Repair just that file from the verified online metadata
        // before starting Java, without a second full installation.
        if(!cacheOnly) OfficialClientMetadata::restore(gameRoot,version,metadata,*task);
        std::optional<FabricProfile::Profile> loader;
        if(!fabric.isEmpty()) {
            task->activity=ContentTransfer::GameLoaderCheck;
            loader=FabricProfile::resolve(version,fabric,localSource.document,*task,error,FabricProfile::Side::Client,profileFamily(family));
            if(!loader) return metadataFailure(error);
        }
        std::optional<ForgeClientPrep::Profile> forgeProfile;
        if(!forge.isEmpty()) {
            task->activity=ContentTransfer::GameLoaderCheck;
            bool damagedLibrary=false;
            forgeProfile=ForgeClientPrep::resolve(gameRoot,version,forge,*task,error,family,!local || allowMetadata,&damagedLibrary);
            if(!forgeProfile) {
                // A loader verification failure is not corrupt Mojang offline metadata.
                VanillaLaunch::Plan damaged;
                damaged.error=error;
                damaged.damagedManagedFiles=damagedLibrary;
                return damaged;
            }
        }
        task->activity=ContentTransfer::GameJava;
        const auto javaMajor=PackReadiness::javaMajor(QJsonDocument::fromJson(metadata).object());
        const auto homes=VanillaGameProcess::javaHomes();
        auto javaHomes=ManagedJava::appendHomes(homes,javaCache,javaMajor);
        if(!cacheOnly && ManagedJava::find(javaHomes,javaMajor).isEmpty()) {
            QString javaError;
            if(ManagedJava::ensure(homes,javaCache,javaMajor,*task,javaError).isEmpty()) {
                VanillaLaunch::Plan damaged;
                damaged.error=javaError;
                return damaged;
            }
            javaHomes=ManagedJava::appendHomes(homes,javaCache,javaMajor);
        }
        auto plan=VanillaLaunch::prepare(gameRoot,version,metadata,javaHomes,memory,*task,
                                      loader ? &*loader : nullptr,instanceGame,forgeProfile ? &*forgeProfile : nullptr,local);
        if(!cacheOnly && !task->cancelled() && plan.error.isEmpty() && !docs.save(cache) && local) {
            plan.error=tr("Не удалось сохранить данные офлайн-запуска. Проверь доступ к папке данных лаунчера.");
        }
        return plan;
    }));
    return true;
}
VanillaClientControl::~VanillaClientControl() {
    if(task_) task_->cancel();
    if(watcher_.isRunning()) watcher_.waitForFinished();
    if(launchWatcher_.isRunning()) launchWatcher_.waitForFinished();
}
QString VanillaClientControl::notice() const { return noticeForLanguage(false); }
QString VanillaClientControl::noticeForLanguage(bool english) const {
    if(!task_) return notice_;
    const auto step=GamePreparationNotice::text(*task_,preparing_,networkRate_.bytesPerSecond(),
        QLocale(english?QLocale::English:QLocale::Russian),english);
    return step.isEmpty()?notice_:step;
}
QVariantMap VanillaClientControl::installationOperation(bool english) const {
    if(!task_ || activeId_.isEmpty()) return {};
    QString title=library_.previewPack(activeId_).value("name").toString();
    if(title.isEmpty()) title=tr("Minecraft");
    return InstallMeter::row("game:"+activeId_,title,noticeForLanguage(english),progressMeasured()?InstallMeter::fraction(*task_):-1.);
}
bool VanillaClientControl::progressMeasured() const { return task_ && GamePreparationNotice::measured(*task_); }
double VanillaClientControl::fraction() const {
    if(!task_) return 0;
    const auto total=task_->expected.load();
    return total>0 ? qBound(0.,double(task_->copied.load())/double(total),1.) : 0.;
}
QString VanillaClientControl::preparationError(const QString &id) const {
    const auto problem=preparationErrors_.value(id);
    if(!problem.isEmpty() || !PackFiles::isCanonicalId(id) || library_.fixtureMode()) return problem;
    const auto pack=library_.previewPack(id);
    const auto family=pack.value("loader").toString();
    if((family!="Forge" && family!="NeoForge") || pack.value("pendingFiles").toInt()>0) return {};
    const auto game=pack.value("game").toString();
    const auto build=pack.value("build").toString();
    if(game.isEmpty() || build.isEmpty() || ForgeClientPrep::supported(game,build,family)) return {};
    const auto label=build.startsWith(game+"-")?build.sliced(game.size()+1):build;
    return tr("Для Minecraft %1 и %2 %3 пока нет проверенного способа установки. Сборка сохранена.").arg(game,family,label);
}
bool VanillaClientControl::canPrepare(const QString &id) const {
    return canPrepareRuntime(id,false) || (!preparedFiles(id) && canPrepareRuntime(id,true));
}
bool VanillaClientControl::canRepairRuntime(const QString &id) const {return canPrepareRuntime(id,true);}
bool VanillaClientControl::suggestRuntimeRepair(const QString &id) const {
    return suggestedRuntimeRepair_.contains(id) && canRepairRuntime(id);
}
bool VanillaClientControl::repairRuntime(const QString &id) {return startRuntime(id,true);}
bool VanillaClientControl::canPrepareRuntime(const QString &id,bool repair) const {
    if(root_.isEmpty() || library_.fixtureMode() || library_.readOnly() || !PackFiles::isCanonicalId(id)) return false;
    const auto p=library_.previewPack(id);
    const auto loader=p.value("loader").toString();
    const auto build=p.value("build").toString();
    const bool forge=(loader=="Forge" || loader=="NeoForge") && ForgeClientPrep::supported(p.value("game").toString(),build,loader);
    if((loader!="Vanilla" && !(profileLoader(loader) && FabricProfile::safeVersion(build)) && !forge) ||
       p.value("stage").toInt()!=0 || (!p.value("archiveFormat").toString().isEmpty() && !importedRuntime(p))) return false;
    if(!WorldZip::safeName(p.value("game").toString()) || !mayEditPack(id)) return false;
    const auto instance=PackFiles::instancePath(root_,id);
    if(instance.isEmpty() || (importedRuntime(p) && !PackFiles::plainDirectoryTree(QDir(instance).filePath("game")))) return false;
    const auto localRuntime=runtimeFolder(instance,p);
    if(localRuntime.isEmpty()) return false;
    const QFileInfo target(localRuntime);
    if(PackFiles::redirected(target)) return false;
    if(!repair) return !target.exists();
    // Never replace game/, which contains worlds, settings and mods.
    return importedRuntime(p) && target.isDir() && PackFiles::plainDirectoryTree(localRuntime);
}
bool VanillaClientControl::start(const QString &id) {
    return startRuntime(id,!canPrepareRuntime(id,false) && !preparedFiles(id));
}
bool VanillaClientControl::startRuntime(const QString &id,bool repair) {
    if(busy() || !runningId_.isEmpty() || !canPrepareRuntime(id,repair) || library_.sharedImportBusy() || library_.pendingFileBusy() ||
       library_.backupBusy() || library_.contentImportBusy()) {
        notice_=tr("Подготовка недоступна: есть другая операция или в сборке уже есть файлы.");
        emit changed();
        return false;
    }
    const auto instance=library_.ensurePackFolder(id);
    const auto expected=PackFiles::instancePath(root_,id);
    if(instance.isEmpty() || expected.isEmpty() || QDir::cleanPath(instance)!=QDir::cleanPath(expected)){
        notice_=tr("Папка сборки недоступна.");
        emit changed();
        return false;
    }
    // An accepted manual preparation takes the place of the import's queued
    // job. A failed Play must not trigger a second unattended installation.
    library_.takeQueuedPreparation(id);
    const auto pack=library_.previewPack(id);
    const auto target=runtimeFolder(instance,pack);
    const auto version=pack.value("game").toString();
    const auto fabric=profileLoader(pack.value("loader").toString())?pack.value("build").toString():QString{};
    auto task=std::make_shared<ContentTransfer>();
    networkRate_.reset();
    task_=task;
    preparing_=true;
    preparationErrors_.remove(id);
    activeId_=id;
    notice_=tr("Проверяем версию Minecraft…");
    tick_.start(); notifyReadinessChanged();
    const auto family=pack.value("loader").toString();
    const auto forge=(family=="Forge" || family=="NeoForge")?pack.value("build").toString():QString{};
    auto source=source_;
    source.cacheRoot=QDir(root_).filePath("mojang-cache-v1");
    source.javaCacheRoot=QDir(root_).filePath("managed-java-v1");
    source.javaHomes=VanillaGameProcess::javaHomes();
    // Prioritize the official client artifact on legacy releases. Actual
    // capability is checked from verified bytes, never inferred from the ID.
    static const QRegularExpression legacy(R"(\A1\.(?:[0-9]|1[0-5])(?:\.[0-9]+)?\z)");
    source.preflightOfflineClient=playAfterPreparation_ && playAfterPreparation_->id==id &&
        !playAfterPreparation_->offlineName.isEmpty() && legacy.match(version).hasMatch();
    const auto offlinePath=offlineCache(id,pack);
    watcher_.setFuture(QtConcurrent::run([target,version,task,source=std::move(source),fabric,forge,family,offlinePath,repair]() mutable {
        const auto fail=[](const QString &message){return VanillaPrepare::Result{message};};
        const QFileInfo original(target);
        const QDir instance(original.absolutePath());
        const auto lockPath=instance.filePath(".wither-runtime-install.lock");
        if(!PackFiles::plainDirectoryTree(instance.path()) || PackFiles::redirected(QFileInfo(lockPath)))
            return fail(tr("Папка сборки недоступна."));
        QLockFile lock(lockPath);
        if(!lock.tryLock(0)) return fail(tr("Файлы игры уже устанавливаются."));
        std::unique_ptr<QTemporaryDir> stage;
        auto destination=target;
        if(repair) {
            if(!PackFiles::plainDirectoryTree(target)) return fail(tr("Папка файлов игры изменилась."));
            stage=std::make_unique<QTemporaryDir>(instance.filePath(".wither-runtime-repair-XXXXXX"));
            if(!stage->isValid()) return fail(tr("Не удалось подготовить временную папку."));
            destination=stage->filePath("runtime");
            source.reuseRuntime=target;
        }
        OfflineLaunch::Documents docs;
        const auto recorded=docs.record(source);
        auto result=!forge.isEmpty() ? ForgeClientPrep::install(version,forge,destination,recorded,source.javaHomes,*task,family)
            : VanillaPrepare::install(VanillaPrepare::Mode::Client,version,destination,recorded,*task,fabric,{},profileFamily(family));
        if(!result.error.isEmpty() || task->cancelled()) return result;
        if(repair) {
            // Publish only the validated staging directory. Retain the previous runtime separately.
            const auto previous=instance.filePath(".wither-runtime-before-"+QUuid::createUuid().toString(QUuid::Id128));
            if(!PackFiles::plainDirectoryTree(target) || !PackFiles::plainDirectoryTree(destination) ||
               QFileInfo::exists(previous) || PackFiles::redirected(QFileInfo(previous)) || !PackShareImport::directoryMove(target,previous))
                return fail(tr("Не удалось заменить файлы игры. Исходная папка не изменена."));
            if(!PackShareImport::directoryMove(destination,target)) {
                if(!PackShareImport::directoryMove(previous,target))
                    return fail(tr("Не удалось завершить восстановление. Предыдущие файлы сохранены: %1").arg(QDir::toNativeSeparators(previous)));
                return fail(tr("Не удалось применить восстановление. Предыдущие файлы возвращены."));
            }
        }
        docs.save(offlinePath);
        return result;
    }));
    return true;
}
bool VanillaClientControl::cancel() {
    if(!task_ || !task_->cancel()) return false;
    notice_=tr("Отменяю загрузку…"); emit changed();
    return true;
}
