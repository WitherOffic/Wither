#include "servercontentzip.h"
#include "serverpackwiz.h"
#include "serverpackcreator.h"
#include "serverprismimport.h"
#include "importstage.h"
#include "vanillaservercontrol.h"
#include "installmeter.h"
#include <QDesktopServices>
#include <QDirIterator>
#include <QDateTime>
#include "forgeserverprep.h"
#include "servermodrinth.h"
#include "serverworld.h"
#include "serverresources.h"
#include "witherhttp.h"
#include "localjava.h"
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>
#include <QtConcurrentRun>

namespace {
constexpr auto legacyId="local-vanilla-server";
constexpr auto prefix="local-server-";
constexpr auto selectedFile="wither-selected-server.txt";
bool profileId(const QString &id) {return id==legacyId || (id.startsWith(prefix) && PackFiles::isCanonicalId(id.mid(13)));}
constexpr auto eulaPreference="wither-server-eula-consent.json";
constexpr auto eulaRecord=R"({"agreement":"https://www.minecraft.net/eula","scope":"local-server","schema":1})";
QByteArray read(const QString &dir,const QString &file,qint64 max) {
    QFile f(QDir(dir).filePath(file));
    if(!PackFiles::plainDirectoryTree(dir) || PackFiles::redirected(QFileInfo(f)) ||
       !f.open(QIODevice::ReadOnly) || f.size()>max) return {};
    return f.read(max+1);
}
QString addonRevision(const QFileInfo &entry) {
    return QString::number(entry.size())+u':'+QString::number(entry.lastModified().toMSecsSinceEpoch())+
        u':'+QString::number(entry.birthTime().toMSecsSinceEpoch());
}
QStringList javaHomes() {
    QStringList out;
    auto add=[&](QString dir){
        dir=QDir::fromNativeSeparators(dir);
        if(!dir.isEmpty() && QDir::isAbsolutePath(dir) && !out.contains(dir)) out.append(dir);
    };
    add(qEnvironmentVariable("JAVA_HOME"));
    const auto java=QStandardPaths::findExecutable("java");
    if(!java.isEmpty()) add(QFileInfo(QFileInfo(java).absolutePath()).absolutePath());
#ifdef Q_OS_WIN
    for(const auto &vendor:QStringList{"Eclipse Adoptium","Java","Microsoft","BellSoft","Zulu"}){
        const auto programFiles=qEnvironmentVariable("ProgramFiles");
        if(programFiles.isEmpty()) continue;
        QDir root(QDir(programFiles).filePath(vendor));
        for(const auto &entry:root.entryInfoList(QDir::Dirs|QDir::NoDotAndDotDot,QDir::Name))
            add(entry.absoluteFilePath());
    }
#endif
    return out;
}
}

