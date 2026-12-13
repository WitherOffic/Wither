#include "witherrecovery.h"
#include "packfiles.h"
#include <io.h>
#include <wincrypt.h>
#include "launcherupdatestage.h"
#include "contenttransfer.h"
#include <QProcess>
#include <QElapsedTimer>
#include <QDirIterator>
#include <QLockFile>
#include <QCoreApplication>
#include <QThread>
#include <QSaveFile>

namespace WitherRecovery {
namespace {
constexpr int limit=4096;
QString scope(const QString &raw) {
    if(!QDir::isAbsolutePath(raw)) return {};
    const auto path=QDir::cleanPath(raw);
    const QFileInfo info(path);
    static const QRegularExpression mask(QStringLiteral(R"(\AWither-recovery-drill-[A-Za-z0-9]{6}\z)"));
    if(!mask.match(info.fileName()).hasMatch() || !PackFiles::plainDirectoryTree(path) ||
       QDir(info.absolutePath()).canonicalPath().compare(QDir(QDir::tempPath()).canonicalPath(),Qt::CaseInsensitive)!=0)
        return {};
    return info.canonicalFilePath();
}
QString profileScope(const QString &raw) {
    if(!QDir::isAbsolutePath(raw)) return {};
    const auto path=QDir::cleanPath(raw);
    const QFileInfo info(path);
    static const QRegularExpression mask(QStringLiteral(R"(\AWither-profile-drill-[A-Za-z0-9]{6}\z)"));
    if(!mask.match(info.fileName()).hasMatch() || !PackFiles::plainDirectoryTree(path) ||
       QDir(info.absolutePath()).canonicalPath().compare(QDir(QDir::tempPath()).canonicalPath(),Qt::CaseInsensitive)!=0)
        return {};
    return info.canonicalFilePath();
}
std::shared_ptr<void> pinRoot(const QString &path) {
    auto handle=CreateFileW(QDir::toNativeSeparators(path).toStdWString().c_str(),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(handle==INVALID_HANDLE_VALUE) return {};
    return {handle,[](void *value){CloseHandle(value);}};
}
QString rootId(HANDLE handle) {
    BY_HANDLE_FILE_INFORMATION stat{};
    if(!GetFileInformationByHandle(handle,&stat) || !(stat.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) ||
       (stat.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)) return {};
    return QString::number(stat.dwVolumeSerialNumber)+':'+QString::number(stat.nFileIndexHigh)+':'+QString::number(stat.nFileIndexLow);
}
QByteArray entryHash(const QDir &root,const char *name=entryName) {
    QFile file(root.filePath(name));
    const QFileInfo info(file);
    if(!info.isFile() || PackFiles::redirected(info) || !file.open(QIODevice::ReadOnly) ||
       file.size()<512 || file.size()>32*1024*1024) return {};
    QCryptographicHash sha(QCryptographicHash::Sha256);
    return sha.addData(&file)?sha.result().toHex():QByteArray{};
}
QByteArray dpapi(const QByteArray &bytes,bool seal) {
    if(bytes.isEmpty() || bytes.size()>limit) return {};
    DATA_BLOB input{DWORD(bytes.size()),reinterpret_cast<BYTE *>(const_cast<char *>(bytes.constData()))}, output{};
    const auto ok=seal?CryptProtectData(&input,L"Wither isolated recovery owner",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&output):
        CryptUnprotectData(&input,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&output);
    const auto clear=qScopeGuard([&]{if(output.pbData) LocalFree(output.pbData);});
    if(!ok || !output.cbData || output.cbData>limit) return {};
    return QByteArray(reinterpret_cast<const char *>(output.pbData),qsizetype(output.cbData));
}
QByteArray readMarker(const QDir &root,const char *name=ownerName) {
    QFile file(root.filePath(name)); const QFileInfo info(file);
    if(!info.isFile() || PackFiles::redirected(info) || !file.open(QIODevice::ReadOnly) || file.size()>limit) return {};
    const auto bytes=file.read(limit+1);
    return dpapi(bytes,false);
}
}
Ownership open(const QString &raw) {
    const auto path=scope(raw);
    if(path.isEmpty()) return {};
    auto pin=pinRoot(path);
    if(!pin) return {};
    const auto id=rootId(pin.get());
    if(id.isEmpty() || scope(raw)!=path) return {};
    const QDir root(path);
    const auto stamp=QJsonDocument::fromJson(readMarker(root)).object();
    const auto owner=stamp.value("owner").toString();
    const auto baseline=stamp.value("baseline").toString().toLatin1();
    const auto hash=entryHash(root);
    const auto worker=stamp.value("worker").toString().toLatin1();
    if(!worker.isEmpty() && (worker.size()!=64 || entryHash(root,workerName)!=worker)) return {};
    const auto decoded=QByteArray::fromHex(baseline);
    const auto pinText=stamp.value("spki").toString().toLatin1(),signingKey=QByteArray::fromHex(pinText);
    const auto schema=stamp.value("schema").toInt();
    const auto version=schema==3?QStringLiteral("0.1.97"):stamp.value("baselineVersion").toString();
    const auto explicitData=stamp.value("dataRoot").toString();
    const auto data=schema==5?profileScope(explicitData):root.filePath("data");
    if(data.isEmpty() || !PackFiles::plainDirectoryTree(data) || (schema==5 && data!=explicitData)) return {};
    auto profile=pinRoot(data);
    if(!profile || (schema==5 && (stamp.value("dataRootId")!=rootId(profile.get()) || profileScope(data)!=data))) return {};
    const auto feed=schema==3?QUrl("https://wither-update.test/release.json"):
        QUrl(stamp.value("feed").toString(),QUrl::StrictMode);
    if(!((schema==3 && stamp.size()==8) || (schema==4 && stamp.size()==10) || (schema==5 && stamp.size()==12)) ||
       (!signingKey.isEmpty() && !LauncherUpdateTrust::configured(
            {signingKey,feed,"windows-x64","portable-zip",version})) ||
       (!pinText.isEmpty() && (signingKey.size()!=91 || signingKey.toHex()!=pinText)) || !PackFiles::isCanonicalId(owner) ||
       stamp.value("path")!=path || stamp.value("rootId")!=id || hash.isEmpty() ||
       stamp.value("entry").toString().toLatin1()!=hash || decoded.size()!=32 || decoded.toHex()!=baseline) return {};
    return {path,owner,version,data,feed,decoded,signingKey,worker,std::move(pin),std::move(profile)};
}
bool recheck(const Ownership &ownership,const QString &root,const QString &owner) {
    if(!ownership.pin || !ownership.dataPin || owner!=ownership.owner || ownership.root!=QDir::cleanPath(root)) return false;
    const auto current=open(root);
    return current.pin && current.root==ownership.root && rootId(current.pin.get())==rootId(ownership.pin.get()) &&
        current.owner==ownership.owner && current.baseline==ownership.baseline && current.publicSpki==ownership.publicSpki && current.workerHash==ownership.workerHash &&
        current.feed==ownership.feed && current.baselineVersion==ownership.baselineVersion &&
        current.dataRoot==ownership.dataRoot && rootId(current.dataPin.get())==rootId(ownership.dataPin.get());
}
namespace {
LauncherUpdateTrust::Result signedRelease(const Ownership &owner,const QByteArray &envelope) {
    const LauncherUpdateTrust::Policy policy{owner.publicSpki,owner.feed,"windows-x64","portable-zip",owner.baselineVersion};
    return LauncherUpdateTrust::check(envelope,policy);
}
bool saveProof(const QDir &root,const QJsonObject &fields,const char *name=commitName) {
    const auto path=root.filePath(name);
    const QFileInfo target(path);
    if(target.exists() || PackFiles::redirected(target)) return false;
    const auto bytes=dpapi(QJsonDocument(fields).toJson(QJsonDocument::Compact),true);
    if(bytes.isEmpty()) return false;
    const auto temp=root.filePath(".commit-"+QUuid::createUuid().toString(QUuid::WithoutBraces));
    QFile file(temp);
    if(!file.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return false;
    const auto tidy=qScopeGuard([&]{file.close();QFile::remove(temp);});
    if(file.write(bytes)!=bytes.size() || !file.flush() ||
       !FlushFileBuffers(reinterpret_cast<HANDLE>(_get_osfhandle(file.handle())))) return false;
    file.close();
    return MoveFileExW(QDir::toNativeSeparators(temp).toStdWString().c_str(),
        QDir::toNativeSeparators(path).toStdWString().c_str(),MOVEFILE_WRITE_THROUGH);
}
bool copyCandidate(const QString &source,const QDir &root) {
    const auto path=root.filePath("candidate");
    const QFileInfo before(path);
    if(before.exists() || PackFiles::redirected(before) || !root.mkdir("candidate")) return false;
    const QDir origin(source), destination(path);
    QDirIterator visit(source,QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System,QDirIterator::Subdirectories);
    while(visit.hasNext()){
        const auto item=visit.next();
        const auto info=visit.fileInfo();
        const auto rel=origin.relativeFilePath(item);
        if(PackFiles::redirected(info) || !PackFiles::plain(rel)) return false;
        if(info.isDir()) {
            if(!destination.mkpath(rel) || !PackFiles::plainDirectoryTree(destination.filePath(rel))) return false;
        } else {
            const auto to=destination.filePath(rel);
            if(!info.isFile() || !destination.mkpath(QFileInfo(rel).path()) ||
               !PackFiles::plainDirectoryTree(QFileInfo(to).absolutePath()) || !QFile::copy(item,to)) return false;
        }
    }
    return true;
}
bool observedFrame(const QDir &root,const LauncherRollbackLab::Plan &plan,const QString &scratchName=QStringLiteral("probe-data")) {
    const auto scratch=root.filePath(scratchName);
    const QFileInfo previous(scratch);
    if(previous.exists() || PackFiles::redirected(previous) || !root.mkdir(scratchName) ||
       !PackFiles::plainDirectoryTree(scratch)) return false;
    const auto image=root.filePath("active/bin/Wither.exe");
    QProcess candidate;
    candidate.setWorkingDirectory(QFileInfo(image).absolutePath());
    candidate.start(image,{"--portable-data",scratch,"--legacy-migration-frame",plan.nonce},QIODevice::ReadOnly);
    if(!candidate.waitForStarted(4000)) return false;
    const auto stop=qScopeGuard([&]{if(candidate.state()!=QProcess::NotRunning){candidate.kill();candidate.waitForFinished(4500);}});
    const auto expected=QByteArray("WITHER_QT_FRAME ")+plan.nonce.toLatin1()+' '+QByteArray::number(candidate.processId());
    QElapsedTimer clock; clock.start();
    candidate.setReadChannel(QProcess::StandardOutput);
    QByteArray line;
    while(clock.elapsed()<18000 && candidate.state()!=QProcess::NotRunning) {
        candidate.waitForReadyRead(200);
        line+=candidate.readAllStandardOutput();
        if(line.size()>4096 || candidate.readAllStandardError().size()>65536) return false;
        if(line.contains('\n')) return line.trimmed()==expected && candidate.state()!=QProcess::NotRunning;
    }
    return false;
}
}
QByteArray confirmedRuntime(const Ownership &owner,const LauncherRollbackLab::Plan &plan) {
    const QDir root(owner.root);
    if(!recheck(owner,owner.root,owner.owner) || plan.oldDigest!=owner.baseline) return {};
    const auto receipt=QJsonDocument::fromJson(readMarker(root,commitName)).object();
    const auto signedManifest=QByteArray::fromBase64(receipt.value("manifest").toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
    const auto release=signedRelease(owner,signedManifest);
    if(receipt.size()!=9 || receipt.value("schema")!=1 || receipt.value("owner")!=owner.owner ||
       receipt.value("rootId")!=rootId(owner.pin.get()) || receipt.value("nonce")!=plan.nonce ||
       receipt.value("version")!=plan.version || receipt.value("old").toString().toLatin1()!=plan.oldDigest.toHex() ||
       receipt.value("new").toString().toLatin1()!=plan.newDigest.toHex() || receipt.value("frame")!="qt-first-frame" ||
       release.status!=LauncherUpdateTrust::Status::Available || release.release.version!=plan.version)
        return {};
    return plan.newDigest;
}
bool checkpointGeneration(const Ownership &owner,const LauncherRollbackLab::Plan &plan) {
    const QDir root(owner.root);
    if(!recheck(owner,owner.root,owner.owner) || confirmedRuntime(owner,plan).size()!=32 ||
       LauncherRollbackLab::treeDigest(root.filePath("active"))!=plan.newDigest ||
       LauncherRollbackLab::treeDigest(root.filePath("backup"))!=plan.oldDigest) return false;
    const auto proof=readMarker(root,commitName);
    if(proof.isEmpty()) return false;
    const QJsonObject generation{{"schema",1},{"generation",1},{"owner",owner.owner},
        {"rootId",rootId(owner.pin.get())},{"dataRoot",owner.dataRoot},{"dataRootId",rootId(owner.dataPin.get())},
        {"nonce",plan.nonce},{"version",plan.version},
        {"active",QString::fromLatin1(plan.newDigest.toHex())},
        {"fallback",QString::fromLatin1(plan.oldDigest.toHex())},
        {"commitProof",QString::fromLatin1(QCryptographicHash::hash(proof,QCryptographicHash::Sha256).toHex())}};
    const QFileInfo target(root.filePath(generationName));
    if(PackFiles::redirected(target)) return false;
    if(target.exists()) return QJsonDocument::fromJson(readMarker(root,generationName)).object()==generation;
    return saveProof(root,generation,generationName);
}
LauncherRollbackLab::Result installApproved(const Ownership &owner,const QByteArray &manifest,const QUrl &archive,
                                            const LauncherRollbackLab::Hook &afterCommit,const QByteArray &uiStageDigest) {
    using namespace LauncherRollbackLab;
    if(manifest.isEmpty() || manifest.size()>1800 || !recheck(owner,owner.root,owner.owner)) return Result::Conflict;
    const auto release=signedRelease(owner,manifest);
    if(release.status!=LauncherUpdateTrust::Status::Available) return Result::Conflict;
    const QDir root(owner.root);
    const auto entryLock=root.filePath("entry.lock");
    if(PackFiles::redirected(QFileInfo(entryLock))) return Result::Conflict;
    QLockFile gate(entryLock);gate.setStaleLockTime(0);
    if(!gate.tryLock(0)) return Result::Busy;
    const auto check=[&](const QString &path,const QString &id){return recheck(owner,path,id);};
    if(!check(owner.root,owner.owner) || treeDigest(root.filePath("active"))!=owner.baseline) return Result::Conflict;
    for(const auto *name:{"candidate","backup","rejected","intent.json","decision.json","awaiting.json",
                          "old-moved.json","new-moved.json","probe-data",commitName,generationName}) {
        const QFileInfo existing(root.filePath(name));
        if(existing.exists() || PackFiles::redirected(existing)) return Result::Conflict;
    }
    ContentTransfer transfer;
    const auto stage=LauncherUpdateStage::prepare(archive,release.release,"windows-x64",transfer);
    if(!stage || !LauncherUpdateStage::intact(*stage)) return Result::Conflict;
    const auto runtime=LauncherUpdateStage::runtimePath(*stage);
    const auto fingerprint=treeDigest(runtime);
    if(fingerprint.size()!=32 || fingerprint==owner.baseline ||
       (!uiStageDigest.isEmpty() && fingerprint!=uiStageDigest) || !check(owner.root,owner.owner)) return Result::Conflict;
    if(!copyCandidate(runtime,root) || treeDigest(root.filePath("candidate"))!=fingerprint) return Result::Conflict;
    const Plan plan{release.release.version,QUuid::createUuid().toString(QUuid::WithoutBraces),owner.baseline,fingerprint};
    const auto promoted=beginChecked(owner.root,owner.owner,plan,{},check);
    if(promoted!=Result::Promoted) return promoted;
    if(treeDigest(root.filePath("active"))!=fingerprint || !observedFrame(root,plan) ||
       treeDigest(root.filePath("active"))!=fingerprint || !check(owner.root,owner.owner)) return Result::Error;
    const auto receipt=QJsonObject{{"schema",1},{"owner",owner.owner},{"rootId",rootId(owner.pin.get())},
        {"nonce",plan.nonce},{"version",plan.version},{"old",QString::fromLatin1(plan.oldDigest.toHex())},
        {"new",QString::fromLatin1(fingerprint.toHex())},{"frame","qt-first-frame"},
        {"manifest",QString::fromLatin1(manifest.toBase64())}};
    if(!saveProof(root,receipt)) return Result::Error;
    if(afterCommit) afterCommit(Edge::AfterApprovalReceipt);
    return confirmChecked(owner.root,owner.owner,plan,check,
        [&](const Plan &stored){return confirmedRuntime(owner,stored)==fingerprint;},afterCommit);
}


namespace {
constexpr auto requestName="request.bin", armedName="armed.bin", closedName="closed.bin";
QDir lane(const Ownership &owner) {return QDir(QDir(owner.root).filePath("handoff"));}
QString processPath(HANDLE process) {
    QString text(32768,QChar(0)); DWORD size=DWORD(text.size());
    if(!QueryFullProcessImageNameW(process,0,reinterpret_cast<wchar_t *>(text.data()),&size)) return {};
    text.resize(size);return QFileInfo(text).canonicalFilePath();
}
quint64 born(HANDLE process) {
    FILETIME a{},b{},c{},d{};
    if(!GetProcessTimes(process,&a,&b,&c,&d)) return 0;
    return (quint64(a.dwHighDateTime)<<32)|quint64(a.dwLowDateTime);
}
std::shared_ptr<void> getProcess(quint64 pid) {
    if(!pid || pid>MAXDWORD) return {};
    HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,DWORD(pid));
    if(!h) return {};
    return {h,[](void *v){CloseHandle(v);}};
}
QString expectedPath(const Ownership &owner,const char *name) {
    const auto path=QDir(owner.root).filePath(name);
    if(!PackFiles::plainDirectoryTree(QFileInfo(path).absolutePath()) || !QFileInfo(path).isFile() ||
       PackFiles::redirected(QFileInfo(path))) return {};
    return QFileInfo(path).canonicalFilePath();
}
bool sameProcess(HANDLE handle,quint64 creation,const QString &image) {
    return handle && creation && !image.isEmpty() && born(handle)==creation &&
        processPath(handle).compare(image,Qt::CaseInsensitive)==0 && WaitForSingleObject(handle,0)==WAIT_TIMEOUT;
}
QJsonObject material(const Ownership &owner,const QString &nonce,const char *kind,quint64 oldPid) {
    return {{"rootId",rootId(owner.pin.get())},{"owner",owner.owner},{"nonce",nonce},{"kind",kind},
        {"oldPid",QString::number(oldPid)}};
}
bool matches(const Ownership &owner,const QJsonObject &o,const QString &nonce,const char *kind,quint64 pid) {
    if(!owner.pin || !PackFiles::isCanonicalId(nonce) || !pid) return false;
    const auto expected=material(owner,nonce,kind,pid);
    for(auto at=expected.begin();at!=expected.end();++at)
        if(o.value(at.key())!=at.value()) return false;
    return true;
}
QJsonObject loadHandoff(const Ownership &owner,const char *name) {
    const auto dir=lane(owner);
    if(!PackFiles::plainDirectoryTree(dir.path())) return {};
    return QJsonDocument::fromJson(readMarker(dir,name)).object();
}
bool putHandoff(const Ownership &owner,const QJsonObject &o,const char *name) {
    const auto dir=lane(owner);
    return PackFiles::plainDirectoryTree(dir.path()) && saveProof(dir,o,name);
}
void resultNote(const Ownership &owner,const QString &status,quint64 oldPid=0,quint64 newPid=0,DWORD oldExit=0) {
    // Diagnostic witness for the disposable test only. Never an authorization source.
    const auto dir=lane(owner);
    if(!PackFiles::plainDirectoryTree(dir.path())) return;
    const auto path=dir.filePath("result.json");
    if(QFileInfo::exists(path) || PackFiles::redirected(QFileInfo(path))) return;
    QSaveFile out(path);out.setDirectWriteFallback(false);
    const auto bytes=QJsonDocument(QJsonObject{{"status",status},{"old",QString::number(oldPid)},{"new",QString::number(newPid)},{"oldExit",qint64(oldExit)}})
        .toJson(QJsonDocument::Compact);
    if(out.open(QIODevice::WriteOnly) && out.write(bytes)==bytes.size()) out.commit();
}
}
Ownership openCurrentRuntime() {
    const QFileInfo current(QCoreApplication::applicationFilePath());
    auto root=current.dir();
    if(current.fileName()!="Wither.exe" || root.dirName()!="bin" || !root.cdUp() ||
       root.dirName()!="active" || !root.cdUp()) return {};
    return open(root.absolutePath());
}
bool acceptsActivation(const Ownership &owner,const QString &data,const LauncherUpdateTrust::Policy &policy) {
    return owner.pin && !owner.workerHash.isEmpty() && recheck(owner,owner.root,owner.owner) &&
        QFileInfo(data).canonicalFilePath()==owner.dataRoot &&
        owner.publicSpki==policy.publicKey && owner.feed==policy.feed && owner.baselineVersion==policy.currentVersion &&
        policy.platform=="windows-x64" && policy.package=="portable-zip" && LauncherUpdateTrust::configured(policy) &&
        sameProcess(GetCurrentProcess(),born(GetCurrentProcess()),expectedPath(owner,"active/bin/Wither.exe"));
}
CloseTicket requestWorker(const Ownership &owner,const QByteArray &envelope,const QUrl &archive,const QByteArray &stageDigest) {
    if(!recheck(owner,owner.root,owner.owner) || owner.workerHash.isEmpty() || stageDigest.size()!=32 ||
       !archive.isLocalFile() || envelope.isEmpty() || envelope.size()>1800 ||
       signedRelease(owner,envelope).status!=LauncherUpdateTrust::Status::Available) return {};
    const auto oldImage=expectedPath(owner,"active/bin/Wither.exe");
    const auto helper=expectedPath(owner,workerName);
    const auto creation=born(GetCurrentProcess());
    if(helper.isEmpty() || !sameProcess(GetCurrentProcess(),creation,oldImage)) return {};
    QFileInfo source(archive.toLocalFile());
    if(!source.isFile() || PackFiles::redirected(source) || !PackFiles::plainDirectoryTree(source.absolutePath())) return {};
    const QDir root(owner.root);
    if(QFileInfo::exists(lane(owner).path()) || PackFiles::redirected(QFileInfo(lane(owner).path())) ||
       !root.mkdir("handoff") || !PackFiles::plainDirectoryTree(lane(owner).path()) ||
       !QFile::copy(source.absoluteFilePath(),lane(owner).filePath("payload.zip"))) return {};
    const CloseTicket t{QUuid::createUuid().toString(QUuid::WithoutBraces),quint64(GetCurrentProcessId())};
    auto req=material(owner,t.nonce,"approved-close",t.oldPid);
    req.insert("born",QString::number(creation));
    req.insert("deadline",QString::number(GetTickCount64()+60000));
    req.insert("stage",QString::fromLatin1(stageDigest.toHex()));
    req.insert("manifest",QString::fromLatin1(envelope.toBase64()));
    if(!putHandoff(owner,req,requestName)) return {};
    QProcess process;
    process.setCreateProcessArgumentsModifier([](auto *args){args->flags|=CREATE_NO_WINDOW;});
    process.setProgram(helper);
    process.setWorkingDirectory(owner.root);
    if(!process.startDetached()) return {};
    return t;
}
bool workerArmed(const Ownership &owner,const CloseTicket &t) {
    if(!recheck(owner,owner.root,owner.owner) || t.oldPid!=GetCurrentProcessId()) return false;
    const auto o=loadHandoff(owner,armedName);
    const auto worker=getProcess(o.value("worker").toString().toULongLong());
    return o.size()==7 && matches(owner,o,t.nonce,"armed",t.oldPid) &&
        sameProcess(worker.get(),o.value("born").toString().toULongLong(),expectedPath(owner,workerName));
}
bool confirmWindowClosed(const Ownership &owner,const CloseTicket &t) {
    return workerArmed(owner,t) && putHandoff(owner,material(owner,t.nonce,"qt-window-closed",t.oldPid),closedName);
}
int runWorker(const Ownership &owner) {
    if(!recheck(owner,owner.root,owner.owner) || owner.workerHash.isEmpty() ||
       processPath(GetCurrentProcess()).compare(expectedPath(owner,workerName),Qt::CaseInsensitive)!=0 ||
       !PackFiles::plainDirectoryTree(lane(owner).path())) return 30;
    const auto guardPath=lane(owner).filePath("worker.lock");
    if(PackFiles::redirected(QFileInfo(guardPath))) return 30;
    QLockFile guard(guardPath);guard.setStaleLockTime(0);
    if(!guard.tryLock(0)) return 31;
    const auto req=loadHandoff(owner,requestName);
    const auto id=req.value("nonce").toString();
    const auto pid=req.value("oldPid").toString().toULongLong();
    const auto creation=req.value("born").toString().toULongLong();
    const auto expiry=req.value("deadline").toString().toULongLong(),now=GetTickCount64();
    const auto stageText=req.value("stage").toString().toLatin1(),stage=QByteArray::fromHex(stageText);
    const auto env=QByteArray::fromBase64(req.value("manifest").toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
    auto old=getProcess(pid);
    if(req.size()!=9 || !matches(owner,req,id,"approved-close",pid) || expiry<=now || expiry>now+60000 ||
       stage.size()!=32 || stage.toHex()!=stageText || signedRelease(owner,env).status!=LauncherUpdateTrust::Status::Available ||
       !sameProcess(old.get(),creation,expectedPath(owner,"active/bin/Wither.exe"))) return 32;
    auto ack=material(owner,id,"armed",pid);
    ack.insert("worker",QString::number(GetCurrentProcessId()));
    ack.insert("born",QString::number(born(GetCurrentProcess())));
    if(!putHandoff(owner,ack,armedName)) return 33;
    const auto wait=WaitForSingleObject(old.get(),DWORD(expiry-now));
    DWORD code=STILL_ACTIVE;
    const auto closure=loadHandoff(owner,closedName);
    if(wait!=WAIT_OBJECT_0 || !GetExitCodeProcess(old.get(),&code) || code!=0 ||
       closure.size()!=5 || !matches(owner,closure,id,"qt-window-closed",pid)) {
        resultNote(owner,"refused-close",pid,0,code);return 34;
    }
    old.reset(); // The identity and clean exit are established; do not retain the old process handle during rename.
    const auto installed=installApproved(owner,env,QUrl::fromLocalFile(lane(owner).filePath("payload.zip")),{},stage);
    if(installed!=LauncherRollbackLab::Result::Committed) {
        resultNote(owner,"refused-install",pid);return 35;
    }
    QProcess boot;
    boot.setWorkingDirectory(owner.root);
    boot.start(expectedPath(owner,entryName),{},QIODevice::ReadOnly);
    if(!boot.waitForStarted(4000) || !boot.waitForFinished(25000) ||
       boot.exitStatus()!=QProcess::NormalExit || boot.exitCode()!=0) {
        resultNote(owner,"refused-boot",pid);return 36;
    }
    const auto text=boot.readAllStandardOutput().trimmed();
    const auto next=text.startsWith("WITHER_BOOT ")?text.mid(12).toULongLong():0;
    if(!next || next==pid) {resultNote(owner,"refused-boot",pid);return 37;}
    resultNote(owner,"started-new",pid,next);
    return 0;
}


#ifdef WITHER_RECOVERY_FIXTURE
namespace {
constexpr auto pendingPointer=".selector-pending", acceptedPointer=".selector-accepted", currentPointer=".selector-current";
struct SelectionBase {QString version; QByteArray digest,previousProof;};
struct SelectorNames {
    const char *pending,*accepted,*current,*lane;
};
SelectorNames selectorNames(quint32 n) {
    return n==2 ? SelectorNames{pendingPointer,acceptedPointer,currentPointer,"generations/2"} :
        SelectorNames{".selector-3-pending",".selector-3-accepted",".selector-3-current","generations/3"};
}
QJsonObject selectorFields(const Ownership &owner,const QString &laneId,const LauncherRollbackLab::Plan &plan,
                           const QByteArray &envelope,const SelectionBase &base,quint32 n) {
    return {{"schema",2},{"generation",int(n)},{"rootId",rootId(owner.pin.get())},
        {"profileId",rootId(owner.dataPin.get())},{"owner",owner.owner},{"laneId",laneId},
        {"old",QString::fromLatin1(plan.oldDigest.toHex())},{"new",QString::fromLatin1(plan.newDigest.toHex())},
        {"version",plan.version},{"previousVersion",base.version},{"previousProof",QString::fromLatin1(base.previousProof.toHex())},
        {"nonce",plan.nonce},{"manifest",QString::fromLatin1(envelope.toBase64())}};
}
bool selectorAbsent(const QDir &root,const char *name) {
    const QFileInfo f(root.filePath(name));return !f.exists() && !PackFiles::redirected(f);
}
LauncherUpdateTrust::Result selectorRelease(const Ownership &owner,const QByteArray &envelope,const SelectionBase &base) {
    return LauncherUpdateTrust::check(envelope,{owner.publicSpki,owner.feed,"windows-x64","portable-zip",base.version});
}
struct SelectionProof {
    LauncherRollbackLab::Plan plan;
    QJsonObject pending,approval,current;
};
SelectionProof parseSelector(const Ownership &owner,const QDir &root,const QString &laneId,
                             const SelectionBase &base,quint32 n) {
    const auto names=selectorNames(n);
    const auto pending=QJsonDocument::fromJson(readMarker(root,names.pending)).object();
    const auto envelope=QByteArray::fromBase64(pending.value("manifest").toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
    const auto release=selectorRelease(owner,envelope,base);
    const LauncherRollbackLab::Plan plan{pending.value("version").toString(),pending.value("nonce").toString(),base.digest,
        QByteArray::fromHex(pending.value("new").toString().toLatin1())};
    if(release.status!=LauncherUpdateTrust::Status::Available || release.release.version!=plan.version ||
       !PackFiles::isCanonicalId(plan.nonce) || plan.newDigest.size()!=32 || plan.oldDigest==plan.newDigest ||
       pending!=selectorFields(owner,laneId,plan,envelope,base,n)) return {};
    auto approval=pending;approval.insert("frame","qt-first-frame");
    auto current=approval;current.insert("settled","durable-commit-and-verified-trees");
    return {plan,pending,approval,current};
}
bool matchesSelectorJournal(const QDir &lane,const Ownership &owner,const LauncherRollbackLab::Plan &plan,quint32 n) {
    if(selectorAbsent(lane,"intent.json")) return true;
    const QFileInfo intent(lane.filePath("intent.json"));
    QFile file(intent.absoluteFilePath());
    if(!intent.isFile() || PackFiles::redirected(intent) || !file.open(QIODevice::ReadOnly) || file.size()>4096)
        return false;
    const auto j=QJsonDocument::fromJson(file.read(4097)).object();
    return j.value("owner")==owner.owner && j.value("generation")==int(n) &&
           j.value("nonce")==plan.nonce && j.value("version")==plan.version &&
           j.value("old")==QString::fromLatin1(plan.oldDigest.toHex()) &&
           j.value("new")==QString::fromLatin1(plan.newDigest.toHex());
}
bool matchesSelectorCommit(const QDir &lane,const Ownership &owner,const LauncherRollbackLab::Plan &plan,quint32 n) {
    const QFileInfo decision(lane.filePath("decision.json"));
    QFile file(decision.absoluteFilePath());
    if(!decision.isFile() || PackFiles::redirected(decision) || !file.open(QIODevice::ReadOnly) || file.size()>4096)
        return false;
    auto d=QJsonDocument::fromJson(file.read(4097)).object();
    const auto checksum=d.take("checksum").toString().toLatin1();
    const QJsonObject expected{{"owner",owner.owner},{"generation",int(n)},{"nonce",plan.nonce},
        {"version",plan.version},{"kind","commit"},{"reason","ready"}};
    return d==expected && checksum==QCryptographicHash::hash(
        QJsonDocument(d).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex();
}
SelectionBase selectionBase(const Ownership &owner,const QDir &root,quint32 n) {
    const SelectionBase initial{owner.baselineVersion,owner.baseline,{}};
    if(n==2) return initial;
    const auto names=selectorNames(2);
    const QDir lane(root.filePath(names.lane));
    const auto parentPin=pinRoot(root.filePath("generations")), lanePin=pinRoot(lane.path());
    if(!parentPin || !lanePin || rootId(parentPin.get()).isEmpty() || rootId(lanePin.get()).isEmpty()) return {};
    const auto proof=parseSelector(owner,root,rootId(lanePin.get()),initial,2);
    const auto approval=QJsonDocument::fromJson(readMarker(root,names.accepted)).object();
    const auto sealed=readMarker(root,names.current);
    const auto current=QJsonDocument::fromJson(sealed).object();
    if(proof.pending.isEmpty() || approval!=proof.approval || current!=proof.current ||
       !matchesSelectorJournal(lane,owner,proof.plan,2) ||
       selectorAbsent(lane,"intent.json") || !matchesSelectorCommit(lane,owner,proof.plan,2) ||
       LauncherRollbackLab::treeDigest(lane.filePath("backup"))!=proof.plan.oldDigest) return {};
    return {proof.plan.version,proof.plan.newDigest,QCryptographicHash::hash(sealed,QCryptographicHash::Sha256)};
}
}
LauncherRollbackLab::Result runGenerationSelectorFixture(const Ownership &owner,const QByteArray &manifest,
                                                         const QUrl &archive,const LauncherRollbackLab::Hook &cut,quint32 n) {
    using namespace LauncherRollbackLab;
    if((n!=2 && n!=3) || manifest.isEmpty() || manifest.size()>1800 ||
       !recheck(owner,owner.root,owner.owner)) return Result::Conflict;
    const auto names=selectorNames(n);
    const QDir root(owner.root), lane(root.filePath(names.lane));
    if(PackFiles::redirected(QFileInfo(root.filePath("entry.lock")))) return Result::Conflict;
    QLockFile gate(root.filePath("entry.lock"));gate.setStaleLockTime(0);
    if(!gate.tryLock(0)) return Result::Busy;
    const auto base=selectionBase(owner,root,n);
    if(base.digest.size()!=32 || !selectorAbsent(root,names.pending) || !selectorAbsent(root,names.accepted) ||
       !selectorAbsent(root,names.current) || !selectorAbsent(root,names.lane) ||
       (n==2 && !selectorAbsent(root,"generations")) || !selectorAbsent(root,commitName) ||
       !selectorAbsent(root,"intent.json") || treeDigest(root.filePath("active"))!=base.digest) return Result::Conflict;
    const auto release=selectorRelease(owner,manifest,base);
    if(release.status!=LauncherUpdateTrust::Status::Available) return Result::Conflict;
    ContentTransfer transfer;
    const auto stage=LauncherUpdateStage::prepare(archive,release.release,"windows-x64",transfer);
    if(!stage || !LauncherUpdateStage::intact(*stage)) return Result::Conflict;
    const auto runtime=LauncherUpdateStage::runtimePath(*stage), nonce=QUuid::createUuid().toString(QUuid::WithoutBraces);
    const Plan plan{release.release.version,nonce,base.digest,treeDigest(runtime)};
    if(plan.newDigest.size()!=32 || plan.newDigest==plan.oldDigest ||
       (n==2 && !root.mkdir("generations"))) return Result::Conflict;
    const auto parentPin=pinRoot(root.filePath("generations"));
    if(!parentPin || rootId(parentPin.get()).isEmpty() ||
       !QDir(root.filePath("generations")).mkdir(QString::number(n))) return Result::Conflict;
    const auto lanePin=pinRoot(lane.path());
    if(!lanePin || rootId(lanePin.get()).isEmpty() || !copyCandidate(runtime,lane) ||
       treeDigest(lane.filePath("candidate"))!=plan.newDigest) return Result::Conflict;
    const auto fields=selectorFields(owner,rootId(lanePin.get()),plan,manifest,base,n);
    if(!saveProof(root,fields,names.pending)) return Result::Error;
    const auto check=[&](const QString &p,const QString &id){return recheck(owner,p,id);};
    const auto result=beginChecked(owner.root,owner.owner,plan,cut,check,n);
    if(result!=Result::Promoted) return result;
    if(!observedFrame(root,plan,QStringLiteral("probe-data-")+QString::number(n)) ||
       treeDigest(root.filePath("active"))!=plan.newDigest || !recheck(owner,owner.root,owner.owner)) return Result::Error;
    auto receipt=fields;receipt.insert("frame","qt-first-frame");
    if(!saveProof(root,receipt,names.accepted)) return Result::Error;
    if(cut) cut(Edge::AfterApprovalReceipt);
    // The fixture bootstrap (rather than the writer) selects and seals current.
    return confirmChecked(owner.root,owner.owner,plan,check,[&](const Plan &){
        return QJsonDocument::fromJson(readMarker(root,names.accepted)).object()==receipt;
    },cut,n);
}
LauncherRollbackLab::Result recoverGenerationSelectorFixture(const Ownership &owner,quint32 n,
        const std::function<bool(const QString &,const QString &)> &boot) {
    using namespace LauncherRollbackLab;
    if((n!=2 && n!=3) || !recheck(owner,owner.root,owner.owner)) return Result::Conflict;
    const QDir root(owner.root);
    if(PackFiles::redirected(QFileInfo(root.filePath("entry.lock")))) return Result::Conflict;
    QLockFile gate(root.filePath("entry.lock"));gate.setStaleLockTime(0);
    if(!gate.tryLock(0)) return Result::Busy;
    const auto names=selectorNames(n), advanced=selectorNames(3);
    const QDir lane(root.filePath(names.lane));
    const auto base=selectionBase(owner,root,n);
    if(base.digest.size()!=32 || (n==2 && (!selectorAbsent(root,advanced.pending) || !selectorAbsent(root,advanced.lane))))
        return Result::Conflict;
    if(selectorAbsent(root,names.pending))
        return selectorAbsent(root,names.accepted) && selectorAbsent(root,names.current) &&
            selectorAbsent(root,names.lane) && treeDigest(root.filePath("active"))==base.digest ? Result::NotStarted : Result::Conflict;
    const auto parentPin=pinRoot(root.filePath("generations")), lanePin=pinRoot(lane.path());
    if(!parentPin || !lanePin || rootId(parentPin.get()).isEmpty() || rootId(lanePin.get()).isEmpty()) return Result::Conflict;
    const auto proof=parseSelector(owner,root,rootId(lanePin.get()),base,n);
    const auto &plan=proof.plan;
    if(proof.pending.isEmpty() || !matchesSelectorJournal(lane,owner,plan,n)) return Result::Conflict;
    const bool accepted=!selectorAbsent(root,names.accepted);
    const bool current=!selectorAbsent(root,names.current);
    if((accepted && QJsonDocument::fromJson(readMarker(root,names.accepted)).object()!=proof.approval) ||
       (current && (!accepted || QJsonDocument::fromJson(readMarker(root,names.current)).object()!=proof.current ||
                    !matchesSelectorCommit(lane,owner,plan,n))))
        return Result::Conflict;
    const auto result=recoverChecked(owner.root,owner.owner,base.digest,
        [&](const QString &p,const QString &id){return recheck(owner,p,id);},
        [&](const Plan &stored){return accepted && stored.nonce==plan.nonce && stored.version==plan.version &&
                stored.oldDigest==plan.oldDigest && stored.newDigest==plan.newDigest;},n);
    if(result==Result::NotStarted)
        return !accepted && !current && treeDigest(root.filePath("active"))==plan.oldDigest &&
            treeDigest(lane.filePath("candidate"))==plan.newDigest && selectorAbsent(lane,"backup") ?
            Result::NotStarted : Result::Conflict;
    if(result==Result::Committed && !current && !saveProof(root,proof.current,names.current)) return Result::Error;
    if(result!=Result::Committed && current) return Result::Conflict;
    if(boot && (result==Result::Committed || (n==3 && result==Result::RolledBack))){
        const auto expected=result==Result::Committed?plan.newDigest:plan.oldDigest;
        const QFileInfo target(root.filePath("active/bin/Wither.exe"));
        if(!recheck(owner,owner.root,owner.owner) || treeDigest(root.filePath("active"))!=expected ||
           !target.isFile() || PackFiles::redirected(target) || !boot(target.absoluteFilePath(),owner.dataRoot))
            return Result::Error;
    }
    return result;
}
bool provision(const QString &raw,const QByteArray &publicSpki,const QString &existingExternalProfile,
               const QString &expectedVersion) {
    if(!publicSpki.isEmpty() && publicSpki.size()!=91) return false;
    const auto path=scope(raw);
    if(path.isEmpty()) return false;
    const auto pin=pinRoot(path);
    if(!pin || scope(raw)!=path) return false;
    const auto id=rootId(pin.get());
    const QDir root(path);
    if(id.isEmpty()) return false;
    const bool external=!existingExternalProfile.isEmpty();
    const auto pathToData=external?profileScope(existingExternalProfile):root.filePath("data");
    if(pathToData.isEmpty() || !PackFiles::plainDirectoryTree(pathToData)) return false;
    const auto profile=pinRoot(pathToData);
    if(!profile || rootId(profile.get()).isEmpty() ||
       (external && (publicSpki.isEmpty() || profileScope(pathToData)!=pathToData))) return false;
    const auto baseline=LauncherRollbackLab::treeDigest(root.filePath("active"));
    const auto hash=entryHash(root);
    if(baseline.size()!=32 || hash.isEmpty()) return false;
    const QFileInfo workerFile(root.filePath(workerName));
    const auto worker=workerFile.exists()?entryHash(root,workerName):QByteArray{};
    if(PackFiles::redirected(workerFile) || (workerFile.exists() && worker.isEmpty())) return false;
    auto info=QJsonObject{{"schema",external?5:3},{"rootId",id},{"path",path},
        {"owner",QUuid::createUuid().toString(QUuid::WithoutBraces)},{"entry",QString::fromLatin1(hash)},
        {"baseline",QString::fromLatin1(baseline.toHex())},{"spki",QString::fromLatin1(publicSpki.toHex())},{"worker",QString::fromLatin1(worker)}};
    if(!expectedVersion.isEmpty() && !external) return false;
    if(external) {
        if(!expectedVersion.isEmpty()){
            const auto path=QDir::toNativeSeparators(root.filePath("active/bin/Wither.exe")).toStdWString();
            DWORD reserved=0;
            const auto size=GetFileVersionInfoSizeW(path.c_str(),&reserved);
            if(size==0 || size>64*1024) return false;
            QByteArray resource(int(size),Qt::Uninitialized);
            if(!GetFileVersionInfoW(path.c_str(),0,size,resource.data())) return false;
            VS_FIXEDFILEINFO *meta=nullptr;UINT count=0;
            if(!VerQueryValueW(resource.data(),L"\\",reinterpret_cast<void **>(&meta),&count) ||
               !meta || count<sizeof(VS_FIXEDFILEINFO) || meta->dwSignature!=0xfeef04bd ||
               LOWORD(meta->dwFileVersionLS)!=0) return false;
            const auto actual=QStringLiteral("%1.%2.%3").arg(HIWORD(meta->dwFileVersionMS))
                .arg(LOWORD(meta->dwFileVersionMS)).arg(HIWORD(meta->dwFileVersionLS));
            if(actual!=expectedVersion) return false;
        }
        info.insert("baselineVersion",expectedVersion.isEmpty()?QStringLiteral("0.1.97"):expectedVersion);
        info.insert("feed","https://wither-update.test/release.json");
        info.insert("dataRoot",pathToData);
        info.insert("dataRootId",rootId(profile.get()));
    }
    const auto bytes=dpapi(QJsonDocument(info).toJson(QJsonDocument::Compact),true);
    QFile file(root.filePath(ownerName));
    if(bytes.isEmpty() || PackFiles::redirected(QFileInfo(file)) ||
       !file.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return false;
    return file.write(bytes)==bytes.size() && file.flush() &&
        FlushFileBuffers(reinterpret_cast<HANDLE>(_get_osfhandle(file.handle())));
}
#endif
}

