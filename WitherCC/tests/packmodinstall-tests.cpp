#include "../src/packmodinstall.h"
#include "jarfixture.h"
#include <QCoreApplication>
#include <QProcess>
#include <QElapsedTimer>
#include <cstdlib>
#include <QTemporaryDir>
#include <QLockFile>
#include <cstdio>
#include <stdexcept>

namespace {
using namespace PackModInstall;
const QString pack = "04af5ff0-0d33-4bbb-bdf8-a430846b1d81";
const QStringList projects{"Root0001","Base0002","Leaf0003"};
const QStringList versions{"Version1","Version2","Version3"};
const QStringList names{"root.jar","base.jar","leaf.jar"};

using namespace JarFixture;

struct Fixture final : PackModGraph::Source {
    QTemporaryDir root;
    Scope scope{root.path(),pack,"1.21.1","Fabric",projects[0],versions[0]};
    QString instance = root.filePath("instances/"+pack);
    QString mods = instance+"/game/mods";
    QList<QByteArray> data;
    PackModGraph::Ticket ticket;
    ContentTransfer task;
    QVariantMap display;
    QStringList fetched;
    bool conflict = false;
    explicit Fixture(const QString &pattern = QDir::tempPath()+"/WitherJar-XXXXXX") : root(pattern) {
        if (!root.isValid() || !QDir().mkpath(mods)) throw std::runtime_error("temp");
        for (const auto &p : projects) data.append(jar("{\"id\":\""+p.toUtf8()+"\"}"));
    }
    QString target(int i) const { return mods+"/"+names[i]; }
    QString url(int i) const {
        return "https://cdn.modrinth.com/data/"+projects[i]+"/versions/"+versions[i]+"/"+names[i];
    }
    QJsonDocument read(const QUrl &key,ContentTransfer &) override {
        for (int i = 0; i < projects.size(); ++i) {
            if (key.path() == "/v2/project/"+projects[i])
                return QJsonDocument(QJsonObject{{"id",projects[i]},{"project_type","mod"},{"client_side","required"}});
            if (key.path() != "/v2/version/"+versions[i]) continue;
            QJsonArray deps;
            if (i+1 < projects.size()) deps.append(QJsonObject{{"project_id",projects[i+1]},
                {"version_id",versions[i+1]},{"dependency_type","required"}});
            if (conflict && i == 2) deps.append(QJsonObject{{"project_id",projects[0]},
                                                           {"dependency_type","incompatible"}});
            const QJsonObject file{{"url",url(i)},{"filename",names[i]},{"size",data[i].size()},
                {"hashes",QJsonObject{{"sha512",QString::fromLatin1(sha(data[i]).toHex())}}}};
            return QJsonDocument(QJsonObject{{"id",versions[i]},{"project_id",projects[i]},{"status","listed"},
                {"game_versions",QJsonArray{scope.game}},{"loaders",QJsonArray{"fabric"}},
                {"files",QJsonArray{file}},{"dependencies",deps}});
        }
        return {};
    }
    QJsonDocument lookup(const QStringList &,ContentTransfer &) override { return QJsonDocument(QJsonObject{}); }
    bool review() {
        ContentTransfer check;
        QVariantMap selected{{"id",versions.first()},{"file",names.first()},
                             {"digest",sha(data.first())},{"bytes",data.first().size()}};
        display = PackModGraph::review(*this,selected,projects.first(),scope.game,scope.loader,scope.root,
                                       scope.pack,check,&ticket);
        return display.value("verified").toBool();
    }
    Download source = [this](const QUrl &key, qint64 size, QIODevice &out, ContentTransfer &) {
        for (int i = 0; i < projects.size(); ++i) {
            if (key.toString() != url(i)) continue;
            fetched.append(names[i]);
            const auto &bytes = data[i];
            return size == bytes.size() && out.write(bytes.left(11)) == 11 && out.write(bytes.mid(11)) == size-11;
        }
        return false;
    };
    Result run(const Published &notice = {}) { return install(ticket,scope,source,task,notice); }
    bool clean() const {
        const auto flags = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;
        return QDir(instance).entryList({".withercc*"},flags).isEmpty() &&
               QDir(mods).entryList({".withercc*"},flags).isEmpty();
    }
    bool empty() const { return clean() && QDir(mods).isEmpty(); }
};
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); return 1; } } while(false)

