#pragma once
#include "../src/vanillaservercontrol.h"
#include "../src/packsharezip.h"

namespace ServerAddonCatalogFixture {
inline QByteArray archive(const QByteArray &bytes) {
    using namespace PackShareZip;
    const Item item{"fabric.mod.json",0,quint32(bytes.size()),quint32(crc32(0,reinterpret_cast<const Bytef *>(bytes.constData()),uInt(bytes.size())))};
    auto data=local(item)+bytes;
    const quint32 offset=data.size(); const auto index=central(item); data+=index;
    put32(data,0x06054b50); put16(data,0); put16(data,0); put16(data,1); put16(data,1);
    put32(data,index.size()); put32(data,offset); put16(data,0);
    return data;
}
struct Sources {
    const QMap<QString,QByteArray> files{{"example.jar",archive(R"({"id":"example","environment":"*"})")},
                                         {"required.jar",archive(R"({"id":"required","environment":"*"})")}};
    QUrl url(const QString &project,const QString &release,const QString &file) const {
        return QUrl("https://cdn.modrinth.com/data/"+project+"/versions/"+release+"/"+file);
    }
    QJsonObject version(bool primary) const {
        const QString project=primary?"MockMain":"MockDep1", release=primary?"MainRev1":"DepRev01";
        const QString file=primary?"example.jar":"required.jar";
        const auto sha=QString::fromLatin1(QCryptographicHash::hash(files.value(file),QCryptographicHash::Sha512).toHex());
        return {{"id",release},{"project_id",project},{"status","listed"},{"date_published","2025-01-01T22:00:00Z"},
            {"version_type","release"},{"environment",primary?"client_and_server":"server_only"},
            {"game_versions",QJsonArray{"1.20.1"}},{"loaders",QJsonArray{"fabric"}},
            {"dependencies",primary?QJsonArray{QJsonObject{{"dependency_type","required"},{"project_id",QJsonValue()},
                {"version_id","DepRev01"}}}:QJsonArray{}},
            {"files",QJsonArray{QJsonObject{{"filename",file},{"url",url(project,release,file).toString()},
                {"primary",true},{"size",files.value(file).size()},{"hashes",QJsonObject{{"sha512",sha}}}}}}};
    }
    QJsonDocument doc(const QUrl &u) const {
        if(u.authority()!="api.modrinth.com" || u.scheme()!="https") return {};
        const auto p=u.path(); const auto q=QUrlQuery(u);
        if(p=="/v2/search" && q.queryItemValue("facets",QUrl::FullyDecoded).contains("categories:fabric")) {
            if(q.queryItemValue("query",QUrl::FullyDecoded)=="nothing") return QJsonDocument(QJsonObject{{"hits",QJsonArray{}}});
            QJsonObject first{{"project_id","MockMain"},{"title","Серверный пример"},{"description","Два JAR для проверки маршрута через интерфейс"},
                {"server_side","optional"},{"versions",QJsonArray{"1.20.1"}}};
            auto second=first; second["project_id"]="Client99";second["server_side"]="unsupported";
            return QJsonDocument(QJsonObject{{"hits",QJsonArray{first,second,first}}});
        }
        if(p=="/v2/project/MockMain" || p=="/v2/project/MockDep1")
            return QJsonDocument(QJsonObject{{"id",p.section('/',-1)},{"title","Example"},{"project_type","mod"},{"server_side","optional"}});
        if(p=="/v2/project/MockMain/version" && q.queryItemValue("game_versions",QUrl::FullyDecoded)=="[\"1.20.1\"]")
            return QJsonDocument(QJsonArray{version(true)});
        if(p=="/v2/version/DepRev01") return QJsonDocument(version(false));
        return {};
    }
    ContentDownload::Source downloader(bool corrupt=false) const {
        return [s=*this,corrupt](const QUrl &u,qint64 size,QIODevice &sink,ContentTransfer &task) {
            if(u!=s.url("MockMain","MainRev1","example.jar") && u!=s.url("MockDep1","DepRev01","required.jar")) return false;
            auto data=s.files.value(u.fileName());
            if(corrupt && u.fileName()=="example.jar") data[0]='X';
            return !task.cancelled() && data.size()==size && sink.write(data)==size;
        };
    }
};
inline bool rules(const QString &root) {
    using namespace ServerAddonCatalog;
    Sources s;
    const Target fabric{"1.20.1","fabric"}, vanilla{"1.20.1","vanilla"}, paper{"1.20.1","paper"};
    if(!searchUrl(vanilla,"").isEmpty() || searchUrl(paper,"").isEmpty() ||
       !searchUrl(fabric,"hello\nworld").isEmpty()) return false;
    ContentTransfer checked;
    const auto plan=resolve(fabric,"MockMain",[&](const QUrl &u,ContentTransfer &){return s.doc(u);},checked);
    if(!plan.error.isEmpty() || plan.plan.size()!=2 || plan.plan.front().file.name!="required.jar" || !plan.plan.last().client) return false;
    for(int failure=0;failure<4;++failure) {
        ContentTransfer task;
        const auto bad=resolve(fabric,"MockMain",[&](const QUrl &u,ContentTransfer &){
            if(u.path()!="/v2/project/MockMain/version") return s.doc(u);
            auto v=s.version(true);
            if(failure==0) v["environment"]="client_only";
            if(failure==1) v["game_versions"]=QJsonArray{"1.21.1"};
            if(failure==2) v["dependencies"]=QJsonArray{QJsonObject{{"dependency_type","required"},{"project_id","MockMain"}}};
            if(failure==3) v["dependencies"]=QJsonArray{QJsonObject{{"dependency_type","incompatible"},{"project_id","MockMain"}}};
            return QJsonDocument(QJsonArray{v});
        },task);
        if(bad.error.isEmpty() || !bad.plan.isEmpty()) return false;
    }
    const auto sandbox=QDir(root).filePath("bad-download");
    if(!QDir().mkpath(sandbox)) return false;
    ContentTransfer broken;
    const auto rejected=ServerAddonCatalog::install(root,"test",sandbox,"Fabric",fabric,plan.plan,broken,s.downloader(true));
    return rejected.enabled==0 && !rejected.error.isEmpty() && !QFileInfo::exists(QDir(sandbox).filePath("mods"));
}
}

