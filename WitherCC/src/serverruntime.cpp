#include "serverruntime.h"
#include "logprivacy.h"
#include "serverresources.h"
#include "serverloader.h"
#include <QScopedValueRollback>
#include <QScopeGuard>
#include <QtConcurrentRun>
#include "localjava.h"
#include "worldzip.h"
#include <QUuid>
#include <QThread>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <psapi.h>
#endif

namespace {
#ifdef Q_OS_WIN
// Keep the job handle in the launcher, never in Java or its descendants.
struct ServerStartup {
    STARTUPINFOEXW info{};
    QByteArray storage;
    bool initialized=false;
    HANDLE handles[3]{};
    HANDLE job=nullptr;
    ~ServerStartup() { if(initialized) DeleteProcThreadAttributeList(info.lpAttributeList); }
    bool configure(QProcess::CreateProcessArguments *args,HANDLE owner) {
        SIZE_T bytes=0;
        InitializeProcThreadAttributeList(nullptr,2,0,&bytes);
        if(!bytes || bytes>65536) return false;
        storage.resize(qsizetype(bytes));
        info.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if(!InitializeProcThreadAttributeList(info.lpAttributeList,2,0,&bytes)) return false;
        initialized=true;
        info.StartupInfo=*args->startupInfo;
        info.StartupInfo.cb=sizeof(info);
        handles[0]=info.StartupInfo.hStdInput;
        handles[1]=info.StartupInfo.hStdOutput;
        handles[2]=info.StartupInfo.hStdError;
        job=owner;
        if(!UpdateProcThreadAttribute(info.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_JOB_LIST,
                                       &job,sizeof(job),nullptr,nullptr) ||
           !UpdateProcThreadAttribute(info.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                       handles,sizeof(handles),nullptr,nullptr)) return false;
        args->startupInfo=&info.StartupInfo;
        args->flags|=EXTENDED_STARTUPINFO_PRESENT;
        args->inheritHandles=true;
        return true;
    }
};
#endif
// Deliberately support only unambiguous local configurations. No rewriting
// server.properties, accepting the EULA or picking a public bind address.
bool loopback(const QDir &root,LocalStatus::Target &target) {
    target={};
    QFile f(root.filePath("server.properties"));
    if(PackFiles::redirected(QFileInfo(f)) || !f.open(QIODevice::ReadOnly) || f.size()>65536) return false;
    bool local=false,portSeen=false,statusSeen=false;
    for(auto line:f.read(65537).split('\n')) {
        line=line.trimmed();
        if(line.startsWith('#') || line.startsWith('!') || line.isEmpty()) continue;
        const auto sep=line.indexOf('=');
        if(sep<=0 || line.left(sep).contains('\\') || line.endsWith('\\') || line.contains('\r')) return false;
        const auto key=line.left(sep).trimmed(),value=line.mid(sep+1).trimmed();
        if(key.contains(' ') || key.contains(':') || key.contains('\t')) return false;
        if(key=="server-ip") {
            if(local || value!="127.0.0.1") return false;
            local=true;
        }
        if(key=="server-port") {
            if(portSeen || value.isEmpty() || value.size()>5 ||
               !std::all_of(value.cbegin(),value.cend(),[](char c){return c>='0' && c<='9';})) return false;
            portSeen=true;
            target.port=value.toUShort();
            if(!target.port) return false;
        }
        if(key=="enable-status") {
            if(statusSeen || (value.toLower()!="true" && value.toLower()!="false")) return false;
            statusSeen=true;
            target.enabled=value.toLower()=="true";
        }
        if((key=="enable-rcon" || key=="enable-query" || key=="management-server-enabled") && value!="false") return false;
    }
    return local && f.atEnd() && f.error()==QFileDevice::NoError;
}
}