// Crash a separate process, leaving the real staging directory, locks and
// published Windows handles to the OS. Its parent owns the temporary tree.
int crashAfter(int count, bool existing) {
    Fixture f(QDir::current().filePath("crash-XXXXXX"));
    if (existing && !put(f.mods+"/prior.jar",f.data[1])) return 61;
    if (!f.review() || !f.ticket) return 62;
    f.run([&](const QString &,int n) {
        if (n == count) std::_Exit(86);
    });
    return 63;
}

struct Crash {
    QTemporaryDir parent;
    QString root, instance, mods, stage;
    QString target(int i) const { return mods+"/"+names.at(i); }
    QString part(int i) const { return stage+"/"+QString::number(i)+".part"; }
    QString marker() const { return stage+"/commit.json"; }
    Recovery recoverNow() const { return recover(root,pack); }
    bool start(int n, bool existing = false) {
        if (!parent.isValid()) return false;
        QProcess child;
        child.setWorkingDirectory(parent.path());
        child.start(QCoreApplication::applicationFilePath(),
                    {"--crash",QString::number(n),existing ? "existing" : "new"});
        if (!child.waitForFinished(10000) || child.exitCode() != 86) {
            std::fprintf(stderr,"child exit %d %s\n",child.exitCode(),child.readAllStandardError().constData());
            return false;
        }
        const auto dirs = QDir(parent.path()).entryList({"crash-*"},QDir::Dirs);
        if (dirs.size() != 1) return false;
        root = parent.filePath(dirs.first());
        instance = root+"/instances/"+pack;
        mods = instance+"/game/mods";
        const auto logs = QDir(instance).entryList({".withercc-mod-install-*"},QDir::Dirs | QDir::Hidden);
        if (logs.size() != 1) return false;
        stage = instance+"/"+logs.first();
        return QFileInfo::exists(marker());
    }
};

int startupCheck(const QString &exe) {
    Crash c;
    CHECK(c.start(2));
    const QJsonObject local{{"Id",pack},{"Name","Recovery fixture"},{"Minecraft","1.21.1"},{"Loader","Fabric"}};
    const auto catalog = QJsonDocument(QJsonObject{{"version",1},{"packs",QJsonArray{local}}}).toJson();
    CHECK(put(c.root+"/pack-catalog.json",catalog));
    CHECK(put(c.mods+"/keep.jar","unrelated"));
    QProcess app;
    app.setWorkingDirectory(c.root);
    app.start(exe,{"--portable-data",c.root});
    CHECK(app.waitForStarted(8000));
    QElapsedTimer clock;
    clock.start();
    while (QFileInfo::exists(c.marker()) && clock.elapsed() < 15000 && !app.waitForFinished(50)) {}
    const bool running = app.state() == QProcess::Running;
    if (running) { app.kill(); app.waitForFinished(5000); }
    CHECK(running && !QFileInfo::exists(c.stage) && readFile(c.mods+"/keep.jar") == "unrelated");
    CHECK(!QFileInfo::exists(c.target(0)) && !QFileInfo::exists(c.target(1)));
    CHECK(readFile(c.root+"/pack-catalog.json") == catalog);
    const auto logs = QDir(c.instance).entryList({".withercc-mod-recovered-*"},QDir::Dirs | QDir::Hidden);
    CHECK(logs.size() == 1 && QFileInfo::exists(c.instance+"/"+logs[0]+"/commit.json"));
    std::puts("OK actual Wither startup on temporary portable data after interrupted publication, unrelated JAR and catalogue preserved");
    return 0;
}

