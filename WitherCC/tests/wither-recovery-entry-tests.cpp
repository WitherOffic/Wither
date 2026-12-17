#include "../src/witherrecovery.h"
#include "../src/packfiles.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QDirIterator>
#include <QLockFile>
#include <QProcess>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>

using LauncherRollbackLab::Edge;
using LauncherRollbackLab::Plan;
using LauncherRollbackLab::Result;
namespace {
constexpr auto sentinel="withersave-unmodified";
QString bootPath(const QDir &root) {return root.filePath("data/observed-boot");}
bool write(const QString &path,const QByteArray &v) {
    QSaveFile out(path);
    out.setDirectWriteFallback(false);
    return out.open(QIODevice::WriteOnly) && out.write(v)==v.size() && out.commit();
}
QByteArray read(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
}
int child(const QString &exe,const QStringList &args={},int timeout=12000,QByteArray *output=nullptr) {
    QProcess process;
    process.setWorkingDirectory(QDir::tempPath());
    process.setCreateProcessArgumentsModifier([](auto *v){v->flags|=CREATE_NO_WINDOW;});
    process.start(exe,args,QIODevice::ReadOnly);
    if(!process.waitForStarted(4000) || !process.waitForFinished(timeout)) return -1;
    if(output) *output=process.readAllStandardOutput();
    return process.exitStatus()==QProcess::NormalExit?process.exitCode():-2;
}
bool waitBoot(const QDir &root) {
    QElapsedTimer clock; clock.start();
    while(clock.elapsed()<7000 && read(bootPath(root))!="old") QThread::msleep(25);
    return read(bootPath(root))=="old" && read(root.filePath("data/world"))==sentinel;
}
struct Case {
    QTemporaryDir tmp{QDir::temp().filePath(QStringLiteral("Wither-recovery-drill-XXXXXX"))};
    QDir root{QFileInfo(tmp.path()).canonicalFilePath()};
    QString entry=root.filePath(WitherRecovery::entryName);
    bool init(const QString &runner,const QString &anchor,bool seal=true,const QByteArray &key={}) {
        return tmp.isValid() && root.mkpath("active/bin") && root.mkpath("data") &&
            QFile::copy(anchor,entry) && QFile::copy(runner,root.filePath("active/bin/Wither.exe")) &&
            write(root.filePath("active/bin/version"),"old") &&
            write(root.filePath("data/world"),sentinel) &&
            (!seal || WitherRecovery::provision(root.path(),key));
    }
    bool stage(const QString &runner) {
        return root.mkpath("candidate/bin") && QFile::copy(runner,root.filePath("candidate/bin/Wither.exe")) &&
             write(root.filePath("candidate/bin/version"),"new");
    }
    bool journalAbsent() const {
        return !QFileInfo::exists(root.filePath("intent.json")) && !QFileInfo::exists(root.filePath("decision.json"));
    }
};
bool verifyBootPid(const Case &promoted,quint64 pid,const QString &data={}) {
        if(!pid || pid>MAXDWORD) return false;
        const auto h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_TERMINATE|SYNCHRONIZE,FALSE,DWORD(pid));
        if(!h) return false;
        const auto close=qScopeGuard([&]{CloseHandle(h);});
        QString observed(32768,QChar(0)); DWORD length=DWORD(observed.size());
        if(!QueryFullProcessImageNameW(h,0,reinterpret_cast<wchar_t *>(observed.data()),&length)) return false;
        observed.resize(length);
        const auto expected=QFileInfo(promoted.root.filePath("active/bin/Wither.exe")).canonicalFilePath();
        if(expected.isEmpty() || QFileInfo(observed).canonicalFilePath().compare(expected,Qt::CaseInsensitive)!=0) return false;
        // Never stop a different process. This held handle identifies only the exact disposable copy.
        const auto cleanup=qScopeGuard([&]{TerminateProcess(h,0);WaitForSingleObject(h,5000);});
        const auto lock=QDir(data.isEmpty()?promoted.root.filePath("data"):data).filePath(".wither-launcher-window.lock");
        QElapsedTimer clock;clock.start();
        while(clock.elapsed()<9000 && WaitForSingleObject(h,0)==WAIT_TIMEOUT) {
            if(read(lock).split('\n').value(0).toULongLong()==pid) return true;
            QThread::msleep(25);
        }
        return false;
}bool bootReal(const Case &promoted,const QString &data={}) {
    QByteArray answer;
    if(child(promoted.entry,{},25000,&answer)!=0 || !answer.startsWith("WITHER_BOOT ")) return false;
    return verifyBootPid(promoted,answer.mid(12).trimmed().toULongLong(),data);
}