VanillaServerControl::VanillaServerControl(QString root,QObject *parent,VanillaPrepare::Source source,LocalStatus::Source statusSource)
    :QObject(parent),root_(std::move(root)),source_(std::move(source)) {
    setupRestore();
    recoverRestores();
    if(!root_.isEmpty()) {
        QStringList formats{".vanilla-", ".wither-server-archive-"};
#ifdef Q_OS_WIN
        formats.append({".forge-installer-", ".forge-"});
#endif
        ImportStage::recoverAsync(root_, formats);
    }
    load();
    setupPlayers();
    setupBackup();
    connect(&addonCatalogWatcher_,&QFutureWatcher<ServerAddonCatalog::Result>::finished,this,[this]{
        const auto result=addonCatalogWatcher_.result();
        const auto task=std::exchange(addonCatalogTask_,{});
        const bool search=addonCatalogState_=="search";
        addonCatalogState_.clear();
        if(task && !task->cancelled() && selected_==addonCatalogProfile_ && addonCatalogTarget()==addonCatalogScope_) {
            addonCatalogError_=result.error;
            if(search) addonCatalogRows_=result.rows;
            else addonCatalogPlan_=result.plan;
        }
        emit addonCatalogChanged();
    });
    connect(&cfWatcher_,&QFutureWatcher<ServerCurseForge::Result>::finished,this,[this]{
        const auto result=cfWatcher_.result();
        const auto task=std::exchange(cfTask_,{});
        const auto phase=std::exchange(cfPhase_,{});
        if(task && !task->cancelled() && cfProfile_==selected_ && cfScope_==addonCatalogTarget()) {
            cfError_=result.error;
            if(phase=="search") cfProjects_=result.projects;
            else if(phase=="releases") cfReleases_=result.files;
            else cfPlan_=result.files;
        }
        emit curseForgeChanged();
    });
    connect(&addonWatcher_,&QFutureWatcher<ServerAddonImport::Result>::finished,this,[this]{
        const bool cancelled=task_->cancelled();
        auto future=addonWatcher_.future();
        const auto result=future.takeResult();
        task_.reset();
        const bool installing=std::exchange(addonInstalling_,false);
        if(std::exchange(addonCatalogInstalling_,false)) emit addonCatalogChanged();
        if(cancelled) {emit addonImportChanged(); report(ContentTransfer::cancelMessage());return;}
        if(!result.error.isEmpty()) {emit addonImportChanged();report(result.error);return;}
        if(installing) {emit addonImportChanged();report(tr("Добавлено · включено %1, выключено %2.").arg(result.enabled).arg(result.disabled));return;}
        addonBatch_=result.batch;
        emit addonImportChanged();
        report(tr("Проверка JAR завершена. Подтвердите добавление."));
    });
    connect(&watcher_, &QFutureWatcher<VanillaPrepare::Result>::finished,this,[this]{
        const auto result=watcher_.result();
        task_.reset();
        const auto dest=std::exchange(pendingDir_,{});
        const auto label=std::exchange(pendingName_,{});
        if(!result.error.isEmpty()) { report(result.error); return; }
        if(PackFiles::plainDirectoryTree(dest)){
            QFile f(QDir(dest).filePath("wither-name.txt"));
            if(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)) f.write(label.toUtf8());
        }
        refreshProfiles();
        if(!selectProfile(QFileInfo(dest).fileName())) {report(tr("Не удалось прочитать подготовленный сервер."));return;}
        report(tr("%1: сервер подготовлен. Для запуска нужна Java %2.").arg(loader()).arg(result.java));
    });
    connect(&linkWatcher_,&QFutureWatcher<ServerModrinth::Offer>::finished,this,[this]{
        const bool cancelled=task_->cancelled();
        auto offer=linkWatcher_.result();
        task_.reset();
        if(cancelled) {report(tr("Проверка ссылки отменена."));return;}
        if(!offer.error.isEmpty()) {report(offer.error);return;}
        linkOffer_=std::move(offer);
        report(tr("Выпуск проверен. Архив ещё не скачан."));
    });
    connect(&launchWatcher_,&QFutureWatcher<LaunchTrust>::finished,this,[this]{
        const auto result=launchWatcher_.result();
        const bool cancelled=task_->cancelled();
        task_.reset();
        if(cancelled) {report(tr("Запуск отменён. Java не запускалась."));return;}
        if(!result.profile && !result.forgeVerified && !result.paper) {report(result.error);return;}
        startVerified(consent_,result.profile,result.paper);
    });
    connect(&runtime_,&ServerRuntime::started,this,[this]{report(tr("Java запущена. Ожидаю готовности сервера…"));});
    runtime_.setStatusSource(std::move(statusSource));
    connect(&runtime_,&ServerRuntime::readyChanged,this,[this]{
        if(ready()) report(tr("Сервер готов на 127.0.0.1:%1.").arg(runtime_.localPort()));
        else emit changed();
    });
    connect(&runtime_,&ServerRuntime::localStatusChanged,this,[this]{
        const auto status=runtime_.localStatus();
        if(status.isEmpty()) {emit changed();return;}
        const auto kind=status.value("kind").toString();
        const auto address=QStringLiteral("127.0.0.1:%1").arg(runtime_.localPort());
        if(kind=="minecraft") {
            auto text=tr("%1 · Minecraft отвечает за %2 мс").arg(address).arg(status.value("responseMs").toLongLong());
            if(status.contains("online")) {
                text+=tr(" · Игроки %1").arg(status.value("online").toInt());
                if(status.contains("capacity")) text+=tr(" / %1").arg(status.value("capacity").toInt());
            }
            report(text);
        } else if(kind=="different-process") report(tr("%1 · Порт занят другим процессом.").arg(address));
        else if(kind=="disabled") report(tr("%1 · Статус отключён в server.properties.").arg(address));
        else if(kind=="config-changed") report(tr("Настройки сервера изменились. Локальная проверка приостановлена."));
        else if(kind=="unknown-owner") report(tr("%1 · Не удалось подтвердить владельца порта.").arg(address));
        else if(ready()) report(tr("%1 · Нет ответа Minecraft. Число игроков неизвестно.").arg(address));
        else emit changed();
    });
    connect(&runtime_,&ServerRuntime::finished,this,[this](int,bool requested,bool,const QString &error){
        launchLock_.reset();
        report(error.isEmpty()?requested?tr("Сервер остановлен."):tr("Сервер завершил работу."):error);
    });
}
VanillaServerControl::~VanillaServerControl() {
    if(restore_.task) {
        restore_.task->cancel();
        restore_.worker.waitForFinished();
    }
    if(backup_.task) {
        backup_.task->cancel();
        if(backup_.restore && backup_.profile==selected_)
            runtime_.writePlayerCommand(backup_.run,dir_,PlayerAdmin::Command::SaveOn,{});
        backup_.worker.waitForFinished();
    }
    if(task_) task_->cancel();
    if(addonCatalogTask_) addonCatalogTask_->cancel();
    if(addonCatalogWatcher_.isRunning()) addonCatalogWatcher_.waitForFinished();
    if(cfTask_) cfTask_->cancel();
    if(cfWatcher_.isRunning()) cfWatcher_.waitForFinished();
    if(addonWatcher_.isRunning()) addonWatcher_.waitForFinished();
    if(watcher_.isRunning()) watcher_.waitForFinished();
    if(launchWatcher_.isRunning()) launchWatcher_.waitForFinished();
    if(linkWatcher_.isRunning()) linkWatcher_.waitForFinished();
}
VanillaServerControl::Profile VanillaServerControl::readProfile(const QString &id) const {
    Profile p;
    if(root_.isEmpty() || !profileId(id) || ServerRestore::pending(root_,id)) return p;
    p.id=id;
    p.dir=QDir(root_).filePath(id);
    p.metadata=read(p.dir,"version.json",2*1024*1024);
    const auto data=QJsonDocument::fromJson(p.metadata).object();
    const auto version=data["id"].toString();
    if(!WorldZip::safeName(version) || PackReadiness::javaMajor(data)<8 ||
       !data["downloads"].toObject()["server"].isObject()) return p;
    for(const auto &family:QStringList{"Fabric","Quilt"}) {
        const auto base=family.toLower();
        const auto leaf="wither-"+base+"-server.json";
        const QFileInfo mark(QDir(p.dir).filePath(leaf));
        if(!mark.exists() && !PackFiles::redirected(mark)) continue;
        const auto profile=QJsonDocument::fromJson(read(p.dir,leaf,4096)).object();
        const auto build=profile["loader"].toString();
        if(!p.profileBuild.isEmpty() || !FabricProfile::safeVersion(build) || profile["game"]!=version ||
           profile["id"]!=QString(base+"-loader-"+build+"-"+version)) {
            p.error=tr("Профиль локального сервера %1 повреждён или конфликтует с другим загрузчиком.").arg(family);return p;
        }
        p.profileBuild=build;p.profileFamily=family;
    }
    for(const auto &family:QStringList{"Forge","NeoForge"}) {
        const auto leaf=family=="NeoForge"?"wither-neoforge-server.json":"wither-forge-server.json";
        const QFileInfo forgeMark(QDir(p.dir).filePath(leaf));
        if(!forgeMark.exists() && !PackFiles::redirected(forgeMark)) continue;
        const auto forge=QJsonDocument::fromJson(read(p.dir,leaf,1024*1024)).object();
        const auto build=forge["build"].toString();
        if(!p.profileBuild.isEmpty() || !p.forge.isEmpty() || !ForgeServerPrep::supported(version,build,family) || forge["game"]!=version) {
            p.error=tr("Профиль локального сервера %1 повреждён.").arg(family);return p;
        }
        p.forge=build;p.forgeFamily=family;
    }
    const QDir folder(p.dir);
    for(const auto family:{PaperServer::Family::Paper,PaperServer::Family::Folia,PaperServer::Family::Purpur}){
        const auto leaf=PaperServer::marker(family);
        const QFileInfo paperMark(folder.filePath(leaf)),paperJar(folder.filePath(PaperServer::jar(family)));
        if(!paperMark.exists() && !PackFiles::redirected(paperMark) &&
           !paperJar.exists() && !PackFiles::redirected(paperJar)) continue;
        const auto paper=QJsonDocument::fromJson(read(p.dir,leaf,4096)).object();
        const auto build=QString::number(paper["build"].toInt(-1));
        if(!p.profileBuild.isEmpty() || !p.forge.isEmpty() || !p.paper.isEmpty() || !PaperServer::safeVersion(version) || paper["game"]!=version ||
           !PaperServer::safeBuild(build) || !paperJar.isFile() || PackFiles::redirected(paperJar) || folder.exists("server.jar")){
            p.error=tr("Профиль локального сервера %1 повреждён или конфликтует с другим загрузчиком.").arg(PaperServer::title(family));return p;
        }
        p.paper=build;p.paperFamily=family;
    }
    p.version=data;
    const auto label=QString::fromUtf8(read(p.dir,"wither-name.txt",1024)).simplified();
    p.name=label.isEmpty()?p.loader()+" "+version:label.left(60);
    return p;
}

