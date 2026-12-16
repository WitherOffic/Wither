#pragma once
#include "jarfixture.h"
#include "../src/packfiles.h"
#include <QEventLoop>
#include <QTimer>
#include <QTemporaryDir>

namespace CatalogChecks {
using namespace JarFixture;
struct Source final:PackModGraph::Source {
    const QStringList projects{"Root0001","Base0002"}, versions{"Version1","Version2"};
    const QList<QByteArray> bytes{jar("{\"id\":\"root\"}"),jar("{\"id\":\"base\"}")};
    bool conflict=false,corrupt=false;
    int downloads=0;
    QJsonDocument read(const QUrl &u,ContentTransfer &) override {
        auto path=u.path();
        if(path.endsWith("/search")) {
            QJsonObject hit{{"project_id",projects[0]},{"title","Example"},{"project_type","mod"},
                            {"versions",QJsonArray{"1.21.1"}},{"client_side","required"}};
            return QJsonDocument(QJsonObject{{"total_hits",1},{"hits",QJsonArray{hit}}});
        }
        for(int i=0;i<2;++i) {
            if(path.endsWith("/project/"+projects[i])) return QJsonDocument(QJsonObject{{"id",projects[i]},
                {"project_type","mod"},{"project_types",QJsonArray{"mod"}},{"client_side","required"}});
            const bool listing=path.endsWith("/project/"+projects[i]+"/version");
            if(!listing && path!="/v2/version/"+versions[i] && !path.endsWith("/project/"+projects[i]+"/version/"+versions[i])) continue;
            const auto file=projects[i]+".jar";
            QJsonObject asset{{"url","https://cdn.modrinth.com/data/"+projects[i]+"/versions/"+versions[i]+"/"+file},
                {"filename",file},{"size",bytes[i].size()},{"hashes",QJsonObject{{"sha512",QString::fromLatin1(sha(bytes[i]).toHex())}}}};
            QJsonArray deps;
            if(!i) deps.append(QJsonObject{{"project_id",projects[1]},{"version_id",versions[1]},{"dependency_type","required"}});
            else if(conflict) deps.append(QJsonObject{{"project_id",projects[0]},{"dependency_type","incompatible"}});
            QJsonObject row{{"project_id",projects[i]},{"id",versions[i]},{"game_versions",QJsonArray{"1.21.1"}},
                {"loaders",QJsonArray{"fabric"}},{"status","listed"},{"version_type","release"},{"files",QJsonArray{asset}},{"dependencies",deps}};
            return listing?QJsonDocument(QJsonArray{row}):QJsonDocument(row);
        }
        return {};
    }
    QJsonDocument lookup(const QStringList &hashes,ContentTransfer &task) override {
        QJsonObject rows;
        for(int i=0;i<bytes.size();++i) {
            const auto key=QString::fromLatin1(sha(bytes.at(i)).toHex());
            if(hashes.contains(key)) rows[key]=read(QUrl("https://api.modrinth.com/v2/version/"+versions.at(i)),task).object();
        }
        return QJsonDocument(rows);
    }
};
inline int run() {
    QTemporaryDir root;
    Library lib;
    if(!root.isValid() || !lib.setOwnedPath(root.filePath("lib.json"))) return 1;
    const auto id=lib.addPreviewPack("Mods","1.21.1","Fabric","0.16.0","",false);
    auto src=std::make_shared<Source>();
    if(id.isEmpty() || !lib.setModCatalogSource(src,[src](QUrl url,qint64 size,QIODevice &out,ContentTransfer &){
        ++src->downloads;
        int i=src->projects.indexOf(QFileInfo(url.path()).baseName());
        return i>=0 && out.write(src->corrupt?QByteArray(size,'x'):src->bytes[i])==size;
    })) return 2;
    QTimer watchdog;
    QObject::connect(&watchdog,&QTimer::timeout,[]{qFatal("catalog timeout");});
    watchdog.start(15000);
    QEventLoop loop;
    QVariantMap display;
    bool ok=false;
    auto receive=[&](QVariantMap row){display=row;loop.quit();};
    QObject::connect(&lib,&Library::modrinthSearchFinished,&loop,[&](QString,int,QVariantMap row){receive(row);});
    QObject::connect(&lib,&Library::modrinthPreviewFinished,&loop,[&](QString,int,QVariantMap row){receive(row);});
    QObject::connect(&lib,&Library::modrinthModReviewFinished,&loop,[&](QString,QString,QVariantMap row){receive(row);});
    QObject::connect(&lib,&Library::contentImportFinished,&loop,[&](QString key,int kind,bool success,QString message){
        ok=key==id && kind==1 && success; if(!success) fprintf(stderr,"catalog transaction: %s\n",message.toUtf8().constData()); loop.quit();
    });
    if(!lib.searchModrinthContent(id,1,"Example",0)) return 3;
    loop.exec();
    const auto p=display["rows"].toList().value(0).toMap()["id"].toString();
    if(p!=src->projects.first() || !lib.beginModrinthPreview(id,1,"https://modrinth.com/mod/"+p)) return 4;
    loop.exec();
    const auto row=display["versions"].toList().value(0).toMap();
    const auto version=row["id"].toString();
    auto install=[&]{return lib.installModrinthPreview(id,1,version);};
    if(version!=src->versions.first() || row.contains("digest") || install()) return 5;
    auto review=[&]{
        if(!lib.beginModrinthModReview(id,version)) return false;
        loop.exec();
        return display["canInstall"].toBool();
    };
    src->conflict=true;
    if(review() || display["problems"].toList().isEmpty() || install() || src->downloads) return 6;
    src->conflict=false;
    src->corrupt=true;
    if(!review() || lib.installModrinthPreview(id,1,"Version2") || !install()) return 7;
    loop.exec();
    const auto instance=PackFiles::instancePath(root.path(),id);
    if(instance.isEmpty()) return 20;
    const auto mods=QDir(instance).filePath("game/mods/");
    if(ok || install() || !QDir(mods).entryList({"*.jar"},QDir::Files).isEmpty()) return 8;
    src->corrupt=false;
    if(!review() || !install() || install()) return 9;
    loop.exec();
    const bool repeated=install();
    const auto primary=readFile(QDir(mods).filePath("Root0001.jar")),dependency=readFile(QDir(mods).filePath("Base0002.jar"));
    if(!ok || repeated || primary!=src->bytes[0] || dependency!=src->bytes[1]) {
        fprintf(stderr,"catalog fixture: installed=%d repeated=%d primaryBytes=%lld dependencyBytes=%lld downloads=%d\n",int(ok),int(repeated),static_cast<long long>(primary.size()),static_cast<long long>(dependency.size()),int(src->downloads));
        return 10;
    }
    if(!lib.togglePackMod(id,"Root0001.jar") || readFile(QDir(mods).filePath("Root0001.jar.disabled"))!=src->bytes[0] ||
        !lib.togglePackMod(id,"Root0001.jar.disabled")) return 11;
    const auto copied=lib.addPreviewPack("Cached", "1.21.1", "Fabric", "0.16.0",{},false);
    const auto bad=lib.addPreviewPack("Wrong Loader", "1.21.1", "NeoForge", "21.1.168",{},false);
    if(copied.isEmpty() || bad.isEmpty() || !lib.searchCachedMods(bad,{},0)) return 12;
    loop.exec();
    if(!display.value("rows").toList().isEmpty() || !lib.searchCachedMods(copied,"Root0001",0)) return 13;
    loop.exec();
    const auto matches=display.value("rows").toList();
    if(matches.size()!=1) return 14;
    const auto saved=matches.first().toMap();
    const auto savedHash=saved.value("digestHex").toString();
    if(savedHash!=QString::fromLatin1(sha(src->bytes[0]).toHex()) ||
       !lib.beginCachedModPreview(copied,p,version,QString::fromLatin1(sha(src->bytes[1]).toHex()))) return 15;
    loop.exec();
    if(display.value("error").toString().isEmpty() || !lib.beginCachedModPreview(copied,p,version,savedHash)) return 16;
    loop.exec();
    if(display.value("versions").toList().size()!=1 || !lib.beginModrinthModReview(copied,version)) return 17;
    loop.exec();
    const auto network=src->downloads;
    if(!display.value("canInstall").toBool() || !lib.installModrinthPreview(copied,1,version)) return 18;
    loop.exec();
    const auto cachedInstance=PackFiles::instancePath(root.path(),copied);
    if(cachedInstance.isEmpty() || src->downloads!=network || readFile(QDir(cachedInstance).filePath("game/mods/Root0001.jar"))!=src->bytes[0]) return 19;
    return 0;
}
}
