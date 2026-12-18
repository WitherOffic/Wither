#include "installedmodfixture.h"
#include "../src/packmodremove.h"
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
#include <unistd.h>
#endif

namespace {
const QString rootJar = "renamed.jar", baseJar = "base.jar", sideJar = "side.jar.disabled";
const QStringList all{rootJar,baseJar,sideJar};

struct Removal : Fixture {
    PackModRemove::Ticket removal;
    explicit Removal(QString pattern = QDir::tempPath()+"/WitherRemove-XXXXXX") : Fixture(pattern) {
        const auto provider = metadata;
        metadata = [this,provider](const QString &route,const QJsonObject &body,ContentTransfer &meter) {
            routesOk &= route == "version_files";
            return provider(route,body,meter);
        };
    }
    bool check(const QStringList &names = all) {
        ContentTransfer meter;
        selection = PackModRemove::review(scope,names,metadata,meter,removal);
        return routesOk && removal && selection.value("verified").toBool();
    }
    PackModRemove::Result execute(const PackModInstall::Published &event = {}) {
        return PackModRemove::apply(removal,scope,metadata,task,editable,event);
    }
    QString stage() const {
        const auto names = QDir(instance).entryList({".withercc-mod-removal-*"},QDir::Dirs | QDir::Hidden);
        return names.size() == 1 ? instance+"/"+names.first() : QString{};
    }
    void require(QString project,QString version,QJsonArray required) {
        installed[hash(data(version))] = release(project,version,project+".jar",required);
    }
};

int dependencies() {
    {
        Removal f;
        CHECK(!f.check({baseJar}) && f.issue("required",A) && !f.removal);
        CHECK(f.selection.value("affected").toStringList() == QStringList{rootJar});
        f.add("Leaf0004","LeafOld1","leaf.jar",{dep({},a)});
        CHECK(!f.check({baseJar}) && f.issue("required",A));
        CHECK((f.selection.value("affected").toStringList() == QStringList{"leaf.jar",rootJar}));
        CHECK(!f.check({rootJar,baseJar}) && f.issue("required","Leaf0004"));
        CHECK(f.check({rootJar,baseJar,"leaf.jar"}) && f.originals() && f.clean());
        CHECK(!f.check({}) && !f.check({rootJar,rootJar}) && !f.check({"../base.jar"}));
        CHECK(!f.check({"BASE.jar"}) && !f.check({"absent.jar"}) && f.originals());
    }
    {
        Removal f;
        f.require(A,a,{dep(B)});
        f.require(B,b,{dep(A,a)});
        CHECK(!f.check({rootJar}) && f.issue("required",B));
        CHECK(!f.check({baseJar}) && f.issue("required",A));
        CHECK(f.check({baseJar,rootJar}));
        const auto result = f.execute();
        if (!result.ok()) std::fprintf(stderr,"cycle removal %s %s\n",qPrintable(result.code),qPrintable(result.file));
        CHECK(result.removed == 2);
        CHECK(readFile(f.mods+"/"+sideJar) == data(c));
    }
    {
        Removal f;
        f.require(A,a,{dep(B,{},"optional"),dep(B,b,"embedded"),dep(B,b,"incompatible")});
        f.require(C,c,{dep(B,b)});
        CHECK(f.check({baseJar}) && f.execute().ok());
        CHECK(readFile(f.mods+"/"+rootJar) == data(a) && readFile(f.mods+"/"+sideJar) == data(c));
    }
    {
        Removal f;
        f.require(A,a,{dep(B,bb)});
        CHECK(!f.check({baseJar}) && f.issue("required",A)); // declared provider, even if exact pin was broken
        f.require(A,a,{dep(A,b)});
        CHECK(!f.check({baseJar}) && f.selection.value("error") == "dependency-metadata");
    }
    {
        Removal f;
        CHECK(put(f.mods+"/unknown.jar","unidentified") && !f.check({rootJar}));
        CHECK(f.selection.value("error") == "unidentified" && !f.check({"unknown.jar"}));
        CHECK(f.check({sideJar}) && f.execute().ok());
        CHECK(readFile(f.mods+"/unknown.jar") == "unidentified" && readFile(f.mods+"/"+rootJar) == data(a));
    }
    {
        Removal f;
        CHECK(put(f.mods+"/duplicate.jar",data(a)) && !f.check() && f.selection.value("error") == "duplicate");
    }
    {
        Removal f;
        f.add("Keep0004","KeepOld1","keep.jar");
        CHECK(f.check() && f.originals() && f.clean());
        f.selection.clear();
        const auto r = f.execute();
        if (!r.ok()) std::fprintf(stderr,"removal %s %s\n",qPrintable(r.code),qPrintable(r.file));
        CHECK(r.ok() && r.removed == 3 && !f.task.cancel() && r.rollbackFailed.isEmpty() && f.stage() == r.backupPath);
        CHECK(f.routesOk && f.downloads == 0 && (f.batches == QList<int>{4,4}));
        CHECK(!QFileInfo::exists(r.backupPath+"/commit.json") && readFile(f.mods+"/keep.jar") == data("KeepOld1"));
        const auto doc = QJsonDocument::fromJson(readFile(r.backupPath+"/removed.json")).object();
        CHECK(doc.value("type") == "removal" && doc.value("pack") == pack && doc.value("entries").toArray().size() == 3);
        for (const auto &item : doc.value("entries").toArray()) {
            const auto v = item.toObject();
            const auto name = v.value("file").toString();
            const auto bytes = readFile(r.backupPath+"/originals/"+name);
            CHECK(all.contains(name) && !QFileInfo::exists(f.mods+"/"+name));
            CHECK(bytes == data(v.value("version").toString()) && hash(bytes) == v.value("sha512").toString());
        }
        CHECK(PackModInstall::recover(f.root.path(),pack).code == "clean");
        CHECK(backups(f.scope).value("rows").toList().isEmpty());
        ContentTransfer again;
        CHECK(PackModRemove::apply(f.removal,f.scope,f.metadata,again,f.editable).code == "used-plan");
        CleanupTicket prune;
        CHECK(reviewCleanup(f.scope,1,f.metadata,again,prune).value("count") == 0 && !prune);
        CHECK(readFile(r.backupPath+"/originals/"+rootJar) == data(a));
    }
    std::puts("OK direct and transitive consumers, version-only pin, cycle, optional and disabled, unknowns, exact selection, kept backups and receipts");
    return 0;
}

int failures() {
    for (int i = 0; i <= 5; ++i) {
        Removal f;
        CHECK(f.check());
        if (!i) f.task.cancel();
        const auto r = f.execute([&](const QString &,int n) {
            if (i == n) f.task.cancel();
            if (i == 4 && n == 2) throw std::runtime_error("observer");
            if (i == 5 && n == 1) f.writable = false;
        });
        CHECK(r.code == (i == 4 ? "callback" : i == 5 ? "not-editable" : "cancelled"));
        CHECK(!r.removed && r.rollbackFailed.isEmpty() && r.backupPath.isEmpty() && f.originals() && f.clean());
    }
    {
        Removal f;
        CHECK(f.check());
        const auto previous = f.removal;
        CHECK(!f.check({baseJar}) && !f.removal);
        CHECK(PackModRemove::apply(previous,f.scope,f.metadata,f.task,f.editable).code == "stale" && f.originals());
    }
    {
        Removal f;
        CHECK(f.check());
        f.scope.game = "1.20.1";
        CHECK(f.execute().code == "invalid-plan" && f.originals());
    }
    {
        Removal f;
        CHECK(f.check({rootJar}));
        f.require(B,b,{dep(A,a)});
        CHECK(f.execute().code == "required" && f.originals() && f.clean());
    }
    {
        Removal f;
        CHECK(f.check());
        f.metadata = [](const QString &,const QJsonObject &,ContentTransfer &) -> QJsonDocument { throw 1; };
        CHECK(f.execute().code == "lookup" && f.originals());
    }
    {
        Removal f;
        CHECK(f.check());
        const auto name = f.mods+"/"+rootJar;
        CHECK(QFile::rename(name,name+".aside") && put(name,data(a)));
        CHECK(f.execute().code == "changed" && f.originals() && f.clean());
    }
    {
        Removal f;
        CHECK(f.check());
        const auto name = f.mods+"/"+rootJar;
        auto changed = data(a);
        changed[44] ^= 1;
        CHECK(QFile::rename(name,name+".aside") && put(name,changed));
        CHECK(!f.execute().ok() && readFile(name) == changed && f.clean());
    }
    {
        Removal f;
        CHECK(f.check());
        const auto r = f.execute([&](const QString &,int n){ if (n == 3) put(f.mods+"/late.jar","foreign"); });
        CHECK(r.code == "changed" && f.originals() && f.clean() && readFile(f.mods+"/late.jar") == "foreign");
    }
    {
        Removal f;
        CHECK(f.check());
        const auto r = f.execute([&](const QString &,int n) {
            if (n == 1) put(f.stage()+"/originals/"+baseJar,"foreign");
        });
        CHECK(r.code == "backup" && f.originals() && r.rollbackFailed.isEmpty());
        CHECK(readFile(r.backupPath+"/originals/"+baseJar) == "foreign");
    }
    {
        Removal f;
        CHECK(f.check());
        const auto r = f.execute([&](const QString &,int n) {
            if (n == 2 && put(f.mods+"/"+rootJar,"foreign")) f.task.cancel();
        });
        CHECK(r.code == "cancelled" && r.rollbackFailed == QStringList{rootJar});
        CHECK(readFile(f.mods+"/"+rootJar) == "foreign" && readFile(r.backupPath+"/originals/"+rootJar) == data(a));
        CHECK(readFile(f.mods+"/"+baseJar) == data(b) && QFileInfo::exists(r.backupPath+"/commit.json"));
        CHECK(PackModInstall::recover(f.root.path(),pack).code == "ambiguous");
        CHECK(QFile::rename(f.mods+"/"+rootJar,f.mods+"/keep.txt"));
        CHECK(PackModInstall::recover(f.root.path(),pack).code == "rolled-back" && f.originals());
        CHECK(readFile(f.mods+"/keep.txt") == "foreign" && PackModInstall::recover(f.root.path(),pack).code == "clean");
    }
    for (const auto &path : {"/.withercc-content.lock","/.withercc-restore.lock","/game/mods/.withercc-import.lock"}) {
        Removal f;
        CHECK(f.check());
        QLockFile lock(f.instance+path);
        CHECK(lock.tryLock(0) && f.execute().code == "busy" && f.originals());
    }
    {
        Removal f;
        CHECK(f.check() && put(f.instance+"/.withercc-mod-cleanup.json","pending"));
        CHECK(f.execute().code == "interrupted" && !f.check() && f.originals());
    }
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    {
        Removal f;
        CHECK(f.check());
        const auto live = QFile::encodeName(f.mods+"/"+rootJar);
        const auto copy = f.root.filePath("outside.jar");
        CHECK(::link(live.constData(),QFile::encodeName(copy).constData()) == 0);
        const auto r=f.execute();
        CHECK(!r.ok() && r.removed==0 && r.rollbackFailed.isEmpty() && f.originals() &&
              f.clean() && readFile(copy)==data(a));
    }
#endif
    std::puts("OK lost scope and editability, stale plans, new dependency, SHA and identity mismatch, cancellation after each move, exception, locks, foreign collisions and retry");
    return 0;
}

int crash(int n) {
    Removal f(QDir::current().filePath("crash-XXXXXX"));
    if (!f.check()) return 62;
    f.execute([&](const QString &,int count){ if (count == n) std::_Exit(86); });
    return 63;
}

int recoverRemoval(const QString &exe = {}) {
    for (int i = exe.isEmpty() ? 1 : 3; i <= (exe.isEmpty() ? 7 : 3); ++i) {
        QTemporaryDir parent;
        CHECK(parent.isValid());
        QProcess child;
        child.setWorkingDirectory(parent.path());
        child.start(QCoreApplication::applicationFilePath(),{"--crash",QString::number(qMin(i,3))});
        CHECK(child.waitForFinished(15000) && child.exitCode() == 86);
        const auto dirs = QDir(parent.path()).entryList({"crash-*"},QDir::Dirs);
        CHECK(dirs.size() == 1);
        const auto root = parent.filePath(dirs.first()), instance = root+"/instances/"+pack, mods = instance+"/game/mods";
        const auto stages = QDir(instance).entryList({".withercc-mod-removal-*"},QDir::Dirs | QDir::Hidden);
        CHECK(stages.size() == 1);
        const auto stage = instance+"/"+stages.first(), marker = stage+"/commit.json";
        const auto first = stage+"/originals/"+rootJar, last = stage+"/originals/"+sideJar;
        CHECK(readFile(first) == data(a) && !QFileInfo::exists(mods+"/"+rootJar) && QFileInfo::exists(marker));
        if (i > 3) {
            if (i == 4) {
                auto bytes = data(c);
                bytes[48] ^= 1;
                QFile file(last);
                CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size());
                file.close();
            }
            if (i == 5) CHECK(QFile::rename(last,root+"/aside") && put(last,data(c)));
            if (i == 6) CHECK(put(stage+"/originals/extra.jar","extra"));
            if (i == 7) CHECK(QFile::rename(marker,root+"/aside") && put(marker,"bad"));
            CHECK(!PackModInstall::recover(root,pack).ok() && QFileInfo::exists(marker));
            CHECK(readFile(first) == data(a) && !QFileInfo::exists(mods+"/"+rootJar) && !QFileInfo::exists(mods+"/"+baseJar));
            continue;
        }
        if (exe.isEmpty()) {
            const auto r = PackModInstall::recover(root,pack);
            CHECK(r.code == "rolled-back" && r.moved == i);
        } else CHECK(startWither(exe,root,stage) == 0);
        CHECK(readFile(mods+"/"+rootJar) == data(a) && readFile(mods+"/"+baseJar) == data(b));
        CHECK(readFile(mods+"/"+sideJar) == data(c) && QFileInfo::exists(stage+"/rolled-back.json"));
        CHECK(PackModInstall::recover(root,pack).code == "clean");
    }
    std::puts(exe.isEmpty() ? "OK subprocess exits after each removal, tamper detection and idempotent recovery" :
                              "OK provisional removal reversed by Wither startup on isolated portable data");
    return 0;
}
PackModRemove::RestoreTicket restorePlan(Removal &f,const QString &backup,QVariantMap *details=nullptr) {
    PackModRemove::RestoreTicket ticket;
    ContentTransfer inspect;
    const auto report=PackModRemove::reviewRestore(f.scope,backup,f.metadata,inspect,ticket);
    if(details) *details=report;
    if(!report.value("verified").toBool()) ticket.reset();
    return ticket;
}