bool ServerRuntime::localConfiguration(const QString &dir) { return configuredLoopbackPort(dir)!=0; }
quint16 ServerRuntime::configuredLoopbackPort(const QString &dir) {
    LocalStatus::Target target;
    return !dir.isEmpty() && PackFiles::plainDirectoryTree(dir) && loopback(QDir(dir),target) ? target.port : 0;
}
ServerRuntime::ServerRuntime(QObject *parent):QObject(parent) {
    timeout_.setSingleShot(true);
    statusTimer_.setSingleShot(true);
    connect(&statusTimer_,&QTimer::timeout,this,&ServerRuntime::pollStatus);
    metricsTimer_.setInterval(1000);
    connect(&metricsTimer_,&QTimer::timeout,this,&ServerRuntime::sampleMetrics);
    connect(&timeout_,&QTimer::timeout,this,[this]{
        if(!running() || process_.state()==QProcess::NotRunning) return;
        forced_=true;
        process_.kill();
    });
    connect(&process_,&QProcess::started,this,[this] {
        console_.setProcessRunning(true);
        beginMetrics();
        if(statusSource_ && !requested_) statusTimer_.start(0);
        record(tr("[Wither] Процесс Java запущен."));
        if(requested_) process_.write("stop\n");
        emit started();
    });
    connect(&process_,&QProcess::readyReadStandardOutput,this,[this]{drain(false);});
    connect(&process_,&QProcess::readyReadStandardError,this,[this]{drain(true);});
    connect(&process_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e) {
        if(e==QProcess::FailedToStart) complete(-1,tr("Не удалось запустить Java. %1").arg(process_.errorString()));
        else if(e!=QProcess::Crashed) {
            error_=tr("Ошибка обмена с процессом Java. %1").arg(process_.errorString());
            record(error_,true);
        }
    });
    connect(&process_,&QProcess::finished,this,[this](int code,QProcess::ExitStatus status){
        QString reason;
        if(forced_) reason=tr("Сервер не ответил на stop и остановлен принудительно.");
        else if(status==QProcess::CrashExit) reason=tr("Процесс Java аварийно завершился. Код %1.").arg(code);
        else if(code) reason=tr("Сервер завершился с кодом %1.").arg(code);
        else if(!ready_ && !requested_) reason=tr("Сервер завершился до сообщения о готовности.");
        complete(code,reason);
    });
}
ServerRuntime::~ServerRuntime() {
#ifdef Q_OS_WIN
    const auto releaseJob=qScopeGuard([&]{closeServerJob();});
#endif
    if(repair_) {
        repair_->cancel();
        repairWatcher_->waitForFinished();
        delete repairWatcher_;
        return;
    }
    endMetrics();
    if(!running()) return;
    stop(3000);
    if(!process_.waitForFinished(3000) && process_.state()!=QProcess::NotRunning) {
        forced_=true;
        process_.kill();
        process_.waitForFinished();
    }
}
bool ServerRuntime::setLibraryRepairSource(ServerLibraryRepair::Source source) {
    if(running() || preparing_ || bool(source.catalogue)!=bool(source.download)) return false;
    source_=std::move(source);
    return true;
}
QVariantMap ServerRuntime::repairStatus() const {
    if(!repair_) return {};
    return {{"total",repair_->expected.load()},{"copied",repair_->copied.load()},
            {"downloading",repair_->downloading.load()},{"verifying",repair_->verifying.load()},
            {"cancelling",repair_->cancelled()}};
}
void ServerRuntime::resetView() {
    if(running() || preparing_) return;
    console_.clear();
    endMetrics();
    journal_.setFileName(QString{});
}
bool ServerRuntime::reject(const QString &reason) {
    error_=reason;
    if(journal_.isOpen()) {
        record(error_,true);
        journal_.close();
    }
    argumentFiles_.reset();
    return false;
}
bool ServerRuntime::start(const QString &directory,const QJsonObject &server,const QJsonObject &version,
                          const QStringList &javaHomes,const std::optional<FabricProfile::Profile> &fabric) {
    if(running() || preparing_) return false;
    QScopedValueRollback<bool> preparing(preparing_,true);
    journal_.setFileName(QString{});
    error_.clear();
    QDir root(directory);
    if(!root.isAbsolute() || root.path().startsWith("//") || !PackFiles::plainDirectoryTree(root.path()))
        return reject(tr("Недоступна локальная папка сервера."));
    if(!server["EulaApproved"].toBool()) return reject(tr("Запуск требует принятого соглашения EULA."));
    if(!loopback(root,target_)) return reject(tr("Проверь server-ip=127.0.0.1, server-port и enable-status. Для локального запуска отключи RCON и внешние службы."));
    const auto lockPath=root.filePath(".wither-server.lock");
    auto lock=std::make_unique<QLockFile>(lockPath);
    lock->setStaleLockTime(0);
    if(PackFiles::redirected(QFileInfo(lockPath)) || !lock->tryLock(0))
        return reject(tr("Сервер уже запущен или папка заблокирована."));
    journal_.setFileName(root.filePath("wither-"+QUuid::createUuid().toString(QUuid::WithoutBraces)+".log"));
    if(!journal_.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return reject(tr("Не удалось создать журнал сервера."));
    journalFull_=false;
    for(const auto key:{"CustomJavaArguments","Arguments","Jvm"})
        if(!server[key].toString().trimmed().isEmpty()) return reject(tr("Пользовательские команды запуска пока не поддерживаются."));
    auto number=[&](QString key){return server.contains(key)?server[key].toInt(-1):0;};
    const int min=number("MinRam"),max=number("MaxRam"),threads=number("Threads");
    if(min<0 || max<0 || min>1048576 || max>1048576 || (max && min>max) || threads<0 || threads>1024)
        return reject(tr("Проверь ограничения памяти и число потоков."));
    const int memoryLimit=LauncherMemory::safeLimitMiB();
    if(!ServerResources::withinMemoryLimit(min,max,memoryLimit))
        return reject(tr("Лимит памяти сервера на этом ПК: %1 МБ. Уменьши Xms или Xmx.").arg(memoryLimit));
    if(server.contains("Entry") && !server["Entry"].isString()) return reject(tr("Некорректный Entry сервера."));
    const auto entry=QDir::fromNativeSeparators(server["Entry"].toString().trimmed());
    const bool direct=entry.endsWith(".jar",Qt::CaseInsensitive);
    ServerLoader::Plan loader;
    const int explicitJava=number("Java");
    int required=explicitJava?explicitJava:PackReadiness::javaMajor(version);
    if(fabric) {
        QString reason;
        ContentTransfer check;
        const auto jar=version["downloads"].toObject()["server"].toObject();
        qint64 budget=256LL*1024*1024;
        if(fabric->side!=FabricProfile::Side::Server || fabric->version!=version["id"].toString() || entry!="server.jar" ||
           PackReadiness::check(root.path(),entry,jar["size"].toInteger(-1),jar["sha1"].toString(),budget,check)!=PackReadiness::Match)
            return reject(tr("Серверный JAR не прошёл проверку."));
        if(!FabricProfile::verify(root.path(),*fabric,check,reason)) return reject(reason);
    }
    if(direct) {
        const auto parts=entry.split('/');
        if(!std::all_of(parts.begin(),parts.end(),WorldZip::safeName))
            return reject(tr("Укажи относительный путь к серверному JAR."));
        const QFileInfo jar(root.filePath(entry));
        if(!jar.isFile() || PackFiles::redirected(jar) || !PackFiles::plainDirectoryTree(jar.absolutePath()))
            return reject(tr("Серверный JAR не найден или недоступен."));
    } else {
        const auto problem=ServerLoader::prepare(root,server,version,loader,bool(source_));
        if(!problem.isEmpty()) return reject(problem);
        required=loader.java;
    }
    if(required<8 || required>100) return reject(tr("Не определена версия Java для сервера."));
    QString java;
    for(const auto &home:javaHomes) {
        if(LocalJava::inspect(QUrl::fromLocalFile(home),required)["state"]!="match") continue;
#ifdef Q_OS_WIN
        java=QDir(home).filePath("bin/java.exe");
#else
        java=QDir(home).filePath("bin/java");
#endif
        break;
    }
    if(java.isEmpty()) return reject(tr("Не найдена совместимая Java %1.").arg(required));
    auto args=ServerResources::jvm(min,max,threads);
    if(fabric) {
        args<<fabric->serverArguments();
    } else if(direct) args<<"-jar"<<entry<<"nogui";
    else {
        record(tr("[Wither] %1 %2, Minecraft %3, Java %4, %5")
            .arg(loader.family,loader.build,loader.game).arg(required).arg(loader.entry));
        if(!error_.isEmpty()) return reject(error_);
        if(!loader.missing.isEmpty()) {
            record(tr("[Wither] Восстановление библиотек перед запуском. Файлов — %1.").arg(loader.missing.size()));
            if(!error_.isEmpty()) return reject(error_);
            lock_=std::move(lock);
            forced_=requested_=ready_=false;
            const auto task=repair_=std::make_shared<ContentTransfer>();
            const auto batch=std::make_shared<ServerLibraryRepair::Batch>();
            auto *watcher=repairWatcher_=new QFutureWatcher<QString>(this);
            connect(watcher,&QFutureWatcher<QString>::finished,this,
                [this,watcher,task,batch,root,loader,server,version,java,args]() mutable {
                QString failure=watcher->result();
                if(task->cancelled()) failure=tr("Восстановление библиотек отменено. Java не запускалась.");
                LocalStatus::Target current;
                if(failure.isEmpty() && (!PackFiles::plainDirectoryTree(root.absolutePath()) || !loopback(root,current) || current!=target_))
                    failure=tr("Каталог или локальная конфигурация сервера изменились.");
                const auto home=QDir::cleanPath(QFileInfo(java).absolutePath()+"/..");
                if(failure.isEmpty() && LocalJava::inspect(QUrl::fromLocalFile(home),loader.java)["state"]!="match")
                    failure=tr("Выбранная Java изменилась во время восстановления.");
                if(failure.isEmpty()) {
                    argumentFiles_=std::make_unique<QTemporaryDir>(root.filePath(".wither-args-XXXXXX"));
                    if(!loader.write(*argumentFiles_,args)) failure=tr("Не удалось сохранить аргументы запуска.");
                }
                if(failure.isEmpty()) failure=batch->publish(root,server,version,loader,*task);
                else batch->abandon();
                watcher->deleteLater();
                repairWatcher_=nullptr;
                repair_.reset();
                if(failure.isEmpty()) {
                    // No signals between the final file check and QProcess::start.
                    launch(root,java,args);
                    if(journal_.isOpen()) record(tr("[Wither] Библиотеки восстановлены и проверены. Файлов — %1.").arg(loader.missing.size()));
                }
                emit repairingChanged();
                if(!failure.isEmpty()) complete(-1,failure);
            });
            watcher->setFuture(QtConcurrent::run([source=source_,root,loader,batch,task,owner=thread()] {
                try {return batch->stage(root,loader,source,*task,owner);}
                catch(...) {return QStringLiteral("Ошибка источника библиотек загрузчика.");}
            }));
            emit repairingChanged();
            return true;
        }
        argumentFiles_=std::make_unique<QTemporaryDir>(root.filePath(".wither-args-XXXXXX"));
        if(!loader.write(*argumentFiles_,args)) return reject(tr("Не удалось сохранить проверенные аргументы запуска."));
    }
    lock_=std::move(lock);
    forced_=requested_=ready_=false;
    launch(root,java,args);
    return true;
}
void ServerRuntime::launch(const QDir &root,const QString &java,const QStringList &args) {
    droppingLine_[0]=droppingLine_[1]=false;
    buffers_[0].clear();
    buffers_[1].clear();
    stdoutRead_=replyAfter_=0;
    run_=QUuid::createUuid();
    statusAge_.invalidate();
    auto env=QProcessEnvironment::systemEnvironment();
    for(const auto key:{"JAVA_TOOL_OPTIONS","JDK_JAVA_OPTIONS","_JAVA_OPTIONS","CLASSPATH"}) env.remove(key);
    process_.setProcessEnvironment(env);
    process_.setWorkingDirectory(root.absolutePath());
#ifdef Q_OS_WIN
    const auto job=CreateJobObjectW(nullptr,nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION policy{};
    policy.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if(!job || !SetInformationJobObject(job,JobObjectExtendedLimitInformation,&policy,sizeof(policy))) {
        if(job) CloseHandle(job);
        complete(-1,tr("Не удалось привязать сервер к Wither. Сервер не запущен."));
        return;
    }
    serverJob_=reinterpret_cast<quintptr>(job);
    // Qt calls the modifier and CreateProcess synchronously on Windows. The
    // job is assigned at process creation, not after Java begins to execute.
    ServerStartup startup;
    process_.setCreateProcessArgumentsModifier([&](QProcess::CreateProcessArguments *call){
        if(!startup.configure(call,job)) {
            // Do not fall back to running an unmanaged server.
            call->applicationName=nullptr;
            call->arguments=nullptr;
        }
    });
    const auto clearModifier=qScopeGuard([&]{process_.setCreateProcessArgumentsModifier({});});
#endif
    process_.start(java,args);
}
#ifdef Q_OS_WIN
void ServerRuntime::closeServerJob() {
    if(!serverJob_) return;
    const auto job=reinterpret_cast<HANDLE>(serverJob_);
    serverJob_=0;
    CloseHandle(job);
}
#endif
QString ServerRuntime::playerRun() const {
    if(!running() || requested_ || !ready_ || process_.state()!=QProcess::Running || process_.processId()<=0) return {};
    return run_.toString(QUuid::WithoutBraces);
}
bool ServerRuntime::writePlayerCommand(const QString &run,const QString &dir,PlayerAdmin::Command cmd,const QString &name) {
    using enum PlayerAdmin::Command;
    if(PlayerAdmin::takesName(cmd)?!PlayerAdmin::validName(name):!name.isEmpty()) return false;
    QByteArray bytes;
    switch(cmd) {
    case List: bytes="list"; break;
    case Allow: bytes="whitelist add"; break;
    case Disallow: bytes="whitelist remove"; break;
    case Enable: bytes="whitelist on"; break;
    case Disable: bytes="whitelist off"; break;
    case Op: bytes="op"; break;
    case Deop: bytes="deop"; break;
    case Ban: bytes="ban"; break;
    case Pardon: bytes="pardon"; break;
    case Kick: bytes="kick"; break;
    case Survival: bytes="gamemode survival"; break;
    case Creative: bytes="gamemode creative"; break;
    case Adventure: bytes="gamemode adventure"; break;
    case Spectator: bytes="gamemode spectator"; break;
    case SaveWorld: bytes="save-all"; break;
    case SaveOff: bytes="save-off"; break;
    case Flush: bytes="save-all flush"; break;
    case SaveOn: bytes="save-on"; break;
    default: return false;
    }
    if(!name.isEmpty()) bytes+=' '+name.toLatin1();
    bytes+='\n';
    if(run.isEmpty() || playerRun()!=run || process_.workingDirectory()!=dir || process_.bytesToWrite()!=0 ||
       !PackFiles::plainDirectoryTree(dir)) return false;
    // Include partial lines, the remainder of the current stdout batch and bytes already queued by Qt.
    const auto boundary=stdoutRead_+quint64(qMax<qint64>(0,process_.bytesAvailable()));
    if(process_.write(bytes)!=bytes.size()) return false;
    replyAfter_=boundary;
    return true;
}
bool ServerRuntime::stop(int timeoutMs) {
    if(repair_) {
        if(requested_ || !repair_->cancel()) return false;
        requested_=true;
        return true;
    }
    if(!running() || requested_ || process_.state()==QProcess::NotRunning) return false;
    requested_=true;
    clearStatus();
    timeout_.start(qBound(1,timeoutMs,300000));
    if(process_.state()==QProcess::Running) process_.write("stop\n");
    return true;
}
bool ServerRuntime::setStatusSource(LocalStatus::Source source) {
    if(running() || preparing_) return false;
    statusSource_=std::move(source);
    return true;
}
std::optional<LocalStatus::Session> ServerRuntime::joinSession() const {
    if(!running() || requested_ || !ready_ || !target_.enabled || !statusSource_ ||
       process_.state()!=QProcess::Running || process_.processId()<=0 ||
       localStatus_.value("kind")!="minecraft" || !statusAge_.isValid() || statusAge_.elapsed()>18000)
        return std::nullopt;
    LocalStatus::Target current;
    const auto dir=process_.workingDirectory();
    if(!PackFiles::plainDirectoryTree(dir) || !loopback(QDir(dir),current) || current!=target_)
        return std::nullopt;
    // Recheck the listener immediately, without opening another TCP connection.
    const auto connection=statusSource_();
    if(!connection || connection->owner(target_.port,0)!=process_.processId()) return std::nullopt;
    return LocalStatus::Session{run_,target_.port};
}
void ServerRuntime::clearStatus() {
    statusAge_.invalidate();
    statusTimer_.stop();
    if(statusQuery_) *statusQuery_=true;
    statusQuery_.reset();
    if(localStatus_.isEmpty()) return;
    localStatus_.clear();
    emit localStatusChanged();
}
void ServerRuntime::pollStatus() {
    if(!running() || requested_ || statusQuery_ || !statusSource_ || process_.state()!=QProcess::Running) return;
    const auto pid=process_.processId();
    const auto cancelled=statusQuery_=std::make_shared<std::atomic_bool>(false);
    QElapsedTimer age;
    age.start();
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,pid,cancelled,age]{
        watcher->deleteLater();
        if(cancelled!=statusQuery_ || *cancelled) return;
        statusQuery_.reset();
        if(!running() || requested_ || process_.state()!=QProcess::Running || process_.processId()!=pid) return;
        localStatus_=watcher->result();
        statusAge_=age;
        if(localStatus_.isEmpty()) localStatus_={{"kind","unavailable"},{"port",target_.port}};
        localStatus_.insert("observedAt",QDateTime::currentDateTimeUtc());
        if(!ready_ && localStatus_.value("kind")=="minecraft") {
            ready_=true;
            record(tr("[Wither] Сервер ответил на локальную проверку Minecraft."));
            emit readyChanged();
        }
        emit localStatusChanged();
        if(!requested_ && running() && target_.enabled && process_.processId()==pid)
            statusTimer_.start(ready_ || elapsed_.elapsed()>=120000?12000:2000);
    });
    watcher->setFuture(QtConcurrent::run([source=statusSource_,target=target_,pid,cancelled,dir=process_.workingDirectory()]{
        try {
            LocalStatus::Target current;
            if(!PackFiles::plainDirectoryTree(dir) || !loopback(QDir(dir),current) || current.port!=target.port)
                return QVariantMap{{"kind","config-changed"},{"port",target.port}};
            if(!current.enabled) return QVariantMap{{"kind","disabled"},{"port",target.port}};
            return LocalStatus::query(target,pid,source,*cancelled);
        }
        catch(...) {return QVariantMap{};}
    }));
}
void ServerRuntime::beginMetrics() {
    endMetrics();
    elapsed_.start();
#ifdef Q_OS_WIN
    const auto pid=process_.processId();
    if(pid>0 && static_cast<quint64>(pid)<=MAXDWORD)
        observedProcess_=reinterpret_cast<quintptr>(OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_VM_READ,FALSE,DWORD(pid)));
