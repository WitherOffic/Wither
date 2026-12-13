#include "windowseditions.h"
#include "worldzip.h"
#include "installmeter.h"
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTemporaryDir>
#include <QLockFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QMutex>
#include <QProcessEnvironment>
#include <QUuid>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QProcess>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QElapsedTimer>
#include <QThread>
#include <iterator>
#include <QtConcurrentRun>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <tlhelp32.h>
#include <appmodel.h>
#include <shobjidl.h>
#endif

struct HorizonJob {
    std::atomic_bool cancel{false};
    QMutex guard;
    WindowsEditions::HorizonChallenge challenge;
    bool signIn=false;
};

namespace {
const auto horizonVersion = QStringLiteral("v0.2.97");
const WindowsEditions::HorizonHashes wpfHashes = {
    "a9deef9382ff765a6ca6fc35869a597ec953f5f6b9208d209ecf6cb1105eb13d",
    "33d4beb63149ab2eda906864f8974a72f862318373f21478147af9e2e6bc7e4f",
    "942e5baeb1c9bdab6c9748f992055dfad8d2211cbea9073e826d16c755792b4c"
};
enum class PathState { Present, Missing, Unusable };
PathState regularPath(const QString &root, const QString &relative, bool directory = false) {
    auto path = QDir(root).absolutePath();
    auto parts = relative.split('/', Qt::SkipEmptyParts);
    parts.prepend(QString());
    for (qsizetype i=0; i<parts.size(); ++i) {
        if (i) path += '/' + parts[i];
        const QFileInfo info(path);
        if (info.isSymLink() || info.isJunction()) return PathState::Unusable;
#ifdef Q_OS_WIN
        const DWORD attr = GetFileAttributesW(reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(path).utf16()));
        if (attr == INVALID_FILE_ATTRIBUTES) {
            const DWORD err=GetLastError();
            return err==ERROR_FILE_NOT_FOUND || err==ERROR_PATH_NOT_FOUND ? PathState::Missing : PathState::Unusable;
        }
        if (attr & FILE_ATTRIBUTE_REPARSE_POINT) return PathState::Unusable;
#endif
        if (!info.exists()) return PathState::Missing;
        if ((i+1<parts.size() || directory) ? !info.isDir() : !info.isFile()) return PathState::Unusable;
    }
    return PathState::Present;
}
bool hashMatches(const QString &path, const QByteArray &expected) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size()<1 || f.size()>1024ll*1024*1024) return false;
    QCryptographicHash h(QCryptographicHash::Sha256);
    return h.addData(&f) && h.result().toHex()==expected;
}
bool ensureHorizonDirectory(const QString &path) {
    if(!QDir::isAbsolutePath(path) || QDir::cleanPath(path)!=path) return false;
    const auto kind=regularPath(path,{},true);
    if(kind==PathState::Unusable) return false;
    const auto parent=QFileInfo(path).absolutePath();
    if(parent==path) return kind==PathState::Present;
    if(!ensureHorizonDirectory(parent)) return false;
    return kind==PathState::Present || (QDir().mkdir(path) && regularPath(path,{},true)==PathState::Present);
}
bool safeHorizonRedirect(const QUrl &url) {
    return url.isValid() && url.scheme()=="https" && url.host()=="release-assets.githubusercontent.com" &&
           url.port(443)==443 && url.userInfo().isEmpty() && !url.hasFragment() && !url.path().isEmpty();
}

bool fetchPinnedHorizon(const QUrl &url,QIODevice &output,qint64 size,ContentTransfer &meter) {
    auto *archive=qobject_cast<QFile *>(&output);
    if(!archive) return false;
    QDeadlineTimer deadline(10*60*1000);
    const auto offset=meter.copied.load();
    constexpr int tries=3;
    for(int attempt=0;attempt<tries;++attempt) {
        if(deadline.hasExpired() || meter.cancelled()) return false;
        if(attempt && (!archive->resize(0) || !archive->seek(0))) return false;
        meter.copied=offset;
        QNetworkAccessManager net;
        QUrl current=url;
        bool retry=false;
        for(int hop=0;hop<2;++hop) {
            if(deadline.hasExpired() || meter.cancelled()) return false;
            QNetworkRequest req(current);
            req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
            req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
            req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
            req.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
            // Track inactivity here so a stalled network is distinct from user cancellation.
            // Retry independent HTTP streams after an interrupted transfer.
            if(attempt) req.setAttribute(QNetworkRequest::Http2AllowedAttribute,false);
            req.setRawHeader("User-Agent","Wither");
            req.setRawHeader("Accept-Encoding","identity");
            req.setRawHeader("Accept","application/octet-stream");
            auto *reply=net.get(req);
            if(!reply) return false;
            reply->setReadBufferSize(256*1024);
            QEventLoop loop;
            QTimer tick; tick.setInterval(50);
            bool valid=true, stalled=false;
            QElapsedTimer lastProgress; lastProgress.start();
            qint64 read=0;
            const auto stop=[&]{
                valid=false;
                if(!reply->isFinished()) reply->abort();
                loop.quit();
            };
            const auto drain=[&]{
                if(!valid || meter.cancelled() || deadline.hasExpired()) {stop();return;}
                if(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()!=200) return;
                const auto encoding=reply->rawHeader("Content-Encoding").trimmed().toLower();
                bool hasLength=false;
                const auto lengthHeader=reply->rawHeader("Content-Length");
                const auto length=lengthHeader.toLongLong(&hasLength);
                if((!encoding.isEmpty() && encoding!="identity") ||
                   (!lengthHeader.isEmpty() && (!hasLength || length!=size))) {stop();return;}
                while(reply->bytesAvailable()>0) {
                    if(meter.cancelled() || deadline.hasExpired()) {stop();return;}
                    const auto part=reply->read(128*1024);
                    if(part.isEmpty() || part.size()>size-read || output.write(part)!=part.size()) {stop();return;}
                    read+=part.size(); meter.copied=offset+read; lastProgress.restart();
                }
            };
            QObject::connect(&tick,&QTimer::timeout,&loop,[&]{
                if(deadline.hasExpired() || meter.cancelled()) stop();
                else if(lastProgress.hasExpired(90000)) {stalled=true;stop();}
            });
            QObject::connect(reply,&QNetworkReply::readyRead,&loop,drain);
            QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
            tick.start();
            if(!reply->isFinished()) loop.exec();
            tick.stop();
            drain();
            const auto status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const auto next=current.resolved(reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl());
            const auto code=reply->error();
            delete reply;
            if(meter.cancelled() || deadline.hasExpired()) return false;
            if(stalled) {retry=true;break;}
            if(!valid) return false;
            if(code==QNetworkReply::NoError && status==200 && read==size) return true;
            if(code==QNetworkReply::RemoteHostClosedError || code==QNetworkReply::TimeoutError ||
               code==QNetworkReply::TemporaryNetworkFailureError || code==QNetworkReply::ServiceUnavailableError ||
               (code==QNetworkReply::NoError && status==200 && read<size) || status==502 || status==504) {
                retry=true; break;
            }
            if(code!=QNetworkReply::NoError || hop ||
               (status!=301 && status!=302 && status!=303 && status!=307 && status!=308) ||
               !safeHorizonRedirect(next)) return false;
            current=next;
        }
        if(!retry) return false;
    }
    return false;
}

