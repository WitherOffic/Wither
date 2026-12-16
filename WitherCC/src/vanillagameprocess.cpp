#include <QTemporaryFile>
#include <memory>
#include "javajvmargfile.h"
#include "vanillagameprocess.h"
#include "packfiles.h"
#include "localjava.h"
#include "javagamepath.h"
#include "offlineplayer.h"
#include <QStandardPaths>
#include <algorithm>
#ifdef Q_OS_WIN
#include "durableclientwin.h"
#include "offlineplayerbridgebytes.h"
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
        if(!error_.isEmpty()) {
            const auto hint=ClientCrashAdvice::adviceFromJournal(currentJournal_);
            if(!hint.isEmpty()) error_+=" "+hint;
        }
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
bool VanillaGameProcess::stopForConfirmedUninstall() {
    if(durableLaunch_.isRunning()) return false;
    if(witness_) return witness_->stopForConfirmedUninstall();
    if(process_ && process_->state()!=QProcess::NotRunning) {
        process_->kill();
        return true;
    }
    return !running();
}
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
#ifdef Q_OS_MACOS
    for(const auto &root:QStringList{"/Library/Java/JavaVirtualMachines",
            QDir(QDir::homePath()).filePath("Library/Java/JavaVirtualMachines")}) {
        if(!PackFiles::plainDirectoryTree(root)) continue;
        for(const auto &jdk:QDir(root).entryInfoList({"*.jdk"},QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks,QDir::Name)) {
            const auto home=QDir(jdk.absoluteFilePath()).filePath("Contents/Home");
            if(PackFiles::plainDirectoryTree(home)) add(home);
        }
    }
#endif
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
            const auto instance=PackFiles::instancePath(spec.root,spec.pack);
            if(instance.isEmpty()) return QString{};
            const auto wanted=QDir(instance).filePath("wither-journals");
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
    if(!plan.localOnly || !OfflinePlayer::validName(nickname) || plan.javaExecutable.isEmpty() ||
       plan.mainClass.isEmpty() || !PackFiles::plainDirectoryTree(plan.workingDirectory))
        return refuse(tr("Некорректный локальный профиль или план запуска."));
    const auto playerId=OfflinePlayer::uuid(nickname);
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
#ifdef Q_OS_WIN
    if(std::any_of(nickname.cbegin(),nickname.cend(),[](QChar c){return c.unicode()>127;})) {
        // Java on Windows may decode its process arguments using the ANSI
        // codepage. Use ASCII on the boundary and reconstruct inside the VM.
        const auto cp=args.indexOf("-cp");
        const auto name=plan.game.indexOf("--username");
        static const QSet<QString> supportedOfflineEntries{
            "net.minecraft.client.main.Main","net.fabricmc.loader.impl.launch.knot.KnotClient",
            "net.fabricmc.loader.launch.knot.KnotClient","org.quiltmc.loader.impl.launch.knot.KnotClient"
        };
        if(!supportedOfflineEntries.contains(plan.mainClass))
            return refuse(tr("Этот загрузчик пока не поддерживает русский ник в локальной игре. Выберите ник латиницей."));
        if(cp<0 || cp+1>=args.size() || args.count("-cp")!=1 ||
           name<0 || name+1>=plan.game.size() || plan.game.count("--username")!=1 || plan.game.at(name+1)!=nickname)
            return refuse(tr("Не удалось безопасно передать русский ник в Java. Проверьте конфигурацию сборки."));
        auto dir=std::make_shared<QTemporaryDir>(QDir(QFileInfo(plan.workingDirectory).absolutePath()).filePath(".withercc-offline-name-XXXXXX"));
        if(!dir->isValid() || !PackFiles::plainDirectoryTree(dir->path()))
            return refuse(tr("Не удалось подготовить локальный запуск с русским ником."));
        // Mojang signs some classes in the unnamed package; keep our helper in
        // a distinct package rather than mixing signers in the same Java package.
        const auto bridgePackage=QDir(dir->path()).filePath("dev/wither/offline");
        if(!QDir().mkpath(bridgePackage) || !PackFiles::plainDirectoryTree(bridgePackage))
            return refuse(tr("\u0421\u0440\u0435\u0434\u0435 Java \u043d\u0435\u0434\u043e\u0441\u0442\u0443\u043f\u0435\u043d \u043f\u0443\u0442\u044c Minecraft."));
        QFile bridge(QDir(bridgePackage).filePath("WitherOfflineNameBridge.class"));
        const auto bytes=QByteArray::fromBase64(WitherOfflineBridgeClass);
        if(!bridge.open(QIODevice::WriteOnly|QIODevice::NewOnly) || bridge.write(bytes)!=bytes.size() || !bridge.flush())
            return refuse(tr("Не удалось подготовить файл локального запуска с русским ником."));
        bridge.close();
        plan.offlineNameBridge=std::move(dir);
        const auto javaBridge=JavaGamePath::argument(plan.workingDirectory,plan.offlineNameBridge->path());
        if(javaBridge.isEmpty())
            return refuse(tr("\u0421\u0440\u0435\u0434\u0435 Java \u043d\u0435\u0434\u043e\u0441\u0442\u0443\u043f\u0435\u043d \u043f\u0443\u0442\u044c Minecraft."));
        args[cp+1]=javaBridge+QDir::listSeparator()+args.at(cp+1);
        plan.game[name+1]=QStringLiteral("WitherOfflinePlaceholder");
        QString encoded;
        encoded.reserve(nickname.size()*4);
        for(QChar c:nickname) encoded+=QStringLiteral("%1").arg(c.unicode(),4,16,QChar('0'));
        // Java 17 on Windows may still choose a legacy default charset for
        // Minecraft's file appender, replacing a valid Cyrillic name with '?'.
        args<<QStringLiteral("-Dfile.encoding=UTF-8")
            <<QStringLiteral("dev.wither.offline.WitherOfflineNameBridge")<<encoded<<plan.mainClass;
    } else