void VanillaServerControl::refreshProfiles() {
    profiles_.clear();
    if(root_.isEmpty() || !PackFiles::plainDirectoryTree(root_)) return;
    auto add=[this](const QString &id) {
        auto p=readProfile(id);
        if(!p.version.isEmpty()) profiles_.append(std::move(p));
        else if(id==legacyId && !p.error.isEmpty()) notice_=p.error;
    };
    add(legacyId);
    const auto names=QDir(root_).entryList({QStringLiteral("local-server-*")},QDir::Dirs|QDir::NoDotAndDotDot,QDir::Time);
    for(const auto &id:names) add(id);
}
void VanillaServerControl::load() {
    refreshProfiles();
    if(profiles_.isEmpty()) return;
    const auto saved=QString::fromUtf8(read(root_,selectedFile,100));
    const auto found=std::find_if(profiles_.cbegin(),profiles_.cend(),[&](const Profile &p){return p.id==saved;});
    activate(found==profiles_.cend()?profiles_.front():*found);
}
void VanillaServerControl::activate(const Profile &p) {
    selected_=p.id;dir_=p.dir;name_=p.name;metadata_=p.metadata;version_=p.version;
    profileBuild_=p.profileBuild;profileFamily_=p.profileFamily;forge_=p.forge;forgeFamily_=p.forgeFamily;
    paper_=p.paper;paperFamily_=p.paperFamily;
}
bool VanillaServerControl::saveSelection(const QString &id) const {
    const auto path=QDir(root_).filePath(selectedFile);
    if(!PackFiles::plainDirectoryTree(root_) || PackFiles::redirected(QFileInfo(path))) return false;
    QSaveFile f(path);
    f.setDirectWriteFallback(false);
    const auto data=id.toUtf8();
    return f.open(QIODevice::WriteOnly) && f.write(data)==data.size() && f.commit();
}
bool VanillaServerControl::selectProfile(const QString &id) {
    if(busy() || running() || launchLock_) return false;
    if(std::none_of(profiles_.cbegin(),profiles_.cend(),[&](const Profile &p){return p.id==id;})) return false;
    const auto p=readProfile(id);
    if(p.version.isEmpty()) {
        refreshProfiles();
        return report(tr("Профиль сервера больше недоступен. Его файлы не изменены."));
    }
    const bool switching=selected_!=id;
    activate(p);
    for(auto &row:profiles_) if(row.id==p.id) {row=p;break;}
    if(switching) {
        clearCurseForge();
        addonBatch_.reset();
        emit addonImportChanged();
        restore_.status.clear();
        emit restoreChanged();
        backup_.last.clear();
        emit backupChanged();
        resetPlayers();
        runtime_.resetView();
        linkOffer_={};
    }
    const auto saved=saveSelection(id);
    report(saved?QString{}:tr("Сервер выбран, но не удалось сохранить выбор для следующего запуска."));
    return true;
}
QVariantList VanillaServerControl::profiles() const {
    QVariantList rows;
    for(const auto &p:profiles_)
        rows.append(QVariantMap{{"id",p.id},{"name",p.name},{"loader",p.loader()},{"game",p.version["id"].toString()},
                                {"selected",p.id==selected_},{"running",p.id==selected_ && running()}});
    return rows;
}
QVariantMap VanillaServerControl::serverConfigPreview(const QString &profile,const QString &file) const {
    if(profile!=selected_ || !installed() || !PackFiles::plainDirectoryTree(dir_) ||
       (file!="server.properties" && file!="eula.txt")) return {};
    const auto path=QDir(dir_).filePath(file);
    QFile source(path);
    const QFileInfo info(path);
    if(!info.isFile() || PackFiles::redirected(info) || !source.open(QIODevice::ReadOnly) || source.size()>65536) return {};
    const auto data=source.read(65537);
    if(data.size()>65536 || data.contains('\0')) return {};
    // Render only known, non-secret launcher controls, never arbitrary properties or continuation lines.
    if(file=="server.properties") {
        const auto snapshot=worldSettings();
        if(snapshot.isEmpty()) return {};
        const auto known=snapshot.value("values").toMap();
        const QStringList keys{"gamemode","difficulty","view-distance","simulation-distance","pvp","hardcore",
            "spawn-protection","motd","max-players","allow-flight","force-gamemode"};
        QStringList lines;
        for(const auto &key:keys) {
            if(!known.contains(key)) continue;
            auto value=known.value(key).toString();
            value.replace('\n',"\\n").replace('\r',"\\r");
            lines.append(key+"="+value);
        }
        const auto port=configuredLocalPort();
        if(port) lines.prepend("server-port="+QString::number(port));
        return {{"ok",true},{"text",lines.join('\n')}};
    }
    return {{"ok",true},{"text",accepted()?QStringLiteral("eula=true"):QStringLiteral("eula=false")}};
}
ServerAddonCatalog::Target VanillaServerControl::addonCatalogTarget() const {
    return {version_.value("id").toString(),loader().toLower()};
}
QVariantMap VanillaServerControl::addonCatalog() const {
    const auto target=addonCatalogTarget();
    QVariantList plan;
    for(const auto &row:addonCatalogPlan_)
        plan.append(QVariantMap{{"file",row.file.name},{"client",row.client}});
    return {{"supported",installed() && target.supported()},{"game",target.game},{"loader",loader()},
        {"plugin",target.plugin()},{"rows",addonCatalogRows_},{"plan",plan},{"project",addonCatalogProject_},
        {"phase",addonCatalogState_},{"error",addonCatalogError_},{"installing",addonCatalogInstalling_}};
}
bool VanillaServerControl::cancelAddonCatalogInstall() {
    return addonCatalogInstalling_ && cancel();
}
void VanillaServerControl::clearAddonCatalog() {
    if(addonCatalogTask_) addonCatalogTask_->cancel();
    addonCatalogProfile_.clear(); addonCatalogProject_.clear(); addonCatalogRows_.clear();
    addonCatalogPlan_.clear(); addonCatalogError_.clear();
    emit addonCatalogChanged();
}
bool VanillaServerControl::searchAddonCatalog(const QString &profile,const QString &query) {
    const auto target=addonCatalogTarget();
    if(profile!=selected_ || !installed() || addonCatalogTask_ || ServerAddonCatalog::searchUrl(target,query).isEmpty()) return false;
    clearAddonCatalog();
    addonCatalogProfile_=profile; addonCatalogScope_=target; addonCatalogState_="search";
    auto task=addonCatalogTask_=std::make_shared<ContentTransfer>();
    addonCatalogWatcher_.setFuture(QtConcurrent::run([target,query,task,read=addonRead_]{
        QNetworkAccessManager net; QDeadlineTimer deadline(18000);
        return ServerAddonCatalog::search(target,query,read?read:ServerAddonCatalog::network(net,deadline),*task);
    }));
    emit addonCatalogChanged();
    return true;
}
bool VanillaServerControl::planAddonCatalog(const QString &profile,const QString &project) {
    const auto target=addonCatalogTarget();
    if(profile!=selected_ || profile!=addonCatalogProfile_ || target!=addonCatalogScope_ || addonCatalogTask_ ||
       std::none_of(addonCatalogRows_.cbegin(),addonCatalogRows_.cend(),[&](const auto &row){return row.toMap()["id"]==project;}))
        return false;
    addonCatalogPlan_.clear(); addonCatalogError_.clear(); addonCatalogProject_=project; addonCatalogState_="plan";
    auto task=addonCatalogTask_=std::make_shared<ContentTransfer>();
    addonCatalogWatcher_.setFuture(QtConcurrent::run([target,project,task,read=addonRead_]{
        QNetworkAccessManager net; QDeadlineTimer deadline(28000);
        return ServerAddonCatalog::resolve(target,project,read?read:ServerAddonCatalog::network(net,deadline),*task);
    }));
    emit addonCatalogChanged();
    return true;
}
bool VanillaServerControl::installAddonCatalog(const QString &profile,const QString &project) {
    if(profile!=selected_ || profile!=addonCatalogProfile_ || project!=addonCatalogProject_ ||
       addonCatalogTarget()!=addonCatalogScope_ || addonCatalogPlan_.isEmpty() || running() || busy() || launchLock_) return false;
    auto plan=addonCatalogPlan_; const auto target=addonCatalogScope_;
    const auto fresh=readProfile(profile);
    if(fresh.dir!=dir_ || fresh.metadata!=metadata_ || fresh.loader()!=loader())
        return report(tr("Версия или загрузчик сервера изменились. Откройте каталог заново."));
    auto task=task_=std::make_shared<ContentTransfer>();
    addonInstalling_=true; addonCatalogInstalling_=true;
    addonWatcher_.setFuture(QtConcurrent::run([root=root_,profile,dir=dir_,family=loader(),target,plan,task,source=addonDownload_]{
        return ServerAddonCatalog::install(root,profile,dir,family,target,plan,*task,source);
    }));
    clearAddonCatalog();
    report(tr("Установка дополнений Modrinth…"));
    return true;
}

