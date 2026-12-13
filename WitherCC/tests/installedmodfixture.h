#pragma once
#include "../src/packmodupdate.h"
#include "jarfixture.h"
#include <QCoreApplication>
#include <QProcess>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QLockFile>
#include <cstdio>
#include <cstdlib>

namespace {
using namespace JarFixture;
using namespace PackModUpdate;
const QString pack = "04af5ff0-0d33-4bbb-bdf8-a430846b1d81";
const QString A = "Root0001", B = "Base0002", C = "Side0003";
const QString a = "RootOld1", b = "BaseOld1", c = "SideOld1";
const QString aa = "RootNew2", bb = "BaseNew2", cc = "SideNew2";
QByteArray data(const QString &version) {
    return jar("{\"id\":\""+version.toUtf8()+"\"}","fabric.mod.json",version.endsWith('2'));
}
QString hash(const QByteArray &bytes) { return QString::fromLatin1(sha(bytes).toHex()); }
QJsonObject dep(QString project,QString version = {},QString type = "required") {
    QJsonObject d{{"dependency_type",type}};
    if (!project.isEmpty()) d["project_id"] = project;
    if (!version.isEmpty()) d["version_id"] = version;
    return d;
}
QString url(QString project,QString version,QString file) {
    return "https://cdn.modrinth.com/data/"+project+"/versions/"+version+"/"+file;
}
QJsonObject release(QString project,QString version,QString file,QJsonArray deps = {},QByteArray bytes = {}) {
    if (bytes.isEmpty()) bytes = data(version);
    const auto date = version.endsWith('2') ? "2026-02-01T00:00:00Z" : "2025-01-01T00:00:00Z";
    QJsonObject asset{{"url",url(project,version,file)},{"filename",file},{"primary",true},
                      {"size",bytes.size()},{"hashes",QJsonObject{{"sha512",hash(bytes)}}}};
    return {{"id",version},{"project_id",project},{"status","listed"},{"date_published",date},
            {"version_type","release"},{"loaders",QJsonArray{"fabric"}},{"game_versions",QJsonArray{"1.21.1"}},
            {"dependencies",deps},{"files",QJsonArray{asset}}};
}

struct Fixture {
    QTemporaryDir root;
    Scope scope{root.path(),pack,"1.21.1","Fabric"};
    QString instance = root.filePath("instances/"+pack), mods = instance+"/game/mods";
    QJsonObject installed, updates;
    QHash<QString,QByteArray> remote;
    Scan inventory;
    Ticket ticket;
    ContentTransfer task;
    QVariantMap listing, selection;
    bool writable = true, routesOk = true;
    int downloads = 0;
    QList<int> batches;
    explicit Fixture(QString pattern = QDir::tempPath()+"/WitherUpdate-XXXXXX") : root(pattern) {
        if (!root.isValid() || !QDir().mkpath(mods)) throw std::runtime_error("temp");
        add(A,a,"renamed.jar",{dep(B,b)});
        add(B,b,"base.jar");
        add(C,c,"side.jar.disabled");
        offer(A,a,aa,"root-new.jar",{dep(B,bb),dep(C,{},"optional")});
        offer(B,b,bb,"base.jar");
        offer(C,c,cc,"side-new.jar");
    }
    void add(QString project,QString version,QString name,QJsonArray deps = {}) {
        if (!put(mods+"/"+name,data(version))) throw std::runtime_error("fixture");
        installed[hash(data(version))] = release(project,version,project+".jar",deps);
    }
    void offer(QString project,QString old,QString version,QString name,QJsonArray deps = {},QByteArray bytes = {}) {
        if (bytes.isEmpty()) bytes = data(version);
        updates[hash(data(old))] = release(project,version,name,deps,bytes);
        remote.insert(url(project,version,name),bytes);
    }
    Metadata metadata = [this](const QString &route,const QJsonObject &body,ContentTransfer &) {
        const auto batch = body.value("hashes").toArray();
        routesOk &= body.value("algorithm") == "sha512" && batch.size() <= 64 && !batch.isEmpty();
        if (route == "version_files") batches.append(int(batch.size()));
        else routesOk &= route == "version_files/update" && body.value("loaders").toArray() == QJsonArray{"fabric"} &&
            body.value("version_types").toArray() == QJsonArray{"release"} &&
            body.value("game_versions").toArray() == QJsonArray{"1.21.1"};
        QJsonObject result;
        const auto &available = route == "version_files" ? installed : updates;
        for (const auto &key : batch) {
            if (available.contains(key.toString())) result[key.toString()] = available.value(key.toString());
        }
        return QJsonDocument(result);
    };
    PackModInstall::Download download = [this](const QUrl &key,qint64 expected,QIODevice &sink,ContentTransfer &) {
        ++downloads;
        const auto bytes = remote.value(key.toString());
        return expected == bytes.size() && sink.write(bytes) == expected;
    };
    Editable editable = [this]{ return writable; };
    bool plan(const QStringList &projects = {A,B}) {
        ContentTransfer read;
        listing = scan(scope,metadata,read,inventory);
        selection = review(inventory,projects,ticket);
        return routesOk && ticket && selection.value("verified").toBool();
    }
    Result run(const PackModInstall::Published &event = {}) {
        return PackModUpdate::apply(ticket,scope,download,task,editable,event);
    }
    bool originals() const {
        return readFile(mods+"/renamed.jar") == data(a) && readFile(mods+"/base.jar") == data(b) &&
               readFile(mods+"/side.jar.disabled") == data(c) && !QFileInfo::exists(mods+"/root-new.jar");
    }
    bool clean() const {
        const auto flags = QDir::AllEntries | QDir::Hidden | QDir::System;
        return QDir(instance).entryList({".withercc*"},flags).isEmpty() && QDir(mods).entryList({".withercc*"},flags).isEmpty();
    }
    bool issue(const QString &code, const QString &owner) const {
        for (const auto &item : selection.value("problems").toList()) {
            const auto row = item.toMap();
            if (row.value("code") == code && row.value("project") == owner) return true;
        }
        return false;
    }
};
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); return 1; } } while(false)

int startWither(const QString &exe, const QString &root, const QString &stage, bool cleaning = false) {
    const QJsonObject local{{"Id",pack},{"Name","Update fixture"},{"Minecraft","1.21.1"},{"Loader","Fabric"}};
    const auto catalog = QJsonDocument(QJsonObject{{"version",1},{"packs",QJsonArray{local}}}).toJson();
    CHECK(put(root+"/pack-catalog.json",catalog));
    QProcess app;
    app.setWorkingDirectory(root);
    app.start(exe,{"--portable-data",root});
    CHECK(app.waitForStarted(8000));
    QElapsedTimer clock;
    clock.start();
    auto waiting = [&]{ return cleaning ? QFileInfo::exists(stage+"/.withercc-mod-cleanup.json") :
                                          !QFileInfo::exists(stage+"/rolled-back.json"); };
    while (waiting() && clock.elapsed() < 15000 && !app.waitForFinished(50)) {}
    const bool running = app.state() == QProcess::Running;
    if (running) { app.kill(); app.waitForFinished(5000); }
    CHECK(running && readFile(root+"/pack-catalog.json") == catalog);
    return 0;
}
}