struct HorizonPart {
    QString target, prefix, stageName;
    QUrl url;
    qint64 size;
    QByteArray archiveHash;
    bool game;
};
bool horizonPartMatches(const QString &path,bool game) {
    const auto verified=[&](const QString &file,const QByteArray &hash) {
        return regularPath(path,file)==PathState::Present && hashMatches(QDir(path).filePath(file),hash);
    };
    return game ? verified("horizon-client.exe",wpfHashes.client) && verified("horizon-prepare.exe",wpfHashes.prepare)
                  && regularPath(path,".installed")==PathState::Present
                : verified("horizon-launcher.exe",wpfHashes.launcher);
}
bool unpackPinnedHorizon(QFile &archive,const HorizonPart &part,const QString &destination,ContentTransfer &meter) {
    WorldZip::Layout layout;
    if(!WorldZip::inspect(archive,layout,meter,false) || !layout.payloadBytes) return false;
    qint64 written=0;
    for(const auto &entry:layout.entries) {
        if(meter.cancelled()) return false;
        if(!part.prefix.isEmpty() && entry.path==part.prefix.chopped(1) && entry.directory) continue;
        if(!entry.path.startsWith(part.prefix)) return false;
        const auto relative=entry.path.sliced(part.prefix.size());
        if(relative.isEmpty() || WorldZip::portableKey(relative)==".installed") return false;
        const auto path=QDir(destination).filePath(relative);
        if(entry.directory) {
            if(!QDir().mkpath(path)) return false;
        } else {
            if(!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
            QFile out(path);
            if(!out.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
               !WorldZip::extractFile(archive,out,entry,meter,written)) return false;
        }
    }
    if(part.game) {
        QFile marker(QDir(destination).filePath(".installed"));
        if(!marker.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return false;
    }
    return horizonPartMatches(destination,part.game);
}
#ifdef Q_OS_WIN
WindowsEditions::Lifetime horizonLifetime(const QString &expected) {
    const auto snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if (snapshot==INVALID_HANDLE_VALUE) return {};
    const auto close=qScopeGuard([&]{CloseHandle(snapshot);});
    PROCESSENTRY32W entry{};
    entry.dwSize=sizeof(entry);
    DWORD ownSession=0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(),&ownSession) || !Process32FirstW(snapshot,&entry)) return {};
    do {
        if (QString::fromWCharArray(entry.szExeFile).compare("horizon-client.exe",Qt::CaseInsensitive)!=0) continue;
        DWORD session=0;
        if (!ProcessIdToSessionId(entry.th32ProcessID,&session) || session!=ownSession) continue;
        auto process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,entry.th32ProcessID);
        if (!process) continue;
        const auto handle=std::shared_ptr<void>(process,[](void *value){ CloseHandle(value); });
        QString image(32768,QChar(0)); DWORD length=DWORD(image.size());
        if (!QueryFullProcessImageNameW(process,0,reinterpret_cast<wchar_t *>(image.data()),&length)) continue;
        image.resize(length);
        const auto candidate=QFileInfo(image).canonicalFilePath();
        if (!candidate.isEmpty() && CompareStringOrdinal(reinterpret_cast<const wchar_t *>(candidate.utf16()),int(candidate.size()),
             reinterpret_cast<const wchar_t *>(expected.utf16()),int(expected.size()),TRUE)==CSTR_EQUAL &&
            WaitForSingleObject(process,0)==WAIT_TIMEOUT)
            return [handle]{return WaitForSingleObject(handle.get(),0)==WAIT_TIMEOUT;};
    } while (Process32NextW(snapshot,&entry));
    return {};
}
WindowsEditions::Lifetime bedrockLifetime(DWORD pid,quint64 dispatchedAt=0);
WindowsEditions::Lifetime runningBedrock();
WindowsEditions::Result bedrock() {
    wchar_t systemDir[MAX_PATH]{};
    const auto length=GetSystemDirectoryW(systemDir,MAX_PATH);
    if (!length || length>=MAX_PATH) return {"unavailable",{}};
    QProcess p;
    p.setCreateProcessArgumentsModifier([](auto *a){a->flags |= CREATE_NO_WINDOW;});
    p.setProgram(QDir(QString::fromWCharArray(systemDir,int(length))).filePath("WindowsPowerShell/v1.0/powershell.exe"));
    // Read only: exact retail registration for this Windows user.
    p.setArguments({"-NoProfile","-NonInteractive","-Command",QString::fromLatin1(R"PS(
$ErrorActionPreference='Stop'
$app=Get-AppxPackage -Name Microsoft.MinecraftUWP | Where-Object {$_.PackageFamilyName -ceq 'Microsoft.MinecraftUWP_8wekyb3d8bbwe' -and -not $_.IsResourcePackage} | Select-Object -First 1
if(-not $app){[Console]::WriteLine('MISSING');exit 0}
$start=Get-StartApps | Where-Object {$_.AppId.StartsWith($app.PackageFamilyName+'!', [StringComparison]::Ordinal)} | Select-Object -First 1
if(-not $start){[Console]::WriteLine('INCOMPLETE');exit 0}
[Console]::WriteLine('INSTALLED '+$app.Version.ToString()+' '+$start.AppId)
)PS")});
    p.start();
    if (!p.waitForStarted(2500)) return {"unavailable",{}};
    if (!p.waitForFinished(12000)) { p.kill(); p.waitForFinished(1500); return {"unavailable",{}}; }
    auto result=WindowsEditions::parseBedrock(p.readAllStandardOutput(),p.exitStatus()==QProcess::NormalExit && p.exitCode()==0);
    if(result.state=="installed" || result.state=="running") {
        result.lifetime=runningBedrock();
        result.state=result.lifetime?"running":"installed";
    }
    return result;
}
struct RetailBedrockWitness {
    WindowsEditions::Lifetime lifetime;
    quint64 created=0;
};
RetailBedrockWitness bedrockWitness(DWORD pid,quint64 dispatchedAt,bool requireGame) {
    DWORD ours=0,theirs=0;
    if(!pid || !ProcessIdToSessionId(GetCurrentProcessId(),&ours) ||
       !ProcessIdToSessionId(pid,&theirs) || ours!=theirs) return {};
    const auto process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid);
    if(!process) return {};
    const std::shared_ptr<void> held(process,[](void *handle){CloseHandle(handle);});
    wchar_t family[128]{};
    UINT32 length=UINT32(std::size(family));
    if(GetPackageFamilyName(process,&length,family)!=ERROR_SUCCESS ||
       QString::fromWCharArray(family)!="Microsoft.MinecraftUWP_8wekyb3d8bbwe") return {};
    if(requireGame) {
        QString image(32768,QChar(0)); DWORD chars=DWORD(image.size());
        if(!QueryFullProcessImageNameW(process,0,reinterpret_cast<wchar_t *>(image.data()),&chars) || !chars) return {};
        image.resize(chars);
        if(QFileInfo(image).fileName().compare("Minecraft.Windows.exe",Qt::CaseInsensitive)!=0) return {};
    }
    if(WaitForSingleObject(process,0)!=WAIT_TIMEOUT) return {};
    FILETIME creation{},exit{},kernel{},user{};
    if(!GetProcessTimes(process,&creation,&exit,&kernel,&user)) return {};
    const auto created=(quint64(creation.dwHighDateTime)<<32)|creation.dwLowDateTime;
    if(dispatchedAt && created<=dispatchedAt) return {}; // Already existed before our Windows activation.
    return {[held]{return WaitForSingleObject(held.get(),0)==WAIT_TIMEOUT;},created};
}
WindowsEditions::Lifetime bedrockLifetime(DWORD pid,quint64 dispatchedAt) {
    return bedrockWitness(pid,dispatchedAt,true).lifetime;
}
WindowsEditions::Lifetime activationOwnedBedrock(DWORD pid,quint64 dispatchedAt,DWORD *verifiedPid=nullptr) {
    if(!dispatchedAt) return {};
    if(auto exact=bedrockLifetime(pid,dispatchedAt)) {
        if(verifiedPid) *verifiedPid=pid;
        return exact;
    }
    // Store can return the fresh package bootstrap PID rather than the game PID.
    // Accept only a unique, newer direct retail child of that same live package
    // process and hold the parent witness during enumeration and verification.
    const auto parent=bedrockWitness(pid,dispatchedAt,false);
    if(!parent.lifetime || !parent.lifetime()) return {};
    const auto snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot==INVALID_HANDLE_VALUE) return {};
    const auto close=qScopeGuard([&]{CloseHandle(snapshot);});
    PROCESSENTRY32W entry{};
    entry.dwSize=sizeof(entry);
    DWORD childPid=0;
    WindowsEditions::Lifetime child;
    if(Process32FirstW(snapshot,&entry)) do {
        if(entry.th32ParentProcessID!=pid ||
           QString::fromWCharArray(entry.szExeFile).compare("Minecraft.Windows.exe",Qt::CaseInsensitive)!=0) continue;
        auto found=bedrockWitness(entry.th32ProcessID,parent.created,true);
        if(!found.lifetime || !found.lifetime()) continue;
        if(child) return {}; // Ambiguous: never attribute either game.
        child=std::move(found.lifetime);
        childPid=entry.th32ProcessID;
    } while(Process32NextW(snapshot,&entry));
    if(!child || !parent.lifetime() || !child()) return {};
    if(verifiedPid) *verifiedPid=childPid;
    return child;
}
WindowsEditions::Lifetime runningBedrock() {
    const auto snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot==INVALID_HANDLE_VALUE) return {};
    const auto close=qScopeGuard([&]{CloseHandle(snapshot);});
    PROCESSENTRY32W row{}; row.dwSize=sizeof(row);
    if(Process32FirstW(snapshot,&row)) do {
        if(QString::fromWCharArray(row.szExeFile).compare("Minecraft.Windows.exe",Qt::CaseInsensitive)!=0) continue;
        if(auto lifetime=bedrockLifetime(row.th32ProcessID)) return lifetime;
    } while(Process32NextW(snapshot,&row));
    return {};
}
bool watchBedrock(quint32 hint,const std::atomic_bool &cancel) {
    QElapsedTimer clock;
    clock.start();
    while(!cancel && clock.elapsed()<30000) {
        if(bedrockLifetime(hint) || runningBedrock()) return true;
        QThread::msleep(250);
    }
    return false;
}
WindowsEditions::Activation activationError(HRESULT hr) {
    return {0,QStringLiteral("Windows не запустила приложение (0x%1).").arg(quint32(hr),8,16,QChar('0'))};
}
WindowsEditions::Activation activateRetail(const QString &app) {
    if(!WindowsEditions::retailBedrockId(app)) return {0,QStringLiteral("Windows не подтвердила приложение Bedrock.")};
    const auto initialized=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(FAILED(initialized)) return activationError(initialized);
    const auto cleanup=qScopeGuard([]{CoUninitialize();});
    IApplicationActivationManager *manager=nullptr;
    auto hr=CoCreateInstance(CLSID_ApplicationActivationManager,nullptr,CLSCTX_LOCAL_SERVER,
                             IID_IApplicationActivationManager,reinterpret_cast<void **>(&manager));
    if(FAILED(hr) || !manager) return activationError(FAILED(hr)?hr:E_NOINTERFACE);
    const auto release=qScopeGuard([&]{manager->Release();});
    CoAllowSetForegroundWindow(manager,nullptr);
    DWORD pid=0;
    FILETIME sent{};
    GetSystemTimeAsFileTime(&sent);
    const auto dispatchedAt=(quint64(sent.dwHighDateTime)<<32)|sent.dwLowDateTime;
    hr=manager->ActivateApplication(reinterpret_cast<const wchar_t *>(app.utf16()),nullptr,AO_NOERRORUI,&pid);
    if(FAILED(hr) || !pid) return activationError(FAILED(hr)?hr:E_FAIL);
    return {quint32(pid),{},dispatchedAt};
}
#endif
}
bool WindowsEditions::retailBedrockRunning() {
#ifdef Q_OS_WIN
    return bool(runningBedrock());
#else
    return false;
#endif
}
bool WindowsEditions::retailBedrockId(const QString &appId) {
    static const QRegularExpression allowed(R"(\AMicrosoft\.MinecraftUWP_8wekyb3d8bbwe![A-Za-z0-9.]{1,48}\z)");
    return allowed.match(appId).hasMatch();
}
WindowsEditions::Result WindowsEditions::playBedrock(const BedrockProbe &fresh,const Activate &activate,const Observe &observe,const std::atomic_bool &cancel,const Prove &prove) {
    if(!fresh || !activate || !observe || cancel) return {"unavailable",{},{},QStringLiteral("Запуск отменён.")};
    auto result=fresh();
    if(cancel) {result.detail=QStringLiteral("Запуск отменён.");return result;}
    if(result.state=="running") {result.detail=QStringLiteral("Minecraft: Bedrock Edition уже запущена.");return result;}
    if(result.state!="installed" || !retailBedrockId(result.application)) {
        if(result.state=="installed") result.state="unavailable";
        result.detail=QStringLiteral("Windows не подтвердила установленную Minecraft: Bedrock Edition.");
        return result;
    }
    const auto response=activate(result.application);
    if(!response.processId || !response.error.isEmpty()) {
        result.detail=response.error.isEmpty()?QStringLiteral("Windows не подтвердила запуск приложения."):response.error;
        return result;
    }
    auto owned=prove && response.dispatchedAt && !cancel ? prove(response.processId,response.dispatchedAt) : Lifetime{};
    if(observe(response.processId,cancel)) {
        result.state="running";
        if(!owned && prove && response.dispatchedAt && !cancel) owned=prove(response.processId,response.dispatchedAt);
        if(!cancel && owned && owned()) {result.lifetime=owned;result.fromThisLaunch=true;}
        result.detail=result.fromThisLaunch ? QStringLiteral("Игровой процесс подтверждён.") :
            QStringLiteral("Wither не смог подтвердить запуск игры. Эта сессия не учитывается.");
    } else result.detail=cancel?QStringLiteral("Ожидание остановлено. Игра могла открыться."):
                                QStringLiteral("Не удалось подтвердить запуск игры. Проверь, не открылась ли подсказка Microsoft Store.");
    return result;
}
WindowsEditions::Result WindowsEditions::launchBedrock(const std::atomic_bool &cancel) {
#ifdef Q_OS_WIN
    auto result=playBedrock(bedrock,activateRetail,watchBedrock,cancel,[](quint32 pid,quint64 dispatchedAt){return activationOwnedBedrock(pid,dispatchedAt);});
    if(result.state=="running" && !result.lifetime) result.lifetime=runningBedrock();
    return result;
#else
    Q_UNUSED(cancel)
    return {"unsupported",{},{},QStringLiteral("Bedrock доступна только в Windows.")};
#endif
}
WindowsEditions::Result WindowsEditions::parseBedrock(const QByteArray &output, bool ok) {
    if (!ok || output.size()>128) return {"unavailable",{}};
    const auto text=QString::fromLatin1(output.trimmed());
    if (text=="MISSING") return {"missing",{}};
    if (text=="INCOMPLETE") return {"incomplete",{}};
    static const QRegularExpression form(R"(\A(INSTALLED|RUNNING) ((?:[0-9]{1,5}\.){3}[0-9]{1,5}) (\S{1,100})\z)");
    const auto m=form.match(text);
    return m.hasMatch() && retailBedrockId(m.captured(3)) ? Result{m.captured(1).toLower(),m.captured(2),m.captured(3)} : Result{"unavailable",{}};
}
WindowsEditions::Result WindowsEditions::inspectHorizon(const QString &root, bool supported, const HorizonHashes &hashes, const Running &running) {
    if (!supported) return {"unsupported",{}};
    if (root.isEmpty() || !QDir::isAbsolutePath(root)) return {"unavailable",{}};
    const auto dirs=regularPath(root,{},true);
    if (dirs!=PathState::Present) return {dirs==PathState::Missing?"missing":"unavailable",{}};
    const auto versionDir="launcher/versions/"+horizonVersion+"/";
    const auto launcher=QStringLiteral("tools/0.2.108/horizon-launcher.exe");
    const auto client=versionDir+"horizon-client.exe", prepare=versionDir+"horizon-prepare.exe";
    bool partial=false;
    for (const auto &path : {launcher,client,prepare,versionDir+".installed"}) {
        const auto actual=regularPath(root,path);
        if (actual==PathState::Unusable) return {"unavailable",{}};
        partial |= actual==PathState::Missing;
    }
    if (partial) return {"incomplete",{}};
    const QDir folder(root);
    for (const auto &[name,hash] : {std::pair{launcher,hashes.launcher},std::pair{client,hashes.client},std::pair{prepare,hashes.prepare}})
        if (!hashMatches(folder.filePath(name),hash)) return {"damaged",{}};
    const auto resolved=QFileInfo(folder.filePath(client)).canonicalFilePath();
    if (resolved.isEmpty()) return {"unavailable",{}};
    return {running && running(resolved) ? "running" : "installed",horizonVersion};
}
bool WindowsEditions::horizonToolDirectorySafe(const QString &toolDirectory) {
    const auto executable=QStringLiteral("horizon-launcher.exe");
    const auto vendorLock=QStringLiteral("horizon-launcher.exe.lock");
    if(regularPath(toolDirectory,executable)!=PathState::Present) return false;
    const QDir directory(toolDirectory);
    const auto entries=directory.entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System,QDir::Name);
    if(entries==QStringList{executable}) return true;
    return entries==QStringList{executable,vendorLock} &&
           regularPath(toolDirectory,vendorLock)==PathState::Present &&
           QFileInfo(directory.filePath(vendorLock)).size()==0;
}
WindowsEditions::HorizonChallenge WindowsEditions::parseHorizonChallenge(const QString &line) {
    static const QRegularExpression challenge(R"(\ATo sign in, open (https://[^ ]+) in a browser and enter the code ([A-Z0-9-]{5,20})\z)");
    const auto parsed=challenge.match(line);
    if(!parsed.hasMatch()) return {};
    const auto url=QUrl(parsed.captured(1),QUrl::StrictMode);
    auto path=url.path(QUrl::FullyEncoded);
    if(path.endsWith('/')) path.chop(1);
    if(!url.isValid() || url.scheme()!="https" || url.port(443)!=443 || !url.userInfo().isEmpty() ||
       url.hasQuery() || url.hasFragment() || (url.host()!="microsoft.com" && url.host()!="www.microsoft.com") ||
       (path!="/devicelogin" && path!="/link")) return {};
    return {url,parsed.captured(2)};
}
bool WindowsEditions::horizonOwnsJava(const QByteArray &accountJson) {
    if(accountJson.isEmpty() || accountJson.size()>64*1024) return false;
    const auto doc=QJsonDocument::fromJson(accountJson);
    const auto owns=doc.object().value("owner");
    return doc.isObject() && owns.isBool() && owns.toBool();
}
WindowsEditions::Result WindowsEditions::runHorizonFlow(bool signIn,const HorizonCommand &command,
        const std::function<bool()> &running,const std::atomic_bool &cancel) {
    const auto state=[&](const QString &value,const QString &detail={}) {
        return Result{cancel?"installed":value,horizonVersion,{},
            cancel?QStringLiteral("Действие Horizon отменено."):detail};
    };
    if(cancel || !command || !running) return state("installed");
    if(running()) return state("running");
    QByteArray response;
    const auto owners=[&]() {
        response.clear();
        return !cancel && command({"--json","account","list"},15000,response);
    };
    if(signIn) {
        if(cancel || !command({"account","sign-in"},15*60*1000,response) || !owners() || !horizonOwnsJava(response))
            return state("horizonSignInRequired",QStringLiteral("Horizon не подтвердил вход или лицензию Minecraft: Java Edition."));
        return state("installed",QStringLiteral("Horizon подтвердил лицензию Java Edition. Можно запускать игру."));
    }
    if(!owners() || !horizonOwnsJava(response))
        return state("horizonSignInRequired",QStringLiteral("Войди через Microsoft в Horizon и подтверди лицензию Java Edition."));
    response.clear();
    if(cancel || !command({"prepare","--download","--version",horizonVersion},25*60*1000,response))
        return state("installed",QStringLiteral("Horizon не подготовил ресурсы. Проверь связь и повтори запуск."));
    // Account selection can change while the official tool prepares Minecraft data.
    if(!owners() || !horizonOwnsJava(response))
        return state("horizonSignInRequired",QStringLiteral("Перед запуском не удалось подтвердить лицензию Java Edition."));
    QStringList args={"play","--version",horizonVersion};
    const auto accounts=QJsonDocument::fromJson(response).object().value("accounts").toArray();
    QString selected;
    for(const auto &row:accounts) {
        const auto info=row.toObject();
        if(info.value("selected")!=QJsonValue(true)) continue;
        const auto id=QUuid(info.value("uuid").toString());
        if(!selected.isEmpty() || id.isNull()) return state("horizonSignInRequired",QStringLiteral("Horizon не подтвердил выбранный аккаунт."));
        selected=id.toString(QUuid::Id128);
    }
    if(!selected.isEmpty()) args.append({"--account",selected});
    else if(accounts.size()>1) return state("horizonSignInRequired",QStringLiteral("Выбери лицензированный аккаунт в Horizon."));
    if(running()) return state("running");
    response.clear();
    if(cancel || !command(args,25000,response) || !running())
        return state("installed",QStringLiteral("Windows не подтвердила запуск Horizon."));
    return state("running",QStringLiteral("Процесс Horizon подтверждён."));
}
WindowsEditions::Result WindowsEditions::installHorizon(const QString &root,ContentTransfer &meter,const HorizonFetch &fixtureFetch) {
#ifndef Q_OS_WIN
    Q_UNUSED(root); Q_UNUSED(meter); Q_UNUSED(fixtureFetch);
    return {"unsupported",{}};
#else
    SYSTEM_INFO sys{};
    GetNativeSystemInfo(&sys);
    if(sys.wProcessorArchitecture!=PROCESSOR_ARCHITECTURE_AMD64) return {"unsupported",{}};
    const auto finish=[&](const QString &state,const QString &detail) { return Result{state,{},{},detail}; };
    const auto error=[&](const QString &detail) {
        return finish(meter.cancelled()?"cancelled":"installFailed",
                      meter.cancelled()?QStringLiteral("Установка Horizon отменена."):detail);
    };
    if(meter.cancelled()) return error({});
    if(!ensureHorizonDirectory(root)) return error(QStringLiteral("Папка Horizon недоступна."));
    const QDir home(root);
    const auto lockPath=home.filePath(".wither-install.lock");
    if(regularPath(root,".wither-install.lock")==PathState::Unusable)
        return error(QStringLiteral("Папка Horizon недоступна."));
    QLockFile lock(lockPath);
    lock.setStaleLockTime(0);
    if(!lock.tryLock(0)) return error(QStringLiteral("Другая установка Horizon уже выполняется."));
    const QVector<HorizonPart> parts={
        {"tools/0.2.108",{},"tool",QUrl("https://github.com/horizon-rust/horizon/releases/download/launcher%400.2.108/horizon-launcher-windows-x64.zip"),
         27119729,"945118c82e025526c62a82b10933dd85795e497e61c32eef53cabc87b66f4a16",false},
        {"launcher/versions/"+horizonVersion,"horizon-windows-x64/","game",
         QUrl("https://github.com/horizon-rust/horizon/releases/download/v0.2.97/horizon-windows-x64.zip"),
         31775574,"29d3cef224aecdafea314cf6a3acb5caf8228edef9a3c5d73a0b4fe3b2696fca",true}
    };
    const auto existing=probe(2,root);
    if(existing.state=="running" || existing.state=="installed") return existing;
    for(const auto &part:parts) {
        const auto state=regularPath(root,part.target,true);
        if(state==PathState::Unusable || (state==PathState::Present && !horizonPartMatches(home.filePath(part.target),part.game)))
            return error(QStringLiteral("Существующие файлы Horizon не прошли проверку. Wither их не заменял."));
    }
    QTemporaryDir stage(home.filePath(".wither-horizon-stage-XXXXXX"));
    if(!stage.isValid()) return error(QStringLiteral("Не удалось создать временную папку Horizon."));
    QVector<QPair<QString,QString>> pending;
    const auto fetch=fixtureFetch?fixtureFetch:HorizonFetch(fetchPinnedHorizon);
    qint64 total=0, completed=0;
    for(const auto &part:parts)
        if(regularPath(root,part.target,true)==PathState::Missing) total+=part.size;
    meter.expected=total;
    for(const auto &part:parts) {
        if(meter.cancelled()) return error({});
        const auto target=home.filePath(part.target);
        if(regularPath(root,part.target,true)==PathState::Present) continue;
        const auto archivePath=stage.filePath(part.stageName+".zip");
        QFile archive(archivePath);
        meter.copied=completed; meter.downloading=true;
        const auto fetched=archive.open(QIODevice::WriteOnly|QIODevice::NewOnly) &&
            fetch(part.url,archive,part.size,meter) && archive.flush() && archive.size()==part.size;
        archive.close();
        meter.downloading=false;
        meter.verifying=true;
        if(!fetched) return error(QStringLiteral("Не удалось полностью скачать архив Horizon с GitHub. Повтори установку позже."));
        if(!hashMatches(archivePath,part.archiveHash))
            return error(QStringLiteral("Контрольная сумма архива Horizon не совпала. Установка остановлена."));
        const auto staged=stage.filePath(part.stageName);
        if(!QDir().mkdir(staged) || !archive.open(QIODevice::ReadOnly) || !unpackPinnedHorizon(archive,part,staged,meter))
            return error(QStringLiteral("Не удалось проверить и распаковать архив Horizon."));
        completed+=part.size; meter.copied=completed; meter.verifying=false;
        pending.append({staged,target});
    }
    for(const auto &[from,to]:pending)
        if(!ensureHorizonDirectory(QFileInfo(to).absolutePath()) || QFileInfo::exists(to))
            return error(QStringLiteral("Папка установки Horizon изменилась."));
    if(!meter.beginCommit()) return error({});
    QVector<QPair<QString,QString>> moved;
    for(const auto &[from,to]:pending) {
        if(!QDir().rename(from,to)) {
            for(auto i=moved.crbegin();i!=moved.crend();++i) QDir().rename(i->second,i->first);
            return error(QStringLiteral("Не удалось сохранить установку Horizon."));
        }
        moved.append({from,to});
    }
    const auto current=probe(2,root);
    return (current.state=="installed" || current.state=="running") ? current :
        error(QStringLiteral("Не удалось подтвердить итоговую установку Horizon."));
#endif
}
WindowsEditions::Result WindowsEditions::probe(int edition, const QString &root) {
#ifdef Q_OS_WIN
    if (edition==1) return bedrock();
    SYSTEM_INFO sys{};
    GetNativeSystemInfo(&sys);
    if (edition==2) {
        Lifetime lifetime;
        auto result=inspectHorizon(root,sys.wProcessorArchitecture==PROCESSOR_ARCHITECTURE_AMD64,wpfHashes,
                                   [&](const QString &path){return bool(lifetime=horizonLifetime(path));});
        result.lifetime=std::move(lifetime);
        return result;
    }
#else
    Q_UNUSED(root);
    if (edition==1 || edition==2) return {"unsupported",{}};
#endif
    return {};
}
WindowsEditionStatus::WindowsEditionStatus(Probe probe,Launch launch):probe_(std::move(probe)),launch_(std::move(launch)) {
    horizonTick_.setInterval(250);
    connect(&horizonTick_,&QTimer::timeout,this,[this]{if(edition_==2) emit changed();});
    horizonRunTick_.setInterval(500);
    connect(&horizonRunTick_,&QTimer::timeout,this,[this]{
        if(horizonRun_.lifetime && horizonRun_.lifetime()) return;
        horizonRun_={};
        horizonRunTick_.stop();
        if(edition_==2 && result_.state=="running") refresh(2);
    });
    bedrockTick_.setInterval(500);
    connect(&bedrockTick_,&QTimer::timeout,this,[this]{
        if(bedrockRun_.lifetime && bedrockRun_.lifetime()) return;
        bedrockRun_={};
        bedrockTick_.stop();
        if(edition_==1 && result_.state=="running") {
            result_={"installed",result_.version,result_.application,QStringLiteral("Minecraft: Bedrock Edition закрыта.")};
            emit changed();
        }
    });
}
void WindowsEditionStatus::acceptBedrock(WindowsEditions::Result result) {
    if(result.state=="running" && result.lifetime) {
        if(result.lifetime()) {
            bedrockRun_=result;
            bedrockTick_.start();
        } else result={"installed",result.version,result.application,QStringLiteral("Minecraft: Bedrock Edition закрыта.")};
    } else if(bedrockRun_.lifetime && bedrockRun_.lifetime()) {
        result=bedrockRun_;
    }
    if(edition_==1) {result_=std::move(result);emit changed();}
}
bool WindowsEditionStatus::isHorizonBusy() const {
    return horizonJob_ || horizonTransfer_ || (horizonRun_.lifetime && horizonRun_.lifetime());
}
void WindowsEditionStatus::acceptHorizon(WindowsEditions::Result result) {
    if(result.state=="running" && result.lifetime) {
        if(result.lifetime()) {
            horizonRun_=result;
            horizonRunTick_.start();
        } else result={"installed",result.version};
    } else if(horizonRun_.lifetime && horizonRun_.lifetime()) {
        result=horizonRun_;
    }
    if(edition_==2) { result_=std::move(result); emit changed(); }
}
void WindowsEditionStatus::refresh(int edition) {
    if (edition==edition_ && (result_.state=="checking" || result_.state=="launching")) return;
    if(edition!=1 && launchCancel_) *launchCancel_=true;
    edition_=edition;
    if(edition==2 && horizonTransfer_) {result_={"installing",{}};emit changed();return;}
    if(edition==2 && horizonJob_) {result_={horizonJob_->signIn?"horizonSigningIn":"horizonLaunching",horizonVersion};emit changed();return;}
    if(edition==2 && horizonRun_.lifetime && horizonRun_.lifetime()) {result_=horizonRun_;emit changed();return;}
    if(edition==1 && launchCancel_) {result_={"launching",result_.version};emit changed();return;}
    if ((edition!=1 && edition!=2) || !probe_) { result_={}; emit changed(); return; }
    result_={"checking",{}}; emit changed();
    if (inFlight_[edition]) return;
    inFlight_[edition]=true;
    auto *watcher=new QFutureWatcher<WindowsEditions::Result>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,edition]{
        inFlight_[edition]=false;
        if (edition==1) acceptBedrock(watcher->result());
        else acceptHorizon(watcher->result());
        watcher->deleteLater();
    });
    const auto probe=probe_;
    watcher->setFuture(QtConcurrent::run([probe,edition]{return probe(edition);}));
}