QVariantMap VanillaServerControl::curseForge() const {
    const auto target=addonCatalogTarget();
    const auto files=[](const QList<ServerCurseForge::File> &values){
        QVariantList rows;
        for(const auto &f:values)
            rows.append(QVariantMap{{"id",f.id},{"project",f.project},{"name",f.name},{"size",f.size},{"restricted",f.restricted}});
        return rows;
    };
    return {{"available",installed() && target.supported() && (cfRead_ || ServerCurseForge::keyAvailable())},
        {"phase",cfPhase_},{"error",cfError_},{"projects",cfProjects_},{"releases",files(cfReleases_)},
        {"plan",files(cfPlan_)},{"game",target.game},{"loader",loader()}};
}
void VanillaServerControl::clearCurseForge() {
    if(cfTask_) cfTask_->cancel();
    cfProfile_.clear();cfProjects_.clear();cfReleases_.clear();cfPlan_.clear();
    cfProject_=0;cfError_.clear();
    emit curseForgeChanged();
}
bool VanillaServerControl::queryCurseForge(const QString &profile,const QString &action,const QString &query,int project,int release) {
    const auto scope=addonCatalogTarget();
    if(profile!=selected_ || !installed() || !scope.supported() || cfTask_ ||
       (!cfRead_ && !ServerCurseForge::keyAvailable())) return false;
    if(action=="search") {
        clearCurseForge();
        cfProfile_=profile;cfScope_=scope;
    } else {
        if(cfProfile_!=profile || scope!=cfScope_ ||
           std::none_of(cfProjects_.cbegin(),cfProjects_.cend(),[&](const auto &row){return row.toMap()["id"].toInt()==project;}))
            return false;
        if(action=="releases") {cfProject_=project;cfReleases_.clear();}
        else if(action!="plan" || project!=cfProject_ ||
            std::none_of(cfReleases_.cbegin(),cfReleases_.cend(),[&](const auto &row){return row.id==release;})) return false;
        cfPlan_.clear();
    }
    cfError_.clear();cfPhase_=action;
    auto task=cfTask_=std::make_shared<ContentTransfer>();
    cfWatcher_.setFuture(QtConcurrent::run([scope,action,query,project,release,task,stub=cfRead_]{
        QNetworkAccessManager net;QDeadlineTimer deadline(45000);
        const auto read=stub?stub:ServerCurseForge::manualApi(net,deadline);
        if(action=="search") return ServerCurseForge::search(scope,query,read,*task);
        if(action=="releases") return ServerCurseForge::releases(scope,project,read,*task);
        return ServerCurseForge::plan(scope,project,release,read,*task);
    }));
    emit curseForgeChanged();
    return true;
}
bool VanillaServerControl::prepareCurseForge(const QString &profile,const QUrl &folder) {
    if(cfTask_ || profile!=selected_ || profile!=cfProfile_ || cfScope_!=addonCatalogTarget() ||
        cfPlan_.isEmpty() || running() || busy() || launchLock_) return false;
    const auto fresh=readProfile(profile);
    if(fresh.dir!=dir_ || fresh.metadata!=metadata_ || fresh.loader()!=loader())
        return report(tr("Версия или загрузчик сервера изменились. Откройте каталог заново."));
    addonBatch_.reset();
    addonInstalling_=false;
    auto task=task_=std::make_shared<ContentTransfer>();
    addonWatcher_.setFuture(QtConcurrent::run([root=root_,profile,dir=dir_,family=loader(),scope=cfScope_,
                                               plan=cfPlan_,folder,task]{
        return ServerCurseForge::prepare(root,profile,dir,family,scope,plan,folder,*task);
    }));
    report(tr("Сверяю локальные JAR с выбранным выпуском CurseForge…"));
    return true;
}