#endif
    sampleMetrics();
    metricsTimer_.start();
}
void ServerRuntime::sampleMetrics() {
    if(!elapsed_.isValid() || process_.state()!=QProcess::Running) return;
    const auto now=elapsed_.nsecsElapsed();
    double percent=-1,ramMiB=-1;
#ifdef Q_OS_WIN
    const auto handle=reinterpret_cast<HANDLE>(observedProcess_);
    if(handle) {
        FILETIME created{},exited{},kernel{},user{};
        if(GetProcessTimes(handle,&created,&exited,&kernel,&user)) {
            const auto time=[](const FILETIME &v){return (quint64(v.dwHighDateTime)<<32)|quint64(v.dwLowDateTime);};
            const auto total=time(kernel)+time(user);
            if(sampleTime_>=0 && now>sampleTime_ && total>=cpuTime_)
                percent=qBound(0.,100.*(double(total-cpuTime_)*100.)/(double(now-sampleTime_)*qMax(1,QThread::idealThreadCount())),100.);
            cpuTime_=total;
            sampleTime_=now;
        } else sampleTime_=-1;
        PROCESS_MEMORY_COUNTERS counters{};
        counters.cb=sizeof(counters);
        if(GetProcessMemoryInfo(handle,&counters,sizeof(counters)))
            ramMiB=double(counters.WorkingSetSize)/(1024.*1024.);
    }
#endif
    const auto append=[](QVariantList &history,double value){
        if(history.isEmpty() && value<0) return;
        history.append(value); // missing sample leaves a gap, never a fake zero
        if(history.size()>60) history.removeFirst();
    };
    append(cpuHistory_,percent);
    append(ramHistory_,ramMiB);
    console_.setProcessMetrics({{"cpu",percent},{"ramMiB",ramMiB},{"seconds",now/1000000000},
                                {"cpuHistory",cpuHistory_},{"ramHistory",ramHistory_}});
}
void ServerRuntime::endMetrics() {
    clearStatus();
    metricsTimer_.stop();
    elapsed_.invalidate();
#ifdef Q_OS_WIN
    if(observedProcess_) CloseHandle(reinterpret_cast<HANDLE>(observedProcess_));
#endif
    observedProcess_=0;
    sampleTime_=-1;
    cpuTime_=0;
    cpuHistory_.clear();
    ramHistory_.clear();
    console_.setProcessMetrics({});
}
void ServerRuntime::record(const QString &message,bool standardError) {
    const auto text=LogPrivacy::redact(message);
    if(!journalFull_) {
        constexpr qint64 limit=16LL*1024*1024;
        const QByteArray end="[Wither] Journal limit reached.\n";
        auto bytes=(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)
            +(standardError?" [stderr] ":" [stdout] ")+text+"\n").toUtf8();
        if(bytes.size()+end.size()>limit-journal_.pos()) {
            journalFull_=true;
            bytes=end;
        }
        if(journal_.write(bytes)!=bytes.size() || !journal_.flush()) error_=tr("Не удалось записать журнал сервера.");
    }
    console_.appendProcessLine(text,standardError);
    emit line(text,standardError);
}
void ServerRuntime::drain(bool err,bool final) {
    auto &data=buffers_[err];
    const auto chunk=err?process_.readAllStandardError():process_.readAllStandardOutput();
    if(!err) stdoutRead_+=chunk.size();
    data+=chunk;
    while(!data.isEmpty()) {
        const auto start=err?0:stdoutRead_-quint64(data.size());
        auto n=data.indexOf('\n');
        const bool newline=n>=0;
        if(!newline) n=data.size();
        // A fragment cannot be authenticated as a status or a player response.
        // Drop the entire overlong line, keeping stderr and stdout independent.
        if(droppingLine_[err] || n>65536) {
            const bool first=!droppingLine_[err];
            droppingLine_[err]=!newline && !final;
            data.remove(0,n+int(newline));
            if(first) record(tr("[Wither] Слишком длинная строка пропущена."),err);
            continue;
        }
        if(!newline && !final) break;
        auto raw=data.first(n);
        data.remove(0,n+int(newline));
        if(raw.endsWith('\r')) raw.chop(1);
        const auto text=QString::fromUtf8(raw);
        if(!err && newline) emit playerLine(LogPrivacy::redact(text),start>=replyAfter_);
        record(text,err);
        static const QRegularExpression done(R"((?:^|\]: )Done \([0-9.,]+s\)! )");
        if(!err && newline && !ready_ && done.match(text).hasMatch()) {
            ready_=true;
            emit readyChanged();
        }
    }
}
void ServerRuntime::complete(int code,QString reason) {
    if(!running()) return;
#ifdef Q_OS_WIN
    closeServerJob();
#endif
    timeout_.stop();
    if(process_.isOpen()) {
        drain(false,true);
        drain(true,true);
    }
    if(!reason.isEmpty()) error_=reason;
    record(error_.isEmpty()?tr("[Wither] Сервер остановлен."):error_,!error_.isEmpty());
    journal_.close();
    argumentFiles_.reset();
    endMetrics();
    console_.setProcessRunning(false);
    const bool wasReady=ready_;
    ready_=false;
    if(wasReady) emit readyChanged();
    lock_.reset();
    emit finished(code,requested_,wasReady,error_);
}
