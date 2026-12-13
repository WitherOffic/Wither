#include "../src/launcherrollbacklab.h"
#include "../src/packfiles.h"
#include "../src/launcherupdatestage.h"
#include "../src/contenttransfer.h"
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QSettings>
#include "../src/ownedpackcatalog.h"
#include <QUuid>
#include <cstdio>
#include <cstdlib>
#include <tuple>
#include <windows.h>
#include <QScopeGuard>
#include "updatehandofflab.h"
#include "portableownershiplab.h"

using namespace LauncherRollbackLab;

namespace {
QString token() {return QUuid::createUuid().toString(QUuid::WithoutBraces);}
bool write(const QString &path,const QByteArray &content,QIODevice::OpenMode mode=QIODevice::NewOnly) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly|mode) && f.write(content)==content.size() && f.flush();
}
QByteArray read(const QString &path) {
    QFile f(path);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
}
int resultCode(Result r) {return 100+int(r);}
QProcess::CreateProcessArgumentModifier noWindow() {
    return [](QProcess::CreateProcessArguments *args){args->flags|=CREATE_NO_WINDOW;};
}

struct Case {
    QTemporaryDir dir{QDir::temp().filePath(QStringLiteral("WitherCC-rollback-lab-XXXXXX"))};
    QString owner=token();
    Plan plan{"0.1.99",token(),{},{}};
    explicit Case(bool stubs=true) {
        if(!dir.isValid() || !write(path("lab-owner"),owner.toLatin1()) ||
           !write(path("user-state-sentinel"),"do not touch this test marker")) std::abort();
        if(!stubs) return;
        if(!QDir(dir.path()).mkpath("active/bin") || !QDir(dir.path()).mkpath("candidate/bin") ||
           !write(path("active/bin/Wither.stub"),"known old executable") ||
           !write(path("active/bin/Qt6Core.stub"),"old dependency bytes") ||
           !write(path("candidate/bin/Wither.stub"),"known new executable") ||
           !write(path("candidate/bin/Qt6Core.stub"),"new dependency bytes") || !capture()) std::abort();
    }
    bool capture() {
        plan.oldDigest=treeDigest(path("active"));
        plan.newDigest=treeDigest(path("candidate"));
        return plan.oldDigest.size()==32 && plan.newDigest.size()==32 && plan.oldDigest!=plan.newDigest;
    }
    QString path(const QString &n) const {return QDir(dir.path()).filePath(n);}
    bool oldIsActive() const {
        return treeDigest(path("active"))==plan.oldDigest &&
            !QFileInfo::exists(path("backup")) &&
            read(path("user-state-sentinel"))=="do not touch this test marker";
    }
    bool newIsActive() const {
        return treeDigest(path("active"))==plan.newDigest &&
            treeDigest(path("backup"))==plan.oldDigest &&
            !QFileInfo::exists(path("candidate")) &&
            read(path("user-state-sentinel"))=="do not touch this test marker";
    }
    QString decisionReason() const {
        return QJsonDocument::fromJson(read(path("decision.json"))).object().value("reason").toString();
    }
    QStringList workerArgs(const char *action,Edge cut) const {
        return {"--test-worker",QLatin1String(action),dir.path(),owner,plan.version,plan.nonce,
            QString::fromLatin1(plan.oldDigest.toHex()),QString::fromLatin1(plan.newDigest.toHex()),QString::number(int(cut))};
    }
};

int startSelf(const QStringList &args,int timeout=5000) {
    QProcess proc;
    proc.setCreateProcessArgumentsModifier(noWindow());
    proc.start(QCoreApplication::applicationFilePath(),args,QIODevice::ReadOnly);
    if(!proc.waitForStarted(3000)) return -1;
    if(!proc.waitForFinished(timeout)) {proc.kill();proc.waitForFinished(3000);return -2;}
    return proc.exitCode();
}

Result testStartup(Case &c,const QString &scenario) {
    QProcess proc;
    proc.setCreateProcessArgumentsModifier(noWindow());
    proc.start(QCoreApplication::applicationFilePath(),
        {"--test-readiness",scenario,c.plan.nonce,c.plan.version},QIODevice::ReadOnly);
    if(!proc.waitForStarted(3000)) return Result::Error;
    if(!proc.waitForFinished(scenario=="hang"?350:4000)) {
        proc.kill();
        if(!proc.waitForFinished(4000)) return Result::Error;
        return fail(c.dir.path(),c.owner,Failure::TimedOut);
    }
    if(proc.exitStatus()!=QProcess::NormalExit || proc.exitCode()!=0)
        return fail(c.dir.path(),c.owner,Failure::EarlyExit);
    const auto bytes=proc.readAllStandardOutput();
    const auto json=bytes.size()<=256?QJsonDocument::fromJson(bytes).object():QJsonObject{};
    if(json.size()!=2) return fail(c.dir.path(),c.owner,Failure::UntrustedReady);
    return confirm(c.dir.path(),c.owner,{json.value("version").toString(),json.value("nonce").toString()});
}

bool clonePreview(const QString &source,const QString &target) {
    if(!PackFiles::plainDirectoryTree(source) || QFileInfo::exists(target) || !QDir().mkdir(target)) return false;
    const QDir origin(source),output(target);
    QDirIterator entries(source,QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot,QDirIterator::Subdirectories);
    const QSet<QString> folders{"bin","plugins","qml","translations","demo"};
    qint64 left=512LL*1024*1024;
    int count=0;
    while(entries.hasNext()) {
        const auto file=entries.next();
        const auto info=entries.fileInfo();
        const auto local=origin.relativeFilePath(file);
        if(!folders.contains(local.section('/',0,0)) || PackFiles::redirected(info) || ++count>4096) return false;
        const auto dest=output.filePath(local);
        if(info.isDir()) {
            if(!output.mkpath(local)) return false;
        } else {
            if(!info.isFile() || info.size()<0 || info.size()>left ||
               !output.mkpath(local.section('/',0,-2)) || !QFile::copy(file,dest)) return false;
            left-=info.size();
        }
    }
    return count>100;
}

// A QProcess-owned pipe and handle are used throughout; never resolve or terminate a PID from the proof.
template<class Scope>
Result superviseApp(Scope &c,const QDir &fixture,const QString &scenario,
                    const QString &program=QStringLiteral("Wither-ReadinessLab.exe"),const QString &existingProfile={}) {
    QProcess proc;
    proc.setCreateProcessArgumentsModifier(noWindow());
    auto env=QProcessEnvironment::systemEnvironment();
    for(const auto &key:{"QT_PLUGIN_PATH","QML2_IMPORT_PATH","QML_IMPORT_PATH","QT_DEBUG_PLUGINS"})
        env.remove(key);
    const auto bin=c.path("active/bin");
    const auto system=env.value("SystemRoot");
    if(system.isEmpty()) return Result::Error;
    env.insert("PATH",QDir::toNativeSeparators(bin)+";"+system+"\\System32;"+system);
    env.insert("QT_QPA_PLATFORM","offscreen");
    env.insert("QT_QPA_PLATFORM_PLUGIN_PATH",fixture.filePath("test-platform"));
    env.insert("QT_QUICK_BACKEND","software");
    env.insert("WITHER_READINESS_LAB_NONCE",scenario=="stale"?token():c.plan.nonce);
    env.insert("WITHER_READINESS_LAB_MODE",scenario=="silent"||scenario=="foreign"?"silent":"ready");
    proc.setProcessEnvironment(env);
    proc.setWorkingDirectory(bin);
    const auto executable=c.path("active/bin/"+program);
    const auto profile=existingProfile.isEmpty()?c.path("isolated-profile"):existingProfile;
    if(existingProfile.isEmpty()) {
        if(!QDir().mkdir(profile)) return Result::Error;
        env.remove("WITHER_READINESS_LAB_PROFILE");
    } else env.insert("WITHER_READINESS_LAB_PROFILE","checked");
    proc.setProcessEnvironment(env);
    proc.start(executable,{"--portable-data",profile,"--smoke","--library",
        c.path(scenario=="early"?"absent.json":"active/demo/instances.json")},QIODevice::ReadOnly);
    if(!proc.waitForStarted(4000)) return Result::Error;
    const auto processId=proc.processId();
    QElapsedTimer clock;
    clock.start();
    const int budget=scenario=="silent"||scenario=="foreign"?1800:8000;
    QByteArray proof;
    Failure why=Failure::TimedOut;
    while(clock.elapsed()<budget) {
        proc.waitForReadyRead(int(qMax<qint64>(1,budget-clock.elapsed())));
        proof+=proc.readAllStandardOutput();
        if(proc.state()!=QProcess::Running) {why=Failure::EarlyExit;break;}
        if(proof.size()>320 || proof.contains('\n')) {
            why=Failure::UntrustedReady;
            if(proof.size()>320 || !proof.endsWith('\n') || proof.count('\n')!=1) break;
            const auto body=QJsonDocument::fromJson(proof).object();
            if(body.size()!=4 || body.value("kind").toString()!="wither-first-frame" ||
               body.value("pid").toString()!=QString::number(processId) ||
               body.value("version").toString()!=c.plan.version ||
               body.value("nonce").toString()!=c.plan.nonce || clock.elapsed()>=budget) break;
            const auto result=confirm(c.dir.path(),c.owner,{c.plan.version,c.plan.nonce});
            if(!proc.waitForFinished(6000)) {proc.kill();proc.waitForFinished(4000);return Result::Error;}
            return proc.exitStatus()==QProcess::NormalExit && proc.exitCode()==0?result:Result::Error;
        }
    }
    if(why==Failure::EarlyExit) {
        auto error=proc.readAllStandardError().left(450).simplified();
        std::printf("  owned child exit %d %s\n",proc.exitCode(),error.constData());
        // Missing/broken test binaries are not evidence of the intended early-exit case.
        const int expected=scenario=="early"?2:scenario=="profile-broken-catalog"||scenario=="profile-future-catalog"?106:
            scenario=="profile-broken-identity"?107:0;
        if(expected && (proc.exitStatus()!=QProcess::NormalExit || proc.exitCode()!=expected)) return Result::Error;
    }
    if(proc.state()!=QProcess::NotRunning) {
        proc.kill();
        if(!proc.waitForFinished(4000)) return Result::Error;
    }
    if(proof.isEmpty() && (scenario=="ready"||scenario=="stale"||scenario=="wrong-version")) {
        const auto stderrTail=proc.readAllStandardError().right(1800);
        std::printf("  no proof; stderr: %s\n",stderrTail.constData());
    }
    return fail(c.dir.path(),c.owner,why);
}