bool removalBackupIntact(const QString &path) {
    return QFileInfo::exists(path+"/removed.json") &&
        readFile(path+"/originals/"+rootJar)==data(a) &&
        readFile(path+"/originals/"+baseJar)==data(b) &&
        readFile(path+"/originals/"+sideJar)==data(c);
}

int restoreChecks() {
    {
        Removal f;
        const auto world=f.instance+"/game/world-marker.txt";
        CHECK(put(world,"untouched-world") && f.check());
        const auto removed=f.execute();
        CHECK(removed.ok() && removalBackupIntact(removed.backupPath));
        const auto listed=PackModRemove::backups(f.scope).value("rows").toList();
        CHECK(listed.size()==1 && listed.first().toMap().value("backupPath").toString()==removed.backupPath);
        const auto approved=restorePlan(f,removed.backupPath);
        CHECK(approved);
        ContentTransfer task;
        const auto restored=PackModRemove::restore(approved,f.scope,f.metadata,task,f.editable);
        if(!restored.ok()) std::fprintf(stderr,"restore failed: %s %s\n",qPrintable(restored.code),qPrintable(restored.file));
        CHECK(restored.ok() && restored.restored==3 && f.originals() && restored.recoveryPath.isEmpty());
        CHECK(removalBackupIntact(removed.backupPath) && readFile(world)=="untouched-world" && f.downloads==0);
        QVariantMap duplicate;
        CHECK(!restorePlan(f,removed.backupPath,&duplicate) && duplicate.value("error")=="collision");
    }
    {
        Removal f;
        CHECK(f.check());
        const auto removed=f.execute();
        CHECK(removed.ok());
        auto approved=restorePlan(f,removed.backupPath);
        CHECK(approved && put(f.mods+"/"+baseJar,"foreign"));
        ContentTransfer task;
        CHECK(PackModRemove::restore(approved,f.scope,f.metadata,task,f.editable).code=="collision");
        CHECK(readFile(f.mods+"/"+baseJar)=="foreign" && !QFileInfo::exists(f.mods+"/"+rootJar) &&
            removalBackupIntact(removed.backupPath));
    }
    {
        Removal f;
        CHECK(f.check());
        const auto removed=f.execute();
        CHECK(removed.ok());
        auto approved=restorePlan(f,removed.backupPath);
        CHECK(approved);
        ContentTransfer task;
        const auto result=PackModRemove::restore(approved,f.scope,f.metadata,task,f.editable,
            [&](const QString &,int n){ if(n==2) task.cancel(); });
        CHECK(result.code=="cancelled" && result.rollbackFailed.isEmpty() && result.recoveryPath.isEmpty());
        CHECK(QDir(f.mods).entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden).isEmpty() &&
            removalBackupIntact(removed.backupPath));
    }
    {
        Removal f;
        CHECK(f.check());
        const auto removed=f.execute();
        CHECK(removed.ok());
        auto approved=restorePlan(f,removed.backupPath);
        QFile changed(removed.backupPath+"/originals/"+rootJar);
        CHECK(approved && changed.open(QIODevice::WriteOnly|QIODevice::Truncate) && changed.write("modified")==8);
        changed.close();
        ContentTransfer task;
        CHECK(!PackModRemove::restore(approved,f.scope,f.metadata,task,f.editable).ok());
        CHECK(readFile(removed.backupPath+"/originals/"+rootJar)=="modified" &&
            !QFileInfo::exists(f.mods+"/"+rootJar) && !QFileInfo::exists(f.mods+"/"+baseJar));
    }
    {
        Removal f;
        CHECK(f.check());
        const auto removed=f.execute();
        CHECK(removed.ok());
        auto approved=restorePlan(f,removed.backupPath);
        CHECK(approved);
        ContentTransfer task;
        bool inserted=false;
        const auto result=PackModRemove::restore(approved,f.scope,f.metadata,task,f.editable,
            [&](const QString &,int n){ if(n==1) inserted=put(f.mods+"/"+baseJar,"late-foreign"); });
        CHECK(inserted && result.code=="collision" && result.rollbackFailed.isEmpty() &&
            result.recoveryPath.isEmpty() && readFile(f.mods+"/"+baseJar)=="late-foreign" &&
            !QFileInfo::exists(f.mods+"/"+rootJar) && !QFileInfo::exists(f.mods+"/"+sideJar) &&
            removalBackupIntact(removed.backupPath));
    }
    {
        Removal f, other;
        CHECK(f.check());
        const auto removed=f.execute();
        CHECK(removed.ok());
        QVariantMap denied;
        CHECK(!restorePlan(other,removed.backupPath,&denied) && denied.value("error")=="receipt" &&
            other.originals() && removalBackupIntact(removed.backupPath));
    }
    std::puts("OK restore exact backup, preserve worlds, conflicts before and during restore, cancellation, tamper, isolated packs");
    return 0;
}