WindowsEditionStatus::~WindowsEditionStatus() { if(launchCancel_) *launchCancel_=true; cancelHorizon(); }
bool WindowsEditionStatus::playBedrock() {
    if(edition_!=1 || result_.state!="installed" || launchCancel_ || inFlight_[1] || !launch_) return false;
    const auto cancel=launchCancel_=std::make_shared<std::atomic_bool>(false);
    result_.state="launching"; result_.detail.clear();
    auto *watcher=new QFutureWatcher<WindowsEditions::Result>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher]{
        const bool cancelled=*launchCancel_;
        launchCancel_.reset();
        const auto run=watcher->result();
        emit bedrockLaunchObserved(cancelled ? WindowsEditions::Result{} : run);
        acceptBedrock(run);
        watcher->deleteLater();
    });
    emit bedrockLaunchRequested();
    const auto launch=launch_;
    watcher->setFuture(QtConcurrent::run([cancel,launch]{return launch(*cancel);}));
    emit changed();
    return true;
}

void WindowsEditionStatus::configureHorizon(const QString &scopedRoot) {
    horizonRoot_=scopedRoot;
    emit changed();
}
int WindowsEditionStatus::horizonProgress() const {
    if(!horizonTransfer_ || !horizonTransfer_->downloading) return -1;
    const auto expected=horizonTransfer_->expected.load();
    return expected>0 ? int(qMin<qint64>(horizonTransfer_->copied.load(),expected)*100/expected) : -1;
}
QVariantMap WindowsEditionStatus::installationOperation() const {
    if(!horizonTransfer_) return {};
    const auto &meter=*horizonTransfer_;
    const auto phase=meter.cancelled()?tr("Отмена…"):
        meter.phase.load()==ContentTransfer::Committing?tr("Завершение установки…"):
        meter.verifying.load()?tr("Проверка и распаковка…"):
        meter.downloading.load()?tr("Скачивание файлов…"):tr("Подготовка Horizon…");
    return InstallMeter::row("edition:horizon",QStringLiteral("Horizon"),phase,InstallMeter::fraction(meter));
}
void WindowsEditionStatus::cancelHorizon() { if(horizonTransfer_) horizonTransfer_->cancel(); if(horizonJob_) {horizonJob_->cancel=true;emit changed();} }
bool WindowsEditionStatus::installHorizon() {
    if(edition_!=2 || !horizonInstallAvailable() || horizonTransfer_ || inFlight_[2] ||
       (result_.state!="missing" && result_.state!="incomplete" && result_.state!="installFailed" && result_.state!="cancelled")) return false;
    const auto root=horizonRoot_;
    const auto meter=horizonTransfer_=std::make_shared<ContentTransfer>();
    result_={"installing",{}};
    auto *watcher=new QFutureWatcher<WindowsEditions::Result>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher]{
        horizonTick_.stop();
        horizonTransfer_.reset();
        acceptHorizon(watcher->result());
        watcher->deleteLater();
    });
    horizonTick_.start();
    watcher->setFuture(QtConcurrent::run([root,meter]{return WindowsEditions::installHorizon(root,*meter);}));
    emit changed();
    return true;
}