enum class Admission { Ready, InvalidManifest, StaleReceipt, ChangedStage, CopyError };
struct StagedReceipt {
    std::shared_ptr<const LauncherUpdateStage::Prepared> stage;
    LauncherUpdateTrust::Policy policy;
    QByteArray manifest;
    QByteArray tree;
    QString version;
    QElapsedTimer age;
};

// The receipt belongs to this process and this one test run. Its age is not a
// claim that the release manifest format supports expiry or freshness metadata.
template<class Scope>
Admission admit(Scope &c,const StagedReceipt &receipt,const QByteArray &current,
                qint64 maxAgeMs,const QString &editedCopy={}) {
    const auto fresh=[&]{return receipt.age.isValid() && receipt.age.elapsed()<maxAgeMs;};
    if(!fresh()) return Admission::StaleReceipt;
    const auto release=LauncherUpdateTrust::check(current,receipt.policy);
    if(current!=receipt.manifest || release.status!=LauncherUpdateTrust::Status::Available ||
       release.release.version!=receipt.version) return Admission::InvalidManifest;
    if(!receipt.stage || !LauncherUpdateStage::intact(*receipt.stage)) return Admission::ChangedStage;
    if(!clonePreview(LauncherUpdateStage::runtimePath(*receipt.stage),c.path("candidate"))) return Admission::CopyError;
    // Controlled fixture change between copy and final validation, never in the installed app.
    if(!editedCopy.isEmpty() && !write(c.path("candidate/"+editedCopy),"changed fixture",QIODevice::Truncate))
        return Admission::CopyError;
    if(!c.capture() || c.plan.newDigest!=receipt.tree || !LauncherUpdateStage::intact(*receipt.stage))
        return Admission::ChangedStage;
    if(!fresh()) return Admission::StaleReceipt;
    c.plan.version=receipt.version;
    return Admission::Ready;
}

QByteArray readLimited(const QString &path,qint64 limit) {
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly) || f.size()<1 || f.size()>limit) return {};
    return f.read(limit+1);
}

bool seedProfile(const QDir &profile,const QString &scenario,const QString &sampleImage) {
    constexpr auto marker="Wither isolated profile v1";
    if(!QDir().mkdir(profile.path()) || !write(profile.filePath("witherscope-test-marker"),marker)) return false;
    QSettings prefs(profile.filePath("settings.ini"),QSettings::IniFormat);
    prefs.setValue("ui/guideSeen",true);
    prefs.setValue("ui/launcherSettings",QVariantMap{{"theme",3},{"memory","6"},{"memoryMode",1},{"winter",false},
                   {"timer",false},{"dnd",true},{"language",0},{"noticeSoundEnabled",false}});
    prefs.setValue("lab/unknownLegacySetting","leave unchanged");
    prefs.sync();
    if(prefs.status()!=QSettings::NoError) return false;
    auto config=profile.filePath("local-profile.json");
    if(!write(config,scenario=="profile-broken-identity"?QByteArray("{\"nickname\":"):
        QByteArray("{\"version\":1,\"nickname\":\"LabBuilder\",\"active\":true,\"skin\":\"\",\"slim\":false}"))) return false;
    const auto catalogPath=profile.filePath("pack-catalog.json");
    const auto first=QStringLiteral("50000000-0000-4000-8000-000000000001");
    const auto second=QStringLiteral("50000000-0000-4000-8000-000000000002");
    OwnedPackCatalog catalog(catalogPath);
    QJsonArray rows;
    if(!catalog.load(rows)) return false;
    rows.append(QJsonObject{{"Id",first},{"Name",QStringLiteral("Зимняя сборка")},{"Minecraft","1.20.1"},{"Loader","Vanilla"},{"MemoryMiB",6144}});
    rows.append(QJsonObject{{"Id",second},{"Name","Unmodified survival"},{"Minecraft","1.20.4"},{"Loader","Vanilla"},{"MemoryMiB",4096}});
    if(!catalog.save(rows)) return false;
    if(scenario=="profile-broken-catalog" && !write(catalogPath,"{ incomplete",QIODevice::Truncate)) return false;
    if(scenario=="profile-future-catalog" &&
       !write(catalogPath,QJsonDocument(QJsonObject{{"version",2},{"packs",rows}}).toJson(),QIODevice::Truncate)) return false;
    const QDir game(profile.filePath("instances/"+first+"/game"));
    const QString world=QStringLiteral("saves/Первый мир");
    const QByteArray minimalNbt=QByteArray::fromHex("0a00000a0004446174610000");
    if(!game.mkpath(world+"/region") || !game.mkpath("screenshots") || !game.mkpath("mods") ||
       !write(game.filePath(world+"/level.dat"),minimalNbt) ||
       !write(game.filePath(world+"/level.dat_old"),minimalNbt) ||
       !write(game.filePath(world+"/region/r.0.0.mca"),QByteArray(8192,'\0')) ||
       !write(game.filePath("options.txt"),"lang:ru_ru\nrenderDistance:12\n") ||
       !write(game.filePath("mods/kept-lab.jar"),"synthetic mod data; never executed") ||
       !QFile::copy(sampleImage,game.filePath("screenshots/before-update.png"))) return false;
    return true;
}