int runExternalProfileInstaller(const QString &app,const QString &archive={},const QString &manifest={}) {
    const QFileInfo setup(app);
    if(setup.fileName()!="Wither-OwnedInstallerLab.exe" || !setup.isFile()) return 140;
    const auto installer=setup.absoluteFilePath();
    const auto start=[&](const Case &dest,const QString &profile) {
        return child(installer,{"--owned-external-profile-install-lab",dest.root.path(),profile,"native"},60000);
    };
    {
        Case target;
        QTemporaryDir foreign(QDir::temp().filePath(QStringLiteral("Wither-foreign-profile-XXXXXX")));
        const QDir unrelated(foreign.path());
        if(!foreign.isValid() || !target.tmp.isValid() || !write(unrelated.filePath("untouched"),sentinel) ||
           start(target,foreign.path())!=61 ||
           !target.root.entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden).isEmpty() ||
           read(unrelated.filePath("untouched"))!=sentinel) return 141;
        std::puts("PASS installer refuses an unrelated existing external profile and does not write either directory.");
    }
    Case target;
    QTemporaryDir profileTemp(QDir::temp().filePath(QStringLiteral("Wither-profile-drill-XXXXXX")));
    if(!target.tmp.isValid() || !profileTemp.isValid()) return 142;
    const QDir profile(QFileInfo(profileTemp.path()).canonicalFilePath());
    if(!write(profile.filePath("existing-world"),sentinel) ||
       !write(profile.filePath("existing-config"),"preserve pre-existing config")) return 142;
    const auto status=start(target,profile.path());
    if(status!=0){std::fprintf(stderr,"External profile setup exit %d\n",status);return 143;}
    if(QFileInfo::exists(target.root.filePath("data")) ||
       read(profile.filePath("existing-world"))!=sentinel || read(profile.filePath("existing-config"))!="preserve pre-existing config")
        return 144;
    {
        const auto owner=WitherRecovery::open(target.root.path());
        if(!owner.pin || !owner.dataPin || owner.dataRoot!=profile.path() || !bootReal(target,profile.path()) ||
           read(profile.filePath("existing-world"))!=sentinel ||
           read(profile.filePath("existing-config"))!="preserve pre-existing config" ||
           QFileInfo::exists(target.root.filePath("data"))) return 145;
    }
    std::puts("PASS stable first launch of the actual Qt runtime used the existing separate profile; no private data copy was created.");
    QTemporaryDir parked(QDir::temp().filePath(QStringLiteral("Wither-profile-drill-XXXXXX")));
    if(!parked.isValid()) return 146;
    const auto backup=QFileInfo(parked.path()).canonicalFilePath();
    const auto base=QDir(QFileInfo(profile.path()).absolutePath()).canonicalPath();
    if(base.isEmpty() || base!=QDir(QDir::tempPath()).canonicalPath() ||
       QFileInfo(backup).absolutePath()!=base ||
       !QDir(backup).entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden).isEmpty() ||
       !QDir().rmdir(backup) || !QDir().rename(profile.path(),backup) || !QDir().mkdir(profile.path()) ||
       !write(profile.filePath("existing-world"),sentinel) ||
       !write(profile.filePath("existing-config"),"preserve pre-existing config")) return 146;
    if(child(target.entry)!=21 || !target.journalAbsent() ||
       QFileInfo::exists(profile.filePath(".wither-launcher-window.lock")) ||
       !read(QDir(backup).filePath("existing-config")).startsWith("preserve") ||
       QFileInfo::exists(target.root.filePath("data")) || WitherRecovery::open(target.root.path()).pin) return 147;
    std::puts("PASS materially identical profile contents at the same path but a different Windows file ID are refused; original profile preserved.");
    if(!archive.isEmpty()) {
        Case upgraded;
        QTemporaryDir external(QDir::temp().filePath(QStringLiteral("Wither-profile-drill-XXXXXX")));
        const QDir externalData(QFileInfo(external.path()).canonicalFilePath());
        if(!upgraded.tmp.isValid() || !external.isValid() || !write(externalData.filePath("existing-world"),sentinel) ||
           !QFileInfo(archive).isFile() || read(manifest).isEmpty()) return 148;
        const auto install=child(installer,{"--owned-external-profile-install-lab",upgraded.root.path(),externalData.path(),"lab"},60000);
        const auto owner=WitherRecovery::open(upgraded.root.path());
        if(install!=0 || !owner.pin || owner.dataRoot!=externalData.path() ||
           !upgraded.root.mkdir("feed") || !QFile::copy(archive,upgraded.root.filePath("feed/Wither.zip")) ||
           !QFile::copy(manifest,upgraded.root.filePath("feed/manifest.json"))) return 149;
        QByteArray output;
        const auto old=child(upgraded.root.filePath("active/bin/Wither.exe"),
            {"--portable-data",externalData.path(),"--owned-update-ui-lab","normal"},90000,&output);
        std::fwrite(output.constData(),1,size_t(output.size()),stdout);
        if(old!=0){std::fprintf(stderr,"External profile update old Qt exit %d\n",old);return 150;}
        const auto resultFile=upgraded.root.filePath("handoff/result.json");
        QElapsedTimer clock;clock.start();
        while(clock.elapsed()<70000 && !QFileInfo::exists(resultFile)) QThread::msleep(25);
        const auto result=QJsonDocument::fromJson(read(resultFile)).object();
        const auto prior=result.value("old").toString().toULongLong(),next=result.value("new").toString().toULongLong();
        if(result.value("status")!="started-new" || result.value("oldExit").toInteger(-1)!=0 || !prior || !next || prior==next ||
           !verifyBootPid(upgraded,next,externalData.path()) || QFileInfo::exists(upgraded.root.filePath("data")) ||
           LauncherRollbackLab::treeDigest(upgraded.root.filePath("backup"))!=owner.baseline ||
           read(externalData.filePath("existing-world"))!=sentinel) {
            std::fprintf(stderr,"External profile worker outcome: %s\n",read(resultFile).constData());return 151;
        }
        std::printf("PASS first signed update with separate existing profile: Qt PID %llu -> %llu; external data and rollback bytes preserved.\n",
                    static_cast<unsigned long long>(prior),static_cast<unsigned long long>(next));
        const auto activeDigest=LauncherRollbackLab::treeDigest(upgraded.root.filePath("active"));
        const auto intent=read(upgraded.root.filePath("intent.json"));
        const auto decision=read(upgraded.root.filePath("decision.json"));
        const auto proof=read(upgraded.root.filePath(WitherRecovery::commitName));
        if(intent.isEmpty() || decision.isEmpty() || proof.isEmpty() ||
           WitherRecovery::installApproved(owner,read(manifest),QUrl::fromLocalFile(archive))!=Result::Conflict ||
           read(upgraded.root.filePath("intent.json"))!=intent || read(upgraded.root.filePath("decision.json"))!=decision ||
           read(upgraded.root.filePath(WitherRecovery::commitName))!=proof ||
           LauncherRollbackLab::treeDigest(upgraded.root.filePath("active"))!=activeDigest ||
           LauncherRollbackLab::treeDigest(upgraded.root.filePath("backup"))!=owner.baseline ||
           QFileInfo::exists(upgraded.root.filePath("candidate")) || read(externalData.filePath("existing-world"))!=sentinel)
            return 152;
        std::puts("PASS second transaction is explicitly refused after commit; previous decision, sealed proof, runtime and external data are unchanged.");
        const auto generationPath=upgraded.root.filePath(WitherRecovery::generationName);
        const auto generation=read(generationPath);
        if(generation.size()<32 || !bootReal(upgraded,externalData.path()) || read(generationPath)!=generation ||
           read(externalData.filePath("existing-world"))!=sentinel) return 153;
        std::puts("PASS committed external-profile generation was sealed by stable boot and byte-identical across the next boot.");
        auto modified=generation;
        modified[modified.size()/2]=char(modified.at(modified.size()/2)^1);
        if(!write(generationPath,modified) || child(upgraded.entry)!=23 || read(generationPath)!=modified ||
           LauncherRollbackLab::treeDigest(upgraded.root.filePath("active"))!=activeDigest ||
           LauncherRollbackLab::treeDigest(upgraded.root.filePath("backup"))!=owner.baseline ||
           read(externalData.filePath("existing-world"))!=sentinel) return 154;
        std::puts("PASS edited generation checkpoint refused without recreating it, booting a launcher or changing runtime, fallback or profile.");
        std::puts("7/7 external-profile installer, update and generation checkpoints.");
    } else std::puts("3/3 external-profile gates: foreign scope, clean stable first launch, replaced file identity.");
    return 0;

}