namespace {
WindowsEditions::Result nativeHorizonFlow(const QString &root,HorizonJob &job) {
#ifdef Q_OS_WIN
    using namespace WindowsEditions;
    const auto fresh=probe(2,root);
    if(fresh.state!="installed" && fresh.state!="running") return fresh;
    const QDir base(root);
    const auto engine=base.filePath("launcher");
    const auto worlds=base.filePath("worlds");
    const auto launcher=base.filePath("tools/0.2.108/horizon-launcher.exe");
    const auto client=base.filePath("launcher/versions/"+horizonVersion+"/horizon-client.exe");
    const auto lockPath=base.filePath(".wither-install.lock");
    if(regularPath(root,".wither-install.lock")==PathState::Unusable)
        return {"installed",horizonVersion,{},QStringLiteral("Путь Horizon не прошёл проверку.")};
    QLockFile lock(lockPath);
    lock.setStaleLockTime(0);
    if(!lock.tryLock(0) || !ensureHorizonDirectory(engine) || !ensureHorizonDirectory(worlds))
        return {"installed",horizonVersion,{},QStringLiteral("Папка Horizon занята или недоступна.")};
    const auto canonical=QFileInfo(client).canonicalFilePath();
    if(canonical.isEmpty()) return {"damaged",{}};
    wchar_t systemDir[MAX_PATH]{};
    const auto len=GetSystemDirectoryW(systemDir,MAX_PATH);
    if(!len || len>=MAX_PATH) return {"unavailable",{}};
    const auto windowsSystem=QString::fromWCharArray(systemDir,int(len));
    const auto original=QProcessEnvironment::systemEnvironment();
    QProcessEnvironment env;
    for(const auto &key: {"SystemRoot","WINDIR","USERPROFILE","LOCALAPPDATA","APPDATA","PROGRAMDATA","TEMP","TMP"})
        if(original.contains(key)) env.insert(key,original.value(key));
    env.insert("PATH",windowsSystem);
    env.insert("HORIZON_LAUNCHER_HOME",engine);
    env.insert("HORIZON_HOME",worlds);
    bool dispatched=false;
    const auto command=[&](const QStringList &args,int timeout,QByteArray &output) {
        if(job.cancel || regularPath(root,"tools/0.2.108/horizon-launcher.exe")!=PathState::Present ||
           !hashMatches(launcher,wpfHashes.launcher)) return false;
        // The signed-off archive has one file; the launcher may add its zero-length lock.
        // Neither the lock nor any other neighbouring executable/library may be substituted.
        const auto tool=QFileInfo(launcher).absolutePath();
        if(!horizonToolDirectorySafe(tool)) return false;
        if(args.value(0)=="play" && probe(2,root).state!="installed") return false;
        QProcess child;
        child.setCreateProcessArgumentsModifier([](auto *a){a->flags |= CREATE_NO_WINDOW;});
        child.setProgram(launcher);
        child.setArguments(args);
        child.setWorkingDirectory(tool);
        child.setProcessEnvironment(env);
        child.start();
        if(!child.waitForStarted(4000)) return false;
        QDeadlineTimer deadline(timeout);
        QByteArray partial;
        bool valid=true;
        const bool challenge=args==QStringList{"account","sign-in"};
        const bool wantsOutput=args==QStringList{"--json","account","list"};
        const auto consume=[&]{
            const auto out=child.readAllStandardOutput();
            if(wantsOutput) {
                if(out.size()>64*1024-output.size()) valid=false;
                else output+=out;
            }
            const auto err=child.readAllStandardError();
            if(challenge) {
                partial+=err;
                if(partial.size()>16*1024) {valid=false;partial.clear();return;}
                qsizetype pos=0;
                while((pos=partial.indexOf('\n'))>=0) {
                    const auto parsed=parseHorizonChallenge(QString::fromUtf8(partial.first(pos)).trimmed());
                    partial.remove(0,pos+1);
                    if(!parsed.code.isEmpty()) {
                        QMutexLocker lock(&job.guard);
                        if(job.challenge.code.isEmpty()) job.challenge=parsed;
                    }
                }
            }
        };
        while(child.state()!=QProcess::NotRunning && !job.cancel && valid && !deadline.hasExpired()) {
            child.waitForReadyRead(150);
            consume();
        }
        consume();
        if(child.state()!=QProcess::NotRunning) {
            child.kill(); // This is the explicitly started vendor command, never an existing game.
            child.waitForFinished(2000);
            return false;
        }
        if(job.cancel || !valid || deadline.hasExpired() || child.exitStatus()!=QProcess::NormalExit || child.exitCode()!=0) return false;
        if(args.value(0)=="play") dispatched=true;
        return true;
    };
    Lifetime lifetime;
    const auto running=[&]{
        QDeadlineTimer deadline(dispatched?12000:0);
        do {
            if(job.cancel) return false;
            if((lifetime=horizonLifetime(canonical))) return true;
            if(!deadline.hasExpired()) QThread::msleep(150);
        } while(!deadline.hasExpired());
        return false;
    };
    auto result=runHorizonFlow(job.signIn,command,running,job.cancel);
    result.lifetime=std::move(lifetime);
    return result;
#else
    Q_UNUSED(root);Q_UNUSED(job);
    return {"unsupported",{}};
#endif
}
}

