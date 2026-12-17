#include "linuxlauncherupdate.h"
#if __has_include(<linux/openat2.h>)
#include "linuxupdatecleanup.h"
#endif
#include "contenttransfer.h"
#include "packfiles.h"
#include <QCoreApplication>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QProcess>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QThread>
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <QCryptographicHash>
#include <signal.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace LinuxLauncherUpdate {
namespace {
constexpr auto requestPrefix=".wither-update-";
constexpr auto runtimeName="bin/Wither";
constexpr unsigned exchangeFlag=2; // Linux RENAME_EXCHANGE.

bool below(const QString &path,const QString &parent) {return path.startsWith(parent+'/');}

bool owner(const QString &path,bool directory,bool privateDir=false) {
    struct stat s{};
    return lstat(QFile::encodeName(path).constData(),&s)==0 &&
        (directory?S_ISDIR(s.st_mode):S_ISREG(s.st_mode)) &&
        s.st_uid==geteuid() && !(s.st_mode&(S_IWGRP|S_IWOTH)) &&
        (directory || s.st_nlink==1) && (!privateDir || !(s.st_mode&0077));
}

bool entirelyOwned(const QString &root) {
    if(!owner(root,true) || !PackFiles::plainDirectoryTree(root)) return false;
    QDirIterator entries(root,QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot,QDirIterator::Subdirectories);
    const QDir d(root);
    for(qsizetype count=0;entries.hasNext();++count) {
        const auto path=entries.next();
        const auto relative=d.relativeFilePath(path);
        const auto dir=entries.fileInfo().isDir();
        if(count>=10000 || !owner(path,dir) || !LauncherUpdateStage::linuxRuntimeEntryAllowed(relative,dir)) return false;
    }
    return true;
}

QByteArray readOwned(const QString &file,qsizetype max) {
    QFile f(file);
    if(!owner(file,false) || !f.open(QIODevice::ReadOnly) || f.size()>max) return {};
    return f.read(max+1);
}

bool writeNew(const QString &file,const QByteArray &data) {
    QFile f(file);
    return f.open(QIODevice::WriteOnly|QIODevice::NewOnly) &&
        f.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner) &&
        f.write(data)==data.size() && f.flush();
}

bool tokenDir(const QString &path,const QString &root) {
    const QFileInfo f(path);
    static const QRegularExpression token(R"(\A[.]wither-update-[A-Za-z0-9]{6}\z)");
    return f.isAbsolute() && f.canonicalFilePath()==path && owner(path,true,true) &&
        token.match(f.fileName()).hasMatch() && f.absolutePath()==QFileInfo(root).absolutePath();
}

QString realExecutable() {
    return QFileInfo("/proc/self/exe").canonicalFilePath();
}

bool transferArchive(const QString &source,const QString &dest) {
    QFile in(source),out(dest);
    if(!owner(source,false) || !in.open(QIODevice::ReadOnly) || in.size()<128 ||
       in.size()>LauncherUpdateTrust::maxPackage || !out.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
       !out.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner)) return false;
    auto left=in.size();
    while(left>0) {
        const auto part=in.read(qMin<qint64>(left,128*1024));
        if(part.isEmpty() || out.write(part)!=part.size()) return false;
        left-=part.size();
    }
    return in.atEnd() && out.flush();
}

bool renameExchange(const QString &one,const QString &two) {
#ifdef SYS_renameat2
    return syscall(SYS_renameat2,AT_FDCWD,QFile::encodeName(one).constData(),AT_FDCWD,
                   QFile::encodeName(two).constData(),exchangeFlag)==0;
#else
    Q_UNUSED(one); Q_UNUSED(two);
    return false;
#endif
}

int watchProcess(qint64 pid) {
#ifdef SYS_pidfd_open
    return pid>1 ? int(syscall(SYS_pidfd_open,int(pid),0)) : -1;
#else
    Q_UNUSED(pid);
    return -1;
#endif
}

bool exited(int fd,int ms) {
    if(fd<0) return false;
    pollfd ready{fd,POLLIN,0};
    return poll(&ready,1,ms)==1 && (ready.revents&POLLIN);
}

QByteArray processStamp(qint64 pid) {
    if(pid<=1) return {};
    QFile stat(QStringLiteral("/proc/%1/stat").arg(pid));
    if(!stat.open(QIODevice::ReadOnly)) return {};
    const auto row=stat.read(4096);
    const auto close=row.lastIndexOf(')');
    if(close<0) return {};
    const auto fields=row.sliced(close+2).split(' ');
    const auto stamp=fields.value(19); // /proc/PID/stat field 22, process start time.
    bool ok=false;
    const auto ticks=stamp.toULongLong(&ok);
    return ok && ticks && QByteArray::number(ticks)==stamp?stamp:QByteArray{};
}

