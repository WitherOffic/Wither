#include "vanillagameprocess.h"
#include "packfiles.h"
#include <QStandardPaths>
#ifdef Q_OS_WIN
#include "durableclientwin.h"
#include <QCoreApplication>
#include <QtConcurrentRun>
#endif

VanillaGameProcess::VanillaGameProcess(QObject *parent):QObject(parent) {
#ifdef Q_OS_WIN
    monitor_.setInterval(200);
    connect(&monitor_,&QTimer::timeout,this,[this]{
        if(!witness_ || witness_->alive()) return;
        const int status=witness_->exitCode().value_or(-1);
        witness_.reset();
        monitor_.stop(); active_=false;
        error_=status==0?QString{}:tr("Minecraft завершился с кодом %1.").arg(status);
        emit finished(status,error_);
    });
    connect(&durableLaunch_,&QFutureWatcher<QString>::finished,this,[this]{
        currentJournal_=durableLaunch_.result();
        auto proof=PlaytimeProof::recoverReceipt(receiptRoot_,receiptPack_,receiptKey_,receiptOwner_);
        if(currentJournal_.isEmpty() || !proof || proof->runId!=receiptRun_ || !proof->process->alive()) {
            active_=false;
            error_=tr("Не удалось запустить или подтвердить процесс Java.");
            emit finished(-1,error_);
            return;
        }
        witness_=std::move(proof->process);
        monitor_.start(); emit started();
    });
#endif
}
VanillaGameProcess::~VanillaGameProcess() {
#ifdef Q_OS_WIN
    disconnect(&durableLaunch_,nullptr,this,nullptr);
    durableLaunch_.waitForFinished();
#endif
    if(process_) {
        disconnect(process_,nullptr,this,nullptr);
        if(process_->state()!=QProcess::NotRunning) {
            process_->terminate();
            if(!process_->waitForFinished(3000)) {process_->kill();process_->waitForFinished(3000);}
        }
    }
}
bool VanillaGameProcess::running() const {
    return active_ || (process_ && process_->state()!=QProcess::NotRunning);
}
bool VanillaGameProcess::alive() const {
#ifdef Q_OS_WIN
    if(witness_) return witness_->alive();
#endif
    return process_ && process_->state()==QProcess::Running;
}
qint64 VanillaGameProcess::livePid() const {
#ifdef Q_OS_WIN
    if(witness_) return witness_->alive() ? witness_->fingerprint().pid : 0;
#endif
    return process_ && process_->state()==QProcess::Running ? process_->processId() : 0;
}
#ifdef Q_OS_WIN
bool VanillaGameProcess::adopt(std::unique_ptr<PlaytimeProof::ProcessWitness> process) {
    if(running() || !process || !process->alive()) return false;
    currentJournal_.clear();
    error_.clear();
    witness_=std::move(process);
    active_=true; monitor_.start();
    return true;
}
#endif
QStringList VanillaGameProcess::javaHomes() {
    QStringList paths;
    const auto add=[&](QString dir){
        dir=QDir::fromNativeSeparators(dir);
        if(!dir.isEmpty() && QDir::isAbsolutePath(dir) && !paths.contains(dir)) paths.append(dir);
    };
    add(qEnvironmentVariable("JAVA_HOME"));
    const auto executable=QStandardPaths::findExecutable("java");
    if(!executable.isEmpty()) add(QDir::cleanPath(QFileInfo(executable).absolutePath()+"/.."));
#ifdef Q_OS_WIN
    const auto programFiles=qEnvironmentVariable("ProgramFiles");
    if(!programFiles.isEmpty()) for(const auto &vendor:QStringList{"Eclipse Adoptium","Java","Microsoft","BellSoft","Zulu"}){
        for(const auto &dir:QDir(QDir(programFiles).filePath(vendor)).entryInfoList(QDir::Dirs|QDir::NoDotAndDotDot,QDir::Name))
            add(dir.absoluteFilePath());
    }
#endif
    return paths;
}
bool VanillaGameProcess::start(VanillaLaunch::Plan plan,const MinecraftAuth::Identity &identity,const Scope &scope) {
    if(running()) return false;
    currentJournal_.clear();
    const auto refuse=[&](QString error){error_=std::move(error);return false;};
    if(!plan.error.isEmpty()) return refuse(plan.error);
    if(plan.localOnly) return refuse(tr("Офлайн-план нельзя запустить с аккаунтом Microsoft."));
    if(identity.minecraftBearer.isEmpty() || identity.expires<=QDateTime::currentDateTimeUtc())
        return refuse(tr("Сеанс Microsoft истёк. Войди снова."));
    if(plan.javaExecutable.isEmpty() || plan.mainClass.isEmpty() || plan.workingDirectory.isEmpty() ||
       !PackFiles::plainDirectoryTree(plan.workingDirectory))
        return refuse(tr("План запуска неполон."));
    const auto token=QString::fromLatin1(identity.minecraftBearer);
    const QHash<QString,QString> values{
        {"${auth_player_name}",identity.name},{"${auth_uuid}",identity.id},{"${auth_access_token}",token},
        {"${auth_session}","token:"+token+":"+identity.id},{"${auth_xuid}",identity.xuid},
        {"${clientid}",MinecraftAuth::appId()}};
    bool bearer=false;
    for(auto &arg:plan.game) {
        if(arg=="${auth_access_token}") bearer=true;
        if(values.contains(arg)) arg=values.value(arg);
        else if(arg.contains("${")) return refuse(tr("В команде остался неподставленный параметр аккаунта."));
        if(arg.startsWith('@') || !PackFiles::plain(arg))
            return refuse(tr("Некорректный аргумент аккаунта."));
    }
    if(!bearer) return refuse(tr("Minecraft не получил проверенный сеанс."));
    auto args=plan.jvm;
    args.append(plan.mainClass);args.append(plan.game);
#ifdef Q_OS_WIN
    if(!scope.root.isEmpty()) {
        if(DurableClient::occupancy(scope.root)!=DurableClient::Occupancy::Idle)
            return refuse(tr("В этой папке данных Minecraft уже запущен или запуск не удалось проверить."));
        const auto gameRoot=QFileInfo(plan.workingDirectory).canonicalFilePath();
        const auto exe=QFileInfo(plan.javaExecutable).canonicalFilePath();
        if(gameRoot.isEmpty() || exe.isEmpty()) return refuse(tr("Путь к игре или Java изменился."));
        receiptRoot_=scope.root; receiptPack_=scope.pack; receiptKey_=scope.key; receiptOwner_=identity.id;
        receiptRun_=QUuid::createUuid().toString(QUuid::WithoutBraces);
        DurableClient::Plan spec{scope.root,gameRoot,exe,receiptRun_,scope.pack,scope.key,identity.id,
            std::move(args),plan.environment,identity.minecraftBearer};
        error_.clear(); active_=true;
        const auto worker=QCoreApplication::applicationFilePath();
        durableLaunch_.setFuture(QtConcurrent::run([worker,spec=std::move(spec)]{
            const auto response=DurableClient::launch(worker,spec);
            if(!response) return QString{};
            const QFileInfo f(*response);
            const auto wanted=QDir(spec.root).filePath("instances/"+spec.pack+"/wither-journals");
            if(f.absolutePath().compare(wanted,Qt::CaseInsensitive)!=0 || !f.isFile() ||
               PackFiles::redirected(f) || !PackFiles::plainDirectoryTree(wanted) ||
               !f.fileName().startsWith("client-") || !f.fileName().endsWith(".log")) return QString{};
            return f.absoluteFilePath();
        }));
        return true;
    }
#else
    Q_UNUSED(scope)
#endif
    return startManaged(std::move(plan),args,identity.minecraftBearer);
}
bool VanillaGameProcess::startOffline(VanillaLaunch::Plan plan,const QString &nickname) {
    if(running()) return false;
    currentJournal_.clear();
    const auto refuse=[&](QString error){error_=std::move(error);return false;};
    if(!plan.error.isEmpty()) return refuse(plan.error);
    static const QRegularExpression nick(QStringLiteral(R"(\A[A-Za-z0-9_]{3,16}\z)"));
    if(!plan.localOnly || !nick.match(nickname).hasMatch() || plan.javaExecutable.isEmpty() ||
       plan.mainClass.isEmpty() || !PackFiles::plainDirectoryTree(plan.workingDirectory))
        return refuse(tr("Некорректный локальный профиль или план запуска."));
    auto uuid=QCryptographicHash::hash(("OfflinePlayer:"+nickname).toUtf8(),QCryptographicHash::Md5);
    uuid[6]=char((uchar(uuid.at(6))&15)|48);
    uuid[8]=char((uchar(uuid.at(8))&63)|128);
    const auto playerId=QString::fromLatin1(uuid.toHex());
    const QHash<QString,QString> values{
        {"${auth_player_name}",nickname},{"${auth_uuid}",playerId},{"${auth_access_token}","0"},
        {"${auth_session}","0"},{"${auth_xuid}",QString{}},{"${clientid}",QString{}}};
    if(plan.game.count("${auth_access_token}")!=1 || !plan.game.contains("${auth_uuid}") || !plan.game.contains("${auth_player_name}"))
        return refuse(tr("Параметры локального игрока неполны."));
    for(auto &arg:plan.game) {
        const auto key=arg.section('=',0,0).toLower();
        if(key.startsWith("--quickplay") || key=="--server" || key=="--port" || key=="--" ||
           key=="--disablemultiplayer" || key=="--disablechat")
            return refuse(tr("Сборка пытается переопределить одиночный режим."));
        if(values.contains(arg)) arg=values.value(arg);
        else if(arg.contains("${")) return refuse(tr("Остался неподставленный параметр аккаунта."));
        if(arg.startsWith('@') || !PackFiles::plain(arg))
            return refuse(tr("Некорректный аргумент локального профиля."));
    }
    auto args=plan.jvm;
    args.append(plan.mainClass);args.append(plan.game);
    args<<"--disableMultiplayer"<<"--disableChat";
    return startManaged(std::move(plan),args,{});
}
bool VanillaGameProcess::startManaged(VanillaLaunch::Plan plan,const QStringList &args,const QByteArray &secret) {
    const auto refuse=[&](QString error){error_=std::move(error);return false;};
    const auto logRoot=QDir(QFileInfo(plan.workingDirectory).absolutePath()).filePath("wither-journals");
    if(!QDir().mkpath(logRoot) || !PackFiles::plainDirectoryTree(logRoot))
        return refuse(tr("Не удалось подготовить папку журнала."));
    if(!journal_.open(QDir(logRoot),secret,plan.localOnly)) return refuse(tr("Не удалось создать журнал Minecraft."));
    currentJournal_=journal_.path();
    error_.clear(); active_=true;
    // Keep resources and path in the retained plan, not the bound game arguments.
    plan.game.clear();
    plan_=std::move(plan);
    // The failed-start path must not reuse the pipe state of a prior game.
    auto *child=new QProcess(this);
    process_=child;
    connect(child,&QProcess::readyReadStandardOutput,this,[this]{drain(0);});
    connect(child,&QProcess::readyReadStandardError,this,[this]{drain(1);});
    connect(child,&QProcess::started,this,[this]{journal_.event("Minecraft process started.");emit started();});
    connect(child,&QProcess::errorOccurred,this,[this,child](QProcess::ProcessError e){
        if(e!=QProcess::FailedToStart) return;
        // On Windows this signal can be synchronous inside QProcess::start.
        // Defer journal draining and plan release until Qt has unwound it.
        QMetaObject::invokeMethod(child,[this,child]{
            if(process_==child && child->state()==QProcess::NotRunning) complete(-1,tr("Не удалось запустить Java."),false);
        },Qt::QueuedConnection);
    });
    connect(child,&QProcess::finished,this,[this](int code,QProcess::ExitStatus exit){
        complete(code,exit==QProcess::CrashExit ? tr("Процесс Minecraft аварийно завершился.") :
            code!=0 ? tr("Minecraft завершился с кодом %1.").arg(code) : QString{});
    });
    child->setProcessEnvironment(plan_.environment);
    child->setWorkingDirectory(plan_.workingDirectory);
    child->start(plan_.javaExecutable,args);
    return true;
}
void VanillaGameProcess::drain(int ch,bool final) {
    if(!process_) return;
    const auto bytes=ch?process_->readAllStandardError():process_->readAllStandardOutput();
    journal_.append(ch,bytes,final);
}

void VanillaGameProcess::complete(int code,QString error,bool readOutput) {
    if(!active_) return;
    if(readOutput) {drain(0,true);drain(1,true);}
    journal_.event("Minecraft exit: "+QByteArray::number(code));
    journal_.close();plan_={};active_=false;error_=std::move(error);
    if(process_) {
        disconnect(process_,nullptr,this,nullptr);
        process_->deleteLater();
        process_=nullptr;
    }
    emit finished(code,error_);
}