int signedActivationExercise(bool profiles=false) {
    QDir repo(QCoreApplication::applicationDirPath());
    if(!repo.cdUp() || !repo.cdUp() || repo.dirName()!="WitherCC") return 15;
    const QDir fixture(repo.filePath(profiles?"evidence/WpfProfileContinuity-lab":"evidence/WpfSignedActivation-lab"));
    const QDir renderer(repo.filePath("evidence/WpfUpdateReadiness-lab"));
    const auto zip=fixture.filePath("signed-runtime.zip");
    const auto manifestFile=fixture.filePath("test-release.json");
    const auto old=repo.filePath("dist/windows-x64-ui-preview-140");
    const auto published=repo.filePath("dist/windows-x64-ui-preview-141");
    const auto oldHash=treeDigest(old),publishedHash=treeDigest(published);
    if(oldHash.size()!=32 || publishedHash.size()!=32 ||
       !QFileInfo::exists(renderer.filePath("test-platform/qoffscreen.dll"))) return 16;
    StagedReceipt receipt;
    receipt.policy={readLimited(fixture.filePath("test-public-key.spki"),512),
        QUrl("https://wither-update.test/release.json"),"windows-x64","portable-zip","0.1.98"};
    receipt.manifest=readLimited(manifestFile,LauncherUpdateTrust::maxManifest);
    const auto verified=LauncherUpdateTrust::check(receipt.manifest,receipt.policy);
    if(verified.status!=LauncherUpdateTrust::Status::Available || verified.release.version!="0.1.99") return 17;
    auto badManifest=receipt.manifest;
    // Break the actual signature value without changing the release version or envelope.
    auto envelope=QJsonDocument::fromJson(badManifest).object();
    const auto sig=envelope.value("Signature").toString();
    if(sig.isEmpty()) return 18;
    auto broken=sig;
    broken[0]=sig[0]=='A'?QChar('B'):QChar('A');
    envelope.insert("Signature",broken);
    badManifest=QJsonDocument(envelope).toJson(QJsonDocument::Compact);
    if(LauncherUpdateTrust::check(badManifest,receipt.policy).status!=LauncherUpdateTrust::Status::Rejected) return 19;
    auto replayPolicy=receipt.policy;
    replayPolicy.currentVersion=verified.release.version;
    if(LauncherUpdateTrust::check(receipt.manifest,replayPolicy).status!=LauncherUpdateTrust::Status::Current) return 20;
    // This is the exact production verifier and extractor, with only a disposable signing key.
    ContentTransfer transfer;
    receipt.stage=LauncherUpdateStage::prepare(QUrl::fromLocalFile(zip),verified.release,receipt.policy.platform,transfer);
    if(!receipt.stage || !LauncherUpdateStage::intact(*receipt.stage)) return 21;
    receipt.tree=treeDigest(LauncherUpdateStage::runtimePath(*receipt.stage));
    receipt.version=verified.release.version;
    receipt.age.start();
    if(receipt.tree.size()!=32) return 22;
    std::puts("PASS ZIP signature, exact package hash, Windows PE version, full extracted tree; same-version replay refused.");
    std::fflush(stdout);
    int pass=0,total=0;
    const auto report=[&](const QString &scenario,bool ok) {
        ++total;pass+=ok;std::printf("%s signed activation: %s\n",ok?"PASS":"FAIL",qPrintable(scenario));
        std::fflush(stdout);
    };
    constexpr qint64 lifetime=10*60*1000;
    const auto scenarios=profiles?QStringList{"profile-ready","profile-broken-catalog","profile-future-catalog",
          "profile-broken-identity","profile-interrupted"}:QStringList{"altered-manifest","stale-receipt","copy-changed",
          "ready","early","locked","interrupted-replace","interrupted-restore","stage-changed"};
    for(const auto &scenario:scenarios) {
        Case c(false);
        if(!clonePreview(old,c.path("active"))) return 23;
        c.plan.oldDigest=oldHash;
        const auto profile=profiles?c.path("persistent-profile"):QString{};
        QByteArray profileHash;
        if(profiles) {
            if(!seedProfile(QDir(profile),scenario,repo.filePath("assets/WitherBrand.png"))) return 26;
            profileHash=treeDigest(profile);
            if(profileHash.size()!=32) return 27;
        }
        const auto untouched=[&]{
            return c.oldIsActive() && !QFileInfo::exists(c.path("intent.json")) &&
                !QFileInfo::exists(c.path("isolated-profile"));
        };
        if(scenario=="stage-changed" &&
           !write(QDir(LauncherUpdateStage::runtimePath(*receipt.stage)).filePath("bin/qt.conf"),
                  "changed staged settings",QIODevice::Truncate)) return 24;
        const auto admitted=admit(c,receipt,scenario=="altered-manifest"?badManifest:
             readLimited(manifestFile,LauncherUpdateTrust::maxManifest),scenario=="stale-receipt"?0:lifetime,
             scenario=="copy-changed"?QStringLiteral("bin/qt.conf"):QString{});
        if(scenario=="altered-manifest" || scenario=="stale-receipt" ||
           scenario=="copy-changed" || scenario=="stage-changed") {
            const auto need=scenario=="altered-manifest"?Admission::InvalidManifest:
               scenario=="stale-receipt"?Admission::StaleReceipt:Admission::ChangedStage;
            report(scenario,admitted==need && untouched());
            continue;
        }
        if(admitted!=Admission::Ready || c.plan.oldDigest!=oldHash || c.plan.newDigest!=receipt.tree) {
            report(scenario,false);continue;
        }
        if(profiles) {
            bool correct=false;
            if(scenario=="profile-interrupted") {
                correct=startSelf(c.workerArgs("begin",Edge::AfterNewMove),60000)==77 &&
                    startSelf({"--test-recover",c.dir.path(),c.owner},60000)==resultCode(Result::RolledBack) &&
                    c.oldIsActive();
            } else if(begin(c.dir.path(),c.owner,c.plan)==Result::Promoted) {
                const auto outcome=superviseApp(c,renderer,scenario,"Wither.exe",profile);
                correct=scenario=="profile-ready"?outcome==Result::Committed && c.newIsActive() &&
                    c.decisionReason()=="ready":outcome==Result::RolledBack && c.oldIsActive() &&
                    c.decisionReason()=="early-exit" && treeDigest(c.path("rejected"))==receipt.tree;
            }
            report(scenario,correct && treeDigest(profile)==profileHash);
            continue;
        }
        if(scenario=="locked") {
            const auto active=QDir::toNativeSeparators(c.path("active")).toStdWString();
            const auto file=QDir::toNativeSeparators(c.path("active/bin/Qt6Core.dll")).toStdWString();
            const auto heldDir=CreateFileW(active.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,
                                           nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
            const auto heldFile=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,
                                           nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
            const auto result=begin(c.dir.path(),c.owner,c.plan);
            if(heldFile!=INVALID_HANDLE_VALUE) CloseHandle(heldFile);
            if(heldDir!=INVALID_HANDLE_VALUE) CloseHandle(heldDir);
            report(scenario,heldDir!=INVALID_HANDLE_VALUE && heldFile!=INVALID_HANDLE_VALUE &&
                   result==Result::Error && recover(c.dir.path(),c.owner)==Result::RolledBack &&
                   c.oldIsActive() && c.decisionReason()=="move-error");
            continue;
        }
        if(scenario.startsWith("interrupted-")) {
            bool cut=false;
            if(scenario=="interrupted-replace")
                cut=startSelf(c.workerArgs("begin",Edge::AfterNewMove),60000)==77;
            else if(begin(c.dir.path(),c.owner,c.plan)==Result::Promoted)
                cut=startSelf(c.workerArgs("fail",Edge::AfterQuarantine),60000)==77;
            const auto retryArgs=QStringList{"--test-recover",c.dir.path(),c.owner};
            const auto expected=scenario=="interrupted-replace"?"interrupted":"early-exit";
            report(scenario,cut && startSelf(retryArgs,60000)==resultCode(Result::RolledBack) &&
                   startSelf(retryArgs,60000)==resultCode(Result::RolledBack) && c.oldIsActive() &&
                   c.decisionReason()==expected && treeDigest(c.path("rejected"))==receipt.tree);
            continue;
        }
        if(begin(c.dir.path(),c.owner,c.plan)!=Result::Promoted) {report(scenario,false);continue;}
        const auto outcome=superviseApp(c,renderer,scenario,"Wither.exe");
        const auto ok=scenario=="ready"?outcome==Result::Committed && c.newIsActive() && c.decisionReason()=="ready":
            outcome==Result::RolledBack && c.oldIsActive() && c.decisionReason()=="early-exit" &&
            treeDigest(c.path("rejected"))==receipt.tree;
        report(scenario,ok);
    }
    const bool unchanged=treeDigest(old)==oldHash && treeDigest(published)==publishedHash;
    std::printf("Signed activation: %d/%d; original trees %s.\n",pass,total,unchanged?"unchanged":"CHANGED");
    return unchanged && pass==total && total==(profiles?5:9)?0:25;
}

// Light-weight context for the worker process. It never owns/cleans a passed directory.
struct HandoffContext {
    QDir dir;
    QString owner;
    Plan plan;
    QString path(const QString &name) const {return dir.filePath(name);}
};
int handoffEntry(const QString &root,const QString &variant) {
    if(variant!="stub" && variant!="ready" && variant!="early") return 29;
    return UpdateWorkerLab::run(root,[&](const QString &selected,const QString &owner,const Plan &plan) {
        if(variant=="stub") return resultCode(confirm(selected,owner,{plan.version,plan.nonce}));
        QDir repo(QCoreApplication::applicationDirPath());
        if(!repo.cdUp() || !repo.cdUp() || repo.dirName()!="WitherCC") return 29;
        const QDir renderer(repo.filePath("evidence/WpfUpdateReadiness-lab"));
        HandoffContext context{QDir(selected),owner,plan};
        return resultCode(superviseApp(context,renderer,variant,"Wither.exe"));
    });
}
bool untilLine(QProcess &proc,const QByteArray &wanted,int ms) {
    QElapsedTimer elapsed;elapsed.start();
    QByteArray data;
    do {
        data+=proc.readAllStandardOutput();
        if(data.size()>4096 || proc.state()==QProcess::NotRunning) return false;
        if(QByteArray(data).replace("\r\n","\n")==wanted) return true;
        if(data.contains('\n')) return false;
        proc.waitForReadyRead(int(qMax<qint64>(1,ms-elapsed.elapsed())));
    } while(elapsed.elapsed()<ms);
    return proc.state()==QProcess::Running && (data+proc.readAllStandardOutput()).replace("\r\n","\n")==wanted;
}
bool deliver(QProcess &worker,const QByteArray &data) {
    if(worker.write(data)!=data.size()) return false;
    while(worker.bytesToWrite()>0) if(!worker.waitForBytesWritten(2000)) return false;
    return true;
}
bool startWorker(QProcess &worker,const QString &root,const QString &variant) {
    worker.setCreateProcessArgumentsModifier(noWindow());
    worker.start(QCoreApplication::applicationFilePath(),{"--handoff-worker",root,variant});
    return worker.waitForStarted(4000);
}
bool handoffCase(Case &c,const QString &scenario,const QString &variant="stub") {
    using namespace UpdateWorkerLab;
    const auto copied=c.path("active/bin/Wither-owner-lab.exe");
    if(!QFile::copy(QCoreApplication::applicationFilePath(),copied) || !c.capture()) return false;
    Case other;
    QProcess old,worker,duplicate;
    const auto clean=qScopeGuard([&]{
        // Only the harness owns these specific fixtures; the updater itself has no termination rights.
        for(auto *child:{&old,&worker,&duplicate}) if(child->state()!=QProcess::NotRunning){
            child->kill();child->waitForFinished(3000);
        }
    });
    old.setCreateProcessArgumentsModifier(noWindow());
    old.start(scenario=="foreign"?QCoreApplication::applicationFilePath():copied,{"--handoff-old-window"});
    if(!old.waitForStarted(4000) || !untilLine(old,"WINDOW\n",4000)) return false;
    UpdateWorkerLab::WindowsHandle witness(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,DWORD(old.processId())));
    if(!witness.valid() || !born(witness.value)) return false;
    const auto now=GetTickCount64();
    auto ticket=makeTicket(c.dir.path(),c.owner,c.plan,quint32(old.processId()),born(witness.value),scenario!="declined",
        scenario=="expired"?now-1:scenario=="held-open"?now+1600:now+19000);
    if(scenario=="identity") ticket["rootId"]="0:0:0";
    if(scenario=="stale-pid") ticket["born"]=QString::number(born(witness.value)+1);
    auto json=QJsonDocument(ticket).toJson(QJsonDocument::Compact)+'\n';
    if(scenario=="malformed") json="{no valid request}\n";
    const auto target=scenario=="other-root"?other.dir.path():c.dir.path();
    if(!startWorker(worker,target,variant) || !deliver(worker,json)) return false;
    const QMap<QString,Status> denied{{"declined",Status::BadGrant},{"expired",Status::BadGrant},
        {"malformed",Status::BadGrant},{"identity",Status::WrongRoot},{"other-root",Status::WrongRoot},
        {"stale-pid",Status::BadWindow},{"foreign",Status::BadWindow}};
    const auto untouched=[&]{
        return c.oldIsActive() && other.oldIsActive() && !QFileInfo::exists(c.path("intent.json")) &&
            !QFileInfo::exists(other.path("intent.json"));
    };
    if(denied.contains(scenario))
        return worker.waitForFinished(8000) && worker.exitCode()==int(denied.value(scenario)) &&
            !old.waitForFinished(20) && untouched();
    if(!untilLine(worker,"ARMED\n",5000) || !untouched() || old.waitForFinished(30)) return false;
    if(scenario=="held-open")
        return worker.waitForFinished(8000) && worker.exitCode()==int(Status::WaitTimeout) &&
            !old.waitForFinished(20) && untouched();
    if(scenario=="duplicate") {
        if(!startWorker(duplicate,target,variant) || !deliver(duplicate,json) ||
           !duplicate.waitForFinished(6000) || duplicate.exitCode()!=int(Status::Busy) || !untouched()) return false;
    }
    if(scenario=="changed" && !write(c.path("candidate/bin/Qt6Core.stub"),"edited after consent",QIODevice::Truncate)) return false;
    if(!deliver(old,scenario=="bad-exit"?"bad\n":"close\n") || !old.waitForFinished(4500) ||
       !worker.waitForFinished(90000)) return false;
    const auto outcome=worker.exitCode();
    if(scenario=="bad-exit") return outcome==int(Status::WindowFailed) && untouched();
    if(scenario=="changed") return outcome==int(Status::Changed) && untouched();
    if(variant=="early") return outcome==resultCode(Result::RolledBack) && c.oldIsActive() && c.decisionReason()=="early-exit";
    const bool committed=outcome==resultCode(Result::Committed) && c.newIsActive() && c.decisionReason()=="ready";
    if(scenario!="duplicate") return committed;
    // The first worker is gone; neither a fresh worker nor the old ticket can repeat a commit.
    QProcess replay;
    return committed && startWorker(replay,target,variant) && deliver(replay,json) &&
        replay.waitForFinished(5500) && replay.exitCode()==int(Status::Changed) && c.newIsActive();
}