bool restartArgs(const QStringList &args,const QString &root) {
    if(args.isEmpty()) return true;
    if(args.size()!=2 || args.at(0)!="--portable-data") return false;
    const auto path=args.at(1);
    return QDir::isAbsolutePath(path) && QDir::cleanPath(path)==path &&
        path!=root && !below(path,root) && PackFiles::plainDirectoryTree(path);
}

bool stopOnStartupFailure(int fd,qint64 pid,const QString &application) {
    if(exited(fd,0)) return true;
#ifdef SYS_pidfd_send_signal
    if(fd<0 || QFileInfo(QStringLiteral("/proc/%1/exe").arg(pid)).canonicalFilePath()!=application) return exited(fd,0);
    return syscall(SYS_pidfd_send_signal,fd,SIGTERM,nullptr,0)==0 && exited(fd,5000);
#else
    Q_UNUSED(pid); Q_UNUSED(application);
    return false;
#endif
}

bool probeVersion(const QString &file,const QString &version) {
    QProcess p;
    auto environment=QProcessEnvironment::systemEnvironment();
    for(const auto &key:environment.keys())
        if(key.startsWith("LD_") || key.startsWith("QT_") || key.startsWith("QML"))
            environment.remove(key);
    p.setProcessEnvironment(environment);
    p.start(file,{"--version"});
    if(!p.waitForFinished(7000)) {
        if(p.state()!=QProcess::NotRunning) {p.kill();p.waitForFinished(2000);}
        return false;
    }
    return p.exitStatus()==QProcess::NormalExit && p.exitCode()==0 &&
        p.readAllStandardOutput()==("Wither "+version+'\n').toUtf8();
}
}

QString ownedRuntime(const QString &executable,const QString &version,const QString &dataRoot) {
#if defined(SYS_renameat2) && defined(SYS_pidfd_open)
    if(!geteuid() || executable.isEmpty() || QFileInfo(executable).canonicalFilePath()!=executable ||
       !executable.endsWith("/bin/Wither") || !owner(executable,false)) return {};
    const auto root=executable.chopped(sizeof("/bin/Wither")-1);
    const auto parent=QFileInfo(root).absolutePath();
    const auto home=QFileInfo(QDir::homePath()).canonicalFilePath();
    // Never self-update a system package, another user's tree, or a root containing player data.
    if(home.isEmpty() || !below(root,home) || dataRoot==root || below(dataRoot,root) ||
       !owner(parent,true) || !QFileInfo(parent).isWritable() ||
       !LauncherUpdateStage::linuxRuntimeVersion(root,version) || !entirelyOwned(root)) return {};
    // Detect kernels/filters without usable pidfds before exposing a native update.
    const auto test=watchProcess(getpid());
    if(test<0) return {};
    close(test);
    return root;
#else
    Q_UNUSED(executable); Q_UNUSED(version); Q_UNUSED(dataRoot);
    return {};
#endif
}

namespace {
constexpr auto legacySelection="release.json";
constexpr auto githubSelection="github-selection.json";

QByteArray selectionIdentity(const LauncherUpdateTrust::Release &candidate) {
    if(candidate.version.isEmpty() || candidate.version.size()>32 || candidate.bytes<128 ||
       candidate.bytes>LauncherUpdateTrust::maxPackage || candidate.sha256.size()!=32) return {};
    return QJsonDocument(QJsonObject{
        {"version",candidate.version},{"bytes",candidate.bytes},{"sha256",QString::fromLatin1(candidate.sha256.toHex())}
    }).toJson(QJsonDocument::Compact);
}

QString handoffUsing(const QString &application,const QString &root,const QStringList &restart,
             const LauncherUpdateCheck::OnlineHandoff &offer,const char *selectionName,
             const QByteArray &selection,const char *workerFlag) {
    if(application!=QDir(root).filePath(runtimeName) || realExecutable()!=application ||
       offer.result!=LauncherUpdateCheck::HandoffResult::Ready || !offer.lease || !offer.download ||
       !offer.archive.isLocalFile() || !restartArgs(restart,root) ||
       selection.isEmpty() || selection.size()>LauncherUpdateTrust::maxManifest) return {};
    QTemporaryDir tx(QDir(QFileInfo(root).absolutePath()).filePath(".wither-update-XXXXXX"));
    if(!tx.isValid() || !tokenDir(tx.path(),root)) return {};
    QJsonArray options;
    for(const auto &arg:restart) options.append(arg);
    const auto parentStamp=processStamp(getpid());
    if(parentStamp.isEmpty()) return {};
    const auto request=QJsonDocument(QJsonObject{
        {"parent",QString::number(getpid())},{"parentStamp",QString::fromLatin1(parentStamp)},{"restart",options}
    }).toJson(QJsonDocument::Compact);
    if(!writeNew(tx.filePath("request.json"),request) ||
       !writeNew(tx.filePath(selectionName),selection) ||
       !transferArchive(offer.archive.toLocalFile(),tx.filePath("update.zip"))) return {};
    if(!QProcess::startDetached(application,{QString::fromLatin1(workerFlag),tx.path()},QFileInfo(root).absolutePath())) return {};
    tx.setAutoRemove(false);
    return tx.path();
}

}