int runInstaller(const QStringList &args) {
    const QFileInfo setup(args[2]);
    const auto installer=setup.absoluteFilePath(), archive=QFileInfo(args[3]).absoluteFilePath();
    const auto manifest=QFileInfo(args[4]).absoluteFilePath();
    if(setup.fileName()!="Wither-OwnedInstallerLab.exe" || !setup.isFile() ||
       !QFileInfo(archive).isFile() || read(manifest).isEmpty()) return 120;
    const auto install=[&](const QString &exe,const Case &target,const char *layout) {
        return child(exe,{"--owned-clean-install-lab",target.root.path(),QLatin1String(layout)},60000);
    };
    {
        QTemporaryDir foreign(QDir::temp().filePath(QStringLiteral("Wither-unowned-install-XXXXXX")));
        if(!foreign.isValid() || child(installer,{"--owned-clean-install-lab",foreign.path(),"native"},10000)!=61 ||
           !QDir(foreign.path()).entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden).isEmpty()) return 119;
        std::puts("PASS real WPF Setup refused even an empty directory outside the disposable installation naming scope.");
    }
    {
        Case foreign;
        if(!foreign.tmp.isValid() || !write(foreign.root.filePath("foreign-sentinel"),sentinel) ||
           install(installer,foreign,"native")!=61 ||
           read(foreign.root.filePath("foreign-sentinel"))!=sentinel ||
           foreign.root.entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden)!=QStringList{"foreign-sentinel"}) return 121;
        std::puts("PASS real WPF Setup refused occupied/foreign destination without writing.");
    }
    {
        const QDir origin(setup.absolutePath());
        QTemporaryDir mediaCopy(QDir::temp().filePath(QStringLiteral("Wither-owned-installer-media-XXXXXX")));
        if(!mediaCopy.isValid()) return 122;
        const QDir clone(mediaCopy.path());
        for(const auto &file:origin.entryInfoList(QDir::Files|QDir::NoSymLinks))
            if(!QFile::copy(file.absoluteFilePath(),clone.filePath(file.fileName()))) return 122;
        if(!clone.mkdir("media")) return 122;
        for(const auto *name:{"native.zip",WitherRecovery::entryName,WitherRecovery::workerName,"WitherRecoveryProvision.exe"}){
            const auto part=QStringLiteral("media/")+QLatin1String(name);
            if(!QFile::copy(origin.filePath(part),clone.filePath(part))) return 122;
        }
        QFile changed(clone.filePath("media/"+QLatin1String(WitherRecovery::workerName)));
        if(!changed.open(QIODevice::ReadWrite) || !changed.seek(1024)) return 122;
        const auto first=changed.read(1);
        if(first.size()!=1 || !changed.seek(1024)) return 122;
        const char altered=char(first.at(0)^1);
        if(changed.write(&altered,1)!=1 || !changed.flush()) return 122;
        changed.close();
        Case empty;
        if(!empty.tmp.isValid() || install(clone.filePath(setup.fileName()),empty,"native")!=62 ||
           !empty.root.entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden).isEmpty()) return 123;
        std::puts("PASS modified worker companion refused by embedded installer media pins before installing anything.");
    }
    {
        Case native;
        if(!native.tmp.isValid()) return 124;
        const auto status=install(installer,native,"native");
        if(status!=0){std::fprintf(stderr,"Native clean WPF installer exit %d\n",status);return 124;}
        const auto owned=WitherRecovery::open(native.root.path());
        const QDir data(native.root.filePath("data"));
        if(!owned.pin || owned.workerHash.isEmpty() || owned.publicSpki.size()!=91 ||
           !QFileInfo::exists(native.entry) || !QFileInfo::exists(native.root.filePath(WitherRecovery::workerName)) ||
           QFileInfo::exists(native.root.filePath("WitherRecoveryProvision.exe")) ||
           !data.exists() || !data.entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden).isEmpty() ||
           !write(native.root.filePath("data/world"),sentinel) || !bootReal(native) ||
           read(native.root.filePath("data/world"))!=sentinel) return 125;
        std::puts("PASS WPF installer laid out clean native runtime, stable anchor and pinned worker, sealed ownership, removed provisioner; first stable launch opened real Qt in new data scope.");
    }
    {
        Case upgraded;
        if(!upgraded.tmp.isValid()) return 126;
        const auto status=install(installer,upgraded,"lab");
        if(status!=0){std::fprintf(stderr,"Update-fixture clean WPF installer exit %d\n",status);return 126;}
        const auto owner=WitherRecovery::open(upgraded.root.path());
        if(!owner.pin || owner.workerHash.isEmpty() || !upgraded.root.mkdir("feed") ||
           !QFile::copy(archive,upgraded.root.filePath("feed/Wither.zip")) ||
           !QFile::copy(manifest,upgraded.root.filePath("feed/manifest.json")) ||
           !write(upgraded.root.filePath("data/world"),sentinel)) return 127;
        QByteArray output;
        const auto code=child(upgraded.root.filePath("active/bin/Wither.exe"),
            {"--portable-data",upgraded.root.filePath("data"),"--owned-update-ui-lab","normal"},90000,&output);
        std::fwrite(output.constData(),1,size_t(output.size()),stdout);
        if(code!=0){std::fprintf(stderr,"Installer-owned old Qt exit %d\n",code);return 128;}
        const auto file=upgraded.root.filePath("handoff/result.json");
        QElapsedTimer clock;clock.start();
        while(clock.elapsed()<70000 && !QFileInfo::exists(file)) QThread::msleep(25);
        const auto result=QJsonDocument::fromJson(read(file)).object();
        const auto old=result.value("old").toString().toULongLong(),next=result.value("new").toString().toULongLong();
        if(result.value("status")!="started-new" || result.value("oldExit").toInteger(-1)!=0 || !old || !next || old==next ||
           LauncherRollbackLab::treeDigest(upgraded.root.filePath("backup"))!=owner.baseline ||
           read(upgraded.root.filePath("data/world"))!=sentinel || !verifyBootPid(upgraded,next)) {
            std::fprintf(stderr,"Installer-owned worker outcome: %s\n",read(file).constData());return 129;
        }
        std::printf("PASS installer-created owned install, first update via QML arrow: old Qt PID %llu closed cleanly, stable launched new Qt PID %llu, previous tree retained.\n",
                    static_cast<unsigned long long>(old),static_cast<unsigned long long>(next));
    }
    std::puts("5/5 installer-owned tests: out of scope, occupied, tampered, clean stable boot, and first normal-close update.");
    return 0;
}