QString startPortableSetup(bool full=false) {
    QProcess child;
    child.setCreateProcessArgumentsModifier(noWindow());
    child.start(QCoreApplication::applicationFilePath(),
        {full?"--portable-lab-setup-full":"--portable-lab-setup"},QIODevice::ReadOnly);
    if(!child.waitForStarted(4000) || !child.waitForFinished(full?45000:7000) ||
        child.exitStatus()!=QProcess::NormalExit || child.exitCode()!=0) return QString{};
    return PortableOwnershipLab::checkedPath(
        QJsonDocument::fromJson(child.readAllStandardOutput()).object().value("root").toString());
}
int portableExercise() {
    using namespace UpdateWorkerLab;
    namespace Portable=PortableOwnershipLab;
    const auto init=[] {return startPortableSetup();};
    const auto activate=[](const QString &root,QProcess &worker,bool interrupted=false){
        worker.setCreateProcessArgumentsModifier(noWindow());
        worker.start(QCoreApplication::applicationFilePath(),
            {"--portable-lab-activate",root,interrupted?"interrupt":"normal"});
        return worker.waitForStarted(4000);
    };
    const auto trial=[&](const QString &mode) {
        const auto root=init();
        if(root.isEmpty()) return false;
        const QDir slot(root);
        const auto identity=rootFileId(root);
        const auto cleanup=qScopeGuard([&]{
            if(!identity.isEmpty() && Portable::checkedPath(root)==root && rootFileId(root)==identity)
                QDir(root).removeRecursively();
        });
        const auto p=[&](const QString &name){return slot.filePath(name);};
        const auto owner=Portable::installedOwner(root);
        const auto id=rootFileId(root);
        const auto saved=read(p("portable-owner.json"));
        const auto data=read(p("profile/settings.ini"));
        if(owner.isEmpty() || id.isEmpty() || saved.isEmpty() || data.isEmpty()) return false;
        if(!slot.mkpath("candidate/bin") || !write(p("candidate/bin/Wither.stub"),"portable updated fixture")) return false;
        const Plan plan{"0.1.99",token(),treeDigest(p("active")),treeDigest(p("candidate"))};
        if(plan.oldDigest.size()!=32 || plan.newDigest.size()!=32) return false;
        const auto recovery=[&](const QString &target){return startSelf({"--portable-lab-recover",target});};
        const auto untouched=[&]{
            return treeDigest(p("active"))==plan.oldDigest && treeDigest(p("candidate"))==plan.newDigest &&
                !QFileInfo::exists(p("intent.json")) && !QFileInfo::exists(p("backup")) &&
                read(p("profile/settings.ini"))==data;
        };
        if(mode=="setup") {
            const auto other=init();
            const auto otherId=other.isEmpty()?QString{}:rootFileId(other);
            const auto cleanOther=qScopeGuard([&]{
                if(!otherId.isEmpty() && Portable::checkedPath(other)==other && rootFileId(other)==otherId)
                    QDir(other).removeRecursively();
            });
            return !other.isEmpty() && other!=root && rootFileId(other)!=id &&
                !Portable::installedOwner(other).isEmpty() && Portable::installedOwner(other)!=owner &&
                read(p("portable-owner.json"))==saved && untouched();
        }
        if(mode=="no-journal")
            return recovery(root)==resultCode(Result::NotStarted) && recovery(root)==resultCode(Result::NotStarted) && untouched();
        if(mode=="unmarked" || mode=="copied-receipt" || mode=="damaged-receipt" || mode=="alias") {
            Case target;
            auto where=root;
            if(mode=="unmarked" || mode=="copied-receipt") {
                where=target.dir.path();
                if(mode=="copied-receipt" && (!write(target.path("portable-owner.json"),saved) ||
                    !write(target.path("lab-owner"),owner.toLatin1(),QIODevice::Truncate))) return false;
            }
            if(mode=="damaged-receipt" && !write(p("portable-owner.json"),saved+'x',QIODevice::Truncate)) return false;
            if(mode=="alias") where=root+"/.";
            QProcess worker;
            return recovery(where)==resultCode(Result::Conflict) && activate(where,worker) && worker.waitForFinished(6000) &&
                worker.exitCode()==int(Status::WrongRoot) && target.oldIsActive() &&
                !QFileInfo::exists(target.path("intent.json")) && untouched();
        }
        QProcess old,worker;
        const auto cleanProcesses=qScopeGuard([&]{
            for(auto *child:{&old,&worker}) if(child->state()!=QProcess::NotRunning) {
                child->kill();child->waitForFinished(3000);
            }
        });
        old.setCreateProcessArgumentsModifier(noWindow());
        old.start(p("active/bin/Wither-owner-lab.exe"),{"--handoff-old-window"});
        if(!old.waitForStarted(4000) || !untilLine(old,"WINDOW\n",4000)) return false;
        WindowsHandle witness(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,DWORD(old.processId())));
        if(!witness.valid() || !born(witness.value)) return false;
        auto ticket=makeTicket(root,owner,plan,quint32(old.processId()),born(witness.value),
            mode!="declined",GetTickCount64()+17500);
        if(!activate(root,worker,mode=="interruption") || !deliver(worker,Portable::encode(ticket)+'\n')) return false;
        if(mode=="declined")
            return worker.waitForFinished(7000) && worker.exitCode()==int(Status::BadGrant) && untouched() &&
                recovery(root)==resultCode(Result::NotStarted) && !old.waitForFinished(30);
        if(!untilLine(worker,"ARMED\n",6000) || !untouched() || old.waitForFinished(30) ||
           recovery(root)!=resultCode(Result::Busy) || !untouched()) return false;
        if(mode=="receipt-changed-while-armed" && !write(p("portable-owner.json"),saved+'x',QIODevice::Truncate)) return false;
        if(!deliver(old,"close\n") || !old.waitForFinished(5000) || !worker.waitForFinished(8000)) return false;
        if(mode=="receipt-changed-while-armed")
            return worker.exitCode()==int(Status::WrongRoot) && untouched();
        if(mode=="interruption") {
            const auto interrupted=(worker.exitCode()==77 && !QFileInfo::exists(p("active")) &&
                QFileInfo::exists(p("intent.json")) && treeDigest(p("backup"))==plan.oldDigest);
            if(!interrupted) return false;
            // Do not settle a previously authorized transaction if its ownership receipt is missing.
            const auto damaged=write(p("portable-owner.json"),saved+'x',QIODevice::Truncate) &&
                recovery(root)==resultCode(Result::Conflict) && !QFileInfo::exists(p("active")) &&
                treeDigest(p("backup"))==plan.oldDigest;
            return damaged && write(p("portable-owner.json"),saved,QIODevice::Truncate) &&
                recovery(root)==resultCode(Result::RolledBack) && recovery(root)==resultCode(Result::RolledBack) &&
                treeDigest(p("active"))==plan.oldDigest && treeDigest(p("candidate"))==plan.newDigest &&
                !QFileInfo::exists(p("backup")) && read(p("profile/settings.ini"))==data && Portable::installedOwner(root)==owner;
        }
        return mode=="success" && worker.exitCode()==resultCode(Result::Committed) &&
            recovery(root)==resultCode(Result::Committed) && treeDigest(p("active"))==plan.newDigest &&
            treeDigest(p("backup"))==plan.oldDigest && !QFileInfo::exists(p("candidate")) &&
            read(p("profile/settings.ini"))==data && read(p("portable-owner.json"))==saved;
    };
    const QStringList modes{"setup","no-journal","unmarked","copied-receipt","damaged-receipt","alias",
        "declined","receipt-changed-while-armed","interruption","success"};
    int passed=0;
    for(const auto &mode:modes) {
        const auto ok=trial(mode);
        passed+=ok;
        std::printf("%s portable ownership: %s\n",ok?"PASS":"FAIL",qPrintable(mode));
        std::fflush(stdout);
    }
    std::printf("Portable ownership: %d/%lld.\n",passed,static_cast<long long>(modes.size()));
    return passed==modes.size()?0:1;
}