int recoveryChecks() {
    Fixture expected;
    for (int n = 1; n <= 3; ++n) {
        Crash c;
        CHECK(c.start(n));
        CHECK(QFileInfo::exists(c.target(n-1)));
        auto r = c.recoverNow();
        if (!r.ok()) std::fprintf(stderr,"recovery %s %s %s\n",qPrintable(r.code),qPrintable(r.path),qPrintable(r.file));
        CHECK(r.code == (n == 3 ? "completed" : "rolled-back"));
        CHECK(r.moved == (n == 3 ? 0 : n));
        CHECK(!QFileInfo::exists(c.stage) && QFileInfo::exists(r.path+"/commit.json"));
        for (int i = 0; i < 3; ++i) {
            if (n < 3) CHECK(!QFileInfo::exists(c.target(i)));
            CHECK(readFile(n == 3 ? c.target(i) : r.path+"/"+QString::number(i)+".part") == expected.data[i]);
        }
        CHECK(c.recoverNow().code == "clean");
    }
    std::puts("OK real subprocess exits after 1, 2 and 3 renames, stale locks, rollback/completion, exact archived bytes and idempotence");
    {
        Crash c;
        CHECK(c.start(2));
        // A second interruption after one successful reverse rename.
#ifdef Q_OS_WIN
        CHECK(QFile::rename(c.target(1),c.part(1)));
#else
        CHECK(QFile::remove(c.target(1)));
#endif
        CHECK(c.recoverNow().code == "rolled-back" && !QFileInfo::exists(c.target(0)));
        CHECK(c.recoverNow().code == "clean");
    }
    {
        Crash c;
        CHECK(c.start(1,true));
        CHECK(c.recoverNow().code == "rolled-back" && readFile(c.mods+"/prior.jar") == expected.data[1]);
    }
    for (int mode = 0; mode < 3; ++mode) {
        Crash c;
        CHECK(c.start(2,mode == 2));
        const auto path = mode == 0 ? c.target(1) : mode == 1 ? c.part(2) : c.mods+"/prior.jar";
        auto bytes = readFile(path);
        CHECK(!bytes.isEmpty());
        bytes[10] ^= 1;
        QFile out(path);
        CHECK(out.open(QIODevice::WriteOnly | QIODevice::Truncate) && out.write(bytes) == bytes.size());
        out.close();
        const auto r = c.recoverNow();
        CHECK(r.code == "mismatch" && r.moved == 0 && readFile(path) == bytes);
        CHECK(readFile(c.target(0)) == expected.data[0] && QFileInfo::exists(c.marker()));
    }
    {
        Crash c;
        CHECK(c.start(1));
        CHECK(QFile::rename(c.target(0),c.mods+"/original.bak") && put(c.target(0),expected.data[0]));
        const auto result = c.recoverNow();
#ifdef Q_OS_WIN
        CHECK(result.code == "mismatch");
#else
        // POSIX publishes a hard link until commit. Two different inodes at
        // the staged and published names must be rejected before any move.
        CHECK(result.code == "ambiguous");
        CHECK(readFile(c.part(0)) == expected.data[0]);
#endif
        CHECK(result.moved == 0 && readFile(c.target(0)) == expected.data[0] &&
              readFile(c.mods+"/original.bak") == expected.data[0] && QFileInfo::exists(c.marker()));
    }
    std::puts("OK interrupted rollback, unchanged pre-existing dependency, changed target/part/dependency and identical replacement");
    {
        Crash c;
        CHECK(c.start(2));
        const auto raw = readFile(c.marker());
        auto body = QJsonDocument::fromJson(raw).object();
        body["pack"] = "04af5ff0-0d33-4bbb-bdf8-a430846b1d82";
        QFile out(c.marker());
        CHECK(out.open(QIODevice::WriteOnly | QIODevice::Truncate));
        CHECK(out.write(QJsonDocument(body).toJson()) > 0);
        out.close();
        CHECK(c.recoverNow().code == "journal" && readFile(c.target(0)) == expected.data[0]);
    }
    {
        Crash c;
        CHECK(c.start(1));
        CHECK(put(c.stage+"/foreign.txt","keep"));
        CHECK(c.recoverNow().code == "unexpected" && readFile(c.stage+"/foreign.txt") == "keep");
    }
    {
        Crash c;
        CHECK(c.start(1));
        QLockFile lock(c.mods+"/.withercc-import.lock");
        CHECK(lock.tryLock(0) && c.recoverNow().code == "busy");
        lock.unlock();
        ContentTransfer cancelled;
        cancelled.cancel();
        CHECK(recover(c.root,pack,&cancelled).code == "cancelled" && QFileInfo::exists(c.target(0)));
        CHECK(c.recoverNow().code == "rolled-back");
    }
    {
        Crash c;
        CHECK(c.start(1));
        const auto second = c.instance+"/.withercc-mod-install-Second";
        CHECK(QDir().mkdir(second) && put(second+"/commit.json","{}"));
        CHECK(c.recoverNow().code == "blocked" && readFile(c.target(0)) == expected.data[0]);
    }
    {
        Crash c;
        CHECK(c.start(1));
        Fixture f;
        f.scope.root = c.root;
        CHECK(f.review() && f.ticket && f.display.value("recovery") == "rolled-back");
        CHECK(!QFileInfo::exists(c.target(0)) && f.run().ok() && f.fetched.size() == 3);
    }
    std::puts("OK damaged journal, foreign entry, lock, cancellation, multiple journals and automatic retry through graph");
    for (int mode = 0; mode < 7; ++mode) {
        Crash c;
        CHECK(c.start(2));
        const auto raw = readFile(c.marker());
        auto body = QJsonDocument::fromJson(raw).object();
        auto rows = body.value("entries").toArray();
        auto first = rows.first().toObject();
        if (mode == 0) first["file"] = "../outside.jar";
        if (mode == 1) first["sha512"] = QString(128,'z');
        if (mode == 2) first["file"] = "BASE.JAR";
        if (mode == 3) first["bytes"] = -1;
        rows[0] = first;
        body["entries"] = rows;
        if (mode == 4) body["stage"] = ".withercc-mod-install-XXXXXX";
        body.remove("checksum");
        body["checksum"] = QString::fromLatin1(sha(QJsonDocument(body).toJson(QJsonDocument::Compact)).toHex());
        auto changed = QJsonDocument(body).toJson(QJsonDocument::Compact);
        if (mode == 5) changed = raw.chopped(1);
        if (mode == 6) changed = QByteArray(129*1024,'x');
        QFile out(c.marker());
        CHECK(out.open(QIODevice::WriteOnly | QIODevice::Truncate) && out.write(changed) == changed.size());
        out.close();
        CHECK(c.recoverNow().code == "journal" && readFile(c.marker()) == changed &&
              readFile(c.target(0)) == expected.data[0] && readFile(c.target(1)) == expected.data[1]);
    }
    {
        Crash c;
        CHECK(c.start(1));
        const auto other = c.instance+"/game/.wither-mod-update-foreign";
        CHECK(QDir().mkdir(other) && put(other+"/commit.json","do not change"));
        CHECK(c.recoverNow().code == "blocked" && readFile(other+"/commit.json") == "do not change");
        CHECK(readFile(c.target(0)) == expected.data[0] && QFileInfo::exists(c.marker()));
    }
    {
        Crash c;
        CHECK(c.start(2));
        Fixture f;
        f.scope.root = c.root;
        CHECK(put(c.stage+"/foreign.txt","keep"));
        CHECK(!f.review() && !f.ticket && f.display.value("recovery") == "unexpected");
        CHECK(readFile(c.target(0)) == expected.data[0] && readFile(c.target(1)) == expected.data[1]);
    }
    std::puts("OK malformed paths, hashes, case collisions, wrong stage, sizes, truncation, WPF marker and blocked ticket");
    return 0;
}