int runOneClick(const QStringList &args) {
    const auto ui=QFileInfo(args[2]).absoluteFilePath(), anchor=QFileInfo(args[3]).absoluteFilePath();
    const auto worker=QFileInfo(args[4]).absoluteFilePath(), archive=QFileInfo(args[5]).absoluteFilePath();
    const auto manifest=QFileInfo(args[6]).absoluteFilePath();
    const auto key=read(args[7]);
    if(key.size()!=91 || !QFileInfo(archive).isFile() || read(manifest).isEmpty()) return 100;
    {
        QTemporaryDir foreign(QDir::temp().filePath("Wither-foreign-ui-XXXXXX"));
        if(!foreign.isValid() || child(ui,{"--portable-data",foreign.path(),"--owned-update-ui-lab","normal"},10000)!=168)
            return 101;
        std::puts("PASS unowned UI lab data root rejected.");
    }
    for(const auto scenario:{QStringLiteral("normal"),QStringLiteral("draft"),QStringLiteral("tamper"),
                             QStringLiteral("blocked"),QStringLiteral("crash")}) {
        Case fixture;
        // The exact old Qt UI process runs out of active, the directory later renamed by the worker.
        const auto old=fixture.root.filePath("active/bin/Wither.exe");
        if(!fixture.init(ui,anchor,false) ||
           !QFile::copy(worker,fixture.root.filePath(WitherRecovery::workerName)) ||
           !WitherRecovery::provision(fixture.root.path(),key) || !fixture.root.mkdir("feed") ||
           !QFile::copy(archive,fixture.root.filePath("feed/Wither.zip")) ||
           !QFile::copy(manifest,fixture.root.filePath("feed/manifest.json"))) return 102;
        const auto baseline=LauncherRollbackLab::treeDigest(fixture.root.filePath("active"));
        QByteArray stdoutText;
        const auto status=child(old,{"--portable-data",fixture.root.filePath("data"),"--owned-update-ui-lab",scenario},
                               90000,&stdoutText);
        std::fwrite(stdoutText.constData(),1,size_t(stdoutText.size()),stdout);
        if(scenario=="crash" ? status!=74 && status!=-2 : status!=0) {
            std::fprintf(stderr,"UI scenario %s exited %d\n",qPrintable(scenario),status);return 103;
        }
        if(read(fixture.root.filePath("data/world"))!=sentinel) return 104;
        if(scenario=="tamper" || scenario=="blocked") {
            if(!fixture.journalAbsent() || QFileInfo::exists(fixture.root.filePath("backup")) ||
               QFileInfo::exists(fixture.root.filePath("handoff")) ||
               LauncherRollbackLab::treeDigest(fixture.root.filePath("active"))!=baseline) return 105;
            continue;
        }
        const auto path=fixture.root.filePath("handoff/result.json");
        QElapsedTimer clock;clock.start();
        while(clock.elapsed()<70000 && !QFileInfo::exists(path)) QThread::msleep(25);
        const auto result=QJsonDocument::fromJson(read(path)).object();
        if(scenario=="crash") {
            const auto code=result.value("oldExit").toInteger(-1);
            if(result.value("status")!="refused-close" || code<=0 || code==STILL_ACTIVE || !fixture.journalAbsent() ||
               QFileInfo::exists(fixture.root.filePath("backup")) ||
               LauncherRollbackLab::treeDigest(fixture.root.filePath("active"))!=baseline) {
                std::fprintf(stderr,"Crash worker witness: %s\n",read(path).constData());return 107;
            }
            std::printf("PASS old Qt exited abnormally (Windows code %lld) after arming and close receipt; worker refused all runtime mutation.\n",static_cast<long long>(code));
            continue;
        }
        const auto prior=result.value("old").toString().toULongLong(),next=result.value("new").toString().toULongLong();
        if(result.value("status")!="started-new" || !prior || !next || prior==next ||
           !QFileInfo::exists(fixture.root.filePath(WitherRecovery::commitName)) ||
           LauncherRollbackLab::treeDigest(fixture.root.filePath("backup"))!=baseline || !verifyBootPid(fixture,next)) {
            std::fprintf(stderr,"Owned worker outcome in %s: %s\n",qPrintable(scenario),read(path).constData());return 106;
        }
        std::printf("PASS %s: old Qt PID %llu exited normally, stable entry launched distinct Qt PID %llu; world and old tree preserved.\n",
                    qPrintable(scenario),static_cast<unsigned long long>(prior),static_cast<unsigned long long>(next));
    }
    std::puts("6/6 owned close/update scenarios: unowned, normal, draft, tampered, blocked, abnormal exit.");
    return 0;
}