int handoffExercise(bool full) {
    if(!full) {
        const QStringList scenarios{"declined","malformed","expired","other-root","identity","stale-pid","foreign",
             "held-open","bad-exit","changed","success","duplicate"};
        int ok=0;
        for(const auto &scenario:scenarios) {
            Case c;
            const auto pass=handoffCase(c,scenario);
            ok+=pass;
            std::printf("%s handoff: %s\n",pass?"PASS":"FAIL",qPrintable(scenario));
            std::fflush(stdout);
        }
        std::printf("Handoff: %d/%lld.\n",ok,static_cast<long long>(scenarios.size()));
        return ok==scenarios.size()?0:1;
    }
    QDir repo(QCoreApplication::applicationDirPath());
    if(!repo.cdUp() || !repo.cdUp() || repo.dirName()!="WitherCC") return 15;
    const auto old=repo.filePath("dist/windows-x64-ui-preview-140");
    const auto published=repo.filePath("dist/windows-x64-ui-preview-141");
    const auto oldHash=treeDigest(old),publishedHash=treeDigest(published);
    if(oldHash.size()!=32 || publishedHash.size()!=32) return 16;
    const QDir fixture(repo.filePath("evidence/WpfSignedActivation-lab"));
    StagedReceipt receipt;
    receipt.policy={readLimited(fixture.filePath("test-public-key.spki"),512),
        QUrl("https://wither-update.test/release.json"),"windows-x64","portable-zip","0.1.98"};
    receipt.manifest=readLimited(fixture.filePath("test-release.json"),LauncherUpdateTrust::maxManifest);
    const auto verified=LauncherUpdateTrust::check(receipt.manifest,receipt.policy);
    if(verified.status!=LauncherUpdateTrust::Status::Available || verified.release.version!="0.1.99") return 17;
    ContentTransfer transfer;
    receipt.stage=LauncherUpdateStage::prepare(QUrl::fromLocalFile(fixture.filePath("signed-runtime.zip")),
        verified.release,receipt.policy.platform,transfer);
    if(!receipt.stage) return 18;
    receipt.tree=treeDigest(LauncherUpdateStage::runtimePath(*receipt.stage));
    receipt.version=verified.release.version;
    receipt.age.start();
    if(receipt.tree.size()!=32) return 19;
    int passed=0;
    for(const QString variant:{"ready","early"}) {
        Case c(false);
        if(!clonePreview(old,c.path("active")) || admit(c,receipt,receipt.manifest,120000)!=Admission::Ready ||
           c.plan.oldDigest!=oldHash || c.plan.newDigest!=receipt.tree) return 20;
        const bool ok=handoffCase(c,"success",variant);
        std::printf("%s handoff full signed runtime: %s\n",ok?"PASS":"FAIL",qPrintable(variant));
        std::fflush(stdout);
        passed+=ok;
    }
    const bool unchanged=treeDigest(old)==oldHash && treeDigest(published)==publishedHash;
    std::printf("Full signed runtimes: %d/2; original trees %s.\n",passed,unchanged?"unchanged":"CHANGED");
    return passed==2 && unchanged?0:21;
}


int portableFullSetup() {
    QDir repo(QCoreApplication::applicationDirPath());
    if(!repo.cdUp() || !repo.cdUp() || repo.dirName()!="WitherCC") return 29;
    return PortableOwnershipLab::setup([&](const QDir &slot) {
        return clonePreview(repo.filePath("dist/windows-x64-ui-preview-140"),slot.filePath("active")) &&
            QFile::copy(repo.filePath("evidence/WpfUpdateConsent-lab/Wither-ConsentLab.exe"),
                        slot.filePath("active/bin/Wither-owner-lab.exe"));
    });
}
struct OwnedCase {
    QDir dir;
    QString owner;
    Plan plan{"0.1.99",token(),{},{}};
    QString path(const QString &name) const {return dir.filePath(name);}
    bool capture() {
        plan.oldDigest=treeDigest(path("active"));
        plan.newDigest=treeDigest(path("candidate"));
        return plan.oldDigest.size()==32 && plan.newDigest.size()==32 && plan.oldDigest!=plan.newDigest;
    }
    bool oldIsActive() const {
        return treeDigest(path("active"))==plan.oldDigest && !QFileInfo::exists(path("backup")) &&
            PortableOwnershipLab::installedOwner(dir.path())==owner;
    }
    bool newIsActive() const {
        return treeDigest(path("active"))==plan.newDigest && treeDigest(path("backup"))==plan.oldDigest &&
            !QFileInfo::exists(path("candidate")) && PortableOwnershipLab::installedOwner(dir.path())==owner;
    }
    QString decisionReason() const {
        return QJsonDocument::fromJson(read(path("decision.json"))).object().value("reason").toString();
    }
};

