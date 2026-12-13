#include "launcherrollbacklab.h"
#include "packfiles.h"
#include <QDirIterator>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QMap>
#include <QScopeGuard>
#include <optional>
#include <memory>
#include <io.h>

namespace LauncherRollbackLab {
namespace {
constexpr qint64 maxTreeBytes=512LL*1024*1024;
constexpr int maxNodes=4096;
constexpr qint64 maxRecordBytes=4096;
constexpr auto intentName="intent.json";
constexpr auto decisionName="decision.json";
constexpr auto awaitingName="awaiting.json";

bool uuid(const QString &id) {return PackFiles::isCanonicalId(id);}
bool versionOk(const QString &v) {
    static const QRegularExpression r(QStringLiteral(R"(\A(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})\z)"));
    return r.match(v).hasMatch();
}
bool hashText(const QString &s) {
    static const QRegularExpression r(QStringLiteral(R"(\A[0-9a-f]{64}\z)"));
    return r.match(s).hasMatch();
}
bool planOk(const Plan &p) {
    return versionOk(p.version) && uuid(p.nonce) && p.oldDigest.size()==32 &&
           p.newDigest.size()==32 && p.oldDigest!=p.newDigest;
}
bool absent(const QString &path) {
    const QFileInfo f(path);
    return !f.exists() && !PackFiles::redirected(f);
}
QString nativePath(const QString &p) {return QDir::toNativeSeparators(p);}

QByteArray readBounded(const QString &path,qint64 limit) {
    const QFileInfo info(path);
    QFile file(path);
    if(!info.isFile() || PackFiles::redirected(info) || !file.open(QIODevice::ReadOnly) || file.size()>limit)
        return {};
    return file.read(limit+1);
}
bool validRoot(const QString &arg,const QString &owner) {
    if(!uuid(owner) || !QDir::isAbsolutePath(arg)) return false;
    const auto root=QDir::cleanPath(arg);
    const QFileInfo info(root);
    static const QRegularExpression name(QStringLiteral(R"(\AWitherCC-rollback-lab-[A-Za-z0-9]{6}\z)"));
    if(!name.match(info.fileName()).hasMatch() || !PackFiles::plainDirectoryTree(root) ||
       QDir(info.absolutePath()).canonicalPath().compare(QDir(QDir::tempPath()).canonicalPath(),Qt::CaseInsensitive)!=0)
        return false;
    return readBounded(QDir(root).filePath("lab-owner"),64)==owner.toLatin1();
}

struct JournalLane {QString path;std::shared_ptr<void> parentPin,pin;};
std::shared_ptr<void> pinLane(const QString &path) {
    const auto handle=CreateFileW(nativePath(path).toStdWString().c_str(),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(handle==INVALID_HANDLE_VALUE) return {};
    std::shared_ptr<void> pin{handle,[](void *value){CloseHandle(value);}};
    BY_HANDLE_FILE_INFORMATION stat{};
    if(!GetFileInformationByHandle(handle,&stat) || !(stat.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) ||
       (stat.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)) return {};
    return pin;
}
JournalLane generationLane(const QDir &root,quint32 generation) {
    if(generation==1) return {root.path(),{}, {}}; // Existing journal layout stays readable.
    if(generation<2 || generation>1000000) return {};
    const auto parent=root.filePath(QStringLiteral("generations"));
    auto parentPin=pinLane(parent);
    if(!parentPin) return {};
    const auto path=QDir(parent).filePath(QString::number(generation));
    auto pin=pinLane(path);
    if(!pin || !PackFiles::plainDirectoryTree(path)) return {};
    return {path,std::move(parentPin),std::move(pin)};
}
bool moveNew(const QDir &from,const char *sourceName,const QDir &to,const char *destName,const QByteArray &expected) {
    // All lanes are fixed beneath one pinned install root, with no supplied paths.
    const auto source=from.filePath(QLatin1String(sourceName)),dest=to.filePath(QLatin1String(destName));
    if(!PackFiles::plainDirectoryTree(from.path()) || !PackFiles::plainDirectoryTree(to.path()) ||
       PackFiles::redirected(QFileInfo(source)) || !absent(dest) || treeDigest(source)!=expected) return false;
    return MoveFileExW(nativePath(source).toStdWString().c_str(),nativePath(dest).toStdWString().c_str(),MOVEFILE_WRITE_THROUGH);
}

QByteArray digest(const QByteArray &v) {return QCryptographicHash::hash(v,QCryptographicHash::Sha256);}
QByteArray compact(const QJsonObject &o) {return QJsonDocument(o).toJson(QJsonDocument::Compact);}

bool saveNew(const QDir &root,const char *name,QJsonObject fields) {
    const auto destination=root.filePath(QLatin1String(name));
    if(!PackFiles::plainDirectoryTree(root.path()) || !absent(destination)) return false;
    fields.insert("checksum",QString::fromLatin1(digest(compact(fields)).toHex()));
    const auto bytes=compact(fields);
    if(bytes.size()>maxRecordBytes) return false;
    const auto staging=root.filePath(".phase-"+QUuid::createUuid().toString(QUuid::WithoutBraces));
    QFile t(staging);
    if(!t.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return false;
    const auto cleanup=qScopeGuard([&]{t.close(); if(!absent(staging)) QFile::remove(staging);});
    if(t.write(bytes)!=bytes.size() || !t.flush()) return false;
    const auto handle=reinterpret_cast<HANDLE>(_get_osfhandle(t.handle()));
    if(!FlushFileBuffers(handle)) return false;
    t.close();
    return MoveFileExW(nativePath(staging).toStdWString().c_str(),nativePath(destination).toStdWString().c_str(),
                       MOVEFILE_WRITE_THROUGH);
}

QJsonObject readRecord(const QDir &root,const char *name) {
    auto o=QJsonDocument::fromJson(readBounded(root.filePath(QLatin1String(name)),maxRecordBytes)).object();
    const auto checksum=o.take("checksum").toString();
    if(!hashText(checksum) || digest(compact(o)).toHex()!=checksum.toLatin1()) return {};
    return o;
}
QJsonObject bound(const Plan &p,const QString &owner,quint32 generation) {
    QJsonObject result{{"nonce",p.nonce},{"owner",owner},{"version",p.version}};
    if(generation!=1) result.insert("generation",int(generation));
    return result;
}
bool generationMatches(const QJsonObject &o,quint32 generation) {
    return generation==1 ? !o.contains("generation") : o.value("generation")==int(generation);
}
bool matches(const QJsonObject &o,const Plan &p,const QString &owner,quint32 generation) {
    return generationMatches(o,generation) && o.value("nonce")==p.nonce && o.value("owner")==owner && o.value("version")==p.version;
}
std::optional<Plan> load(const QDir &root,const QString &owner,quint32 generation) {
    const auto obj=readRecord(root,intentName);
    const auto old=obj.value("old").toString(),next=obj.value("new").toString();
    Plan p{obj.value("version").toString(),obj.value("nonce").toString(),
           QByteArray::fromHex(old.toLatin1()),QByteArray::fromHex(next.toLatin1())};
    if(obj.size()!=(generation==1?6:7) || !generationMatches(obj,generation) || obj.value("format").toInt()!=1 || obj.value("owner")!=owner ||
       !hashText(old) || !hashText(next) || !planOk(p)) return {};
    return p;
}

struct Slots {QByteArray active,candidate,backup,rejected;}; // Empty is absent; "?" is unrecognized.
QByteArray slot(const QDir &root,const char *name) {
    const auto path=root.filePath(QLatin1String(name));
    if(absent(path)) return {};
    const auto value=treeDigest(path);
    return value.size()==32?value:QByteArray("?");
}
Slots snapshot(const QDir &root,const QDir &journal) {return {slot(root,"active"),slot(journal,"candidate"),slot(journal,"backup"),slot(journal,"rejected")};}
bool before(const Slots &s,const Plan &p) {
    return s.active==p.oldDigest && s.candidate==p.newDigest && s.backup.isEmpty() && s.rejected.isEmpty();
}
bool promoted(const Slots &s,const Plan &p) {
    return s.active==p.newDigest && s.backup==p.oldDigest && s.candidate.isEmpty() && s.rejected.isEmpty();
}
bool midway(const Slots &s,const Plan &p) {
    return s.active.isEmpty() && s.backup==p.oldDigest &&
        ((s.candidate==p.newDigest && s.rejected.isEmpty()) ||
         (s.candidate.isEmpty() && s.rejected==p.newDigest));
}
bool restored(const Slots &s,const Plan &p) {
    return before(s,p) || (s.active==p.oldDigest && s.backup.isEmpty() &&
                           s.candidate.isEmpty() && s.rejected==p.newDigest);
}
const char *failureName(Failure reason) {
    switch(reason) {
    case Failure::EarlyExit:return "early-exit";
    case Failure::TimedOut:return "timeout";
    case Failure::Cancelled:return "cancelled";
    case Failure::UntrustedReady:return "untrusted-ready";
    }
    return "interrupted";
}
bool allowedReason(const QString &r) {
    return r=="early-exit" || r=="timeout" || r=="cancelled" || r=="untrusted-ready" ||
           r=="interrupted" || r=="move-error";
}
void hit(const Hook &hook,Edge edge) {if(hook) hook(edge);}

Result rollback(const QDir &root,const QDir &journal,const Plan &p,const Hook &hook) {
    auto s=snapshot(root,journal);
    if(restored(s,p)) return Result::RolledBack;
    if(promoted(s,p)) {
        hit(hook,Edge::BeforeQuarantine);
        if(!moveNew(root,"active",journal,"rejected",p.newDigest)) return Result::Error;
        hit(hook,Edge::AfterQuarantine);
        s=snapshot(root,journal);
    }
    if(!midway(s,p)) return Result::Conflict;
    hit(hook,Edge::BeforeRestore);
    if(!moveNew(journal,"backup",root,"active",p.oldDigest)) return Result::Error;
    hit(hook,Edge::AfterRestore);
    return restored(snapshot(root,journal),p)?Result::RolledBack:Result::Conflict;
}

Result settle(const QString &arg,const QString &owner,const Readiness *ready,const char *reason,const Hook &hook,
              const RootCheck &check,const QByteArray &baseline={},const CommitCheck &commit={},quint32 generation=1) {
    if(!check(arg,owner)) return Result::Conflict;
    const QDir root(QDir::cleanPath(arg));
    const auto lockPath=root.filePath("swap.lock");
    if(PackFiles::redirected(QFileInfo(lockPath))) return Result::Conflict;
    QLockFile lock(lockPath);
    lock.setStaleLockTime(0);
    if(!lock.tryLock(0)) return Result::Busy;
    const auto lane=generationLane(root,generation);
    if(lane.path.isEmpty()) return Result::Conflict;
    const QDir journal(lane.path);
    if(!check(root.path(),owner)) return Result::Conflict;
    if(absent(journal.filePath(intentName))) return Result::NotStarted;
    const auto plan=load(journal,owner,generation);
    if(!plan) return Result::Conflict;
    const auto &p=*plan;
    if(!baseline.isEmpty() && p.oldDigest!=baseline) return Result::Conflict;
    const auto current=snapshot(root,journal);
    if(!absent(journal.filePath(decisionName))) {
        const auto d=readRecord(journal,decisionName);
        if(d.size()!=(generation==1?5:6) || !matches(d,p,owner,generation)) return Result::Conflict;
        if(d.value("kind")=="commit" && d.value("reason")=="ready")
            return promoted(current,p) && (!commit || commit(p))?Result::Committed:Result::Conflict;
        if(d.value("kind")!="rollback" || !allowedReason(d.value("reason").toString())) return Result::Conflict;
        return rollback(root,journal,p,hook);
    }
    if(!promoted(current,p) && !midway(current,p) && !restored(current,p)) return Result::Conflict;
    const auto awaited=readRecord(journal,awaitingName);
    const bool success=ready && ready->nonce==p.nonce && ready->version==p.version && promoted(current,p) &&
        awaited.size()==(generation==1?4:5) && matches(awaited,p,owner,generation) && awaited.value("event")=="awaiting" &&
        (!commit || commit(p));
    auto d=bound(p,owner,generation);
    d.insert("kind",success?"commit":"rollback");
    d.insert("reason",success?"ready":ready?"untrusted-ready":reason);
    if(!saveNew(journal,decisionName,d)) return Result::Error;
    hit(hook,success?Edge::AfterCommitDecision:Edge::AfterRollbackDecision);
    return success?(promoted(snapshot(root,journal),p)?Result::Committed:Result::Conflict):rollback(root,journal,p,hook);
}
}

bool ownsRoot(const QString &path,const QString &owner) {return validRoot(path,owner);}

QByteArray treeDigest(const QString &path) {
    if(!PackFiles::plainDirectoryTree(path)) return {};
    const QDir base(path);
    QDirIterator entries(path,QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot,QDirIterator::Subdirectories);
    QMap<QString,QByteArray> rows;
    QSet<QString> insensitive;
    qint64 remaining=maxTreeBytes;
    while(entries.hasNext()) {
        const auto absolute=entries.next();
        const auto fileInfo=entries.fileInfo();
        const auto relative=base.relativeFilePath(absolute);
        const auto portable=relative.normalized(QString::NormalizationForm_C).toCaseFolded();
        if(relative.size()>240 || !PackFiles::plain(relative) || insensitive.contains(portable) ||
           PackFiles::redirected(fileInfo) || rows.size()>=maxNodes) return {};
        insensitive.insert(portable);
        if(fileInfo.isDir()) {rows.insert(relative,"directory");continue;}
        QFile file(absolute);
        const auto size=fileInfo.size();
        if(!fileInfo.isFile() || size<0 || size>remaining || !file.open(QIODevice::ReadOnly)) return {};
        QCryptographicHash sha(QCryptographicHash::Sha256);
        qint64 left=size;
        while(left>0) {
            const auto part=file.read(qMin<qint64>(left,128*1024));
            if(part.isEmpty()) return {};
            sha.addData(part);
            left-=part.size();
        }
        if(!file.atEnd() || file.size()!=size) return {};
        remaining-=size;
        rows.insert(relative,"file:"+QByteArray::number(size)+":"+sha.result().toHex());
    }
    if(rows.isEmpty()) return {};
    QJsonObject o;
    for(auto at=rows.cbegin();at!=rows.cend();++at) o.insert(at.key(),QString::fromLatin1(at.value()));
    return digest(compact(o));
}

Result beginChecked(const QString &arg,const QString &owner,const Plan &p,const Hook &hook,const RootCheck &check,quint32 generation) {
    if(!check || !check(arg,owner) || !planOk(p)) return Result::Conflict;
    const QDir root(QDir::cleanPath(arg));
    const auto lockPath=root.filePath("swap.lock");
    if(PackFiles::redirected(QFileInfo(lockPath))) return Result::Conflict;
    QLockFile lock(lockPath);
    lock.setStaleLockTime(0);
    if(!lock.tryLock(0)) return Result::Busy;
    const auto lane=generationLane(root,generation);
    if(lane.path.isEmpty()) return Result::Conflict;
    const QDir journal(lane.path);
    if(!check(root.path(),owner) || !before(snapshot(root,journal),p)) return Result::Conflict;
    for(const auto *name:{intentName,decisionName,awaitingName,"old-moved.json","new-moved.json"})
        if(!absent(journal.filePath(QLatin1String(name)))) return Result::Conflict;
    auto i=bound(p,owner,generation);
    i.insert("format",1);i.insert("old",QString::fromLatin1(p.oldDigest.toHex()));i.insert("new",QString::fromLatin1(p.newDigest.toHex()));
    hit(hook,Edge::BeforeIntent);
    if(!saveNew(journal,intentName,i)) return Result::Error;
    hit(hook,Edge::AfterIntent);
    const auto phase=[&](const char *name,const char *event){
        auto row=bound(p,owner,generation);
        row.insert("event",QLatin1String(event));
        return saveNew(journal,name,row);
    };
    const auto failedMove=[&]{
        auto d=bound(p,owner,generation);
        d.insert("kind","rollback");d.insert("reason","move-error");
        saveNew(journal,decisionName,d); // The prior intent still covers failure to persist this reason.
        return Result::Error;
    };
    hit(hook,Edge::BeforeOldMove);
    if(!moveNew(root,"active",journal,"backup",p.oldDigest)) return failedMove();
    hit(hook,Edge::AfterOldMove);
    if(!phase("old-moved.json","old-moved")) return Result::Error;
    hit(hook,Edge::BeforeNewMove);
    if(!moveNew(journal,"candidate",root,"active",p.newDigest)) return failedMove();
    hit(hook,Edge::AfterNewMove);
    if(!phase("new-moved.json","new-moved") || !promoted(snapshot(root,journal),p) || !phase(awaitingName,"awaiting"))
        return Result::Error;
    hit(hook,Edge::AfterAwaiting);
    return Result::Promoted;
}

Result begin(const QString &arg,const QString &owner,const Plan &plan,const Hook &hook) {
    return beginChecked(arg,owner,plan,hook,validRoot);
}
Result recoverChecked(const QString &root,const QString &owner,const QByteArray &baseline,const RootCheck &check,const CommitCheck &commit,quint32 generation) {
    if(baseline.size()!=32 || !check) return Result::Conflict;
    // Scoped boot recovery rejects commits without independently checking the attestation.
    const auto trust=commit?commit:CommitCheck([](const Plan &){return false;});
    return settle(root,owner,nullptr,"interrupted",{},check,baseline,trust,generation);
}
Result confirmChecked(const QString &root,const QString &owner,const Plan &plan,
                      const RootCheck &check,const CommitCheck &commit,const Hook &hook,quint32 generation) {
    if(!check || !commit || !planOk(plan)) return Result::Conflict;
    const Readiness ready{plan.version,plan.nonce};
    return settle(root,owner,&ready,"untrusted-ready",hook,check,plan.oldDigest,[&](const Plan &stored){
        return stored.nonce==plan.nonce && stored.version==plan.version && stored.oldDigest==plan.oldDigest &&
            stored.newDigest==plan.newDigest && commit(stored);
    },generation);
}
Result confirm(const QString &root,const QString &owner,const Readiness &ready,const Hook &hook) {
    return settle(root,owner,&ready,"untrusted-ready",hook,validRoot);
}
Result fail(const QString &root,const QString &owner,Failure reason,const Hook &hook) {
    return settle(root,owner,nullptr,failureName(reason),hook,validRoot);
}
Result recover(const QString &root,const QString &owner,const Hook &hook) {
    return settle(root,owner,nullptr,"interrupted",hook,validRoot);
}
}