QString WindowsEditionStatus::horizonDeviceCode() const {
    if(edition_!=2 || !horizonJob_ || !horizonJob_->signIn || horizonJob_->cancel) return {};
    QMutexLocker lock(&horizonJob_->guard);
    return horizonJob_->challenge.code;
}
QUrl WindowsEditionStatus::horizonDeviceUrl() const {
    if(horizonDeviceCode().isEmpty()) return {};
    QMutexLocker lock(&horizonJob_->guard);
    return horizonJob_->challenge.url;
}
bool WindowsEditionStatus::playHorizon() { return startHorizonJob(false); }
bool WindowsEditionStatus::signInHorizon() { return startHorizonJob(true); }
bool WindowsEditionStatus::startHorizonJob(bool signIn) {
    if(edition_!=2 || horizonRoot_.isEmpty() || horizonJob_ || horizonTransfer_ || inFlight_[2] ||
       (result_.state!="installed" && result_.state!="horizonSignInRequired") ||
       (!signIn && result_.state=="horizonSignInRequired")) return false;
    const auto job=horizonJob_=std::make_shared<HorizonJob>();
    job->signIn=signIn;
    result_={signIn?"horizonSigningIn":"horizonLaunching",horizonVersion};
    auto *watcher=new QFutureWatcher<WindowsEditions::Result>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher]{
        horizonJob_.reset();
        horizonTick_.stop();
        acceptHorizon(watcher->result());
        watcher->deleteLater();
    });
    horizonTick_.start();
    const auto root=horizonRoot_;
    watcher->setFuture(QtConcurrent::run([root,job]{return nativeHorizonFlow(root,*job);}));
    emit changed();
    return true;
}