#endif
        args.append(plan.mainClass);
    args.append(plan.game);
    args<<"--disableMultiplayer"<<"--disableChat";
    return startManaged(std::move(plan),args,{});
}
bool VanillaGameProcess::startManaged(VanillaLaunch::Plan plan,const QStringList &args,const QByteArray &secret) {
    const auto refuse=[&](QString error){error_=std::move(error);return false;};
#ifdef Q_OS_MACOS
    const auto native=PackReadiness::gameArchitecture();
    if(native.isEmpty() || !LocalJava::binary(QFileInfo(plan.javaExecutable)).contains(native))
        return refuse(tr("Нужна Java для архитектуры %1. Запуск через Rosetta не выполняется.").arg(native));
#endif
    QStringList invocationArgs=args;
    std::unique_ptr<QTemporaryFile> jvmFile;
#ifdef Q_OS_WIN
    if(plan.javaMajor>=21 && plan.mainClass=="cpw.mods.bootstraplauncher.BootstrapLauncher" &&
       JavaJvmArgFile::tooLongForWindows(plan.javaExecutable,args)) {
        // Never persist the game arguments: they can contain the active session.
        if(plan.jvm.isEmpty() || args.size()<=plan.jvm.size() || args.mid(0,plan.jvm.size())!=plan.jvm ||
           args.at(plan.jvm.size())!=plan.mainClass)
            return refuse(tr("Не удалось безопасно разделить параметры Java и Minecraft."));
        const auto body=JavaJvmArgFile::options(plan.jvm,secret);
        const auto parent=QDir::tempPath();
        if(body.isEmpty() || !QDir::isAbsolutePath(parent) || parent.startsWith("//") ||
           !PackFiles::plainDirectoryTree(parent))
            return refuse(tr("Не удалось подготовить временный файл параметров Java."));
        jvmFile=std::make_unique<QTemporaryFile>(QDir(parent).filePath("wither-jvm-XXXXXX.args"));
        if(!jvmFile->open() || jvmFile->write(body)!=body.size() || !jvmFile->flush())
            return refuse(tr("Не удалось записать временный файл параметров Java."));
        jvmFile->close();
        invocationArgs=args.mid(plan.jvm.size());
        invocationArgs.prepend("@"+QDir::toNativeSeparators(jvmFile->fileName()));
        if(JavaJvmArgFile::tooLongForWindows(plan.javaExecutable,invocationArgs))
            return refuse(tr("Даже сокращённая команда запуска Minecraft слишком длинная."));
    }
#endif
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
    if(jvmFile) jvmFile.release()->setParent(child);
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
    const auto launch=LocalJava::nativeInvocation(plan_.javaExecutable,invocationArgs);
    child->start(launch.executable,launch.arguments);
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
    const auto hint=ClientCrashAdvice::advice(journal_.exit(code,readOutput && !error.isEmpty()));
    if(!hint.isEmpty()) error+=" "+hint;
    journal_.close();plan_={};active_=false;error_=std::move(error);
    if(process_) {
        disconnect(process_,nullptr,this,nullptr);
        process_->deleteLater();
        process_=nullptr;
    }
    emit finished(code,error_);
}