int checks() {
    {
        Fixture f;
        CHECK(f.review() && f.ticket);
        f.display.clear(); // The UI can discard or edit the presentation independently.
        const auto result = f.run();
        if (!result.ok()) std::fprintf(stderr,"code=%s file=%s recovery=%s\n",
            qPrintable(result.code),qPrintable(result.file),qPrintable(result.recoveryPath));
        CHECK(result.ok() && result.installed == 3 && result.recoveryPath.isEmpty());
        CHECK(f.fetched == names && f.clean() && f.task.copied == f.task.expected.load());
        for (int i = 0; i < 3; ++i) CHECK(readFile(f.target(i)) == f.data[i]);
        CHECK(!f.task.cancel());
        ContentTransfer next;
        CHECK(install(f.ticket,f.scope,f.source,next).code == "used-plan");
        CHECK(f.review() && !f.ticket && f.display.value("missingBytes") == 0);
    }
    {
        Fixture f;
        const auto original = f.mods+"/renamed.jar";
        CHECK(put(original,f.data[1]) && f.review() && f.ticket);
        const auto r = f.run();
        CHECK(r.ok() && r.installed == 2 && f.fetched.size() == 2 && !f.fetched.contains(names[1]));
        CHECK(readFile(original) == f.data[1] && !QFileInfo::exists(f.target(1)) && f.clean());
    }
    std::puts("OK install: nested graph, exact bytes, display isolation, one-use plan, already present and renamed JAR");
    {
        Fixture f;
        CHECK(f.review() && f.ticket);
        auto wrong = f.scope;
        wrong.pack = "cb577edc-2664-4759-a970-594efc29734d";
        CHECK(install(f.ticket,wrong,f.source,f.task).code == "invalid-plan");
        wrong = f.scope; wrong.game = "1.20.1";
        CHECK(install(f.ticket,wrong,f.source,f.task).code == "invalid-plan");
        wrong = f.scope; wrong.version = versions[2];
        CHECK(install(f.ticket,wrong,f.source,f.task).code == "invalid-plan");
        f.conflict = true;
        CHECK(!f.review() && !f.ticket && f.run().code == "invalid-plan" && f.fetched.isEmpty() && f.empty());
    }
    {
        Fixture f;
        CHECK(f.review() && put(f.target(1),f.data[1]));
        CHECK(f.run().code == "changed" && f.fetched.isEmpty() && readFile(f.target(1)) == f.data[1] && f.clean());
    }
    {
        Fixture f;
        CHECK(f.review());
        f.data[2][42] ^= 1;
        CHECK(f.run().code == "sha512" && f.fetched.size() == 3 && f.empty());
    }
    for (int i = 0; i < 5; ++i) {
        Fixture f;
        if (i == 0) f.data[1] = QByteArray(64,'x');
        if (i == 1) f.data[1] = jar({},"empty/");
        if (i == 2) f.data[1] = jar("bad","../escape.class");
        if (i == 3) f.data[1][48] ^= 1; // correct SHA-512 for damaged ZIP, incorrect entry CRC
        if (i == 4) f.data[1] = jar("not a JAR","pack.mcmeta");
        CHECK(f.review() && f.run().code == "jar" && f.empty());
    }
    for (int i = 0; i < 3; ++i) {
        Fixture f;
        CHECK(f.review());
        f.source = [i](const QUrl &,qint64 size,QIODevice &out,ContentTransfer &) {
            if (i == 0) return false;
            out.write(QByteArray(size+(i == 1 ? -1 : 1),'x'));
            return true;
        };
        const auto r = f.run();
        CHECK(r.code == (i == 0 ? "download" : i == 1 ? "size" : "write") && f.empty());
    }
    std::puts("OK refusal: scope, unverified graph, stale inventory, SHA-512, empty/invalid/unsafe JAR, CRC, download and size bounds");
    for (int count = 0; count <= 3; ++count) {
        Fixture f;
        CHECK(f.review());
        if (!count) f.task.cancel();
        const auto r = f.run([&](const QString &,int n){ if (n == count) f.task.cancel(); });
        CHECK(r.code == "cancelled" && !r.installed && r.rollbackFailed.isEmpty() && r.recoveryPath.isEmpty() && f.empty());
        if (!count) CHECK(f.fetched.isEmpty());
    }
    {
        Fixture f;
        CHECK(f.review());
        f.source = [](const QUrl &,qint64,QIODevice &out,ContentTransfer &task) {
            out.write("partial"); task.cancel(); return false;
        };
        CHECK(f.run().code == "cancelled" && f.empty());
    }
    {
        Fixture f;
        CHECK(f.review());
        bool inserted = false;
        const auto r = f.run([&](const QString &,int n) {
            if (n == 2) inserted = put(f.target(2),"other owner");
        });
        CHECK(inserted && r.code == "collision" && r.rollbackFailed.isEmpty() && f.clean());
        CHECK(!QFileInfo::exists(f.target(0)) && !QFileInfo::exists(f.target(1)) && readFile(f.target(2)) == "other owner");
    }
    {
        Fixture f;
        CHECK(f.review());
        const auto r = f.run([](const QString &,int n){ if (n == 2) throw std::runtime_error("fixture"); });
        CHECK(r.code == "callback" && r.rollbackFailed.isEmpty() && f.empty());
    }
    std::puts("OK rollback: cancellation before/during copy and after 1/2/3 renames, late collision, throwing observer");
    for (const auto &path : {"/.withercc-restore.lock","/.withercc-content.lock","/game/mods/.withercc-import.lock"}) {
        Fixture f;
        CHECK(f.review());
        QLockFile lock(f.instance+path);
        CHECK(lock.tryLock(0) && f.run().code == "busy" && f.fetched.isEmpty());
        lock.unlock();
        CHECK(f.empty());
    }
    for (const auto &path : {"/.withercc-mod-install-PAST","/game/.wither-mod-update-00112233445566778899001122334455"}) {
        Fixture f;
        const auto stage = f.instance+path;
        CHECK(f.review() && QDir().mkdir(stage) && put(stage+"/commit.json","unresolved"));
        CHECK(f.run().code == "interrupted" && f.fetched.isEmpty() && readFile(stage+"/commit.json") == "unresolved");
    }
    {
        Fixture f;
        CHECK(f.review());
        const auto original = f.source;
        bool changed = false;
        f.source = [&](const QUrl &key,qint64 size,QIODevice &sink,ContentTransfer &task) {
            if (!changed) changed = put(f.mods+"/foreign.jar","retained");
            return original(key,size,sink,task);
        };
        CHECK(f.run().code == "changed" && changed && f.clean());
        CHECK(readFile(f.mods+"/foreign.jar") == "retained" && QDir(f.mods).entryList(QDir::Files).size() == 1);
    }
    {
        Fixture f;
        const auto prior = f.mods+"/renamed.jar";
        CHECK(put(prior,f.data[1]) && f.review());
        auto modified = f.data[1];
        modified[46] ^= 1;
        const auto result = f.run([&](const QString &,int n) {
            if (n != 2) return;
            QFile out(prior);
            if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(modified) != modified.size())
                throw std::runtime_error("fixture");
        });
        CHECK(result.code == "changed" && readFile(prior) == modified && f.clean());
        CHECK(!QFileInfo::exists(f.target(0)) && !QFileInfo::exists(f.target(2)));
    }
    {
        Fixture f;
        CHECK(f.review());
        bool protectedFile = true;
        const auto result = f.run([&](const QString &file,int n) {
            if (n == 1) {
#ifdef Q_OS_WIN
                QFile held(f.mods+"/"+file);
                protectedFile = !held.open(QIODevice::WriteOnly | QIODevice::Append);
#endif
                f.task.cancel();
            }
        });
        CHECK(protectedFile && result.code == "cancelled" && f.empty());
    }
    {
        Fixture f;
        QTemporaryDir fresh;
        CHECK(fresh.isValid());
        f.scope.root = fresh.path();
        CHECK(f.review());
        const auto result = f.run([&](const QString &,int){ f.task.cancel(); });
        CHECK(result.code == "cancelled" && QDir(fresh.path()).isEmpty());
    }
    std::puts("OK isolation: content/restore/import locks, interrupted journals, concurrent changes, protected rollback and new tree cleanup");
    {
        Fixture f;
        f.data[2] = jar(QByteArray(350000,'z'),"test/Leaf.class",true);
        CHECK(f.review() && f.run().ok() && readFile(f.target(2)) == f.data[2] && f.clean());
    }
    {
        Fixture f;
        CHECK(f.review());
        const auto previous = f.source;
        int calls = 0;
        f.source = [&](const QUrl &key,qint64 size,QIODevice &sink,ContentTransfer &task) {
            if (++calls == 2) throw std::runtime_error("transport");
            return previous(key,size,sink,task);
        };
        CHECK(f.run().code == "callback" && calls == 2 && f.empty());
    }
    {
        Fixture f;
        const auto retained = f.mods+"/kept.jar";
        CHECK(put(retained,f.data[1]) && f.review() && f.ticket);
        const auto r = f.run([&](const QString &,int n) {
            if (n == 2) f.task.cancel();
        });
        CHECK(r.code == "cancelled" && r.rollbackFailed.isEmpty() && f.clean());
        CHECK(QDir(f.mods).entryList(QDir::Files).size() == 1 && readFile(retained) == f.data[1]);
    }
    {
        Fixture f;
        CHECK(f.review());
        const auto oldTicket = f.ticket;
        CHECK(f.review() && f.ticket && oldTicket != f.ticket);
        ContentTransfer other;
        QString nested;
        const auto original = f.source;
        f.source = [&](const QUrl &url,qint64 size,QIODevice &out,ContentTransfer &task) {
            if (nested.isEmpty()) nested = install(oldTicket,f.scope,original,other).code;
            return original(url,size,out,task);
        };
        CHECK(f.run().ok() && nested == "busy" && f.fetched.size() == 3 && f.clean());
    }
    std::puts("OK DEFLATE, throwing provider, cancellation preserving existing dependency, competing plan");
    {
        Fixture f;
        CHECK(f.review() && install(f.ticket,f.scope,f.source,f.task,{},true).ok() && f.fetched.size()==3);
        const auto pack2=QStringLiteral("dd318060-ffe4-4322-bcc6-55524acebf91");
        f.scope.pack=pack2;
        const auto modDir=f.root.filePath("instances/"+pack2+"/game/mods");
        int calls=0;
        const Download fail=[&](const QUrl &,qint64,QIODevice &,ContentTransfer &){++calls;return false;};
        ContentTransfer warm;
        CHECK(f.review() && install(f.ticket,f.scope,fail,warm,{},true).ok() && calls==0);
        for(int i=0;i<names.size();++i) CHECK(readFile(QDir(modDir).filePath(names.at(i)))==f.data.at(i));
        CHECK(warm.copied==warm.expected);
    }
    return 0;
}
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    if (argc == 3 && app.arguments().at(1) == "--startup") return startupCheck(app.arguments().at(2));
    if (argc == 4 && app.arguments().at(1) == "--crash")
        return crashAfter(app.arguments().at(2).toInt(),app.arguments().at(3) == "existing");
    if (argc == 2 && app.arguments().at(1) == "--recovery") return recoveryChecks();
    return checks();
}