int runGenerationLanes(const QString &anchor) {
    using namespace LauncherRollbackLab;
    const auto runner=QCoreApplication::applicationFilePath();
    Case fixture;
    if(!fixture.init(runner,anchor) || !fixture.stage(runner)) return 160;
    const auto owner=WitherRecovery::open(fixture.root.path());
    if(!owner.pin) return 161;
    const auto check=[&](const QString &path,const QString &id){return WitherRecovery::recheck(owner,path,id);};
    const auto plan=[&](const QDir &lane,const QByteArray &baseline,const QString &v) {
        return Plan{v,QUuid::createUuid().toString(QUuid::WithoutBraces),baseline,treeDigest(lane.filePath("candidate"))};
    };
    const auto first=plan(fixture.root,owner.baseline,"0.31.0");
    const auto approved=[](const Plan &){return true;}; // Engine only; no release approval is asserted by this fixture.
    if(beginChecked(owner.root,owner.owner,first,{},check)!=Result::Promoted ||
       confirmChecked(owner.root,owner.owner,first,check,approved)!=Result::Committed) return 162;
    const auto sourceIntent=read(fixture.root.filePath("intent.json"));
    const auto sourceDecision=read(fixture.root.filePath("decision.json"));
    const auto firstRetained=[&]{
        return !sourceIntent.isEmpty() && !sourceDecision.isEmpty() &&
          read(fixture.root.filePath("intent.json"))==sourceIntent && read(fixture.root.filePath("decision.json"))==sourceDecision &&
          treeDigest(fixture.root.filePath("backup"))==owner.baseline &&
          read(fixture.root.filePath("data/world"))==sentinel;
    };
    const auto setup=[&](const char *id,const QByteArray &label){
        const auto relative=QStringLiteral("generations/")+QLatin1String(id)+"/candidate/bin";
        return fixture.root.mkpath(relative) && QFile::copy(runner,fixture.root.filePath(relative+"/Wither.exe")) &&
            write(fixture.root.filePath(relative+"/version"),label);
    };
    if(recoverChecked(owner.root,owner.owner,first.newDigest,check,approved,2)!=Result::Conflict ||
       QFileInfo::exists(fixture.root.filePath("generations")) ||
       recoverChecked(owner.root,owner.owner,first.newDigest,check,approved,0)!=Result::Conflict) return 163;
    std::puts("PASS absent or invalid generation refusal creates no directory or record.");
    if(!setup("2","second")) return 164;
    const QDir secondLane(fixture.root.filePath("generations/2"));
    const auto second=plan(secondLane,first.newDigest,"0.31.1");
    if(beginChecked(owner.root,owner.owner,second,{},check,2)!=Result::Promoted ||
       confirmChecked(owner.root,owner.owner,second,check,approved,{},2)!=Result::Committed ||
       recoverChecked(owner.root,owner.owner,second.oldDigest,check,approved,2)!=Result::Committed ||
       treeDigest(secondLane.filePath("backup"))!=first.newDigest || !firstRetained()) return 165;
    std::puts("PASS generation 2 journals and fallback remain separate from generation 1.");
    if(!fixture.root.mkpath("generations/4") ||
       !QFile::copy(secondLane.filePath("intent.json"),fixture.root.filePath("generations/4/intent.json")) ||
       recoverChecked(owner.root,owner.owner,second.oldDigest,check,approved,4)!=Result::Conflict ||
       QFileInfo::exists(fixture.root.filePath("generations/4/decision.json"))) return 166;
    std::puts("PASS copied generation-2 journal will not authorize a different lane.");
    if(!setup("3","third")) return 167;
    const QDir thirdLane(fixture.root.filePath("generations/3"));
    const auto third=plan(thirdLane,second.newDigest,"0.31.2");
    if(beginChecked(owner.root,owner.owner,third,{},check,3)!=Result::Promoted ||
       recoverChecked(owner.root,owner.owner,third.oldDigest,check,approved,3)!=Result::RolledBack ||
       treeDigest(fixture.root.filePath("active"))!=second.newDigest ||
       treeDigest(thirdLane.filePath("rejected"))!=third.newDigest ||
       treeDigest(secondLane.filePath("backup"))!=first.newDigest || !firstRetained()) return 168;
    std::puts("PASS uncommitted generation 3 recovers generation 2 without rewriting earlier fallbacks, journals or world. 4/4 lane cases.");
    return 0;
}

int runSelectors(const QStringList &args) {
    using namespace LauncherRollbackLab;
    const auto anchor=QFileInfo(args[2]).absoluteFilePath(), archive=QFileInfo(args[3]).absoluteFilePath();
    const auto manifest=QFileInfo(args[4]).absoluteFilePath(), runner=QCoreApplication::applicationFilePath();
    const auto key=read(args[5]);
    if(key.size()!=91 || !QFileInfo(archive).isFile() || read(manifest).isEmpty()) return 170;
    const auto cut=[&](const Case &f,const char *edge) {
        return child(runner,{"--selector-cut",f.root.path(),archive,manifest,QLatin1String(edge)},90000);
    };
    Case fresh, before, interrupted, committed;
    if(!fresh.init(runner,anchor,true,key) || !before.init(runner,anchor,true,key) ||
       !interrupted.init(runner,anchor,true,key) || !committed.init(runner,anchor,true,key)) return 171;
    const auto verify=[&](const Case &f){return recoverGenerationSelectorFixture(WitherRecovery::open(f.root.path()));};
    if(verify(fresh)!=Result::NotStarted || cut(before,"before")!=181 || verify(before)!=Result::NotStarted ||
       QFileInfo::exists(before.root.filePath(".selector-accepted")) ||
       read(before.root.filePath("active/bin/version"))!="old") return 172;
    std::puts("PASS pending pointer persisted before intent without selecting the candidate.");
    if(cut(interrupted,"receipt")!=182 || !QFileInfo::exists(interrupted.root.filePath(".selector-accepted")) ||
       verify(interrupted)!=Result::RolledBack || read(interrupted.root.filePath("active/bin/version"))!="old" ||
       read(interrupted.root.filePath("data/world"))!=sentinel) return 173;
    std::puts("PASS signed approval interrupted before durable decision restores the previous tree.");
    if(cut(committed,"decision")!=183 || verify(committed)!=Result::Committed || verify(committed)!=Result::Committed ||
       read(committed.root.filePath("data/world"))!=sentinel) return 174;
    const auto stable=treeDigest(committed.root.filePath("active"));
    const auto pending=read(committed.root.filePath(".selector-pending"));
    const auto backup=treeDigest(committed.root.filePath("generations/2/backup"));
    std::puts("PASS durable decision beats interrupted writer, selects exact signed Qt first-frame receipt twice.");
    if(!write(before.root.filePath(".selector-pending"),pending) || verify(before)!=Result::Conflict ||
       !QFileInfo::exists(before.root.filePath("generations/2/candidate")) ||
       QFileInfo::exists(before.root.filePath("generations/2/intent.json")) ||
       treeDigest(before.root.filePath("active"))!=WitherRecovery::open(before.root.path()).baseline) return 175;
    std::puts("PASS copied sealed pointer from a different native root is refused before mutating.");
    const auto acceptedPath=committed.root.filePath(".selector-accepted");
    auto invalid=read(acceptedPath);
    if(invalid.size()<32) return 176;
    invalid[invalid.size()/2]=char(invalid.at(invalid.size()/2)^1);
    if(!write(acceptedPath,invalid) || verify(committed)!=Result::Conflict || read(acceptedPath)!=invalid ||
       treeDigest(committed.root.filePath("active"))!=stable ||
       treeDigest(committed.root.filePath("generations/2/backup"))!=backup ||
       read(committed.root.filePath("data/world"))!=sentinel) return 177;
    std::puts("PASS forged accepted pointer is refused with no runtime/profile writes. 5/5 selector cases.");
    return 0;
}