QString handoff(const QString &application,const QString &root,const QStringList &restart,
             const LauncherUpdateCheck::OnlineHandoff &offer) {
    return handoffUsing(application,root,restart,offer,legacySelection,offer.signedManifest,"--linux-update-worker");
}

QString handoffGitHub(const QString &application,const QString &root,const QStringList &restart,
                   const LauncherUpdateCheck::OnlineHandoff &offer,const LauncherUpdateTrust::Release &expected) {
    return handoffUsing(application,root,restart,offer,githubSelection,selectionIdentity(expected),"--linux-github-update-worker");
}

bool armed(const QString &request,const QString &runtime) {
    if(!tokenDir(request,runtime) || !owner(QDir(request).filePath("worker.lock"),false)) return false;
    const auto fields=readOwned(QDir(request).filePath("armed"),128).trimmed().split(' ');
    if(fields.size()!=2 || fields.at(1).isEmpty()) return false;
    const auto pid=fields.at(0).toLongLong();
    const auto fd=watchProcess(pid);
    if(fd<0) return false;
    const auto release=qScopeGuard([&]{close(fd);});
    return processStamp(pid)==fields.at(1) &&
        QFileInfo(QStringLiteral("/proc/%1/exe").arg(pid)).canonicalFilePath()==QDir(runtime).filePath(runtimeName) &&
        !exited(fd,0);
}
bool confirmClosed(const QString &request,const QString &runtime) {
    return armed(request,runtime) && writeNew(QDir(request).filePath("closed"),"closed\n");
}