template<class Scope>
bool consentWindowCase(Scope &c,const QDir &repo,const QString &action,int theme,const QString &variant,bool owned=false) {
    using namespace UpdateWorkerLab;
    const auto copied=c.path("active/bin/Wither-owner-lab.exe");
    const auto originalPrivate=repo.filePath("evidence/WpfUpdateConsent-lab/Wither-ConsentLab.exe");
    const auto store=c.path("old-profile");
    if(!QDir().mkdir(store) || (!owned && !QFile::copy(originalPrivate,copied)) || !c.capture()) return false;
    QProcess old,worker;
    const auto clean=qScopeGuard([&]{
        for(auto *child:{&old,&worker}) if(child->state()!=QProcess::NotRunning){
            child->kill();child->waitForFinished(3000);
        }
    });
    old.setCreateProcessArgumentsModifier(noWindow());
    auto env=QProcessEnvironment::systemEnvironment();
    for(const auto &name:{"QT_PLUGIN_PATH","QML2_IMPORT_PATH","QML_IMPORT_PATH","WITHER_READINESS_LAB_PROFILE",
                          "WITHER_READINESS_LAB_NONCE","WITHER_READINESS_LAB_MODE"}) env.remove(name);
    const auto system=env.value("SystemRoot");
    if(system.isEmpty()) return false;
    env.insert("PATH",QDir::toNativeSeparators(c.path("active/bin"))+";"+system+"\\System32;"+system);
    env.insert("QT_QPA_PLATFORM","offscreen");
    env.insert("QT_QPA_PLATFORM_PLUGIN_PATH",repo.filePath("evidence/WpfUpdateReadiness-lab/test-platform"));
    env.insert("QT_QUICK_BACKEND","software");
    env.insert("WITHER_CONSENT_LAB_ACTION",action);
    env.insert("WITHER_CONSENT_LAB_THEME",QString::number(theme));
    old.setWorkingDirectory(c.path("active/bin"));
    old.setProcessEnvironment(env);
    old.start(copied,{"--portable-data",store,"--smoke","--library",c.path("active/demo/instances.json")});
    const auto untouched=[&] {
        return !QFileInfo::exists(c.path("intent.json")) && !QFileInfo::exists(c.path("backup")) && c.oldIsActive();
    };
    const auto failLog=[&](const char *why){
        const auto err=old.readAllStandardError().right(2100).simplified();
        const auto out=old.readAllStandardOutput();
        std::printf("  %s old=%d worker=%d err='%s' out='%s'\n",why,old.exitCode(),worker.exitCode(),err.constData(),out.constData());
        return false;
    };
    if(!old.waitForStarted(4000)) return failLog("start");
    if(action=="window-close") {
        if(!old.waitForFinished(6000) || old.exitCode()!=0 ||
           old.readAllStandardOutput().replace("\r\n","\n")!="DISMISSED\n" || !untouched()) return failLog("close");
    } else {
        const auto wanted=action=="approve"?"ALLOW\n":"DECLINE\n";
        if(!untilLine(old,wanted,6500) || !untouched()) return failLog("decision");
        if(action!="approve") {
            if(!deliver(old,"close\n") || !old.waitForFinished(4500) || old.exitCode()!=0 ||
               old.readAllStandardOutput().replace("\r\n","\n")!="CLOSED\n" || !untouched()) return failLog("decline");
        } else {
            WindowsHandle witness(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,DWORD(old.processId())));
            if(!witness.valid() || !born(witness.value)) return failLog("witness");
            const auto request=makeTicket(c.dir.path(),c.owner,c.plan,quint32(old.processId()),born(witness.value),true,
                                          GetTickCount64()+19000);
            const auto start=[&] {
                if(!owned) return startWorker(worker,c.dir.path(),variant);
                worker.setCreateProcessArgumentsModifier(noWindow());
                worker.start(QCoreApplication::applicationFilePath(),{"--portable-lab-full-worker",c.dir.path(),variant});
                return worker.waitForStarted(4000);
            };
            if(!start() ||
               !deliver(worker,QJsonDocument(request).toJson(QJsonDocument::Compact)+'\n') ||
               !untilLine(worker,"ARMED\n",4500) || !untouched() || old.waitForFinished(30)) return failLog("arm");
            if(!deliver(old,"close\n") || !old.waitForFinished(4500) || old.exitCode()!=0 ||
               old.readAllStandardOutput().replace("\r\n","\n")!="CLOSED\n" ||
               !worker.waitForFinished(90000)) return failLog("normal-close");
            if(variant=="interrupted") {
                if(worker.exitCode()!=77 || QFileInfo::exists(c.path("active")) ||
                   !QFileInfo::exists(c.path("intent.json")) || treeDigest(c.path("backup"))!=c.plan.oldDigest ||
                   startSelf({"--portable-lab-recover",c.dir.path()},30000)!=resultCode(Result::RolledBack) ||
                   startSelf({"--portable-lab-recover",c.dir.path()},30000)!=resultCode(Result::RolledBack) ||
                   !c.oldIsActive() || treeDigest(c.path("candidate"))!=c.plan.newDigest) return failLog("recovery");
            } else {
                const bool valid=variant=="early"?worker.exitCode()==resultCode(Result::RolledBack) &&
                    c.oldIsActive() && c.decisionReason()=="early-exit" && treeDigest(c.path("rejected"))==c.plan.newDigest:
                    worker.exitCode()==resultCode(Result::Committed) && c.newIsActive() && c.decisionReason()=="ready";
                if(!valid) return failLog("settlement");
            }
        }
    }
    const auto saved=c.path("consent.png");
    QFile png(saved);
    if(!png.open(QIODevice::ReadOnly) || png.read(8)!=QByteArray::fromHex("89504e470d0a1a0a") || png.size()<2048) return false;
    png.close();
    const auto shot=repo.filePath(QStringLiteral("evidence/%1/theme-%2-%3-%4.png")
        .arg(owned?"WpfPortableOwnership-lab":"WpfUpdateConsent-lab").arg(theme).arg(action,variant));
    if(!QFileInfo::exists(shot) && !QFile::copy(saved,shot)) return false;
    return true;
}

int consentExercise(bool owned=false) {
    QDir repo(QCoreApplication::applicationDirPath());
    if(!repo.cdUp() || !repo.cdUp() || repo.dirName()!="WitherCC" ||
       !QFileInfo::exists(repo.filePath("evidence/WpfUpdateConsent-lab/Wither-ConsentLab.exe"))) return 15;
    const auto old=repo.filePath("dist/windows-x64-ui-preview-140");
    const auto published=repo.filePath("dist/windows-x64-ui-preview-141");
    const auto oldHash=treeDigest(old),publishedHash=treeDigest(published);
    if(oldHash.size()!=32 || publishedHash.size()!=32) return 16;
    const QDir fixture(repo.filePath("evidence/WpfSignedActivation-lab"));
    StagedReceipt receipt;
    receipt.policy={readLimited(fixture.filePath("test-public-key.spki"),512),
        QUrl("https://wither-update.test/release.json"),"windows-x64","portable-zip","0.1.98"};
    receipt.manifest=readLimited(fixture.filePath("test-release.json"),LauncherUpdateTrust::maxManifest);
    const auto verified=LauncherUpdateTrust::check(receipt.manifest,receipt.policy);
    if(verified.status!=LauncherUpdateTrust::Status::Available || verified.release.version!="0.1.99") return 17;
    ContentTransfer transfer;
    receipt.stage=LauncherUpdateStage::prepare(QUrl::fromLocalFile(fixture.filePath("signed-runtime.zip")),
        verified.release,receipt.policy.platform,transfer);
    if(!receipt.stage) return 18;
    receipt.tree=treeDigest(LauncherUpdateStage::runtimePath(*receipt.stage));
    receipt.version=verified.release.version;
    receipt.age.start();
    if(receipt.tree.size()!=32) return 19;
    const QList<std::tuple<QString,int,QString>> standard{{"cancel",0,"ready"},{"escape",1,"ready"},
        {"dismiss",2,"ready"},{"window-close",3,"ready"},{"approve",4,"ready"},{"approve",0,"early"}};
    const QList<std::tuple<QString,int,QString>> portable{{"cancel",0,"ready"},{"approve",4,"ready"},
        {"approve",0,"early"},{"approve",3,"interrupted"}};
    const auto &scenarios=owned?portable:standard;
    int passed=0;
    for(const auto &[action,theme,variant]:scenarios) {
        bool ok=false;
        if(!owned) {
            Case c(false);
            if(!clonePreview(old,c.path("active")) || admit(c,receipt,receipt.manifest,240000)!=Admission::Ready ||
               c.plan.oldDigest!=oldHash || c.plan.newDigest!=receipt.tree) return 20;
            ok=consentWindowCase(c,repo,action,theme,variant);
        } else {
            const auto root=startPortableSetup(true);
            if(root.isEmpty()) return 20;
            const auto identity=UpdateWorkerLab::rootFileId(root);
            const auto cleanup=qScopeGuard([&]{
                if(!identity.isEmpty() && PortableOwnershipLab::checkedPath(root)==root &&
                   UpdateWorkerLab::rootFileId(root)==identity) QDir(root).removeRecursively();
            });
            OwnedCase c{QDir(root),PortableOwnershipLab::installedOwner(root)};
            if(c.owner.isEmpty() || identity.isEmpty() ||
               admit(c,receipt,receipt.manifest,240000)!=Admission::Ready || c.plan.newDigest!=receipt.tree) return 20;
            const auto data=read(c.path("profile/settings.ini")),marker=read(c.path("portable-owner.json"));
            ok=!data.isEmpty() && !marker.isEmpty() && consentWindowCase(c,repo,action,theme,variant,true) &&
                read(c.path("profile/settings.ini"))==data && read(c.path("portable-owner.json"))==marker;
        }
        std::printf("%s real Wither dialog: %s (%d; %s)\n",ok?"PASS":"FAIL",qPrintable(action),theme,qPrintable(variant));
        std::fflush(stdout);
        passed+=ok;
    }
    const bool unchanged=treeDigest(old)==oldHash && treeDigest(published)==publishedHash;
    std::printf("Real Wither consent: %d/%lld; original trees %s.\n",passed,
        static_cast<long long>(scenarios.size()),unchanged?"unchanged":"CHANGED");
    return passed==scenarios.size() && unchanged?0:21;
}