int crashRestore(int n) {
    Removal f(QDir::current().filePath("crash-XXXXXX"));
    if(!f.check()) return 62;
    const auto removed=f.execute();
    if(!removed.ok()) return 64;
    const auto ticket=restorePlan(f,removed.backupPath);
    if(!ticket) return 65;
    ContentTransfer task;
    PackModRemove::restore(ticket,f.scope,f.metadata,task,f.editable,[&](const QString &,int i){
        if(i==n) std::_Exit(86);
    });
    return 63;
}

int recoverRestore(const QString &exe = {}) {
    for(int count: {1,2,3}) {
        QTemporaryDir parent;
        CHECK(parent.isValid());
        QProcess child;
        child.setWorkingDirectory(parent.path());
        child.start(QCoreApplication::applicationFilePath(),{"--crash-restore",QString::number(count)});
        CHECK(child.waitForFinished(15000) && child.exitCode()==86);
        const auto dirs=QDir(parent.path()).entryList({"crash-*"},QDir::Dirs);
        CHECK(dirs.size()==1);
        const auto root=parent.filePath(dirs.first()), instance=root+"/instances/"+pack, mods=instance+"/game/mods";
        const auto flags=QDir::Dirs|QDir::Hidden;
        const auto stages=QDir(instance).entryList({".withercc-mod-install-*"},flags);
        const auto backups=QDir(instance).entryList({".withercc-mod-removal-*"},flags);
        CHECK(stages.size()==1 && backups.size()==1 && removalBackupIntact(instance+"/"+backups.first()));
        const auto stage=instance+"/"+stages.first();
        CHECK(QFileInfo::exists(stage+"/commit.json") && QFileInfo::exists(mods+"/"+rootJar));
        if(exe.isEmpty()) {
            const auto outcome=PackModInstall::recover(root,pack);
            if(!outcome.ok()) std::fprintf(stderr,"restore recovery failed: %s %s\n",qPrintable(outcome.code),qPrintable(outcome.file));
            CHECK(outcome.code=="rolled-back" && outcome.moved==count);
        } else {
            const QJsonObject local{{"Id",pack},{"Name","Restore fixture"},{"Minecraft","1.21.1"},{"Loader","Fabric"}};
            CHECK(put(root+"/pack-catalog.json",QJsonDocument(QJsonObject{{"version",1},{"packs",QJsonArray{local}}}).toJson()));
            QProcess app;
            app.setWorkingDirectory(root);
            app.start(exe,{"--portable-data",root});
            CHECK(app.waitForStarted(8000));
            QElapsedTimer clock;
            clock.start();
            while(QFileInfo::exists(stage) && clock.elapsed()<15000 && !app.waitForFinished(50)) {}
            const bool running=app.state()==QProcess::Running;
            if(running) { app.kill(); app.waitForFinished(5000); }
            CHECK(running);
        }
        CHECK(!QFileInfo::exists(stage) && removalBackupIntact(instance+"/"+backups.first()));
        for(const auto &name:all) CHECK(!QFileInfo::exists(mods+"/"+name));
        CHECK(PackModInstall::recover(root,pack).code=="clean");
    }
    std::puts("OK interrupted restore reverts partial or fully published uncommitted copies and keeps backup");
    return 0;
}
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto args = app.arguments();
    if (argc == 3 && args[1] == "--crash-restore") return crashRestore(args[2].toInt());
    if (argc == 3 && args[1] == "--restore-startup") return recoverRestore(args[2]);
    if (argc == 2 && args[1] == "--restore-recovery") return recoverRestore();
    if (argc == 2 && args[1] == "--restore") return restoreChecks();
    if (argc == 3 && args[1] == "--crash") return crash(args[2].toInt());
    if (argc == 3 && args[1] == "--startup") return recoverRemoval(args[2]);
    if (argc == 2 && args[1] == "--recovery") return recoverRemoval();
    if (argc == 2 && args[1] == "--failures") return failures();
    return dependencies();
}