int runTwoSigned(const QStringList &args) {
    using namespace LauncherRollbackLab;
    const auto anchor=QFileInfo(args[2]).absoluteFilePath(); const auto key=read(args[3]);
    const auto first=QFileInfo(args[4]).absoluteFilePath(), firstManifest=QFileInfo(args[5]).absoluteFilePath();
    const auto second=QFileInfo(args[6]).absoluteFilePath(), secondManifest=QFileInfo(args[7]).absoluteFilePath();
    const auto runner=QCoreApplication::applicationFilePath(), initial=QFileInfo(args[8]).canonicalFilePath();
    const auto baselineVersion=args.size()==10?args[9]:QStringLiteral("0.1.98");
    if(key.size()!=91 || read(firstManifest).isEmpty() || read(secondManifest).isEmpty() ||
       !PackFiles::plainDirectoryTree(initial) || !QFileInfo(QDir(initial).filePath("bin/Wither.exe")).isFile()) return 190;
    const auto seed=[&](const Case &f){
        if(!f.tmp.isValid() || !QFile::copy(anchor,f.entry)) return false;
        const QDir origin(initial), target(f.root.filePath("active"));
        for(const auto *name:{"bin","demo","plugins","qml","translations"}) {
            const auto part=origin.filePath(name);
            const QFileInfo info(part);
            if(!info.exists() && !PackFiles::redirected(info)) continue;
            if(!PackFiles::plainDirectoryTree(part) || !target.mkpath(QLatin1String(name))) return false;
            QDirIterator visit(part,QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System,QDirIterator::Subdirectories);
            while(visit.hasNext()){
                const auto source=visit.next();
                const auto info=visit.fileInfo();
                const auto relative=origin.relativeFilePath(source);
                if(!PackFiles::plain(relative) || PackFiles::redirected(info)) return false;
                const auto dest=target.filePath(relative);
                if(info.isDir()) {
                    if(!target.mkpath(relative)) return false;
                }else if(!info.isFile() || !target.mkpath(QFileInfo(relative).path()) || !QFile::copy(source,dest)) return false;
            }
        }
        return true;
    };
    const auto source=[&](const Case &f,const QString &archive,const QString &manifest,const char *edge,quint32 n) {
        return child(runner,{"--selector-cut-v2",f.root.path(),archive,manifest,QLatin1String(edge),QString::number(n)},105000);
    };
    const auto boot=[&](const Case &fixture,const QString &dir) {
        QByteArray token;
        if(child(runner,{"--selector-boot-v2",fixture.root.path()},65000,&token)!=0 ||
           !token.startsWith("WITHER_BOOT ")) return false;
        return verifyBootPid(fixture,token.mid(12).trimmed().toULongLong(),dir);
    };
    for(const bool interrupt:{false,true}) {
        Case fixture;
        QTemporaryDir external(QDir::temp().filePath(QStringLiteral("Wither-profile-drill-XXXXXX")));
        const auto dir=QFileInfo(external.path()).canonicalFilePath();
        const auto save=QDir(dir).filePath("existing-world");
        if(!external.isValid() || !write(save,sentinel) ||
           !seed(fixture) || !WitherRecovery::provision(fixture.root.path(),key,dir,baselineVersion) || !bootReal(fixture,dir)) return 191;
        const auto owner=WitherRecovery::open(fixture.root.path());
        if(!owner.pin || owner.dataRoot!=dir ||
           source(fixture,first,firstManifest,"decision",2)!=183 || !boot(fixture,dir)) return 192;
        const auto firstDigest=treeDigest(fixture.root.filePath("active"));
        const auto priorFallback=treeDigest(fixture.root.filePath("generations/2/backup"));
        const auto accepted=fixture.root.filePath(".selector-current");
        const auto acceptedBytes=read(accepted);
        if(firstDigest.size()!=32 || priorFallback!=owner.baseline || acceptedBytes.size()<32 ||
           read(save)!=sentinel || !WitherRecovery::recheck(owner,owner.root,owner.owner)) return 193;
        if(!interrupt) {
            if(source(fixture,first,firstManifest,"none",3)!=185 || QFileInfo::exists(fixture.root.filePath("generations/3")))
                return 194;
            auto modified=acceptedBytes;
            modified[modified.size()/2]=char(modified.at(modified.size()/2)^1);
            if(!write(accepted,modified) || source(fixture,second,secondManifest,"none",3)!=185 ||
               QFileInfo::exists(fixture.root.filePath("generations/3")) || treeDigest(fixture.root.filePath("active"))!=firstDigest ||
               read(save)!=sentinel || !write(accepted,acceptedBytes)) return 195;
            std::puts("PASS stale signed replay and changed preceding generation proof refused before writes.");
        }
        const auto ec=source(fixture,second,secondManifest,interrupt?"receipt":"decision",3);
        if(ec!=(interrupt?182:183) || !boot(fixture,dir) || read(save)!=sentinel ||
           !WitherRecovery::recheck(owner,owner.root,owner.owner) || read(accepted)!=acceptedBytes || QFileInfo::exists(fixture.root.filePath("data")) ||
           treeDigest(fixture.root.filePath("generations/2/backup"))!=priorFallback) {
            std::fprintf(stderr,"Second update returned %d (interrupt=%d)\n",ec,int(interrupt));
            return 196;
        }
        const auto now=treeDigest(fixture.root.filePath("active"));
        if(interrupt){
            if(now!=firstDigest || QFileInfo::exists(fixture.root.filePath(".selector-3-current")) ||
               treeDigest(fixture.root.filePath("generations/3/rejected")).size()!=32) return 197;
            std::puts("PASS second signed update interrupted after actual frame but before commit; bootstrap restored and started first Qt runtime with original external profile.");
        }else{
            if(now.size()!=32 || now==firstDigest || treeDigest(fixture.root.filePath("generations/3/backup"))!=firstDigest ||
               read(fixture.root.filePath(".selector-3-current")).size()<32) return 198;
            if(recoverGenerationSelectorFixture(WitherRecovery::open(owner.root),2)!=Result::Conflict ||
               !boot(fixture,dir) || read(save)!=sentinel) return 199;
            std::puts("PASS two distinct signed native Qt releases committed and started in order; old baseline selection refused, both fallbacks and original external profile retained.");
        }
    }
    std::puts("4/4 two-generation checks: stale replay, modified prior seal, two signed transitions, interrupted second and restart.");
    return 0;
}