QVariantMap VanillaServerControl::addonImport() const {
    if(!addonBatch_ || addonBatch_->profile!=selected_) return {};
    QVariantList list;
    bool client=false,unsupported=false;
    for(const auto &item:addonBatch_->files) {
        client|=item.client; unsupported|=ServerAddonImport::incompatible(item,addonBatch_->loader);
        list.append(QVariantMap{{"file",item.file},{"type",item.folder=="plugins"?tr("Плагин"):tr("Мод")},
                                {"format",item.format},{"client",item.client}});
    }
    return {{"profile",selected_},{"name",name_},{"items",list},{"unsupported",unsupported},{"client",client},
        {"provider",addonBatch_->provider},{"forceDisabled",addonBatch_->forceDisabled}};
}
bool VanillaServerControl::prepareAddonImport(const QString &profile,const QList<QUrl> &paths) {
    if(profile!=selected_ || !installed() || running() || busy() || launchLock_ || paths.isEmpty()) return false;
    addonBatch_.reset();
    addonInstalling_=false;
    auto task=task_=std::make_shared<ContentTransfer>();
    addonWatcher_.setFuture(QtConcurrent::run([root=root_,profile,dir=dir_,family=loader(),paths,task]{
        return ServerAddonImport::prepare(root,profile,dir,family,paths,*task);
    }));
    report(tr("Проверка выбранных JAR…"));
    return true;
}
bool VanillaServerControl::confirmAddonImport(const QString &profile,bool disabled) {
    if(!addonBatch_ || profile!=selected_ || profile!=addonBatch_->profile ||
       dir_!=addonBatch_->dir || loader()!=addonBatch_->loader || running() || busy() || launchLock_) return false;
    if(!addonBatch_->provider.isEmpty()) {
        const auto fresh=readProfile(profile);
        if(fresh.dir!=dir_ || fresh.metadata!=metadata_ || fresh.loader()!=loader())
            return report(tr("Версия или загрузчик сервера изменились. Откройте каталог заново."));
    }
    if(addonBatch_->forceDisabled && !disabled) return false;
    auto batch=std::exchange(addonBatch_,{});
    addonInstalling_=true;
    auto task=task_=std::make_shared<ContentTransfer>();
    addonWatcher_.setFuture(QtConcurrent::run([root=root_,batch,task,disabled]{
        return ServerAddonImport::install(root,*batch,disabled,*task);
    }));
    emit addonImportChanged();
    report(tr("Добавление JAR…"));
    return true;
}
bool VanillaServerControl::dismissAddonImport() {
    if(!addonBatch_ || busy()) return false;
    addonBatch_.reset();
    emit addonImportChanged();
    report(tr("Добавление файлов отменено."));
    return true;
}
QVariantMap VanillaServerControl::serverAddons(const QString &profile) const {
    if(profile!=selected_ || !installed() || !PackFiles::plainDirectoryTree(dir_)) return {};
    QVariantList list;
    for(const auto &folder:{QStringLiteral("mods"),QStringLiteral("plugins")}) {
        const auto sub=QDir(dir_).filePath(folder);
        const QFileInfo f(sub);
        if(PackFiles::redirected(f)) return {};
        if(!f.exists()) continue;
        if(!f.isDir() || !f.isReadable() || !PackFiles::plainDirectoryTree(sub)) return {};
        QDirIterator entries(sub,QDir::Files|QDir::NoDotAndDotDot);
        int seen=0;
        while(entries.hasNext()) {
            entries.next();
            if(++seen>4096) return {};
            const auto entry=entries.fileInfo();
            const auto name=entry.fileName();
            const auto lower=name.toLower();
            const bool enabled=lower.endsWith(".jar");
            if((!enabled && !lower.endsWith(".jar.disabled")) || PackFiles::redirected(entry) ||
               !PackFiles::plain(name) || name.size()>255) continue;
            const auto archive=enabled?name:name.chopped(9);
            list.append(QVariantMap{{"name",archive.chopped(4)},{"file",name},{"enabled",enabled},{"folder",folder},
                {"revision",addonRevision(entry)},{"kind",folder=="plugins"?tr("Плагин"):tr("Мод")}});
        }
    }
    return {{"ok",true},{"items",list}};
}
bool VanillaServerControl::setServerAddonEnabled(const QString &profile,const QString &folder,const QString &name,
                                                 const QString &revision,bool enabled) {
    if(!installed() || profile!=selected_ || running() || busy() || launchLock_ ||
       !PackFiles::plainDirectoryTree(dir_))
        return report(tr("Остановите сервер и обновите список модов."));
    if((folder!="mods" && folder!="plugins") || name.size()>255 || !PackFiles::plain(name))
        return report(tr("Файл дополнения недоступен."));
    const auto suffix=enabled?QStringLiteral(".jar.disabled"):QStringLiteral(".jar");
    if(!name.endsWith(suffix,Qt::CaseInsensitive) || name.size()<=suffix.size() || revision.isEmpty())
        return report(tr("Список модов изменился. Обновите его."));
    const auto next=enabled?name.chopped(9):name+QStringLiteral(".disabled");
    if(next.size()>255 || !PackFiles::plain(next))
        return report(tr("Имя файла дополнения слишком длинное."));
    const auto lockPath=QDir(root_).filePath(".wither-local-servers.lock");
    QLockFile lock(lockPath);
    lock.setStaleLockTime(0);
    if(PackFiles::redirected(QFileInfo(lockPath)) || !lock.tryLock(0))
        return report(tr("Другой локальный сервер Wither уже запускается или работает."));
    const QDir base(QDir(dir_).filePath(folder));
    if(!PackFiles::plainDirectoryTree(base.absolutePath()))
        return report(tr("Папка дополнений недоступна."));
    const QFileInfo original(base.filePath(name)), target(base.filePath(next));
    if(!original.isFile() || PackFiles::redirected(original) || addonRevision(original)!=revision)
        return report(tr("Файл изменился. Обновите список модов."));
    if(target.exists() || PackFiles::redirected(target))
        return report(tr("Файл с таким именем уже есть. Ничего не изменено."));
    if(!QDir(base).rename(name,next))
        return report(tr("Не удалось изменить состояние файла."));
    report(enabled?tr("Файл включён."):tr("Файл отключён."));
    return true;
}
bool VanillaServerControl::openServerFolder() {
    if(!installed() || !PackFiles::plainDirectoryTree(dir_)) return report(tr("Папка сервера недоступна."));
    return QDesktopServices::openUrl(QUrl::fromLocalFile(dir_)) || report(tr("Не удалось открыть папку сервера."));
}
QVariantMap VanillaServerControl::serverJournalTail(const QString &profile) const {
    if(!installed() || profile!=selected_ || !PackFiles::plainDirectoryTree(dir_)) return {};
    const auto path=journal();
    if(path.isEmpty()) return {{"ok",true},{"rows",QVariantList{}}};
    const QFileInfo log(path);
    QFile file(path);
    if(log.absolutePath()!=QDir::cleanPath(dir_) || !log.isFile() || PackFiles::redirected(log) ||
       !file.open(QIODevice::ReadOnly)) return {};
    const auto seek=qMax<qint64>(0,file.size()-128*1024);
    if(!file.seek(seek)) return {};
    auto bytes=file.read(128*1024).split('\n');
    if(seek && !bytes.isEmpty()) bytes.removeFirst();
    QVariantList rows;
    for(qsizetype i=qMax<qsizetype>(0,bytes.size()-180);i<bytes.size();++i) {
        const auto text=QString::fromUtf8(bytes[i]).trimmed().left(4096);
        if(text.isEmpty()) continue;
        const bool important=text.contains("/WARN]") || text.contains("/ERROR]") || text.contains("/FATAL]") || text.startsWith("[stderr] ") || text.contains(" [stderr] ");
        rows.append(QVariant::fromValue(QVariantList{important,text}));
    }
    return {{"ok",true},{"rows",rows}};
}
bool VanillaServerControl::openServerJournal() {
    const auto path=journal();
    const QFileInfo log(path);
    if(!installed() || path.isEmpty() || !PackFiles::plainDirectoryTree(dir_) ||
       log.absolutePath()!=QDir::cleanPath(dir_) || !log.isFile() || !log.isReadable() || PackFiles::redirected(log))
        return report(tr("Журнал выбранного сервера недоступен."));
    return QDesktopServices::openUrl(QUrl::fromLocalFile(log.absoluteFilePath())) || report(tr("Не удалось открыть журнал."));
}
QString VanillaServerControl::journal() const {
    if(!runtime_.journalPath().isEmpty()) return runtime_.journalPath();
    if(!installed() || !PackFiles::plainDirectoryTree(dir_)) return {};
    for(const auto &entry:QDir(dir_).entryInfoList({QStringLiteral("wither-*.log")},QDir::Files,QDir::Time)){
        if(PackFiles::redirected(entry) || !PackFiles::isCanonicalId(entry.completeBaseName().mid(7))) continue;
        return entry.absoluteFilePath();
    }
    return {};
}
QString VanillaServerControl::newProfilePath() {
    if(root_.isEmpty() || !QDir::isAbsolutePath(root_) || !QDir().mkpath(root_) || !PackFiles::plainDirectoryTree(root_)) return {};
    const auto legacy=QDir(root_).filePath(legacyId);
    const QFileInfo original(legacy);
    if(profiles_.isEmpty() && !original.exists() && !PackFiles::redirected(original) &&
       !ServerRestore::pending(root_,legacyId)) return legacy;
    const auto path=QDir(root_).filePath(prefix+QUuid::createUuid().toString(QUuid::WithoutBraces));
    const QFileInfo target(path);
    return target.exists() || PackFiles::redirected(target)?QString{}:path;
}
QVariantMap VanillaServerControl::launchSettings() const {
    if(!installed()) return {};
    const auto required=PackReadiness::javaMajor(version_);
    const auto data=ServerResources::read(dir_,required);
    if(!data.ok) return {};
    const auto homes=javaHomes();
    const auto match=std::find_if(homes.cbegin(),homes.cend(),[&](const QString &home){
        return LocalJava::inspect(QUrl::fromLocalFile(home),required)["state"]=="match";
    });
    const auto entry=!paper_.isEmpty()?PaperServer::jar(paperFamily_):!forge_.isEmpty()?tr("Проверенные аргументы %1").arg(loader()):
        profileBuild_.isEmpty()?QStringLiteral("server.jar"):tr("%1 · KnotServer").arg(loader());
    return {{"profile",selected_},{"revision",data.revision},{"required",required},
            {"java",data.values.java},{"min",data.values.min},{"max",data.values.max},{"threads",data.values.threads},
            {"memoryLimit",LauncherMemory::safeLimitMiB()},
            {"javaFound",match!=homes.cend()},{"directory",QDir::toNativeSeparators(dir_)},{"entry",entry},
            {"method",tr("Автоматическое определение · %1").arg(loader())}};
}
bool VanillaServerControl::saveLaunchSettings(const QString &profile,const QString &revision,int java,int min,int max,int threads) {
    if(!installed() || busy() || running() || launchLock_ || profile!=selected_ || !PackFiles::plainDirectoryTree(dir_))
        return report(tr("Останови сервер и перечитай его настройки запуска."));
    const auto required=PackReadiness::javaMajor(version_);
    const ServerResources::Values values{java,min,max,threads};
    const int limit=LauncherMemory::safeLimitMiB();
    if(min>limit || max>limit)
        return report(tr("Лимит памяти сервера на этом ПК: %1 МБ. Уменьши Xms или Xmx.").arg(limit));
    if(!ServerResources::parse(values.json(),required))
        return report(tr("Проверь Java, память (32–32768 МБ) и число потоков. Минимум не может быть больше заданного максимума."));
    const auto lockPath=QDir(root_).filePath(".wither-local-servers.lock");
    auto lock=std::make_unique<QLockFile>(lockPath);
    lock->setStaleLockTime(0);
    if(PackFiles::redirected(QFileInfo(lockPath)) || !lock->tryLock(0))
        return report(tr("Другой локальный сервер Wither уже запускается или работает."));
    if(!ServerResources::save(dir_,required,revision,values))
        return report(tr("Настройки изменились или не сохранились. Перечитай настройки запуска."));
    report(tr("Параметры Java и памяти сохранены для следующего запуска."));
    return true;
}

