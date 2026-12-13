#pragma once
#include "serveraddoncatalogfixture.h"
#include "../src/servercurseforge.h"
namespace ServerCurseFixture {
using ServerAddonCatalogFixture::archive;
struct Sources {
    enum Mode { Normal, Missing, Cycle, Conflict, ClientOnly, Unknown, WrongFamily, BadGame, NoHash };
    Mode mode=Normal;
    QByteArray jar(bool main) const {
        auto body=main?QByteArray(R"({"id":"forest","environment":"*"})"):QByteArray(R"({"id":"forest_api","environment":"server"})");
        if(main && mode==ClientOnly) body=R"({"id":"forest","environment":"client"})";
        if(main && mode==Unknown) body=R"({"id":"forest"})";
        if(main && mode==WrongFamily) {
            using namespace PackShareZip;
            const QByteArray toml="modLoader=\"javafml\"\n";
            const Item item{"META-INF/mods.toml",0,quint32(toml.size()),quint32(crc32(0,reinterpret_cast<const Bytef *>(toml.constData()),uInt(toml.size())))};
            auto data=local(item)+toml;const auto offset=data.size();const auto index=central(item);data+=index;
            put32(data,0x06054b50);put16(data,0);put16(data,0);put16(data,1);put16(data,1);
            put32(data,index.size());put32(data,offset);put16(data,0);return data;
        }
        return archive(body);
    }
    static QString name(bool main){return main?"forest.jar":"forest-api.jar";}
    static QJsonObject project(int id,int game=432) {
        return {{"id",id},{"gameId",game},{"classId",6},{"isAvailable",true},{"allowModDistribution",false},
                {"name",id==1101?"Лесная экономика":"Forest API"},{"summary","Локальный проверяемый выпуск"}};
    }
    QJsonObject release(bool main,int alternate=0) const {
        QJsonArray deps;
        if(main) deps.append(QJsonObject{{"modId",1102},{"relationType",mode==Conflict?5:3}});
        else if(mode==Cycle) deps.append(QJsonObject{{"modId",1101},{"relationType",3}});
        const auto bytes=jar(main);
        const auto hash=QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha1).toHex());
        return {{"id",(main?2101:2102)+alternate},{"gameId",432},{"modId",main?1101:1102},{"isAvailable",true},
            {"releaseType",alternate==1?2:1},{"gameVersions",QJsonArray{(mode==BadGame||alternate==2)?"1.19.4":"1.20.1",
                alternate==3?"Forge":"Fabric"}},{"fileName",name(main)},{"fileLength",bytes.size()},
            {"fileDate","2026-03-10T00:00:00Z"},{"dependencies",deps},
            {"hashes",mode==NoHash?QJsonArray{}:QJsonArray{QJsonObject{{"algo",1},{"value",hash}}}}};
    }
    QJsonDocument doc(const QUrl &url) const {
        const auto wrap=[](const QJsonValue &v){return QJsonDocument(QJsonObject{{"data",v}});};
        if(url.scheme()!="https" || url.authority()!="api.curseforge.com") return {};
        const auto path=url.path();const auto q=QUrlQuery(url);
        if(path=="/v1/mods/search") {
            if(q.queryItemValue("searchFilter",QUrl::FullyDecoded)!="лес & мох" || q.queryItemValue("classId")!="6" ||
               q.queryItemValue("gameId")!="432" || q.queryItemValue("modLoaderType")!="4" ||
               q.queryItemValue("gameVersion")!="1.20.1") return {};
            return wrap(QJsonArray{project(1101),project(1303,100),project(1101)});
        }
        if(path=="/v1/mods/1101" || path=="/v1/mods/1102") return wrap(project(path.endsWith("1101")?1101:1102));
        if(q.queryItemValue("modLoaderType")!="4" || q.queryItemValue("gameVersion")!="1.20.1") return {};
        if(path=="/v1/mods/1101/files") return wrap(QJsonArray{release(true,1),release(true,2),release(true,3),release(true)});
        if(path=="/v1/mods/1102/files") return wrap(mode==Missing?QJsonArray{}:QJsonArray{release(false)});
        return {};
    }
    ServerCurseForge::Read reader() const {
        return [s=*this](const QUrl &u,ContentTransfer &m){return m.cancelled()?QJsonDocument{}:s.doc(u);};
    }
    static bool put(const QString &path,const QByteArray &data) {
        QFile f(path);return f.open(QIODevice::WriteOnly|QIODevice::NewOnly) && f.write(data)==data.size();
    }
    bool write(const QDir &folder,bool both=true) const {
        return put(folder.filePath(name(true)),jar(true)) && (!both || put(folder.filePath(name(false)),jar(false)));
    }
};
}