int realReadinessExercise() {
    QDir repo(QCoreApplication::applicationDirPath());
    if(!repo.cdUp() || !repo.cdUp() || repo.dirName()!="WitherCC") return 15;
    const QDir fixture(repo.filePath("evidence/WpfUpdateReadiness-lab"));
    const auto old=repo.filePath("dist/windows-x64-ui-preview-140");
    const auto next=repo.filePath("dist/windows-x64-ui-preview-141");
    const auto oldHash=treeDigest(old),nextHash=treeDigest(next);
    if(oldHash.size()!=32 || nextHash.size()!=32 || !QFileInfo::exists(fixture.filePath("Wither-ReadinessLab.exe")) ||
       !QFileInfo::exists(fixture.filePath("test-platform/qoffscreen.dll"))) return 16;
    int passed=0;
    for(const QString scenario:{"ready","early","silent","stale","wrong-version","foreign"}) {
        Case c(false);
        c.plan.version=scenario=="wrong-version"?"0.1.99":"0.1.98";
        if(!clonePreview(old,c.path("active")) || !clonePreview(next,c.path("candidate")) ||
           treeDigest(c.path("candidate"))!=nextHash ||
           !QFile::copy(fixture.filePath("Wither-ReadinessLab.exe"),c.path("candidate/bin/Wither-ReadinessLab.exe")) ||
           !c.capture() || c.plan.oldDigest!=oldHash) return 17;
        if(!write(c.path("app.ready"),QJsonDocument(QJsonObject{{"nonce",c.plan.nonce},
                       {"version",c.plan.version},{"kind","wither-first-frame"}}).toJson())) return 18;
        QProcess foreign;
        if(scenario=="foreign") {
            foreign.setCreateProcessArgumentsModifier(noWindow());
            foreign.start(QCoreApplication::applicationFilePath(),
                {"--test-foreign",c.plan.nonce,c.plan.version},QIODevice::ReadOnly);
            if(!foreign.waitForStarted(3000) || !foreign.waitForReadyRead(3000)) return 19;
        }
        if(begin(c.dir.path(),c.owner,c.plan)!=Result::Promoted) return 20;
        const auto result=superviseApp(c,fixture,scenario);
        bool foreignAlive=true;
        if(scenario=="foreign") {
            foreignAlive=foreign.state()==QProcess::Running &&
                foreign.readAllStandardOutput().contains(c.plan.nonce.toLatin1());
            foreign.kill();
            foreign.waitForFinished(3000);
        }
        const auto reason=c.decisionReason();
        const auto expected=scenario=="ready"?"ready":scenario=="early"?"early-exit":
            scenario=="silent"||scenario=="foreign"?"timeout":"untrusted-ready";
        const bool ok=foreignAlive && reason==expected &&
            (scenario=="ready"?result==Result::Committed && c.newIsActive():
                result==Result::RolledBack && c.oldIsActive() &&
                treeDigest(c.path("rejected"))==c.plan.newDigest);
        std::printf("%s real app: %s, result %d, reason %s\n",ok?"PASS":"FAIL",
            qPrintable(scenario),int(result),qPrintable(reason));
        std::fflush(stdout);
        passed+=ok;
    }
    if(treeDigest(old)!=oldHash || treeDigest(next)!=nextHash) return 21;
    std::printf("Real readiness/rollback: %d/6. Both original preview trees unchanged.\n",passed);
    return passed==6?0:22;
}