int runApproved(const QStringList &args) {
    // All installer writes below are still keyed to a random DPAPI-owned disposable copy.
    const auto anchor=QFileInfo(args[2]).absoluteFilePath(), archive=QFileInfo(args[3]).absoluteFilePath();
    const auto manifest=QFileInfo(args[4]).absoluteFilePath();
    const auto key=read(args[5]);
    const auto runner=QCoreApplication::applicationFilePath();
    if(key.size()!=91 || !QFileInfo(archive).isFile() || read(manifest).isEmpty()) return 80;
    const auto install=[&](const Case &fixture,const QString &zip,const char *edge) {
        return child(runner,{"--approved-cut",fixture.root.path(),zip,manifest,QLatin1String(edge)},60000);
    };
    {
        Case fixture;
        auto wrong=key;wrong[90]=char(wrong.at(90)^1);
        if(!fixture.init(runner,anchor,true,wrong) || install(fixture,archive,"0")!=85 ||
           !fixture.journalAbsent() || QFileInfo::exists(fixture.root.filePath("candidate")) ||
           !write(fixture.root.filePath("tampered.zip"),"different byte sequence")) return 81;
        Case valid;
        if(!valid.init(runner,anchor,true,key) || install(valid,fixture.root.filePath("tampered.zip"),"0")!=85 ||
            !valid.journalAbsent() || QFileInfo::exists(valid.root.filePath("candidate")) ||
            read(valid.root.filePath("data/world"))!=sentinel) return 82;
        std::puts("PASS wrong release pin and mismatched archive refused before candidate or journal writes.");
    }
    {
        Case fixture;
        if(!fixture.init(runner,anchor,true,key) || install(fixture,archive,"1")!=92 ||
           !QFileInfo::exists(fixture.root.filePath(WitherRecovery::commitName)) ||
           QFileInfo::exists(fixture.root.filePath("decision.json")) ||
           child(fixture.entry)!=0 || !waitBoot(fixture.root)) return 83;
        std::puts("PASS worker killed after sealed first-frame receipt but before commit: next boot rolled back.");
    }
    Case promoted;
    if(!promoted.init(runner,anchor,true,key) || install(promoted,archive,"2")!=93 ||
       !QFileInfo::exists(promoted.root.filePath("decision.json")) ||
       !QFileInfo::exists(promoted.root.filePath(WitherRecovery::commitName))) return 84;
    const auto ownership=WitherRecovery::open(promoted.root.path());
    const auto newDigest=LauncherRollbackLab::treeDigest(promoted.root.filePath("active"));
    const auto backup=LauncherRollbackLab::treeDigest(promoted.root.filePath("backup"));
    if(!ownership.pin || newDigest.size()!=32 || backup!=ownership.baseline || newDigest==backup) return 86;
    if(!bootReal(promoted) || read(promoted.root.filePath("data/world"))!=sentinel) return 87;
    std::puts("PASS killed immediately after durable commit: stable boot launched signed real Qt executable in owned user data; previous tree retained.");
    const auto proofPath=promoted.root.filePath(WitherRecovery::commitName);
    const auto sealed=read(proofPath);
    auto modified=sealed;modified[modified.size()/2]=char(modified.at(modified.size()/2)^1);
    if(!write(proofPath,modified) || child(promoted.entry)!=23 ||
       LauncherRollbackLab::treeDigest(promoted.root.filePath("active"))!=newDigest ||
       LauncherRollbackLab::treeDigest(promoted.root.filePath("backup"))!=backup) return 88;
    std::puts("PASS tampered commit receipt refused; active and backup remained intact.");
    if(!write(proofPath,sealed) || !write(promoted.root.filePath("active/bin/qt.conf"),"altered runtime") ||
       child(promoted.entry)!=23 || LauncherRollbackLab::treeDigest(promoted.root.filePath("backup"))!=backup ||
       read(promoted.root.filePath("data/world"))!=sentinel) return 89;
    std::puts("PASS changed committed runtime refused; rollback tree and data untouched. 6/6 approved commit cases.");
    return 0;
}


}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    if(args.size()==5 && args[1]=="--external-profile-setup-lab") return runExternalProfileInstaller(args[2],args[3],args[4]);
    if(args.size()==3 && args[1]=="--external-profile-setup-lab") return runExternalProfileInstaller(args[2]);
    if(args.size()==5 && args[1]=="--real-setup-lab") return runInstaller(args);
    if(args.size()==8 && args[1]=="--one-click-close") return runOneClick(args);
    if(args.size()==3 && args[1]=="--generation-lanes") return runGenerationLanes(args[2]);
    if(args.size()==6 && args[1]=="--generation-selectors") return runSelectors(args);
    if(args.size()==6 && args[1]=="--selector-cut") {
        const auto owner=WitherRecovery::open(args[2]);
        WitherRecovery::runGenerationSelectorFixture(owner,read(args[4]),QUrl::fromLocalFile(args[3]),[&](Edge point){
            if(args[5]=="before" && point==Edge::BeforeIntent) ExitProcess(181);
            if(args[5]=="receipt" && point==Edge::AfterApprovalReceipt) ExitProcess(182);
            if(args[5]=="decision" && point==Edge::AfterCommitDecision) ExitProcess(183);
        });
        return 184;
    }
    if((args.size()==9 || args.size()==10) && args[1]=="--two-signed-updates") return runTwoSigned(args);
    if(args.size()==7 && args[1]=="--selector-cut-v2") {
        const auto owner=WitherRecovery::open(args[2]);
        const auto result=WitherRecovery::runGenerationSelectorFixture(owner,read(args[4]),QUrl::fromLocalFile(args[3]),[&](Edge point){
            if(args[5]=="receipt" && point==Edge::AfterApprovalReceipt) ExitProcess(182);
            if(args[5]=="decision" && point==Edge::AfterCommitDecision) ExitProcess(183);
        },args[6].toUInt());
        return result==Result::Conflict?185:result==Result::Committed?0:184;
    }
    if(args.size()==3 && args[1]=="--selector-boot-v2") {
        const auto owner=WitherRecovery::open(args[2]);
        if(!owner.pin || !owner.dataPin || owner.dataRoot==QDir(owner.root).filePath("data")) return 201;
        const QDir root(owner.root);
        const quint32 selected=QFileInfo::exists(root.filePath(".selector-3-pending")) ||
            QFileInfo::exists(root.filePath("generations/3")) ? 3 : 2;
        qint64 pid=0;
        const auto outcome=WitherRecovery::recoverGenerationSelectorFixture(owner,selected,[&](const QString &image,const QString &profile){
            QProcess app;app.setProgram(image);app.setWorkingDirectory(QFileInfo(image).absolutePath());
            app.setArguments({"--portable-data",profile});
            return app.startDetached(&pid) && pid>0;
        });
        if(outcome!=Result::Committed && !(selected==3 && outcome==Result::RolledBack)) return 202;
        if(pid<=0) return 204;
        std::printf("WITHER_BOOT %lld\n",static_cast<long long>(pid));return 0;
    }
    if(args.size()==6 && args[1]=="--approved") return runApproved(args);
    if(args.size()==6 && args[1]=="--approved-cut") {
        const auto ownership=WitherRecovery::open(args[2]);
        if(!ownership.pin) return 90;
        using namespace LauncherRollbackLab;
        const auto result=WitherRecovery::installApproved(ownership,read(args[4]),QUrl::fromLocalFile(args[3]),[&](Edge point){
            if(args[5]=="1" && point==Edge::AfterApprovalReceipt) ExitProcess(92);
            if(args[5]=="2" && point==Edge::AfterCommitDecision) ExitProcess(93);
        });
        return result==Result::Conflict?85: result==Result::Committed?0:94;
    }
    if(args.size()==3 && args[1]=="--portable-data") {
        const QFileInfo self(QCoreApplication::applicationFilePath());
        auto parent=QDir(self.absolutePath());
        if(!parent.cdUp() || !parent.cdUp()) return 40;
        const auto owner=WitherRecovery::open(parent.path());
        if(!owner.pin || owner.root!=parent.path() ||
           QDir::cleanPath(args[2])!=parent.filePath("data")) return 41;
        return write(bootPath(parent),read(QDir(self.absolutePath()).filePath("version")))?0:42;
    }
    if(args.size()==4 && args[1]=="--cut") {
        const auto owner=WitherRecovery::open(args[2]);
        const auto hookAt=args[3].toInt();
        if(!owner.pin) return 50;
        const QDir root(owner.root);
        const Plan plan{"0.31.170",QUuid::createUuid().toString(QUuid::WithoutBraces),
            owner.baseline,LauncherRollbackLab::treeDigest(root.filePath("candidate"))};
        return LauncherRollbackLab::beginChecked(root.path(),owner.owner,plan,[&](Edge edge){
            if(int(edge)==hookAt) ExitProcess(91); // Kill the writer while the journal lock is held.
        },[&](const QString &p,const QString &i){return WitherRecovery::recheck(owner,p,i);})==Result::Promoted?0:51;
    }
    if(args.size()!=2) return 60;
    const auto runner=QCoreApplication::applicationFilePath(), anchor=QFileInfo(args[1]).absoluteFilePath();
    int cases=0;
    {
        Case fixture;
        if(!fixture.init(runner,anchor) || child(fixture.entry)!=0 || !waitBoot(fixture.root) || !fixture.journalAbsent()) return 61;
        ++cases;
    }
    for(const auto cut:{Edge::AfterIntent,Edge::AfterOldMove,Edge::AfterNewMove,Edge::AfterAwaiting}) {
        Case fixture;
        if(!fixture.init(runner,anchor) || !fixture.stage(runner) ||
           child(runner,{"--cut",fixture.root.path(),QString::number(int(cut))})!=91 ||
           !QFileInfo::exists(fixture.root.filePath("intent.json"))) return 62;
        const auto owner=WitherRecovery::open(fixture.root.path());
        if(!owner.pin || child(fixture.entry)!=0 || !waitBoot(fixture.root) ||
           LauncherRollbackLab::treeDigest(fixture.root.filePath("active"))!=owner.baseline ||
           QFileInfo::exists(fixture.root.filePath("backup"))) {
            std::fprintf(stderr,"Recovery failed after cut %d.\n",int(cut));return 63;
        }
        if(!QFile::remove(bootPath(fixture.root)) || child(fixture.entry)!=0 || !waitBoot(fixture.root)) return 64;
        std::printf("PASS crash cut %d recovered and launched old copy twice; world marker unchanged.\n",int(cut));
        ++cases;
    }
    {
        Case origin, foreign;
        if(!origin.init(runner,anchor) || !foreign.init(runner,anchor,false) ||
           child(foreign.entry)!=21 || !foreign.journalAbsent() || QFileInfo::exists(bootPath(foreign.root))) return 65;
        if(!QFile::copy(origin.root.filePath(WitherRecovery::ownerName),foreign.root.filePath(WitherRecovery::ownerName)) ||
           child(foreign.entry)!=21 || !foreign.journalAbsent() || QFileInfo::exists(bootPath(foreign.root))) return 66;
        cases+=2;
    }
    {
        Case fixture;
        if(!fixture.init(runner,anchor) || !write(fixture.root.filePath("active/bin/version"),"tampered") ||
           child(fixture.entry)!=23 || !fixture.journalAbsent() ||
           QFileInfo::exists(bootPath(fixture.root)) || read(fixture.root.filePath("data/world"))!=sentinel) return 67;
        ++cases;
    }
    {
        Case fixture;
        if(!fixture.init(runner,anchor) || !fixture.stage(runner) ||
           child(runner,{"--cut",fixture.root.path(),QString::number(int(Edge::AfterNewMove))})!=91) return 68;
        const auto backup=LauncherRollbackLab::treeDigest(fixture.root.filePath("backup"));
        if(!write(fixture.root.filePath("active/bin/version"),"tampered") || child(fixture.entry)!=23 ||
           backup!=LauncherRollbackLab::treeDigest(fixture.root.filePath("backup")) ||
           read(fixture.root.filePath("active/bin/version"))!="tampered" ||
           QFileInfo::exists(bootPath(fixture.root)) || read(fixture.root.filePath("data/world"))!=sentinel) return 69;
        ++cases;
    }
    {
        Case fixture;
        if(!fixture.init(runner,anchor) || child(fixture.entry,{fixture.root.path()})!=20) return 70;
        QLockFile held(fixture.root.filePath("entry.lock"));
        if(!held.tryLock(0) || child(fixture.entry)!=22 || !fixture.journalAbsent() ||
           QFileInfo::exists(bootPath(fixture.root))) return 71;
        cases+=2;
    }
    std::printf("%d/11 stable entry cases; no production path, registry, networking or installer.\n",cases);
    return cases==11?0:72;
}

