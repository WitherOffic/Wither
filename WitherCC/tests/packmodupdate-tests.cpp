#include "installedmodfixture.h"
#include "../src/packmodpresence.h"
#include "../src/packcontentfiles.h"
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
#include <unistd.h>
#endif

namespace {

bool required(const Fixture &f) {
    QJsonArray rows;
    auto require=[&](const QString &file,const QString &version) {
        const auto original=data(version);
        rows.append(QJsonObject{{"Path","mods/"+file},{"Sha512",hash(original)},{"Bytes",original.size()}});
    };
    require("renamed.jar",a);
    require("base.jar",b);
    require("side.jar",c);
    return put(f.instance+"/import-pending.json",QJsonDocument(QJsonObject{
        {"Format",1},{"Provider","Modrinth"},{"Required",rows}
    }).toJson(QJsonDocument::Compact));
}

int presenceChecks() {
    Fixture f;
    const auto missing=[&]{return PackModPresence::missing(f.instance,pack);};
    const auto verify=[&](int remaining,int missingCount,int conflicts) {
        ContentTransfer meter;
        const auto result=PackPending::verifyInstalled(f.instance,meter,pack);
        return result.error.isEmpty() && result.remaining==remaining && result.missing==missingCount &&
            result.conflicts==conflicts && result.added==3-remaining;
    };
    CHECK(required(f) && missing().isEmpty());
    {
        const auto folder=f.root.filePath("disabled-submission");
        CHECK(QDir().mkdir(folder) && put(folder+"/side.jar",data(c)));
        ContentTransfer manual;
        const auto chosen=PackPending::add(f.instance,"mods/side.jar",QUrl::fromLocalFile(folder+"/side.jar"),manual,pack);
        CHECK(!chosen.error.isEmpty() && !QFileInfo::exists(f.mods+"/side.jar"));
        ContentTransfer batch;
        const auto found=PackPending::addFolder(f.instance,QUrl::fromLocalFile(folder),batch,pack);
        CHECK(found.error.isEmpty() && found.conflicts==1 && !QFileInfo::exists(f.mods+"/side.jar"));
    }
    CHECK(verify(0,0,0)); // original expected bytes and intentionally disabled original
    CHECK(QFile::rename(f.mods+"/renamed.jar",f.mods+"/unrelated.jar") && missing()=="mods/renamed.jar" && verify(1,1,0));
    CHECK(QFile::rename(f.mods+"/unrelated.jar",f.mods+"/renamed.jar"));
    CHECK(PackContentFiles::moveContent(f.instance,1,"renamed.jar",false).isEmpty() && missing().isEmpty() && verify(0,0,0));
    CHECK(PackContentFiles::moveContent(f.instance,1,"renamed.jar",true).isEmpty() && missing().isEmpty());
    CHECK(f.plan({A,B,C}) && f.run().ok() && missing().isEmpty() && verify(0,0,0));
    CHECK(PackPending::display(f.instance,pack)["rows"].toList().isEmpty());
    CHECK(QFile::rename(f.mods+"/base.jar",f.root.filePath("ok.bak")));
    auto tampered=data(bb);
    tampered[5]^=1; // same path and size; only digest check proves this is not the approved version
    CHECK(put(f.mods+"/base.jar",tampered) && verify(1,0,1));
    CHECK(QFile::remove(f.mods+"/base.jar") && QFile::rename(f.root.filePath("ok.bak"),f.mods+"/base.jar") && verify(0,0,0)); // real reviewed rename/update
    CHECK(QFile::rename(f.mods+"/root-new.jar",f.mods+"/unrelated.jar") && missing()=="mods/root-new.jar" && verify(1,1,0));
    // An old copy put back under the manifest filename must not hide a
    // missing, explicitly upgraded mod from the launch preflight.
    CHECK(put(f.mods+"/renamed.jar",data(a)) && put(f.mods+"/side.jar.disabled",data(c)) &&
          missing()=="mods/root-new.jar");
    CHECK(QFile::remove(f.mods+"/renamed.jar") && QFile::remove(f.mods+"/side.jar.disabled"));
    CHECK(QFile::rename(f.mods+"/unrelated.jar",f.mods+"/root-new.jar"));
    CHECK(PackContentFiles::moveContent(f.instance,1,"root-new.jar",false).isEmpty() && missing().isEmpty() && verify(0,0,0));
    CHECK(PackContentFiles::moveContent(f.instance,1,"root-new.jar",true).isEmpty() && missing().isEmpty());
    {
        const auto folder=f.root.filePath("local-submission");
        CHECK(QDir().mkdir(folder));
        const auto manifest=QDir(f.instance).filePath("import-pending.json");
        auto doc=QJsonDocument::fromJson(readFile(manifest)).object();
        auto rows=doc["Required"].toArray();
        const auto independent=data("Extra001");
        const auto another=data("Extra002");
        rows.append(QJsonObject{{"Path","mods/extra.jar"},{"Sha512",hash(independent)},{"Bytes",independent.size()}});
        rows.append(QJsonObject{{"Path","mods/another.jar"},{"Sha512",hash(another)},{"Bytes",another.size()}});
        doc["Required"]=rows;
        CHECK(QFile::remove(manifest) && put(manifest,QJsonDocument(doc).toJson()));
        CHECK(put(folder+"/old.jar",data(a)) && put(folder+"/base.jar",data(b)) &&
              put(folder+"/extra.jar",independent) && put(f.root.filePath("another.jar"),another));
        CHECK(QFile::rename(f.mods+"/root-new.jar",f.root.filePath("moved.jar")));
        ContentTransfer manualOld;
        const auto old=PackPending::add(f.instance,"mods/renamed.jar",QUrl::fromLocalFile(folder+"/old.jar"),manualOld,pack);
        CHECK(!old.error.isEmpty() && !QFileInfo::exists(f.mods+"/renamed.jar"));
        ContentTransfer noDowngrade;
        const auto repair=PackPending::repair(f.instance,"mods/base.jar",QUrl::fromLocalFile(folder+"/base.jar"),noDowngrade,false,pack);
        CHECK(!repair.error.isEmpty() && readFile(f.mods+"/base.jar")==data(bb));
        ContentTransfer folderImport;
        const auto imported=PackPending::addFolder(f.instance,QUrl::fromLocalFile(folder),folderImport,pack);
        CHECK(imported.error.isEmpty() && imported.added==1 && imported.conflicts==1 && imported.remaining==2 &&
              readFile(f.mods+"/extra.jar")==independent && !QFileInfo::exists(f.mods+"/renamed.jar"));
        ContentTransfer manualNew;
        const auto extra=PackPending::add(f.instance,"mods/another.jar",QUrl::fromLocalFile(f.root.filePath("another.jar")),manualNew,pack);
        CHECK(extra.error.isEmpty() && extra.added==1 && extra.remaining==1 && readFile(f.mods+"/another.jar")==another);
        CHECK(QFile::rename(f.root.filePath("moved.jar"),f.mods+"/root-new.jar"));
        ContentTransfer recheck;
        const auto final=PackPending::verifyInstalled(f.instance,recheck,pack);
        CHECK(final.error.isEmpty() && final.remaining==0 && final.added==5);
    }
    std::puts("OK missing material vs reviewed rename, disable, Library archive/restore and old snapshot import cannot downgrade approved updates");
    return 0;
}

int checks() {
    CHECK(presenceChecks()==0);
    {
        Fixture f;
        CHECK(!f.plan({A}) && f.issue("required",A));
        CHECK(!f.plan({B}) && f.issue("required",A)); // unchanged consumer pins B v1
        CHECK(!f.plan({A,A}) && !f.plan({}) && f.downloads == 0);
        CHECK(f.plan({A,B,C}) && f.listing.value("rows").toList().size() == 3);
        f.selection.clear();
        const auto r = f.run();
        if (!r.ok()) std::fprintf(stderr,"update %s file %s\n",qPrintable(r.code),qPrintable(r.file));
        CHECK(r.ok() && r.updated == 3 && f.downloads == 3 && !f.task.cancel());
        CHECK(readFile(f.mods+"/root-new.jar") == data(aa) && readFile(f.mods+"/base.jar") == data(bb));
        CHECK(readFile(f.mods+"/side-new.jar.disabled") == data(cc) && !QFileInfo::exists(f.mods+"/side-new.jar"));
        CHECK(!QFileInfo::exists(f.mods+"/renamed.jar") && !QFileInfo::exists(f.mods+"/side.jar.disabled"));
        CHECK(readFile(r.backupPath+"/originals/renamed.jar") == data(a));
        CHECK(readFile(r.backupPath+"/originals/base.jar") == data(b));
        CHECK(readFile(r.backupPath+"/originals/side.jar.disabled") == data(c));
        const auto receipt = QJsonDocument::fromJson(readFile(r.backupPath+"/backup.json")).object();
        CHECK(receipt.value("entries").toArray().size() == 3 && !QFileInfo::exists(r.backupPath+"/commit.json"));
        CHECK(PackModInstall::recover(f.root.path(),pack).code == "clean");
        ContentTransfer second;
        CHECK(PackModUpdate::apply(f.ticket,f.scope,f.download,second,f.editable).code == "used-plan");
    }
    {
        Fixture f;
        f.offer(A,a,aa,"root-new.jar",{dep(C)});
        CHECK(!f.plan({A}) && f.issue("required",A)); // disabled dependency cannot satisfy requirement
        f.offer(A,a,aa,"root-new.jar",{dep({},b,"incompatible")});
        CHECK(!f.plan({A}) && f.issue("incompatible",A) && f.originals());
        f.offer(A,a,aa,"root-new.jar",{dep({},bb)});
        f.offer(B,b,bb,"base.jar",{dep(A,aa)});
        CHECK(f.plan() && f.run().ok()); // jointly satisfiable cycle
    }
    {
        Fixture f;
        f.add("Keep0004","KeepOld1","keep.jar",{dep(A,aa,"incompatible")});
        CHECK(!f.plan() && f.issue("incompatible","Keep0004") && f.originals());
    }
    {
        Fixture f;
        f.add("Keep0004","KeepOld1","keep.jar",{dep("Lost0005")});
        CHECK(f.plan() && f.run().ok()); // pre-existing unrelated issue
    }
    {
        Fixture f;
        CHECK(put(f.mods+"/unknown.jar","unidentified") && !f.plan());
        CHECK(f.selection.value("error") == "unidentified" && f.originals());
        CHECK(f.plan({C}) && f.run().ok() && readFile(f.mods+"/unknown.jar") == "unidentified");
    }
    std::puts("OK selection: direct/reverse pins, cycle, denied version, disabled and unknown mods, unaffected issues, renamed files and backups");
    for (int i = 0; i < 8; ++i) {
        Fixture f;
        auto next = f.updates.value(hash(data(a))).toObject();
        if (i == 0) next["version_type"] = "beta";
        if (i == 1) next["loaders"] = QJsonArray{"forge"};
        if (i == 2) next["game_versions"] = QJsonArray{"1.20.1"};
        if (i == 3) next["date_published"] = "2024-01-01T00:00:00Z";
        if (i == 4) next = release(B,aa,"other.jar");
        if (i == 5) next["dependencies"] = QJsonArray{dep({})};
        if (i == 6) next["environment"] = "server_only";
        if (i == 7) next["files"] = QJsonArray{};
        f.updates[hash(data(a))] = next;
        CHECK(!f.plan() && f.listing.value("rejected").toStringList().contains("renamed.jar"));
        CHECK(f.originals() && f.downloads == 0);
    }
    {
        Fixture f;
        f.offer(A,a,aa,"BASE.JAR");
        CHECK(!f.plan() && f.selection.value("error") == "collision");
        CHECK(put(f.mods+"/copy.jar",data(a)) && !f.plan() && f.listing.value("error") == "duplicate");
    }
    {
        Fixture f;
        for (int i = 0; i < 62; ++i)
            CHECK(put(f.mods+"/"+QString::number(i)+".jar.disabled",QByteArray::number(i)));
        CHECK(f.plan() && (f.batches == QList<int>{64,1}));
        f.metadata = [](const QString &,const QJsonObject &,ContentTransfer &){ return QJsonDocument{}; };
        CHECK(!f.plan() && !f.inventory && !f.ticket && f.listing.value("error") == "lookup");
    }
    std::puts("OK metadata: stable release, date, game, loader, identity, malformed dependency, collisions, duplicate hashes, 64+1 and failure");
    {
        Fixture f;
        f.offer(A,a,aa,"side.jar");
        CHECK(!f.plan() && f.selection.value("error") == "collision");
        f.offer(A,a,aa,"RENAMED.jar");
        CHECK(!f.plan() && f.selection.value("error") == "collision");
    }
    {
        Fixture f;
        CHECK(f.plan());
        auto wrong = f.scope;
        wrong.game = "1.20.1";
        CHECK(PackModUpdate::apply(f.ticket,wrong,f.download,f.task,f.editable).code == "invalid-plan");
        const auto old = f.inventory;
        ContentTransfer refresh;
        CHECK(scan(f.scope,{},refresh,f.inventory).value("error") == "input");
        CHECK(f.run().code == "stale" && f.downloads == 0 && f.originals());
        CHECK(review(old,{A,B},f.ticket).value("error") == "stale" && !f.ticket);
    }
    for (int i = 0; i < 4; ++i) {
        Fixture f;
        CHECK(f.plan());
        const auto provider = f.download;
        f.download = [&](const QUrl &key,qint64 expected,QIODevice &sink,ContentTransfer &meter) {
            if (i == 0) { meter.cancel(); return false; }
            if (i == 1) return false;
            if (i == 2) throw std::runtime_error("source");
            if (f.downloads == 0 && !put(f.mods+"/external.jar","external")) return false;
            return provider(key,expected,sink,meter);
        };
        const auto r = f.run();
        const QStringList expected{"cancelled","download","callback","changed"};
        CHECK(r.code == expected.at(i) && f.originals() && f.clean());
        if (i == 3) CHECK(readFile(f.mods+"/external.jar") == "external");
    }
    {
        Fixture f;
        CHECK(f.plan());
        const auto r = f.run([&](const QString &,int n){ if (n == 2) put(f.mods+"/late.jar","late"); });
        CHECK(r.code == "changed" && f.originals() && f.clean() && readFile(f.mods+"/late.jar") == "late");
    }
    std::puts("OK stale scope, failed refresh, cancelled and failed sources, changes during download and after publication");
    for (int phase = 0; phase <= 3; ++phase) {
        Fixture f;
        CHECK(f.plan({A,B,C}));
        if (!phase) f.task.cancel();
        const auto r = f.run([&](const QString &,int n){ if (n == phase) f.task.cancel(); });
        CHECK(r.code == "cancelled" && !r.updated && r.rollbackFailed.isEmpty() && f.originals() && f.clean());
    }
    {
        Fixture f;
        CHECK(f.plan());
        f.editable = [&]{
            if (!QFileInfo::exists(f.mods+"/renamed.jar") && !QFileInfo::exists(f.mods+"/root-new.jar"))
                f.task.cancel();
            return true;
        };
        CHECK(f.run().code == "cancelled" && f.originals() && f.clean());
    }
    {
        Fixture f;
        CHECK(f.plan());
        const auto r = f.run([&](const QString &,int){ f.writable = false; });
        CHECK(r.code == "not-editable" && f.originals() && f.clean());
    }
    {
        Fixture f;
        CHECK(f.plan());
        const auto r = f.run([](const QString &,int n){ if (n == 2) throw std::runtime_error("observer"); });
        CHECK(r.code == "callback" && f.originals() && f.clean());
    }
    {
        Fixture f;
        CHECK(f.plan());
        f.remote[url(B,bb,"base.jar")][48] ^= 1;
        CHECK(f.run().code == "sha512" && f.downloads == 2 && f.originals() && f.clean());
    }
    {
        Fixture f;
        f.offer(B,b,bb,"base.jar",{},QByteArray(90,'x'));
        CHECK(f.plan() && f.run().code == "jar" && f.originals() && f.clean());
    }
    {
        Fixture f;
        CHECK(f.plan());
        auto changed = data(b);
        changed[47] ^= 1;
        QFile out(f.mods+"/base.jar");
        CHECK(out.open(QIODevice::WriteOnly | QIODevice::Truncate) && out.write(changed) == changed.size());
        out.close();
        CHECK(f.run().code == "changed" && f.downloads == 0 && readFile(f.mods+"/base.jar") == changed);
    }
    {
        Fixture f;
        CHECK(f.plan());
        QLockFile lock(f.mods+"/.withercc-import.lock");
        CHECK(lock.tryLock(0) && f.run().code == "busy" && f.downloads == 0 && f.originals());
    }
    std::puts("OK rollback: cancellation before/after each rename and between backup/publication, lost editability, exception, SHA-512, JAR, stale input and lock");
    {
        Fixture f;
        f.offer(B,b,bb,"base-v2.jar");
        CHECK(f.plan());
        bool inserted = false;
        const auto r = f.run([&](const QString &,int n){ if (n == 1) inserted = put(f.mods+"/base-v2.jar","foreign"); });
        CHECK(inserted && r.code == "publish" && r.rollbackFailed.isEmpty() && f.originals() && f.clean());
        CHECK(readFile(f.mods+"/base-v2.jar") == "foreign");
    }
    {
        Fixture f;
        CHECK(f.plan());
        const auto r = f.run([&](const QString &,int){
            if (put(f.mods+"/renamed.jar","foreign")) f.task.cancel();
        });
        CHECK(r.code == "cancelled" && r.rollbackFailed.contains("renamed.jar"));
        CHECK(readFile(r.backupPath+"/originals/renamed.jar") == data(a) && readFile(f.mods+"/renamed.jar") == "foreign");
        CHECK(!PackModInstall::recover(f.root.path(),pack).ok());
        CHECK(QFile::rename(f.mods+"/renamed.jar",f.mods+"/keep.txt"));
        CHECK(PackModInstall::recover(f.root.path(),pack).code == "rolled-back" && f.originals());
        CHECK(readFile(f.mods+"/keep.txt") == "foreign");
    }
    std::puts("OK collisions: preserve foreign target, retain originals on blocked rollback, retry after clearing obstruction");
    return 0;
}


struct Updated : Fixture {
    using Fixture::Fixture;
    QString saved;
    RollbackTicket undo;
    ContentTransfer reverting;
    bool advance() {
        if (!plan({A,B,C})) return false;
        const auto r = run();
        if (!r.ok()) return false;
        saved = r.backupPath;
        for (auto it = updates.constBegin(); it != updates.constEnd(); ++it) {
            const auto v = it.value().toObject();
            installed[hash(data(v.value("id").toString()))] = v;
        }
        batches.clear();
        const auto original = metadata;
        metadata = [this,original](const QString &route,const QJsonObject &body,ContentTransfer &meter) {
            routesOk &= route == "version_files";
            return original(route,body,meter);
        };
        return true;
    }
    bool preview() {
        ContentTransfer read;
        selection = reviewRollback(scope,saved,metadata,read,undo);
        return routesOk && undo && selection.value("verified").toBool();
    }
    Result restoreNow(const PackModInstall::Published &event = {}) {
        return PackModUpdate::rollback(undo,scope,reverting,editable,event);
    }
    bool latest() const {
        return readFile(mods+"/root-new.jar") == data(aa) && readFile(mods+"/base.jar") == data(bb) &&
            readFile(mods+"/side-new.jar.disabled") == data(cc) && !QFileInfo::exists(mods+"/renamed.jar") &&
            !QFileInfo::exists(mods+"/side.jar.disabled");
    }
    bool intact() const {
        return readFile(saved+"/originals/renamed.jar") == data(a) &&
               readFile(saved+"/originals/base.jar") == data(b) &&
               readFile(saved+"/originals/side.jar.disabled") == data(c) &&
               QFileInfo::exists(saved+"/backup.json") && !QFileInfo::exists(saved+"/commit.json");
    }
};

bool corrupt(const QString &path) {
    auto bytes = readFile(path);
    if (bytes.size() <= 50) return false;
    bytes[50] ^= 1;
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}

int rollbackChecks() {
    {
        Updated f;
        CHECK(f.advance());
        const auto history = backups(f.scope).value("rows").toList();
        CHECK(history.size() == 1 && history.first().toMap().value("backupPath") == f.saved);
        CHECK(f.preview() && (f.batches == QList<int>{3,3}));
        const auto rows = f.selection.value("rows").toList();
        CHECK(rows.size() == 3 && rows.first().toMap().value("filename") == "renamed.jar");
        CHECK(rows.last().toMap().value("filename") == "side.jar.disabled");
        const auto originalReceipt = readFile(f.saved+"/backup.json");
        const auto result = f.restoreNow();
        if (!result.ok()) std::fprintf(stderr,"rollback %s %s\n",qPrintable(result.code),qPrintable(result.file));
        CHECK(result.code == "restored" && result.updated == 3 && f.downloads == 3 && !f.reverting.cancel());
        CHECK(f.originals() && f.intact() && readFile(f.saved+"/backup.json") == originalReceipt);
        CHECK(!QFileInfo::exists(f.mods+"/side-new.jar.disabled") && !QFileInfo::exists(f.mods+"/side.jar"));
        CHECK(result.backupPath != f.saved && readFile(result.backupPath+"/originals/root-new.jar") == data(aa));
        CHECK(readFile(result.backupPath+"/originals/base.jar") == data(bb));
        CHECK(readFile(result.backupPath+"/originals/side-new.jar.disabled") == data(cc));
        CHECK(backups(f.scope).value("rows").toList().size() == 2);
        CHECK(PackModInstall::recover(f.root.path(),pack).code == "clean");
        ContentTransfer repeated;
        CHECK(PackModUpdate::rollback(f.undo,f.scope,repeated,f.editable).code == "used-plan");
        CHECK(!f.preview() && f.selection.value("error") == "changed");
        f.saved = result.backupPath;
        CHECK(f.preview() && PackModUpdate::rollback(f.undo,f.scope,repeated,f.editable).ok());
        CHECK(f.latest() && f.downloads == 3);
    }
    std::puts("OK receipt history, whole batch, exact names and disabled state, preserved originals, inverse backup, no network JAR");
    for (int i = 0; i < 7; ++i) {
        Updated f;
        CHECK(f.advance());
        if (i == 0) f.add("Keep0004","KeepOld1","keep.jar",{dep(B,bb)});
        if (i == 1) f.add("Keep0004","KeepOld1","keep.jar",{dep(A,a,"incompatible")});
        if (i == 2) f.installed[hash(data(a))] = release(A,a,"root.jar",{dep(C,c)});
        if (i == 3) f.installed[hash(data(a))] = release(A,a,"root.jar",{dep({},b,"incompatible")});
        if (i == 4) CHECK(put(f.mods+"/unknown.jar","unidentified"));
        if (i == 5) f.installed.remove(hash(data(b)));
        if (i == 6) f.installed[hash(data(b))] = release(A,b,"wrong.jar");
        CHECK(!f.preview() && !f.undo && f.latest() && f.intact());
        if (i < 4) CHECK(f.issue(i%2 ? "incompatible" : "required",i < 2 ? "Keep0004" : A));
        if (i == 4) CHECK(f.selection.value("error") == "unidentified");
        if (i >= 5) CHECK(f.selection.value("error") == "backup-metadata");
    }
    {
        Updated f;
        CHECK(f.advance());
        f.metadata = [](const QString &,const QJsonObject &,ContentTransfer &) -> QJsonDocument { throw 1; };
        CHECK(!f.preview() && f.selection.value("error") == "lookup" && f.latest());
    }
    std::puts("OK reverse pins, direct and reverse exclusions, disabled requirement, unknown active and missing or incorrect metadata");
    for (int i = 0; i < 7; ++i) {
        Updated f;
        CHECK(f.advance());
        const auto receipt = f.saved+"/backup.json";
        const auto original = f.saved+"/originals/base.jar";
        if (i == 0) CHECK(corrupt(receipt));
        if (i == 1) CHECK(corrupt(original));
        if (i == 2) CHECK(QFile::rename(original,original+".moved") && put(original,data(b)));
        if (i == 3) CHECK(put(f.saved+"/rolled-back.json","closed"));
        if (i == 4) f.saved += "/../"+QFileInfo(f.saved).fileName();
        if (i == 5) CHECK(put(f.mods+"/renamed.jar.disabled","other"));
        if (i == 6) CHECK(QFile::rename(f.mods+"/base.jar",f.mods+"/keep.txt") && put(f.mods+"/base.jar",data(bb)));
        CHECK(!f.preview() && !f.undo && f.latest());
        const QStringList errors{"receipt","sha512","backup-changed","receipt","receipt","collision","changed"};
        CHECK(f.selection.value("error") == errors.at(i));
        if (i == 0 || i == 3) CHECK(backups(f.scope).value("rows").toList().isEmpty());
    }
    {
        Updated f, other;
        CHECK(f.advance() && other.advance());
        f.saved = other.saved;
        CHECK(!f.preview() && f.selection.value("error") == "receipt" && f.latest() && other.latest());
    }
    std::puts("OK reject invalid receipt, altered SHA-512, identical copies with new IDs, conflicting names and cross-scope paths");
    for (int i = 0; i < 8; ++i) {
        Updated f;
        CHECK(f.advance() && f.preview());
        const auto original = f.saved+"/originals/renamed.jar";
        if (i == 0) CHECK(corrupt(original));
        if (i == 1) CHECK(corrupt(f.saved+"/backup.json"));
        if (i == 2) CHECK(QFile::rename(original,original+".moved") && put(original,data(a)));
        if (i == 3) CHECK(QFile::rename(f.mods+"/base.jar",f.mods+"/keep.txt") && put(f.mods+"/base.jar",data(bb)));
        if (i == 4) CHECK(put(f.mods+"/late.jar","late"));
        if (i == 5) f.writable = false;
        if (i == 6) f.scope.game = "1.20.1";
        if (i == 7) CHECK(corrupt(f.mods+"/base.jar"));
        const auto current = readFile(f.mods+"/base.jar");
        const auto r = f.restoreNow();
        const QStringList errors{"sha512","receipt","backup-changed","original","changed","not-editable","invalid-plan","changed"};
        CHECK(r.code == errors.at(i) && r.updated == 0 && r.rollbackFailed.isEmpty());
        CHECK(readFile(f.mods+"/base.jar") == current && readFile(f.mods+"/root-new.jar") == data(aa));
        CHECK(!QFileInfo::exists(f.mods+"/renamed.jar") && f.downloads == 3);
    }
    {
        Updated f;
        CHECK(f.advance() && f.preview());
        const auto old = f.undo;
        f.saved += "/bogus";
        CHECK(!f.preview() && !f.undo);
        CHECK(PackModUpdate::rollback(old,f.scope,f.reverting,f.editable).code == "stale" && f.latest());
    }
    std::puts("OK recheck after confirmation, receipt, current and stored identities, SHA-512, stale scope and lost editability");
    for (int i = 0; i <= 5; ++i) {
        Updated f;
        CHECK(f.advance() && f.preview());
        if (!i) f.reverting.cancel();
        const auto result = f.restoreNow([&](const QString &,int n){
            if (n == i) f.reverting.cancel();
            if (i == 4 && n == 2) throw std::runtime_error("undo");
            if (i == 5 && n == 1) f.writable = false;
        });
        CHECK(result.code == (i == 4 ? "callback" : i == 5 ? "not-editable" : "cancelled"));
        CHECK(!result.updated && result.rollbackFailed.isEmpty() && result.backupPath.isEmpty());
        CHECK(f.latest() && f.intact() && backups(f.scope).value("rows").toList().size() == 1);
    }
    {
        Updated f;
        CHECK(f.advance() && f.preview());
        QLockFile lock(f.instance+"/.withercc-content.lock");
        CHECK(lock.tryLock(0) && f.restoreNow().code == "busy" && f.latest() && f.intact());
    }
    std::puts("OK cancellation before and after each replacement, exception, lost editability and busy pack");
    {
        Updated f;
        // A matching SHA-512 does not turn a malformed original into a JAR.
        const QByteArray broken(100,'x');
        CHECK(QFile::rename(f.mods+"/base.jar",f.mods+"/base.old") && put(f.mods+"/base.jar",broken));
        f.installed[hash(broken)] = release(B,b,"base.jar",{},broken);
        f.updates[hash(broken)] = f.updates.value(hash(data(b)));
        CHECK(f.advance() && f.preview());
        const auto r = f.restoreNow();
        CHECK(r.code == "jar" && !r.updated && f.latest() && readFile(f.saved+"/originals/base.jar") == broken);
    }
    {
        Updated f;
        CHECK(f.advance() && f.preview());
        const auto foreign = f.mods+"/root-new.jar";
        const auto r = f.restoreNow([&](const QString &,int n) {
            if (n == 1 && put(foreign,"foreign")) f.reverting.cancel();
        });
        CHECK(r.code == "cancelled" && r.rollbackFailed.contains("root-new.jar") && f.intact());
        CHECK(readFile(foreign) == "foreign" && readFile(r.backupPath+"/originals/root-new.jar") == data(aa));
        CHECK(!PackModInstall::recover(f.root.path(),pack).ok());
        CHECK(QFile::rename(foreign,foreign+".aside"));
        CHECK(PackModInstall::recover(f.root.path(),pack).code == "rolled-back");
        CHECK(readFile(foreign+".aside") == "foreign" && f.latest() && f.intact());
    }
    std::puts("OK malformed original with matching SHA-512 and blocked reversal with a foreign file, safe retry");
    return 0;
}

bool age(const QString &dir,int days) {
    QFile marker(dir+"/backup.json");
    return marker.open(QIODevice::ReadWrite) &&
           marker.setFileTime(QDateTime::currentDateTimeUtc().addDays(-days),QFileDevice::FileModificationTime);
}

struct History : Updated {
    using Updated::Updated;
    CleanupTicket prune;
    ContentTransfer deleting;
    QString keep;
    QVariantMap report;
    bool make() {
        if (!advance() || !preview()) return false;
        const auto result = restoreNow();
        keep = result.backupPath;
        return result.ok() && originals() && intact() && age(saved,90);
    }
    bool check(int days = 30) {
        ContentTransfer read;
        report = reviewCleanup(scope,days,metadata,read,prune);
        return routesOk && prune && report.value("verified").toBool();
    }
    QString reason(const QString &path) const {
        for (const auto &row : report.value("rows").toList())
            if (row.toMap().value("backupPath") == path) return row.toMap().value("reason").toString();
        return {};
    }
    CleanupResult removeExpired() { return cleanup(prune,scope,metadata,deleting,editable); }
};

// Build three real receipt generations. The second may update only a
// subset, leaving one project without an independent rollback.
int generations(bool subset, bool interrupt = false) {
    History f;
    QStringList paths;
    QStringList previous{a,b,c};
    for (int generation = 2; generation <= (subset ? 3 : 4); ++generation) {
        const auto digit = QString::number(generation);
        const QStringList next{"RootNew"+digit,"BaseNew"+digit,"SideNew"+digit};
        const auto projects = (subset && generation > 2) ? QStringList{A,B} : QStringList{A,B,C};
        if (generation > 2) {
            f.updates = {};
            for (int i = 0; i < projects.size(); ++i) {
                f.offer(projects[i],previous[i],next[i],projects[i]+digit+".jar",
                        i == 0 ? QJsonArray{dep(B,next[1])} : QJsonArray{});
                const auto key = hash(data(previous[i]));
                auto v = f.updates.value(key).toObject();
                v["date_published"] = "2026-0"+digit+"-01T00:00:00Z";
                f.updates[key] = v;
            }
        }
        CHECK(f.plan(projects));
        ContentTransfer meter;
        const auto r = PackModUpdate::apply(f.ticket,f.scope,f.download,meter,f.editable);
        CHECK(r.ok() && age(r.backupPath,150-generation*30));
        paths.append(r.backupPath);
        for (int i = 0; i < projects.size(); ++i)
            f.installed[hash(data(next[i]))] = f.updates.value(hash(data(previous[i])));
        previous = next;
    }
    if (subset) {
        CHECK(!f.check(10) && f.reason(paths[0]) == "partial" && f.reason(paths[1]) == "rollback");
        CHECK(QFile::rename(f.mods+"/side-new.jar.disabled",f.root.filePath("disabled.aside")));
        CHECK(!f.check(10) && f.reason(paths[0]) == "no-rollback" && f.reason(paths[1]) == "rollback");
        CHECK(backups(f.scope).value("rows").toList().size() == 2);
    } else {
        CHECK(f.check(10) && f.report.value("count") == 2 && f.reason(paths[2]) == "rollback");
        if (interrupt) {
            const auto result = cleanup(f.prune,f.scope,f.metadata,f.deleting,f.editable,[](const QString &phase,int n){
                if (phase == "group" && n == 1) throw std::runtime_error("next group");
            });
            CHECK(result.code == "incomplete" && result.removed.size() == 1 && !QFileInfo::exists(result.removed.first()));
            const auto remaining = paths[0] == result.removed.first() ? paths[1] : paths[0];
            CHECK(QFileInfo::exists(remaining+"/backup.json"));
            const auto recovered = PackModInstall::recover(f.root.path(),pack);
            CHECK(recovered.code == "cleaned" && recovered.removed == 1);
        } else {
            const auto result = f.removeExpired();
            CHECK(result.ok() && result.removed.size() == 2);
        }
        CHECK(!QFileInfo::exists(paths[0]) && !QFileInfo::exists(paths[1]));
        CHECK(required(f));
        CHECK(PackModPresence::missing(f.instance,pack).isEmpty()); // real cleanup must keep prior update lineage
        ContentTransfer verifyAfterCleanup;
        CHECK(PackPending::verifyInstalled(f.instance,verifyAfterCleanup,pack).remaining==0);
        CHECK(QFile::rename(f.mods+"/Root00014.jar",f.mods+"/unrelated.jar"));
        CHECK(PackModPresence::missing(f.instance,pack)=="mods/Root00014.jar");
        CHECK(QFile::rename(f.mods+"/unrelated.jar",f.mods+"/Root00014.jar"));
        f.saved = paths[2];
        CHECK(f.preview() && f.restoreNow().ok());
        CHECK(readFile(f.mods+"/Root00013.jar") == data("RootNew3") &&
              readFile(f.mods+"/Base00023.jar") == data("BaseNew3") &&
              readFile(f.mods+"/Side00033.jar.disabled") == data("SideNew3"));
    }
    return 0;
}

int cleanupChecks() {
    CHECK(generations(false) == 0 && generations(true) == 0);
    std::puts("OK three generations, multiple expired groups, partial update and missing per-project coverage");
    {
        History f;
        CHECK(f.make());
        CHECK(!f.check(0) && f.report.value("error") == "input" && !f.check(3651));
        CHECK(!f.check(120) && f.reason(f.saved) == "recent" && f.reason(f.keep) == "rollback");
        CHECK(age(f.keep,45) && f.check() && f.report.value("count") == 1 && f.intact());
        CHECK(f.reason(f.saved) == "expired" && f.reason(f.keep) == "rollback");
        const auto expected = data(a).size()+data(b).size()+data(c).size();
        CHECK(f.report.value("bytes").toLongLong() == expected);
        f.report.clear();
        const auto result = f.removeExpired();
        if (!result.ok()) std::fprintf(stderr,"cleanup %s %s\n",qPrintable(result.code),qPrintable(result.path));
        CHECK(result.ok() && result.removed == QStringList{f.saved} && result.bytes == expected);
        CHECK(!QFileInfo::exists(f.saved) && f.originals() && !f.deleting.cancel());
        ContentTransfer retry;
        CHECK(cleanup(f.prune,f.scope,f.metadata,retry,f.editable).code == "used-plan");
        CHECK(!f.check() && f.report.value("count") == 0 && f.reason(f.keep) == "rollback");
        CHECK(backups(f.scope).value("rows").toList().size() == 1);
        f.saved = f.keep;
        CHECK(f.preview() && PackModUpdate::rollback(f.undo,f.scope,retry,f.editable).ok() && f.latest());
        CHECK(f.downloads == 3 && f.routesOk);
    }
    {
        History f;
        CHECK(f.advance() && age(f.saved,180));
        CHECK(!f.check() && f.reason(f.saved) == "rollback" && f.intact() && f.latest());
    }
    std::puts("OK age threshold, dry run, exact bytes, preserve current even when aged, actual rollback after cleanup, one use");
    for (int i = 0; i < 10; ++i) {
        History f;
        CHECK(f.make());
        if (i == 0) CHECK(corrupt(f.keep+"/originals/base.jar"));
        if (i == 1) CHECK(corrupt(f.keep+"/backup.json"));
        if (i == 2) CHECK(age(f.keep,100));
        if (i == 3) f.add("Keep0004","KeepOld1","keep.jar",{dep(B,b)});
        if (i == 4) f.installed.remove(hash(data(bb)));
        if (i == 5) CHECK(put(f.mods+"/unknown.jar","unidentified"));
        if (i == 6) CHECK(put(f.saved+"/originals/.extra","foreign"));
        if (i == 7) CHECK(put(f.saved+"/notes.txt","foreign"));
        if (i == 8) CHECK(corrupt(f.saved+"/originals/renamed.jar"));
        if (i == 9) CHECK(corrupt(f.saved+"/backup.json"));
        CHECK(!f.check() && !f.prune && f.originals());
        CHECK(f.reason(f.saved) == (i < 6 ? "no-rollback" : i == 8 ? "unverified" : "protected"));
        CHECK(QFileInfo::exists(f.saved+"/backup.json") && QFileInfo::exists(f.keep+"/backup.json"));
    }
    std::puts("OK retain without usable newer coverage, dependency conflicts, metadata gaps, SHA mismatch, foreign files");
    for (int i = 0; i < 12; ++i) {
        History f;
        CHECK(f.make() && f.check());
        if (i == 0) CHECK(corrupt(f.saved+"/originals/renamed.jar"));
        if (i == 1) CHECK(corrupt(f.keep+"/originals/base.jar"));
        if (i == 2) CHECK(age(f.saved,1));
        if (i == 3) CHECK(put(f.saved+"/originals/extra","foreign"));
        if (i == 4) CHECK(put(f.mods+"/late.jar","new"));
        if (i == 5) f.installed.remove(hash(data(aa)));
        if (i == 6) f.deleting.cancel();
        if (i == 7) f.writable = false;
        if (i == 8) f.scope.game = "1.20.1";
        if (i == 9) f.editable = []() -> bool { throw std::runtime_error("scope"); };
        if (i == 10) {
            const auto path = f.saved+"/originals/base.jar";
            CHECK(QFile::rename(path,f.root.filePath("aside.jar")) && put(path,data(b)));
        }
        if (i == 11) f.metadata = [](const QString &,const QJsonObject &,ContentTransfer &meter) {
            meter.cancel();
            return QJsonDocument{};
        };
        const auto r = f.removeExpired();
        const QStringList errors{"changed","changed","changed","changed","changed","changed","cancelled","not-editable",
                                 "invalid-plan","callback","changed","cancelled"};
        CHECK(r.code == errors.at(i) && r.removed.isEmpty() && !r.bytes && f.originals());
        CHECK(QFileInfo::exists(f.saved+"/backup.json") && QFileInfo::exists(f.keep+"/backup.json"));
    }
    {
        History f;
        CHECK(f.make() && f.check());
        const auto stale = f.prune;
        CHECK(!f.check(300) && cleanup(stale,f.scope,f.metadata,f.deleting,f.editable).code == "stale" && f.intact());
    }
    std::puts("OK revalidation after preview, cancellation, stale ticket, scope, editability and identical file substitution");
    return 0;
}

int cleanupProtection() {
#ifdef Q_OS_WIN
    {
        History f;
        CHECK(f.make());
        const auto file = QDir::toNativeSeparators(f.saved+"/originals/base.jar").toStdWString();
        const auto attr = GetFileAttributesW(file.c_str());
        CHECK(attr != INVALID_FILE_ATTRIBUTES && SetFileAttributesW(file.c_str(),attr | FILE_ATTRIBUTE_READONLY));
        const auto restore = qScopeGuard([&]{ SetFileAttributesW(file.c_str(),attr); });
        CHECK(!f.check() && f.reason(f.saved) == "unverified" && f.intact());
    }
    {
        History f;
        CHECK(f.make());
        const auto alternate = QDir::toNativeSeparators(f.root.filePath("shared.jar")).toStdWString();
        const auto file = QDir::toNativeSeparators(f.saved+"/originals/base.jar").toStdWString();
        CHECK(CreateHardLinkW(alternate.c_str(),file.c_str(),nullptr));
        CHECK(!f.check() && f.reason(f.saved) == "unverified" && f.intact());
    }
#endif
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    for (int i = 0; i < 3; ++i) {
        History f;
        CHECK(f.make() && f.check());
        const auto jar = f.saved+"/originals/base.jar", external = f.root.filePath("outside.jar");
        if (i == 0) CHECK(::link(QFile::encodeName(jar).constData(),QFile::encodeName(external).constData()) == 0);
        if (i == 1) {
            CHECK(QFile::rename(jar,external));
            CHECK(::symlink(QFile::encodeName(external).constData(),QFile::encodeName(jar).constData()) == 0);
        }
        if (i == 2) {
            CHECK(QFile::setPermissions(jar,QFileDevice::ReadOwner|QFileDevice::ReadUser));
            CHECK(put(external,data(b)));
        }
        CHECK(f.removeExpired().code == "changed" && f.originals());
        CHECK(readFile(external) == data(b) && QFileInfo::exists(f.saved+"/backup.json"));
        CHECK(!QFileInfo::exists(f.instance+"/.withercc-mod-cleanup.json"));
    }
    {
        History f;
        CHECK(f.make() && f.check());
        const auto originals = f.saved+"/originals", aside = f.root.filePath("aside");
        bool replaced = false;
        const auto result = cleanup(f.prune,f.scope,f.metadata,f.deleting,f.editable,
            [&](const QString &phase,int) {
                if (phase != "marker") return;
                replaced = QDir().rename(originals,aside) &&
                    ::symlink(QFile::encodeName(aside).constData(),QFile::encodeName(originals).constData()) == 0;
            });
        CHECK(replaced && result.code == "incomplete" && f.originals());
        CHECK(readFile(aside+"/renamed.jar") == data(a) && readFile(aside+"/base.jar") == data(b));
        CHECK(!PackModInstall::recover(f.root.path(),pack).ok());
        CHECK(readFile(aside+"/side.jar.disabled") == data(c));
    }
#endif
    for (int i = 0; i < 4; ++i) {
        History f;
        CHECK(f.make() && f.check());
        const QStringList markers{"/.withercc-restore.json","/.withercc-mod-install-AAAAAA/commit.json",
                                  "/.withercc-mod-backup-BBBBBB/commit.json","/game/.wither-mod-update-CCCCCC/commit.json"};
        const auto path = f.instance+markers.at(i);
        CHECK(QDir().mkpath(QFileInfo(path).absolutePath()) && put(path,"pending"));
        CHECK(f.removeExpired().code == "interrupted" && f.intact() && f.originals());
        CHECK(!f.check() && f.report.value("error") == "interrupted" && readFile(path) == "pending");
    }
    for (const auto &name : {"/.withercc-restore.lock","/.withercc-content.lock","/game/mods/.withercc-import.lock"}) {
        History f;
        CHECK(f.make() && f.check());
        QLockFile lock(f.instance+name);
        CHECK(lock.tryLock(0) && f.removeExpired().code == "busy" && f.intact());
        CHECK(!f.check() && f.report.value("error") == "busy" && f.originals());
    }
    {
        History f;
        CHECK(f.make() && f.check());
        int count = 0;
        f.editable = [&]{
            if (++count == 2) return put(f.saved+"/commit.json","late");
            return true;
        };
        CHECK(f.removeExpired().code == "interrupted" && readFile(f.saved+"/commit.json") == "late");
        CHECK(readFile(f.saved+"/originals/base.jar") == data(b) && f.originals());
    }
    {
        History f;
        CHECK(f.make());
        const auto base = f.instance+"/.withercc-mod-backup-";
        for (const auto &suffix : {"AAAAAA/0.part","BBBBBB/rolled-back.json","CCCCCC/cleanup.json"}) {
            const auto path = base+suffix;
            CHECK(QDir().mkpath(QFileInfo(path).absolutePath()) && put(path,"retained"));
        }
        CHECK(!f.check() && f.report.value("error") == "interrupted" && f.intact());
        CHECK(PackModInstall::recover(f.root.path(),pack).code == "journal" && f.intact());
        for (const auto &suffix : {"AAAAAA/0.part","BBBBBB/rolled-back.json","CCCCCC/cleanup.json"})
            CHECK(readFile(base+suffix) == "retained");
        CHECK(f.originals());
    }
    std::puts("OK pending install, update, pack restore and WPF journals, three locks, late journal and abandoned folders preserved");
    return 0;
}


const QString cleanupLog = "/.withercc-mod-cleanup.json";
int crashCleanup(const QString &point) {
    History f(QDir::current().filePath("crash-XXXXXX"));
    if (!f.make() || !f.check()) return 62;
    cleanup(f.prune,f.scope,f.metadata,f.deleting,f.editable,[&](const QString &phase,int n){
        if (phase+QString::number(n) == point) std::_Exit(86);
    });
    return 63;
}

int interruptedCleanup(const QString &exe = {}) {
    const QStringList points = exe.isEmpty() ?
        QStringList{"journal0","marker0","file1","file2","file3","originals3","receipt3","group1"} : QStringList{"file1"};
    for (const auto &point : points) {
        QTemporaryDir parent;
        CHECK(parent.isValid());
        QProcess child;
        child.setWorkingDirectory(parent.path());
        child.start(QCoreApplication::applicationFilePath(),{"--crash-cleanup",point});
        CHECK(child.waitForFinished(20000) && child.exitCode() == 86);
        const auto dirs = QDir(parent.path()).entryList({"crash-*"},QDir::Dirs);
        CHECK(dirs.size() == 1);
        const auto root = parent.filePath(dirs.first()), instance = root+"/instances/"+pack, mods = instance+"/game/mods";
        const auto raw = readFile(instance+cleanupLog);
        const auto groups = QJsonDocument::fromJson(raw).object().value("groups").toArray();
        CHECK(groups.size() == 2);
        QString remove, keep;
        for (const auto &group : groups) {
            const auto v = group.toObject();
            (v.value("remove").toBool() ? remove : keep) = instance+"/"+v.value("stage").toString();
        }
        const auto backup = readFile(keep+"/backup.json");
        CHECK(!remove.isEmpty() && !keep.isEmpty() && !backup.isEmpty());
        if (point == "file1") {
            CHECK(!QFileInfo::exists(remove+"/originals/renamed.jar") && readFile(remove+"/originals/base.jar") == data(b));
            CHECK(!readFile(remove+"/cleanup.json").isEmpty());
        }
        if (exe.isEmpty()) {
            const auto r = PackModInstall::recover(root,pack);
            if (!r.ok()) std::fprintf(stderr,"point %s code %s path %s\n",qPrintable(point),qPrintable(r.code),qPrintable(r.path));
            CHECK(r.code == "cleaned" && r.removed == (point == "group1" ? 0 : 1));
        } else {
            CHECK(startWither(exe,root,instance,true) == 0);
        }
        CHECK(!QFileInfo::exists(remove) && !QFileInfo::exists(instance+cleanupLog));
        CHECK(readFile(keep+"/backup.json") == backup && readFile(keep+"/originals/root-new.jar") == data(aa));
        CHECK(readFile(keep+"/originals/base.jar") == data(bb) && readFile(keep+"/originals/side-new.jar.disabled") == data(cc));
        CHECK(readFile(mods+"/renamed.jar") == data(a) && readFile(mods+"/base.jar") == data(b));
        CHECK(readFile(mods+"/side.jar.disabled") == data(c) && PackModInstall::recover(root,pack).code == "clean");
    }
    std::puts(exe.isEmpty() ? "OK eight abrupt process exits from durable journal through final directory, kept backup, live JARs and retry" :
                              "OK automatic cleanup at real Wither startup on isolated portable data");
    return 0;
}

int cleanupSafety() {
    CHECK(generations(false,true) == 0);
    std::puts("OK interruption between two approved groups, recovery of the remaining group and rollback from preserved files");
    {
        History f;
        CHECK(f.make() && f.check());
        const auto result = cleanup(f.prune,f.scope,f.metadata,f.deleting,f.editable,[](const QString &phase,int){
            if (phase == "receipt") throw std::runtime_error("empty folder");
        });
        CHECK(result.code == "incomplete" && QDir(f.saved).isEmpty());
        CHECK(QDir().rename(f.saved,f.root.filePath("aside")) && QDir().mkdir(f.saved));
        CHECK(PackModInstall::recover(f.root.path(),pack).code == "mismatch" && QFileInfo::exists(f.saved));
    }
    for (int i = 0; i < 13; ++i) {
        History f;
        CHECK(f.make() && f.check());
        const auto result = cleanup(f.prune,f.scope,f.metadata,f.deleting,f.editable,[](const QString &phase,int n){
            if (phase == "file" && n == 1) throw std::runtime_error("interrupted");
        });
        CHECK(result.code == "incomplete" && f.originals());
        const auto journal = f.instance+cleanupLog, marker = f.saved+"/cleanup.json";
        const auto jar = f.saved+"/originals/base.jar", last = f.saved+"/originals/side.jar.disabled";
        CHECK(readFile(jar) == data(b) && readFile(last) == data(c));
        if (i == 0) CHECK(corrupt(journal));
        if (i == 1) CHECK(corrupt(marker));
        if (i == 2) CHECK(corrupt(last));
        if (i == 3) CHECK(corrupt(f.keep+"/originals/side-new.jar.disabled"));
        if (i == 4) CHECK(corrupt(f.keep+"/backup.json"));
        if (i == 5) CHECK(put(f.saved+"/originals/foreign","keep"));
        if (i == 6) CHECK(put(f.saved+"/commit.json","pending update"));
        if (i == 7) CHECK(QFile::rename(last,f.root.filePath("aside.jar")) && put(last,data(c)));
        if (i == 8) CHECK(put(f.mods+"/late.jar","late"));
        if (i == 9) CHECK(QFile::rename(last,f.root.filePath("aside.jar"))); // impossible gap
        if (i == 10) CHECK(put(f.instance+"/.withercc-restore.json","foreign operation"));
        ContentTransfer task;
        if (i == 11) task.cancel();
        QLockFile lock(f.instance+"/.withercc-content.lock");
        if (i == 12) CHECK(lock.tryLock(0));
        const auto before = readFile(journal), receipt = readFile(marker), tail = readFile(last);
        const auto r = PackModInstall::recover(f.root.path(),pack,&task);
        CHECK(!r.ok() && r.removed == 0 && readFile(jar) == data(b) && readFile(last) == tail);
        CHECK(readFile(journal) == before && readFile(marker) == receipt && f.originals());
        if (i == 5) CHECK(readFile(f.saved+"/originals/foreign") == "keep");
        if (i == 11 || i == 12) {
            if (i == 12) lock.unlock();
            CHECK(PackModInstall::recover(f.root.path(),pack).code == "cleaned" && !QFileInfo::exists(f.saved));
            f.saved = f.keep;
            ContentTransfer retry;
            CHECK(f.preview() && PackModUpdate::rollback(f.undo,f.scope,retry,f.editable).ok() && f.latest());
        }
    }
    std::puts("OK journal, receipt, SHA-512, preserved rollback, foreign files, replacement IDs, missing suffix, busy, cancellation and retry");
    for (int i = 0; i < 3; ++i) {
        History f;
        CHECK(f.make() && QFile::rename(f.saved+"/backup.json",f.saved+"/cleanup.json"));
        CHECK(QFile::rename(f.saved+"/originals/renamed.jar",f.root.filePath("already-removed.jar")));
        if (i == 1) CHECK(corrupt(f.saved+"/originals/side.jar.disabled"));
        if (i == 2) CHECK(corrupt(f.keep+"/originals/base.jar"));
        const auto r = PackModInstall::recover(f.root.path(),pack);
        CHECK(r.ok() == (i == 0) && f.originals() && QFileInfo::exists(f.keep+"/backup.json"));
        CHECK(QFileInfo::exists(f.saved+"/originals/base.jar") == (i != 0));
    }
    std::puts("OK legacy partial cleanup.json with verified newer group, fail closed for corrupt remaining and preserved files");
    return 0;
}

int crashRollback(int n) {
    Updated f(QDir::current().filePath("crash-XXXXXX"));
    if (!f.advance() || !f.preview()) return 62;
    if (!n) f.editable = [&]{
        if (!QFileInfo::exists(f.mods+"/renamed.jar") && !QFileInfo::exists(f.mods+"/root-new.jar")) std::_Exit(86);
        return true;
    };
    f.restoreNow([&](const QString &,int count){ if (count == n) std::_Exit(86); });
    return 63;
}

int interruptedRollback(const QString &exe = {}) {
    for (int n = exe.isEmpty() ? 0 : 3; n <= 3; ++n) {
        QTemporaryDir parent;
        CHECK(parent.isValid());
        QProcess child;
        child.setWorkingDirectory(parent.path());
        child.start(QCoreApplication::applicationFilePath(),{"--crash-rollback",QString::number(n)});
        CHECK(child.waitForFinished(15000) && child.exitCode() == 86);
        const auto dirs = QDir(parent.path()).entryList({"crash-*"},QDir::Dirs);
        CHECK(dirs.size() == 1);
        const auto root = parent.filePath(dirs.first()), instance = root+"/instances/"+pack, mods = instance+"/game/mods";
        const auto stages = QDir(instance).entryList({".withercc-mod-backup-*"},QDir::Dirs | QDir::Hidden);
        CHECK(stages.size() == 2);
        QString pending, saved;
        for (const auto &stage : stages) {
            const auto path = instance+"/"+stage;
            if (QFileInfo::exists(path+"/commit.json")) pending = path;
            if (QFileInfo::exists(path+"/backup.json")) saved = path;
        }
        CHECK(!pending.isEmpty() && !saved.isEmpty() && saved != pending);
        const auto receipt = readFile(saved+"/backup.json");
        const auto pendingBytes = readFile(pending+"/commit.json");
        ContentTransfer read;
        CleanupTicket prune;
        bool queried = false;
        const auto report = reviewCleanup({root,pack,"1.21.1","Fabric"},1,
            [&](const QString &,const QJsonObject &,ContentTransfer &){ queried = true; return QJsonDocument{}; },read,prune);
        CHECK(!pendingBytes.isEmpty() && report.value("error") == "interrupted" && !prune && !queried);
        CHECK(readFile(pending+"/commit.json") == pendingBytes && readFile(saved+"/backup.json") == receipt);
        CHECK(!receipt.isEmpty() && readFile(pending+"/originals/root-new.jar") == data(aa));
        CHECK(readFile(mods+"/base.jar") == data(n >= 2 ? b : bb));
        CHECK(QFileInfo::exists(mods+"/renamed.jar") == (n > 0) && !QFileInfo::exists(mods+"/root-new.jar"));
        if (exe.isEmpty()) {
            CHECK(PackModInstall::recover(root,pack).code == "rolled-back");
        } else {
            CHECK(startWither(exe,root,pending) == 0);
        }
        CHECK(readFile(saved+"/backup.json") == receipt && readFile(saved+"/originals/renamed.jar") == data(a));
        CHECK(readFile(saved+"/originals/base.jar") == data(b) && readFile(saved+"/originals/side.jar.disabled") == data(c));
        CHECK(readFile(mods+"/root-new.jar") == data(aa) && readFile(mods+"/base.jar") == data(bb));
        CHECK(readFile(mods+"/side-new.jar.disabled") == data(cc) && !QFileInfo::exists(mods+"/side.jar.disabled"));
        CHECK(!QFileInfo::exists(mods+"/renamed.jar") && QFileInfo::exists(pending+"/rolled-back.json"));
        CHECK(PackModInstall::recover(root,pack).code == "clean");
        const auto history = backups({root,pack,"1.21.1","Fabric"}).value("rows").toList();
        CHECK(history.size() == 1 && history.first().toMap().value("backupPath") == saved);
    }
    std::puts(exe.isEmpty() ? "OK interrupted rollback at four points returns to updated files with intact source backup" :
        "OK Wither startup on isolated portable data after last reverse replacement, receipt and updated set preserved");
    return 0;
}

int crashAfter(int n) {
    Fixture f(QDir::current().filePath("crash-XXXXXX"));
    if (!f.plan()) return 62;
    if (!n) f.editable = [&]{
        if (!QFileInfo::exists(f.mods+"/renamed.jar") && !QFileInfo::exists(f.mods+"/root-new.jar")) std::_Exit(86);
        return true;
    };
    f.run([&](const QString &,int count){ if (count == n) std::_Exit(86); });
    return 63;
}

int recovery(const QString &exe = {}) {
    for (int i = exe.isEmpty() ? 0 : 2; i <= (exe.isEmpty() ? 5 : 2); ++i) {
        QTemporaryDir parent;
        CHECK(parent.isValid());
        QProcess child;
        child.setWorkingDirectory(parent.path());
        child.start(QCoreApplication::applicationFilePath(),{"--crash",QString::number(qMin(i,2))});
        CHECK(child.waitForFinished(15000) && child.exitCode() == 86);
        const auto dirs = QDir(parent.path()).entryList({"crash-*"},QDir::Dirs);
        CHECK(dirs.size() == 1);
        const auto root = parent.filePath(dirs.first()), instance = root+"/instances/"+pack, mods = instance+"/game/mods";
        const auto stages = QDir(instance).entryList({".withercc-mod-backup-*"},QDir::Dirs | QDir::Hidden);
        CHECK(stages.size() == 1);
        const auto stage = instance+"/"+stages.first();
        CHECK(QFileInfo::exists(stage+"/commit.json") && readFile(stage+"/originals/renamed.jar") == data(a));
        CHECK(readFile(mods+"/base.jar") == data(i >= 2 ? bb : b));
        if (i > 2) {
            const auto path = i == 3 ? stage+"/originals/renamed.jar" : mods+"/root-new.jar";
            auto bytes = readFile(path);
            CHECK(bytes.size() > 40);
            if (i == 5) {
                CHECK(QFile::rename(path,path+".aside") && put(path,bytes));
            } else {
                bytes[40] ^= 1;
                QFile file(path);
                CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size());
                file.close();
            }
            CHECK(!PackModInstall::recover(root,pack).ok());
            CHECK(readFile(path) == bytes && readFile(mods+"/base.jar") == data(bb));
            CHECK(QFileInfo::exists(stage+"/commit.json") && !QFileInfo::exists(mods+"/renamed.jar"));
            continue;
        }
        if (exe.isEmpty()) {
            const auto result = PackModInstall::recover(root,pack);
            if (!result.ok()) std::fprintf(stderr,"recover %s %s\n",qPrintable(result.code),qPrintable(result.file));
            CHECK(result.code == "rolled-back");
        } else {
            CHECK(startWither(exe,root,stage) == 0);
        }
        CHECK(readFile(mods+"/renamed.jar") == data(a) && readFile(mods+"/base.jar") == data(b));
        CHECK(!QFileInfo::exists(mods+"/root-new.jar") && readFile(mods+"/side.jar.disabled") == data(c));
        CHECK(QFileInfo::exists(stage+"/rolled-back.json") && PackModInstall::recover(root,pack).code == "clean");
    }
    std::puts(exe.isEmpty() ? "OK interrupted updates before first and after each publication, tamper detection and retry" :
                              "OK automatic update rollback at actual Wither startup on temporary portable data");
    return 0;
}
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    if (argc == 3 && app.arguments().at(1) == "--crash-cleanup") return crashCleanup(app.arguments().at(2));
    if (argc == 2 && app.arguments().at(1) == "--cleanup-recovery") return interruptedCleanup();
    if (argc == 2 && app.arguments().at(1) == "--cleanup-safety") return cleanupSafety();
    if (argc == 3 && app.arguments().at(1) == "--cleanup-startup") return interruptedCleanup(app.arguments().at(2));
    if (argc == 2 && app.arguments().at(1) == "--cleanup") return cleanupChecks();
    if (argc == 2 && app.arguments().at(1) == "--cleanup-protection") return cleanupProtection();
    if (argc == 2 && app.arguments().at(1) == "--rollback") return rollbackChecks();
    if (argc == 3 && app.arguments().at(1) == "--crash-rollback") return crashRollback(app.arguments().at(2).toInt());
    if (argc == 3 && app.arguments().at(1) == "--rollback-startup") return interruptedRollback(app.arguments().at(2));
    if (argc == 2 && app.arguments().at(1) == "--rollback-recovery") return interruptedRollback();
    if (argc == 3 && app.arguments().at(1) == "--crash") return crashAfter(app.arguments().at(2).toInt());
    if (argc == 3 && app.arguments().at(1) == "--startup") return recovery(app.arguments().at(2));
    if (argc == 2 && app.arguments().at(1) == "--recovery") return recovery();
    return checks();
}