QVariantMap VanillaServerControl::worldSettings() const {
    if(!installed() || !PackFiles::plainDirectoryTree(dir_)) return {};
    const auto path=QDir(dir_).filePath("server.properties");
    const QFileInfo info(path);
    if(!info.isFile() || PackFiles::redirected(info)) return {};
    const auto bytes=read(dir_,"server.properties",65536);
    if(bytes.isEmpty()) return {};
    const auto document=ServerWorld::parse(bytes,ServerWorld::supportsSimulation(version_["id"].toString()));
    if(!document.ok) return {};
    return {{"profile",selected_},{"revision",QString::fromLatin1(document.digest())},
            {"values",document.initial},{"simulation",document.simulation}};
}

bool VanillaServerControl::saveWorldSettings(const QString &profile,const QString &revision,const QVariantMap &patch) {
    if(!installed() || busy() || running() || launchLock_ || profile!=selected_ || !PackFiles::plainDirectoryTree(dir_))
        return report(tr("Останови сервер и перечитай его настройки."));
    const auto lockPath=QDir(root_).filePath(".wither-local-servers.lock");
    QLockFile lock(lockPath);
    lock.setStaleLockTime(0);
    if(PackFiles::redirected(QFileInfo(lockPath)) || !lock.tryLock(0))
        return report(tr("Другой локальный сервер Wither уже запускается или работает."));
    const auto path=QDir(dir_).filePath("server.properties");
    const auto bytes=read(dir_,"server.properties",65536);
    if(bytes.isEmpty() || !QFileInfo(path).isFile())
        return report(tr("Не удалось прочитать server.properties."));
    const auto document=ServerWorld::parse(bytes,ServerWorld::supportsSimulation(version_["id"].toString()));
    if(!document.ok || document.digest()!=revision.toLatin1())
        return report(tr("server.properties изменился. Перечитай настройки перед сохранением."));
    const auto next=ServerWorld::updated(document,patch);
    if(!next) return report(tr("Проверь значения в настройках мира."));
    if(*next==bytes) return true;
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if(!file.open(QIODevice::WriteOnly) || file.write(*next)!=next->size() ||
       read(dir_,"server.properties",65536)!=bytes || !file.commit())
        return report(tr("Не удалось сохранить server.properties. Перечитай настройки."));
    report(tr("Настройки сохранены. Они применятся при следующем запуске."));
    return true;
}
bool VanillaServerControl::report(const QString &text) {notice_=text; emit changed(); return false;}
bool VanillaServerControl::prepare(const QString &label,const QString &version,const QString &family,const QString &build) {
    if(root_.isEmpty() || busy() || running()) return false;
    const bool forgeInstaller=family=="Forge" || family=="NeoForge";
    const bool profiled=family=="Fabric" || family=="Quilt";
    const bool paper=family=="Paper" || family=="Folia" || family=="Purpur";
    const auto paperFamily=family=="Purpur"?PaperServer::Family::Purpur:family=="Folia"?PaperServer::Family::Folia:PaperServer::Family::Paper;
    if(family!="Vanilla" && !profiled && !forgeInstaller && !paper) return false;
    if(paper && (!PaperServer::safeVersion(version) || (!build.isEmpty() && !PaperServer::safeBuild(build))))
        return report(tr("Для %1 укажи Minecraft 1.21.x и номер сборки либо оставь номер пустым.").arg(family));
    if(profiled && !FabricProfile::safeVersion(build)) return report(tr("Укажи точную сборку %1 Loader.").arg(family));
    if(forgeInstaller && !ForgeServerPrep::supported(version,build,family)) return report(tr("Укажи точную сборку %1 для этой версии Minecraft.").arg(family));
    pendingDir_=newProfilePath();
    if(pendingDir_.isEmpty()) return report(tr("Папка локального сервера недоступна."));
    pendingName_=label.simplified().left(60);
    auto task=std::make_shared<ContentTransfer>();
    task_=task;
    report(tr("Скачиваю и проверяю файлы %1…").arg(family));
    watcher_.setFuture(QtConcurrent::run([dir=pendingDir_,version,task,family,build,forgeInstaller,profiled,paper,paperFamily,source=source_,homes=forgeInstaller?javaHomes():QStringList{}]{
        if(paper) return PaperServer::install(version,build,dir,VanillaPrepare::official(),PaperServer::catalogue(paperFamily),PaperServer::downloader(paperFamily),*task,paperFamily);
        if(forgeInstaller) return ForgeServerPrep::install(version,build,dir,homes,*task,family);
        return VanillaPrepare::install(VanillaPrepare::Mode::Server,version,dir,source,*task,profiled?build:QString{}, {},
            family=="Quilt"?FabricProfile::Family::Quilt:FabricProfile::Family::Fabric);
    }));
    return true;
}
QVariantMap VanillaServerControl::inspectPrism(const QUrl &folder) const {
    const auto p=ServerPrismImport::inspect(folder);
    if(!p) return {{"ok",false},{"error",tr("Choose a supported Prism instance folder containing mmc-pack.json.")}};
    return {{"ok",true},{"game",p->game},{"loader",p->loader},{"build",p->build}};
}
bool VanillaServerControl::preparePrism(const QUrl &folder,const QString &label,bool unknown,bool config) {
    if(root_.isEmpty() || busy() || running()) return false;
    const auto p=ServerPrismImport::inspect(folder);
    if(!p) return report(tr("Invalid or unsupported Prism instance."));
    const auto family=p->loader,version=p->game,build=p->build;
    const bool forgeInstaller=family=="Forge" || family=="NeoForge";
    const bool profiled=family=="Fabric" || family=="Quilt";
    if(profiled && !FabricProfile::safeVersion(build)) return report(tr("Unsupported Prism loader version."));
    if(forgeInstaller && !ForgeServerPrep::supported(version,build,family))
        return report(tr("This Prism Forge/NeoForge version is not supported for server preparation."));
    pendingDir_=newProfilePath();
    if(pendingDir_.isEmpty()) return report(tr("Could not create a server profile."));
    pendingName_=label.simplified().left(60);
    if(pendingName_.isEmpty()) pendingName_=family+" "+version;
    auto task=std::make_shared<ContentTransfer>();
    task_=task;
    report(tr("Preparing a separate server from the Prism instance."));
    watcher_.setFuture(QtConcurrent::run([dir=pendingDir_,version,task,family,build,forgeInstaller,profiled,
                                          folder,expected=*p,unknown,config,source=source_,homes=forgeInstaller?javaHomes():QStringList{}]{
        const VanillaPrepare::ClientExtension content=[&](const QString &stage,int,ContentTransfer &meter) {
            return ServerPrismImport::transfer(folder,expected,stage,unknown,config,meter);
        };
        if(forgeInstaller) return ForgeServerPrep::install(version,build,dir,homes,*task,family,content);
        return VanillaPrepare::install(VanillaPrepare::Mode::Server,version,dir,source,*task,profiled?build:QString{}, {},
            family=="Quilt"?FabricProfile::Family::Quilt:FabricProfile::Family::Fabric,content);
    }));
    return true;
}
QVariantMap VanillaServerControl::modrinthOffer() const {
    if(linkOffer_.archive.isEmpty()) return {};
    return {{"link",linkOffer_.link},{"title",linkOffer_.title},{"release",linkOffer_.release},
            {"game",linkOffer_.games.join(", ")},{"loader",linkOffer_.loaders.join(", ")},{"id",linkOffer_.id},{"size",linkOffer_.size}};
}
void VanillaServerControl::clearModrinthLink() {
    if(linkWatcher_.isRunning() && task_) task_->cancel();
    if(linkOffer_.archive.isEmpty()) return;
    linkOffer_={};
    emit changed();
}
bool VanillaServerControl::checkModrinthLink(const QString &url) {
    if(root_.isEmpty() || busy() || running()) return false;
    linkOffer_={};
    const auto link=ModpackCatalog::link(url);
    if(!link || link->version.isEmpty()) return report(tr("Вставь ссылку Modrinth на конкретную версию сборки."));
    auto task=std::make_shared<ContentTransfer>();
    task_=task;
    report(tr("Проверяю выпуск Modrinth…"));
    linkWatcher_.setFuture(QtConcurrent::run([url,task]{
        return ServerModrinth::lookup(url,WitherHttp::publicDocument,*task);
    }));
    return true;
}
bool VanillaServerControl::importModrinthLink(const QString &url) {
    if(root_.isEmpty() || busy() || running() || linkOffer_.archive.isEmpty() ||
       linkOffer_.link!=url.trimmed()) return false;
    pendingDir_=newProfilePath();
    if(pendingDir_.isEmpty()) return report(tr("Папка локального сервера недоступна."));
    const auto offer=std::exchange(linkOffer_,ServerModrinth::Offer{});
    pendingName_=offer.title.left(60);
    auto task=std::make_shared<ContentTransfer>();
    task_=task;
    report(tr("Скачиваю проверенный выпуск и подготавливаю сервер…"));
    watcher_.setFuture(QtConcurrent::run([dir=pendingDir_,offer,task,homes=javaHomes()]{
        const auto permitted=[&](const QUrl &url){return url==offer.archive;};
        return ServerModrinth::install(offer,dir,homes,WitherHttp::download(permitted),
                                       WitherHttp::downloadPackFiles(MrpackFiles::allowedUrl),*task);
    }));
    return true;
}
QVariantMap VanillaServerControl::inspectServerPackCreator(const QUrl &folder) const {
    if(!folder.isLocalFile() || !folder.host().isEmpty() || folder.hasQuery() || folder.hasFragment())
        return {{"found",false}};
    const auto p=ServerPackCreator::inspect(folder.toLocalFile());
    if(!p) return {{"found",false}};
    return {{"found",true},{"game",p->game},{"loader",p->loader},{"build",p->build},{"error",p->error}};
}
bool VanillaServerControl::prepareContentZip(const QUrl &archive,const QString &label,const QString &version,
        const QString &family,const QString &build,bool unknown,bool config,bool trustedKubeJs) {
    if(root_.isEmpty() || busy() || running() || !archive.isLocalFile() || !archive.host().isEmpty() ||
       archive.hasQuery() || archive.hasFragment() || !FabricProfile::safeVersion(version))return false;
    const auto path=archive.toLocalFile();
    const QFileInfo original(path);
    if(!original.isAbsolute() || path.startsWith("//") || !original.isFile() ||
       original.suffix().compare("zip",Qt::CaseInsensitive)!=0 || PackFiles::redirected(original) ||
       !PackFiles::plainDirectoryTree(original.absolutePath()))return report(tr("Choose a local server content ZIP."));
    const bool forgeInstaller=family=="Forge" || family=="NeoForge";
    const bool profiled=family=="Fabric" || family=="Quilt";
    if((!forgeInstaller && !profiled && family!="Vanilla") || ((forgeInstaller || profiled) && !FabricProfile::safeVersion(build)))
        return report(tr("Select an exact supported Minecraft and loader version."));
    if(forgeInstaller && !ForgeServerPrep::supported(version,build,family))
        return report(tr("This Forge/NeoForge version is not supported for server preparation."));
    pendingDir_=newProfilePath();
    if(pendingDir_.isEmpty())return report(tr("Could not create a server profile."));
    pendingName_=label.simplified().left(60);
    if(pendingName_.isEmpty())pendingName_=original.completeBaseName().simplified().left(60);
    auto task=std::make_shared<ContentTransfer>();
    task_=task;
    report(tr("Preparing a separate server from the selected ZIP."));
    watcher_.setFuture(QtConcurrent::run([dir=pendingDir_,version,task,family,build,forgeInstaller,profiled,path,
                                          unknown,config,trustedKubeJs,source=source_,homes=forgeInstaller?javaHomes():QStringList{}]{
        const VanillaPrepare::ClientExtension content=[&](const QString &stage,int,ContentTransfer &meter) {
            return ServerContentZip::transfer(path,stage,unknown,config,trustedKubeJs,meter);
        };
        if(forgeInstaller)return ForgeServerPrep::install(version,build,dir,homes,*task,family,content);
        return VanillaPrepare::install(VanillaPrepare::Mode::Server,version,dir,source,*task,profiled?build:QString{}, {},
            family=="Quilt"?FabricProfile::Family::Quilt:FabricProfile::Family::Fabric,content);
    }));
    return true;
}
bool VanillaServerControl::importModrinth(const QUrl &archive) {
    if(root_.isEmpty() || busy() || running() || !archive.isLocalFile() ||
       !archive.host().isEmpty() || archive.hasQuery() || archive.hasFragment()) return false;
    const auto path=archive.toLocalFile();
    pendingDir_=newProfilePath();
    if(pendingDir_.isEmpty()) return report(tr("Папка локального сервера недоступна."));
    const QFileInfo local(path);
    pendingName_=(local.fileName()=="pack.toml"?local.dir().dirName():local.completeBaseName()).simplified().left(60);
    auto task=std::make_shared<ContentTransfer>();
    task_=task;
    report(tr("Проверяю архив и подготавливаю серверную сборку…"));
    watcher_.setFuture(QtConcurrent::run([dir=pendingDir_,path,task,homes=javaHomes()]{
        if(QFileInfo(path).fileName()=="pack.toml")
            return ServerPackwiz::install(path,dir,VanillaPrepare::official(),
                WitherHttp::downloadAtMost(ServerPackwiz::allowedUrl),*task,homes);
        return ServerMrpack::install(path,dir,VanillaPrepare::official(),WitherHttp::downloadPackFiles(MrpackFiles::allowedUrl),*task,homes);
    }));
    return true;
}
bool VanillaServerControl::cancel() {
    if(restore_.task) return cancelServerRestore();
    if(backup_.task) return cancelServerBackup();
    if(!task_ || !task_->cancel()) return false;
    report(tr("Отменяю подготовку…")); return true;
}
bool VanillaServerControl::accepted() const {
    return installed() && read(dir_,"eula.txt",8192).split('\n').contains("eula=true");
}
bool VanillaServerControl::rememberedEula() const {
    return installed() && read(root_,eulaPreference,256)==eulaRecord;
}
bool VanillaServerControl::mayStartWithoutPrompt() const {
    return accepted() || rememberedEula();
}
bool VanillaServerControl::rememberEula() {
    if(!installed() || busy() || running()) return false;
    if(rememberedEula()) return true;
    const auto parent=root_;
    const auto path=QDir(parent).filePath(eulaPreference);
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    const QByteArray record(eulaRecord);
    if(!PackFiles::plainDirectoryTree(parent) || PackFiles::redirected(QFileInfo(path)) ||
       !file.open(QIODevice::WriteOnly) || file.write(record)!=record.size() || !file.commit())
        return report(tr("Не удалось сохранить согласие с EULA в настройках Wither."));
    report(tr("Согласие с EULA сохранено для локальных серверов в этом профиле Wither."));
    return true;
}
bool VanillaServerControl::start(bool explicitEula) {
    if(!installed() || busy() || running()) return false;
    if(ServerRestore::pending(root_,selected_)) return report(tr("Сначала заверши восстановление сервера."));
    if(!mayStartWithoutPrompt() && !explicitEula) return report(tr("Для запуска нужно принять соглашение Minecraft."));
    if(profileBuild_.isEmpty() && forge_.isEmpty() && paper_.isEmpty()) return startVerified(explicitEula,std::nullopt);
    consent_=explicitEula;
    const auto task=task_=std::make_shared<ContentTransfer>();
    report(tr("Проверяю профиль сервера %1…").arg(loader()));
    launchWatcher_.setFuture(QtConcurrent::run([version=version_["id"].toString(),metadata=metadata_,loader=profileBuild_,profileFamily=profileFamily_,forge=forge_,family=forgeFamily_,paper=paper_,paperFamily=paperFamily_,dir=dir_,task]{
        LaunchTrust trust;
        const auto source=VanillaPrepare::official();
        const auto official=VanillaPrepare::versionMetadata(version,source,*task,trust.error);
        if(official.isEmpty()) return trust;
        if(official!=metadata) {trust.error=QStringLiteral("Манифест локального сервера отличается от официального.");return trust;}
        if(!paper.isEmpty()) {
            trust.paper=PaperServer::resolve(version,paper,PaperServer::catalogue(paperFamily),*task,trust.error,paperFamily);
            return trust;
        }
        if(!forge.isEmpty()) {
            trust.forgeVerified=ForgeServerPrep::verify(dir,QJsonDocument::fromJson(official).object(),forge,*task,trust.error,family);
            return trust;
        }
        trust.profile=FabricProfile::resolve(version,loader,source.document,*task,trust.error,FabricProfile::Side::Server,
            profileFamily=="Quilt"?FabricProfile::Family::Quilt:FabricProfile::Family::Fabric);
        return trust;
    }));
    return true;
}
bool VanillaServerControl::startVerified(bool explicitEula,const std::optional<FabricProfile::Profile> &fabric,
                                        const std::optional<PaperServer::Release> &paper) {
    const bool already=accepted();
    if(!already && !explicitEula && !rememberedEula()) return report(tr("Для запуска нужно принять соглашение Minecraft."));
    const auto lockPath=QDir(root_).filePath(".wither-local-servers.lock");
    auto lock=std::make_unique<QLockFile>(lockPath);
    lock->setStaleLockTime(0);
    if(PackFiles::redirected(QFileInfo(lockPath)) || !lock->tryLock(0))
        return report(tr("Другой локальный сервер Wither уже запускается или работает."));
    if(ServerRestore::pending(root_,selected_) || read(dir_,"version.json",2*1024*1024)!=metadata_)
        return report(tr("Профиль изменился. Перечитай сервер перед запуском."));
    const auto required=PackReadiness::javaMajor(version_);
    const auto resources=ServerResources::read(dir_,required);
    if(!resources.ok) return report(tr("Настройки запуска сервера повреждены. Java не запускалась."));
    const int limit=LauncherMemory::safeLimitMiB();
    if(!ServerResources::withinMemoryLimit(resources.values.min,resources.values.max,limit))
        return report(tr("Сохранённые настройки превышают лимит %1 МБ на этом ПК. Уменьши Xms или Xmx во вкладке «Запуск и Java».").arg(limit));
    const auto java=resources.values.java?resources.values.java:required;
    const auto homes=javaHomes();
    if(std::none_of(homes.begin(),homes.end(),[java](const QString &home){
        return LocalJava::inspect(QUrl::fromLocalFile(home),java)["state"]=="match";
    })) return report(tr("Не найдена подходящая Java %1. Установи её и повтори запуск.").arg(java));
    if(fabric) {
        QString reason;
        ContentTransfer check;
        if(!FabricProfile::verify(dir_,*fabric,check,reason)) return report(reason);
    }
    const auto jar=version_["downloads"].toObject()["server"].toObject();
    qint64 budget=256LL*1024*1024;ContentTransfer check;
    if(paper){
        QString reason;
        if(!PaperServer::verify(dir_,*paper,check,reason)) return report(reason);
    }
    if(forge_.isEmpty() && !paper && PackReadiness::check(dir_,"server.jar",jar["size"].toInteger(-1),jar["sha1"].toString(),budget,check)!=PackReadiness::Match)
        return report(tr("Серверный JAR не прошёл проверку."));
    if(!already) {
        const auto path=QDir(dir_).filePath("eula.txt");
        QFile f(path);
        if(PackFiles::redirected(QFileInfo(path)) || !f.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
           f.write("eula=true\n")!=10 || !f.flush())
            return report(tr("Не удалось сохранить согласие: существующий eula.txt не перезаписывается."));
    }
    auto settings=resources.values.json();
    settings["Java"]=java;
    settings["EulaApproved"]=true;
    if(paper) settings["Entry"]=PaperServer::jar(paper->family);
    else if(forge_.isEmpty()) settings["Entry"]="server.jar";
    else {settings["Loader"]=forgeFamily_;settings["Minecraft"]=version_["id"];settings["LoaderVersion"]=forge_;}
    launchLock_=std::move(lock);
    if(!runtime_.start(dir_,settings,version_,homes,fabric)) {
        launchLock_.reset();
        return report(runtime_.lastError());
    }
    report(tr("Запускаю локальный сервер…")); return true;
}
std::optional<LocalStatus::Session> VanillaServerControl::localJoinSession(const QString &profile,QString &error) const {
    error.clear();
    if(profile.isEmpty() || profile!=selected_ || !installed() || !running() || !ready())
        error=tr("Выбранный локальный сервер ещё не готов или уже остановлен.");
    else if(auto target=runtime_.joinSession()) return target;
    else error=tr("Не удалось подтвердить локальный порт и статус Minecraft. Проверь настройки сервера.");
    return std::nullopt;
}
bool VanillaServerControl::matchesJoinPack(const QVariantMap &pack,QString &error) const {
    error.clear();
    const auto version=version_["id"].toString();
    const auto build=forge_.isEmpty()?profileBuild_:forge_;
    if(pack.value("game").toString()!=version)
        error=tr("Для этого сервера нужна сборка Minecraft %1.").arg(version);
    else if(!build.isEmpty() && (pack.value("loader").toString()!=loader() || pack.value("build").toString()!=build))
        error=tr("Выбери сборку с загрузчиком %1 %2.").arg(loader(),build);
    return error.isEmpty();
}
std::optional<LocalStatus::Session> VanillaServerControl::joinTarget(const QString &profile,const QVariantMap &pack,QString &error) const {
    if(!matchesJoinPack(pack,error)) return std::nullopt;
    return localJoinSession(profile,error);
}
bool VanillaServerControl::stop() {
    if(backup_.task) return report(tr("Сначала отмени копирование и дождись завершения операции."));
    if(!running() || !runtime_.stop()) return false;
    resetPlayers();
    report(tr("Останавливаю сервер…")); return true;
}


QVariantList VanillaServerControl::installationOperations() const {
    QVariantList result;
    const auto add=[&](const QString &key,const QString &title,const QString &action,const std::shared_ptr<ContentTransfer> &meter) {
        if(!meter) return;
        const auto phase=meter->cancelled()?tr("Отмена…"):meter->verifying.load()?tr("Проверка файлов…"):
            meter->phase.load()==ContentTransfer::Committing?tr("Инициализация сервера…"):
            meter->downloading.load()?tr("Скачивание…"):action;
        result.append(InstallMeter::row(key,title,phase,InstallMeter::fraction(*meter)));
    };
    if(preparing()) add("server",pendingName_.isEmpty()?tr("Сервер Minecraft"):pendingName_,tr("Установка сервера…"),task_);
    add("server-addon",tr("Компоненты сервера"),tr("Установка дополнения…"),addonCatalogTask_);
    if(task_ && !preparing())
        add("server-files",tr("Файлы сервера"),tr("Проверка и подготовка дополнений…"),task_);
    return result;
}
