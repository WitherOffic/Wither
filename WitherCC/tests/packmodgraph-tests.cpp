#include "../src/packmodgraph.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <cstdio>

namespace {
const QString pack = "04af5ff0-0d33-4bbb-bdf8-a430846b1d81";
const QString A = "Root0001", B = "Base0002", C = "Side0003", D = "Leaf0004";
const QString a = "RootVer1", b = "BaseVer2", c = "SideVer3", d = "LeafVer4", older = "BaseVer1";
QByteArray bytes(const QString &id) { return id.toUtf8().repeated(8); }
QByteArray digest(const QString &id) { return QCryptographicHash::hash(bytes(id),QCryptographicHash::Sha512); }
QJsonObject dep(QString project, QString version = {}, QString type = "required") {
    QJsonObject obj{{"dependency_type",type}};
    if (!project.isEmpty()) obj["project_id"] = project;
    if (!version.isEmpty()) obj["version_id"] = version;
    return obj;
}
QJsonObject release(QString project, QString version, QJsonArray deps = {}, QString name = {},
                    qint64 size = 64, QString content = {}) {
    if (name.isEmpty()) name = project+".jar";
    if (content.isEmpty()) content = version;
    const QJsonObject file{{"filename",name},{"primary",true},{"size",size},
        {"url","https://cdn.modrinth.com/data/"+project+"/versions/"+version+"/"+name},
        {"hashes",QJsonObject{{"sha512",QString::fromLatin1(digest(content).toHex())}}}};
    return {{"id",version},{"project_id",project},{"status","listed"},{"version_type","release"},
        {"date_published","2025-01-01T00:00:00Z"},{"game_versions",QJsonArray{"1.21.1"}},
        {"loaders",QJsonArray{"forge"}},{"files",QJsonArray{file}},{"dependencies",deps}};
}

struct Fixture final : PackModGraph::Source {
    QTemporaryDir root;
    QHash<QString,QJsonDocument> docs;
    QStringList reads;
    QJsonObject matches;
    QList<int> batches;
    bool valid = true, cancel = false, lookupFails = false;
    QVariantMap selected{{"id",a},{"file",A+".jar"},{"bytes",64},{"digest",digest(a)}};
    QString mods() const { return root.filePath("instances/"+pack+"/game/mods"); }
    bool write(const QString &name, const QString &id) {
        QFile out(mods()+"/"+name);
        return QDir().mkpath(mods()) && out.open(QIODevice::NewOnly | QIODevice::WriteOnly) &&
               out.write(bytes(id)) == bytes(id).size();
    }
    void add(QString project, QString version, QJsonArray deps = {}) {
        docs["/v2/project/"+project] = QJsonDocument(QJsonObject{{"id",project},{"title",project},
            {"project_type","mod"},{"client_side","required"}});
        auto row = release(project,version,deps);
        docs["/v2/version/"+version] = QJsonDocument(row);
        docs["/v2/project/"+project+"/version"] = QJsonDocument(QJsonArray{row});
    }
    QJsonDocument read(const QUrl &url, ContentTransfer &task) override {
        const auto path = url.path();
        valid &= url.scheme() == "https" && url.host() == "api.modrinth.com" && !reads.contains(path);
        if (path.endsWith("/version")) {
            const QUrlQuery q(url);
            valid &= q.queryItemValue("loaders",QUrl::FullyDecoded) == "[\"forge\"]" &&
                     q.queryItemValue("game_versions",QUrl::FullyDecoded) == "[\"1.21.1\"]";
        }
        reads.append(path);
        if (cancel) task.cancel();
        return docs.value(path);
    }
    QJsonDocument lookup(const QStringList &hashes, ContentTransfer &) override {
        batches.append(hashes.size());
        for (const auto &hash : hashes) valid &= hash.size() == 128;
        return lookupFails ? QJsonDocument{} : QJsonDocument(matches);
    }
    QVariantMap run(QString loader = "Forge") {
        ContentTransfer task;
        return PackModGraph::review(*this,selected,A,"1.21.1",loader,root.path(),pack,task);
    }
};
bool has(const QVariantMap &result, const QString &code) {
    for (const auto &p : result.value("problems").toList())
        if (p.toMap().value("code") == code) return !result.value("verified").toBool();
    return false;
}
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); return 1; } } while (false)