int realRuntimeExercise() {
    QDir repo(QCoreApplication::applicationDirPath());
    if(!repo.cdUp() || !repo.cdUp() || repo.dirName()!="WitherCC") return 15;
    const auto old=repo.filePath("dist/windows-x64-ui-preview-140");
    const auto next=repo.filePath("dist/windows-x64-ui-preview-141");
    const auto oldHash=treeDigest(old),nextHash=treeDigest(next);
    if(oldHash.size()!=32 || nextHash.size()!=32 || oldHash==nextHash) return 16;
    for(const bool interrupt:{false,true}) {
        Case c(false);
        c.plan.version="0.1.98";
        if(!clonePreview(old,c.path("active")) || !clonePreview(next,c.path("candidate")) ||
           !c.capture() || c.plan.oldDigest!=oldHash || c.plan.newDigest!=nextHash) return 17;
        if(interrupt) {
            if(startSelf(c.workerArgs("begin",Edge::AfterNewMove),30000)!=77 ||
               startSelf({"--test-recover",c.dir.path(),c.owner},30000)!=resultCode(Result::RolledBack) ||
               c.decisionReason()!="interrupted") return 18;
        } else {
            if(begin(c.dir.path(),c.owner,c.plan)!=Result::Promoted || testStartup(c,"crash")!=Result::RolledBack ||
               c.decisionReason()!="early-exit") return 19;
        }
        if(!c.oldIsActive() || treeDigest(c.path("rejected"))!=nextHash) return 20;
        std::puts(interrupt?"PASS complete runtimes: updater interrupted after replacement; fresh process restored all old bytes.":
                            "PASS complete runtimes: fixture readiness process exited early; all old bytes restored.");
    }
    if(treeDigest(old)!=oldHash || treeDigest(next)!=nextHash) return 21;
    std::puts("PASS both original packaged previews stayed byte-identical; no runtime from either tree was run.");
    return 0;
}
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    if(args.size()==4 && args[1]=="--test-foreign") {
        std::fprintf(stdout,"%s %s\n",qPrintable(args[2]),qPrintable(args[3]));
        std::fflush(stdout);
        QThread::msleep(15000);
        return 0;
    }
    if(args.size()==2 && args[1]=="--handoff-old-window") {
        std::fputs("WINDOW\n",stdout);
        std::fflush(stdout);
        const auto cmd=UpdateWorkerLab::pipeRequest(30000);
        return cmd=="close\n"?0:27;
    }
    if(args.size()==4 && args[1]=="--handoff-worker") return handoffEntry(args[2],args[3]);
    if(args.size()==2 && args[1]=="--handoff") return handoffExercise(false);
    if(args.size()==2 && args[1]=="--portable-ownership") return portableExercise();
    if(args.size()==2 && args[1]=="--portable-lab-setup") return PortableOwnershipLab::setup();
    if(args.size()==2 && args[1]=="--portable-lab-setup-full") return portableFullSetup();
    if(args.size()==2 && args[1]=="--portable-ownership-full") return consentExercise(true);
    if(args.size()==4 && args[1]=="--portable-lab-full-worker" &&
        (args[3]=="ready" || args[3]=="early" || args[3]=="interrupted")) {
        const auto mode=args[3];
        return PortableOwnershipLab::activate(args[2],mode=="interrupted",
            [&](const QString &root,const QString &owner,const Plan &plan) {
                QDir repo(QCoreApplication::applicationDirPath());
                if(!repo.cdUp() || !repo.cdUp() || repo.dirName()!="WitherCC") return 29;
                HandoffContext context{QDir(root),owner,plan};
                return resultCode(superviseApp(context,QDir(repo.filePath("evidence/WpfUpdateReadiness-lab")),mode,"Wither.exe"));
            });
    }

    if(args.size()==3 && args[1]=="--portable-lab-recover") return PortableOwnershipLab::recoverOnly(args[2]);
    if(args.size()==4 && args[1]=="--portable-lab-activate" && (args[3]=="normal" || args[3]=="interrupt"))
        return PortableOwnershipLab::activate(args[2],args[3]=="interrupt");

    if(args.size()==2 && args[1]=="--consent-ui") return consentExercise();
    if(args.size()==2 && args[1]=="--handoff-full") return handoffExercise(true);
    if(args.size()==2 && args[1]=="--profile-continuity") return signedActivationExercise(true);
    if(args.size()==2 && args[1]=="--signed-activation") return signedActivationExercise();
    if(args.size()==2 && args[1]=="--real-readiness") return realReadinessExercise();
    if(args.size()==5 && args[1]=="--test-readiness") {
        const auto mode=args[2];
        if(mode=="crash") std::_Exit(31); // Dedicated helper, never Wither.
        if(mode=="hang") {QThread::msleep(10000);return 20;}
        if(mode=="malformed") {std::puts("not a readiness message");return 0;}
        auto json=QJsonDocument(QJsonObject{{"nonce",mode=="stale"?token():args[3]},
            {"version",mode=="wrong-version"?QStringLiteral("0.1.98"):args[4]}}).toJson(QJsonDocument::Compact);
        std::fwrite(json.constData(),1,size_t(json.size()),stdout);
        return 0;
    }
    if(args.size()==10 && args[1]=="--test-worker") {
        const auto mode=args[2],root=args[3],owner=args[4];
        const Plan p{args[5],args[6],QByteArray::fromHex(args[7].toLatin1()),QByteArray::fromHex(args[8].toLatin1())};
        bool valid=false;
        const auto requested=args[9].toInt(&valid);
        if(!valid || requested<0 || requested>int(Edge::AfterCommitDecision)) return 97;
        const auto hook=[&](Edge e){if(int(e)==requested) std::_Exit(77);};
        if(mode=="begin") return resultCode(begin(root,owner,p,hook));
        if(mode=="fail") return resultCode(fail(root,owner,Failure::EarlyExit,hook));
        if(mode=="ready") return resultCode(confirm(root,owner,{p.version,p.nonce},hook));
        return 99;
    }
    if(args.size()==4 && args[1]=="--test-recover") return resultCode(recover(args[2],args[3]));
    if(args.size()==2 && args[1]=="--real-trees") return realRuntimeExercise();
    if(args.size()!=1) return 2;
    int passed=0,total=0;
    const auto test=[&](const char *name,bool ok) {
        ++total;passed+=ok;
        std::printf("%s %s\n",ok?"PASS":"FAIL",name);
    };
    {
        Case c;
        test("No journal is a no-op",recover(c.dir.path(),c.owner)==Result::NotStarted && c.oldIsActive());
        test("Wrong ownership token leaves original untouched",begin(c.dir.path(),token(),c.plan)==Result::Conflict &&
            c.oldIsActive() && !QFileInfo::exists(c.path("intent.json")));
    }
    {
        Case c;
        test("Promotion preserves verifiable backup",begin(c.dir.path(),c.owner,c.plan)==Result::Promoted && c.newIsActive());
        test("Matching process readiness commits and retains backup",testStartup(c,"ready")==Result::Committed &&
             c.newIsActive() && c.decisionReason()=="ready");
        test("A new process keeps an already accepted release",startSelf({"--test-recover",c.dir.path(),c.owner})==
             resultCode(Result::Committed) && c.newIsActive());
    }
    for(const auto &[scenario,label,reason]:QList<std::tuple<QString,const char*,const char*>>{
          {"crash","Early process exit restores old content","early-exit"},
          {"hang","Timeout stops only the test process and restores old content","timeout"},
          {"stale","Stale readiness nonce cannot commit","untrusted-ready"},
          {"wrong-version","Wrong readiness version cannot commit","untrusted-ready"},
          {"malformed","Malformed readiness cannot commit","untrusted-ready"}}) {
        Case c;
        test(label,begin(c.dir.path(),c.owner,c.plan)==Result::Promoted && testStartup(c,scenario)==Result::RolledBack &&
             c.oldIsActive() && c.decisionReason()==QLatin1String(reason) && treeDigest(c.path("rejected"))==c.plan.newDigest);
    }
    {
        Case c;
        test("Cancellation before readiness restores old content",begin(c.dir.path(),c.owner,c.plan)==Result::Promoted &&
             fail(c.dir.path(),c.owner,Failure::Cancelled)==Result::RolledBack && c.oldIsActive() &&
             c.decisionReason()=="cancelled");
    }
    for(const auto &[edge,label]:QList<std::pair<Edge,const char*>>{
            {Edge::BeforeIntent,"Updater process dies before journal"},
            {Edge::AfterIntent,"Updater process dies after written intent"},
            {Edge::BeforeOldMove,"Updater process dies just before old move"},
            {Edge::AfterOldMove,"Updater process dies after moving old runtime"},
            {Edge::BeforeNewMove,"Updater process dies just before new move"},
            {Edge::AfterNewMove,"Updater process dies after moving new runtime"},
            {Edge::AfterAwaiting,"Updater process dies while awaiting readiness"}}) {
        Case c;
        const auto interrupted=startSelf(c.workerArgs("begin",edge));
        const auto expected=edge==Edge::BeforeIntent?Result::NotStarted:Result::RolledBack;
        const auto reopened=startSelf({"--test-recover",c.dir.path(),c.owner});
        const bool ok=interrupted==77 && reopened==resultCode(expected) && c.oldIsActive();
        if(!ok) std::printf("  worker=%d recovery=%d expected=%d\n",interrupted,reopened,resultCode(expected));
        test(label,ok);
    }
    for(const auto &[edge,label]:QList<std::pair<Edge,const char*>>{
            {Edge::AfterRollbackDecision,"Interrupted just after rollback decision"},
            {Edge::BeforeQuarantine,"Interrupted before quarantining candidate"},
            {Edge::AfterQuarantine,"Interrupted after quarantining candidate"},
            {Edge::BeforeRestore,"Interrupted before restoring backup"},
            {Edge::AfterRestore,"Interrupted after restoring backup"}}) {
        Case c;
        const bool prepared=begin(c.dir.path(),c.owner,c.plan)==Result::Promoted;
        const auto interrupted=startSelf(c.workerArgs("fail",edge));
        const auto reopened=startSelf({"--test-recover",c.dir.path(),c.owner});
        const bool ok=prepared && interrupted==77 && reopened==resultCode(Result::RolledBack) &&
             c.oldIsActive() && c.decisionReason()=="early-exit";
        if(!ok) std::printf("  worker=%d recovery=%d\n",interrupted,reopened);
        test(label,ok);
    }
    {
        Case c;
        test("Interruption after durable readiness decision retains accepted release",
             begin(c.dir.path(),c.owner,c.plan)==Result::Promoted &&
             startSelf(c.workerArgs("ready",Edge::AfterCommitDecision))==77 &&
             startSelf({"--test-recover",c.dir.path(),c.owner})==resultCode(Result::Committed) && c.newIsActive());
    }
    {
        Case c;
        const auto active=QDir::toNativeSeparators(c.path("active")).toStdWString();
        const auto child=QDir::toNativeSeparators(c.path("active/bin/Wither.stub")).toStdWString();
        const auto handle=CreateFileW(active.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,
            nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
        const auto heldFile=CreateFileW(child.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,
            nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        const auto result=begin(c.dir.path(),c.owner,c.plan);
        if(heldFile!=INVALID_HANDLE_VALUE) CloseHandle(heldFile);
        if(handle!=INVALID_HANDLE_VALUE) CloseHandle(handle);
        const bool ok=handle!=INVALID_HANDLE_VALUE && heldFile!=INVALID_HANDLE_VALUE && result==Result::Error &&
            c.oldIsActive() && recover(c.dir.path(),c.owner)==Result::RolledBack && c.decisionReason()=="move-error";
        if(!ok) std::printf("  lock handles valid=%d/%d; begin=%d\n",
            handle!=INVALID_HANDLE_VALUE,heldFile!=INVALID_HANDLE_VALUE,resultCode(result));
        test("Native directory move denied without replacing anything",ok);
    }
    {
        Case c; QLockFile lock(c.path("swap.lock"));lock.setStaleLockTime(0);
        const bool held=lock.tryLock(0);
        test("Competing updater lock prevents a second swap",
             held && begin(c.dir.path(),c.owner,c.plan)==Result::Busy && c.oldIsActive());
    }
    {
        Case c;
        const bool prepared=begin(c.dir.path(),c.owner,c.plan)==Result::Promoted;
        const bool altered=write(c.path("backup/bin/Wither.stub"),"known old executablf",QIODevice::Truncate);
        test("Changed backup never overwrites the active directory",prepared && altered &&
             recover(c.dir.path(),c.owner)==Result::Conflict &&
             treeDigest(c.path("active"))==c.plan.newDigest && !QFileInfo::exists(c.path("decision.json")));
    }
    {
        Case c;
        const bool prepared=begin(c.dir.path(),c.owner,c.plan)==Result::Promoted;
        const bool altered=write(c.path("active/bin/Qt6Core.stub"),"unknown-data-content",QIODevice::Truncate);
        test("Unknown active tree is left untouched",prepared && altered && recover(c.dir.path(),c.owner)==Result::Conflict &&
            read(c.path("active/bin/Qt6Core.stub"))=="unknown-data-content" && treeDigest(c.path("backup"))==c.plan.oldDigest);
    }
    {
        Case c;
        const bool prepared=begin(c.dir.path(),c.owner,c.plan)==Result::Promoted;
        const bool blocked=QDir(c.dir.path()).mkdir("rejected") && write(c.path("rejected/sentinel"),"unexpected");
        test("Occupied quarantine is not overwritten",prepared && blocked && recover(c.dir.path(),c.owner)==Result::Conflict &&
            read(c.path("rejected/sentinel"))=="unexpected" && c.newIsActive());
    }
    {
        Case c;
        const bool prepared=begin(c.dir.path(),c.owner,c.plan)==Result::Promoted;
        const bool broken=write(c.path("intent.json"),"{}",QIODevice::Truncate);
        test("Corrupt journal blocks edits",prepared && broken && recover(c.dir.path(),c.owner)==Result::Conflict && c.newIsActive());
    }
    {
        Case c;
        const bool prepared=begin(c.dir.path(),c.owner,c.plan)==Result::Promoted;
        const auto original=read(c.path("intent.json"));
        test("A new transaction cannot replace the existing intent",prepared && begin(c.dir.path(),c.owner,c.plan)==Result::Conflict &&
             read(c.path("intent.json"))==original && c.newIsActive());
    }
    std::printf("%d/%d disposable rollback checks passed.\n",passed,total);
    return passed==total?0:1;
}