namespace {
using ResolveRelease = std::function<LauncherUpdateTrust::Result(const QDir &)>;
int workerUsing(const QString &request,const QString &currentVersion,const QString &platform,const ResolveRelease &resolveRelease) {
    const auto app=realExecutable();
    const auto root=ownedRuntime(app,currentVersion,{});
    if(root.isEmpty() || !tokenDir(request,root)) return 30;
    const QDir tx(request);
    const auto digest=QCryptographicHash::hash(root.toUtf8(),QCryptographicHash::Sha256).toHex().left(24);
    const auto globalLock=QDir(QFileInfo(root).absolutePath()).filePath(".wither-install-lock-"+QString::fromLatin1(digest));
    const auto lockFd=open(QFile::encodeName(globalLock).constData(),O_CREAT|O_NOFOLLOW|O_CLOEXEC|O_RDWR,0600);
    if(lockFd<0) return 30;
    const auto releaseLock=qScopeGuard([&]{close(lockFd);});
    struct stat record{};
    if(fstat(lockFd,&record)!=0 || !S_ISREG(record.st_mode) || record.st_uid!=geteuid() ||
       record.st_nlink!=1 || (record.st_mode&0077) || flock(lockFd,LOCK_EX|LOCK_NB)!=0) return 30;
    const auto archive=tx.filePath("update.zip");
    if(!owner(archive,false)) return 30;
    QLockFile lock(tx.filePath("worker.lock")); lock.setStaleLockTime(0);
    if(!lock.tryLock(0)) return 30;
    const auto removeArchive=qScopeGuard([&]{if(owner(archive,false)) QFile::remove(archive);});
    const auto values=QJsonDocument::fromJson(readOwned(tx.filePath("request.json"),8192)).object();
    const auto pid=values["parent"].toString().toLongLong();
    const auto old=watchProcess(pid);
    if(old<0) return 31; // No numeric-PID polling or unchecked process substitution.
    const auto closeOld=qScopeGuard([&]{close(old);});
    QFile id(QStringLiteral("/proc/%1/exe").arg(pid));
    if(QFileInfo(id).canonicalFilePath()!=app || processStamp(pid)!=values["parentStamp"].toString().toLatin1()) return 31;
    QStringList restart;
    if(values.size()!=3 || !values["restart"].isArray()) return 31;
    for(const auto &v:values["restart"].toArray()) {
        if(!v.isString()) return 31;
        restart.append(v.toString());
    }
    if(!restartArgs(restart,root)) return 31;
    const auto release=resolveRelease(tx);
    if(release.status!=LauncherUpdateTrust::Status::Available) return 32;
    ContentTransfer transfer;
    const auto stage=LauncherUpdateStage::prepare(QUrl::fromLocalFile(archive),release.release,platform,transfer,tx.path());
    if(!stage || !LauncherUpdateStage::intact(*stage)) return 32;
    const auto next=LauncherUpdateStage::runtimePath(*stage);
    if(!probeVersion(QDir(next).filePath(runtimeName),release.release.version)) return 33;
    const auto stamp=processStamp(getpid());
    if(stamp.isEmpty() || !writeNew(tx.filePath("armed"),QByteArray::number(getpid())+' '+stamp+'\n')) return 33;
    if(!exited(old,45000) || readOwned(tx.filePath("closed"),16)!="closed\n") return 34;
    if(ownedRuntime(app,currentVersion,{})!=root) return 34;
    if(!LauncherUpdateStage::intact(*stage)) {
        QProcess::startDetached(app,restart,QFileInfo(root).absolutePath());
        return 34;
    }
    struct stat retired{};
    const bool mayPrune=lstat(QFile::encodeName(root).constData(),&retired)==0 && S_ISDIR(retired.st_mode);
    // Keep an old tree as a rollback snapshot until first frame is verified.
    LauncherUpdateStage::retainLinuxRollback(*stage);
    if(!renameExchange(root,next)) {
        QProcess::startDetached(app,restart,QFileInfo(root).absolutePath());
        return 34;
    }
    auto launch=restart;
    launch.append({"--linux-update-boot-ticket",tx.path()});
    const auto restartOld=[&] {
        if(!renameExchange(root,next)) return false;
        return QProcess::startDetached(app,restart,QFileInfo(root).absolutePath());
    };
    qint64 newPid=0;
    if(!QProcess::startDetached(app,launch,QFileInfo(root).absolutePath(),&newPid))
        return restartOld()?35:36;
    const auto live=watchProcess(newPid);
    const auto watchError=errno;
    const auto closeNew=qScopeGuard([&]{if(live>=0)close(live);});
    const auto ready=[&]{return readOwned(tx.filePath("ready"),128)==release.release.version.toUtf8()+'\n';};
    QElapsedTimer clock; clock.start();
    while(!ready() && clock.elapsed()<25000) {
        if(live<0 || exited(live,125)) break;
    }
    // A very fast child may write its receipt and then exit during poll().
    if(ready()) {
#if __has_include(<linux/openat2.h>)
        // A legacy version-only marker may commit for compatibility, but never prunes.
        if(mayPrune && readOwned(tx.filePath("ready-owner"),128)==QByteArray::number(newPid)+'\n')
            LinuxUpdateCleanup::prune(next,retired.st_dev,retired.st_ino);
#endif
        return 0;
    }
    if((live<0 && watchError==ESRCH) || (live>=0 && stopOnStartupFailure(live,newPid,app)))
        return restartOld()?35:36;
    // If a detached PID could not be pinned, don't exchange the runtime under a possibly live application.
    return 36;
}

}

int worker(const QString &request,const LauncherUpdateTrust::Policy &policy) {
    if(!LauncherUpdateTrust::configured(policy)) return 30;
    return workerUsing(request,policy.currentVersion,policy.platform,[&](const QDir &tx){
        return LauncherUpdateTrust::check(readOwned(tx.filePath(legacySelection),LauncherUpdateTrust::maxManifest),policy);
    });
}

int workerGitHub(const QString &request,const QString &currentVersion,const OfficialGitHubLatest &fetchOfficialLatest) {
    if(!fetchOfficialLatest) return 30;
    return workerUsing(request,currentVersion,QStringLiteral("linux-x64"),[&](const QDir &tx){
        const auto requested=readOwned(tx.filePath(githubSelection),256);
        if(requested.isEmpty()) return LauncherUpdateTrust::Result{};
        // A local handoff narrows which update the user approved; it cannot provide trust.
        // Never open a metadata URL supplied by the handoff or fall back to its digest.
        const auto fresh=fetchOfficialLatest();
        if(fresh.status!=LauncherUpdateTrust::Status::Available || selectionIdentity(fresh.release)!=requested)
            return LauncherUpdateTrust::Result{};
        return fresh;
    });
}

bool bootReady(const QString &request,const QString &runtime,const QString &version) {
    // This writes only the nonce directory created by the verified update,
    // never accepts an arbitrary filename or modifies the player profile.
    if(runtime.isEmpty() || !tokenDir(request,runtime) || !owner(QDir(request).filePath("request.json"),false) ||
       !owner(QDir(request).filePath("worker.lock"),false) ||
       !LauncherUpdateStage::linuxRuntimeVersion(runtime,version)) return false;
    const QDir tx(request);
    if(!writeNew(tx.filePath("ready-owner"),QByteArray::number(getpid())+'\n')) return false;
    return writeNew(tx.filePath("ready"),version.toUtf8()+'\n');
}
}