int checks() {
    {
        Fixture f;
        f.add(A,a,{dep(B),dep(C),dep(D,{},"optional"),dep(D,{},"embedded")});
        f.add(B,b,{dep(D),dep({},{},"bad")});
        f.add(C,c,{dep({},older)});
        f.docs["/v2/version/"+older] = QJsonDocument(release(B,older,{dep(A,a)}));
        const auto r = f.run();
        const auto rows = r.value("rows").toList();
        CHECK(f.valid && r.value("verified").toBool() && rows.size() == 3);
        CHECK(rows.at(1).toMap().value("version") == older && r.value("edges").toList().size() == 4);
        CHECK(r.value("missingBytes") == 192 && !QFileInfo::exists(f.mods()));
        CHECK(f.reads.count("/v2/version/"+older) == 1 && !f.reads.contains("/v2/version/"+d));
    }
    {
        Fixture f;
        f.add(A,a,{dep(B),dep(C),dep(D,{},"optional")});
        f.add(B,b,{dep(D)});
        f.add(C,c,{dep(D)});
        f.add(D,d);
        auto beta = release(B,older);
        beta["version_type"] = "beta";
        beta["date_published"] = "2026-01-01T00:00:00Z";
        auto old = release(B,"OldVer00");
        old["date_published"] = "2024-01-01T00:00:00Z";
        auto wrong = release(B,"BadVer00");
        wrong["loaders"] = QJsonArray{"fabric"};
        f.docs["/v2/project/"+B+"/version"] = QJsonDocument(QJsonArray{beta,old,wrong,release(B,b,{dep(D)})});
        const auto r = f.run();
        CHECK(f.valid && r.value("verified").toBool() && r.value("rows").toList().size() == 4);
        CHECK(r.value("edges").toList().size() == 4 && f.reads.count("/v2/project/"+D) == 1);
    }
    {
        Fixture f;
        f.add(A,a,{dep(B,b),dep(C),dep(B,older,"incompatible")});
        f.add(B,b);
        f.add(C,c,{dep(B,older),dep(A,a,"incompatible"),dep(B,{},"incompatible")});
        const auto r = f.run();
        CHECK(f.valid && has(r,"pin-conflict") && has(r,"incompatible-graph"));
        CHECK(r.value("problems").toList().size() == 3);
    }
    {
        Fixture f;
        f.add(A,a,{dep(B)});
        f.add(B,b,{dep(B,older)});
        f.docs["/v2/version/"+older] = QJsonDocument(release(B,older));
        CHECK(has(f.run(),"unstable-pins") && f.valid && f.reads.size() == 5);
    }
    std::puts("OK graph: late exact constraint, cycle, stale branch, diamond, release/date, incompatible pins, oscillation");
    {
        Fixture f;
        f.add(A,a,{dep(B,b),dep(C,c)});
        f.add(B,b);
        f.add(C,c);
        f.docs["/v2/version/"+b] = QJsonDocument(release(B,b,{},"root0001.JAR"));
        f.docs["/v2/version/"+c] = QJsonDocument(release(C,c,{}, {},64,a));
        const auto r = f.run();
        CHECK(has(r,"same-name") && has(r,"same-jar"));
    }
    {
        Fixture f;
        f.add(A,a,{dep(B,b),dep(C,c),dep(D,d,"incompatible")});
        f.add(B,b);
        f.add(C,c);
        CHECK(f.write("renamed.jar",a) && f.write("second.jar",a) && f.write("old.jar",older));
        CHECK(f.write("off.jar.disabled",b) && f.write("denied.jar",d) && QDir().mkdir(f.mods()+"/"+C+".jar"));
        f.matches[QString::fromLatin1(digest(older).toHex())] = release(B,older);
        f.matches[QString::fromLatin1(digest(d).toHex())] = release(D,d);
        const auto before = QDir(f.mods()).entryList();
        const auto r = f.run();
        CHECK(f.valid && f.batches == QList<int>{2});
        CHECK(has(r,"duplicate") && has(r,"disabled") && has(r,"conflict"));
        CHECK(has(r,"other-version") && has(r,"incompatible-local") && before == QDir(f.mods()).entryList());
    }
    {
        Fixture f;
        f.add(A,a,{dep(B,b),dep({},d,"incompatible")});
        f.add(B,b);
        CHECK(f.write("renamed.jar",a) && f.write("no.jar.disabled",d));
        f.matches[QString::fromLatin1(digest(d).toHex())] = release(D,d);
        const auto r = f.run();
        CHECK(r.value("verified").toBool() && r.value("missingBytes") == 64);
        CHECK(r.value("rows").toList().first().toMap().value("file") == "renamed.jar");
        QFile unchanged(f.mods()+"/renamed.jar");
        CHECK(unchanged.open(QIODevice::ReadOnly) && unchanged.readAll() == bytes(a));
    }
    {
        Fixture f;
        f.add(A,a);
        for (int i = 0; i < 65; ++i) CHECK(f.write(QString::number(i)+".jar",QString::number(i)));
        f.matches[QString::fromLatin1(digest("0").toHex())] = release(B,b);
        const auto r = f.run();
        CHECK(has(r,"invalid-match") && has(r,"unidentified") && r.value("unknownFiles") == 65);
        CHECK((f.batches == QList<int>{64,1}));
    }
    {
        Fixture f;
        f.add(A,a);
        f.lookupFails = true;
        CHECK(f.write("other.jar",d) && has(f.run(),"lookup"));
    }
    std::puts("OK inventory: SHA-512, occupied name, duplicate, disabled, alternate version, hash batches, invalid and missing replies");
    for (const auto &field : {"file","bytes","digest"}) {
        Fixture f;
        f.add(A,a);
        if (QString(field) == "file") f.selected[field] = "different.jar";
        else if (QString(field) == "bytes") f.selected[field] = 65;
        else f.selected[field] = digest(b);
        CHECK(has(f.run(),"selection-changed"));
    }
    {
        Fixture f;
        f.add(A,a,{dep(B,"invalid"),dep({},{}),dep(D),dep(C,c)});
        f.add(C,c);
        f.docs["/v2/version/"+c] = QJsonDocument(release(B,c));
        const auto r = f.run();
        CHECK(has(r,"dependency") && has(r,"metadata") && has(r,"incompatible-version"));
        CHECK(!f.reads.contains("/v2/project/"+B));
    }
    for (int i = 0; i < 6; ++i) {
        Fixture f;
        f.add(A,a);
        auto row = release(A,a);
        if (i == 0) row["environment"] = "server_only";
        if (i == 1) row["game_versions"] = QJsonArray{"1.20.1"};
        if (i == 2) row["loaders"] = QJsonArray{"neoforge"};
        if (i == 3) row.remove("dependencies");
        if (i == 4) row["files"] = QJsonArray{};
        if (i == 5) row["status"] = "archived";
        f.docs["/v2/version/"+a] = QJsonDocument(row);
        CHECK(has(f.run(),i == 3 ? "dependencies" : i == 4 ? "jar" : "incompatible-version"));
    }
    {
        Fixture f;
        f.add(A,a);
        f.docs["/v2/project/"+A] = QJsonDocument(QJsonObject{{"id",A},{"project_type","mod"},{"client_side","unsupported"}});
        CHECK(has(f.run(),"project") && f.reads.size() == 1);
    }
    {
        Fixture f;
        f.add(A,a,{dep(B,b),dep(C,c),dep(D,d)});
        f.add(B,b);
        f.add(C,c);
        f.add(D,d);
        f.docs["/v2/version/"+b] = QJsonDocument(release(B,b,{},{},512LL<<20));
        f.docs["/v2/version/"+c] = QJsonDocument(release(C,c,{},{},512LL<<20));
        f.docs["/v2/version/"+d] = QJsonDocument(release(D,d,{},{},(512LL<<20)+1));
        const auto r = f.run();
        CHECK(has(r,"total-size") && has(r,"jar"));
    }
    {
        Fixture f;
        QJsonArray many;
        for (int i = 0; i < 36; ++i) {
            const auto num = QString::number(1000000+i);
            many.append(dep("P"+num));
            f.add("P"+num,"V"+num);
        }
        f.add(A,a,many);
        auto r = f.run();
        CHECK(has(r,"graph-limit") && r.value("rows").toList().size() == 36 && f.reads.size() == 72);
    }
    {
        Fixture f;
        QJsonArray many;
        for (int i = 0; i < 65; ++i) many.append(dep(B));
        f.add(A,a,many);
        CHECK(has(f.run(),"dependencies") && f.reads.size() == 2);
    }
    {
        Fixture f;
        f.add(A,a);
        CHECK(has(f.run("Vanilla"),"input") && f.reads.isEmpty());
        f.cancel = true;
        CHECK(f.run().isEmpty() && f.reads.size() == 1 && !QFileInfo::exists(f.mods()));
    }
    {
        Fixture f;
        f.add(A,a,{dep(B,b),dep(B,b),dep(B,b,"incompatible"),dep(B,b,"incompatible")});
        f.add(B,b);
        auto r = f.run();
        CHECK(has(r,"incompatible-graph") && r.value("edges").toList().size() == 2 && f.valid);
    }
    {
        Fixture f;
        f.add(A,a,{dep(B,b)});
        f.add(B,b);
        auto row = release(B,b);
        auto dev = row["files"].toArray().first().toObject();
        dev["file_type"] = "sources";
        row["files"] = QJsonArray{dev};
        f.docs["/v2/version/"+b] = QJsonDocument(row);
        CHECK(has(f.run(),"jar"));
    }
    {
        Fixture f;
        f.add(A,a);
        CHECK(QDir().mkpath(QFileInfo(f.mods()).absolutePath()));
        QFile obstruction(f.mods());
        CHECK(obstruction.open(QIODevice::NewOnly | QIODevice::WriteOnly));
        obstruction.close();
        CHECK(has(f.run(),"inventory") && QFileInfo(f.mods()).isFile());
    }
    {
        Fixture f;
        f.add(A,a,{dep(B)});
        f.add(B,b);
        f.docs["/v2/project/"+B+"/version"] = QJsonDocument(QJsonArray{release(B,a)});
        CHECK(has(f.run(),"version-owner"));
    }
    std::puts("OK boundaries: repeated declarations, source-only JAR, unreadable inventory, inconsistent version identity");
    std::puts("OK validation: changed selection, malformed metadata, server, game, loader, file and graph bounds, cancellation");
    return 0;
}
}
int main(int argc, char **argv) {
    QCoreApplication app(argc,argv);
    return checks();
}
