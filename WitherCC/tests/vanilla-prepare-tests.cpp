#include "../src/vanillaprepare.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QTemporaryDir root;
    if(!root.isValid()) return 1;
    const QByteArray jar="vanilla-test-jar", resource="sound-data";
    const auto sha=[](const QByteArray &b){return QString::fromLatin1(QCryptographicHash::hash(b,QCryptographicHash::Sha1).toHex());};
    const auto object=QJsonObject{{"hash",sha(resource)},{"size",resource.size()}};
    const auto assets=QJsonDocument(QJsonObject{{"objects",QJsonObject{{"audio/a.ogg",object},{"audio/b.ogg",object}}}}).toJson();
    const QString clientUrl="https://piston-data.mojang.com/client.jar",serverUrl="https://piston-data.mojang.com/server.jar";
    const QString assetUrl="https://piston-meta.mojang.com/asset.json", libUrl="https://libraries.minecraft.net/test.jar";
    const QString metaUrl="https://piston-meta.mojang.com/v1/packages/test/1.20.1.json";
    const auto spec=[&](const QString &url,const QByteArray &b){return QJsonObject{{"url",url},{"sha1",sha(b)},{"size",b.size()}};};
    auto index=spec(assetUrl,assets);index["id"]="5";
    auto library=spec(libUrl,jar);library["path"]="test/fixture/1/fixture-1.jar";
    const QJsonObject meta{{"id","1.20.1"},{"javaVersion",QJsonObject{{"majorVersion",17}}},
        {"assetIndex",index},{"downloads",QJsonObject{{"client",spec(clientUrl,jar)},{"server",spec(serverUrl,jar)}}},
        {"libraries",QJsonArray{QJsonObject{{"downloads",QJsonObject{{"artifact",library}}}}}}};
    const auto json=QJsonDocument(meta).toJson(QJsonDocument::Compact);
    const auto manifest=QJsonDocument(QJsonObject{{"versions",QJsonArray{
        QJsonObject{{"id","1.20.1"},{"type","release"},{"url",metaUrl},{"sha1",sha(json)}}}}}).toJson(QJsonDocument::Compact);
    int reads=0;
    bool broken=false,tamper=false,cancelMid=false;
    const VanillaPrepare::Source source{[&](const QUrl &u,qint64,ContentTransfer &){
        if(u.toString()==metaUrl) {
            if(tamper) return json+" ";
            return json;
        }
        return manifest;
    },[&](const QUrl &u,qint64,QIODevice &sink,ContentTransfer &task){
        ++reads;
        if(cancelMid) {task.cancel();return false;}
        auto data=u.toString()==assetUrl?assets:u.host()=="resources.download.minecraft.net"?resource:jar;
        if(broken) data[0]='?';
        return sink.write(data)==data.size();
    }};
    const auto run=[&](VanillaPrepare::Mode mode,const QString &leaf){
        ContentTransfer task;
        return VanillaPrepare::install(mode,"1.20.1",root.filePath(leaf),source,task);
    };
    using Mode=VanillaPrepare::Mode;
    auto server=run(Mode::Server,"server");
    if(!server.error.isEmpty() || server.java!=17 || server.files!=1 || reads!=1 ||
       !QFileInfo::exists(root.filePath("server/server.jar")) ||
       !QFileInfo::exists(root.filePath("server/server.properties")) ||
       QFileInfo::exists(root.filePath("server/eula.txt"))) return 2;
    const auto client=run(Mode::Client,"client");
    if(!client.error.isEmpty() || client.files!=4 || reads!=5 ||
       !QFileInfo::exists(root.filePath("client/versions/1.20.1/1.20.1.json")) ||
       !QFileInfo::exists(root.filePath("client/libraries/test/fixture/1/fixture-1.jar")) ||
       !QFileInfo::exists(root.filePath("client/assets/objects/"+sha(resource).left(2)+"/"+sha(resource)))) return 3;
    if(run(Mode::Server,"server").error.isEmpty() || reads!=5) return 4;
    tamper=true;
    if(run(Mode::Server,"tamper").error.isEmpty() || reads!=5 || QFileInfo::exists(root.filePath("tamper"))) return 5;
    tamper=false;broken=true;
    if(run(Mode::Server,"corrupt").error.isEmpty() || reads!=6 || QFileInfo::exists(root.filePath("corrupt"))) return 6;
    broken=false;cancelMid=true;
    if(run(Mode::Server,"cancel").error.isEmpty() || reads!=7 || QFileInfo::exists(root.filePath("cancel"))) return 7;
    cancelMid=false;
    std::atomic_int objectAttempts{0};
    auto retry=source;
    retry.worker=[&]{
        return [&](const QUrl &u,qint64,QIODevice &sink,ContentTransfer &) {
            if(u.host()=="resources.download.minecraft.net") {
                if(objectAttempts.fetch_add(1)==0) {
                    sink.write(resource.left(3));
                    return false;
                }
                return sink.write(resource)==resource.size();
            }
            return sink.write(jar)==jar.size();
        };
    };
    ContentTransfer retried;
    const auto parallel=VanillaPrepare::install(Mode::Client,"1.20.1",root.filePath("parallel"),retry,retried);
    if(!parallel.error.isEmpty() || parallel.files!=4 || objectAttempts!=2 || retried.copied!=retried.expected) return 8;
    const auto extensionRun=[&](const QString &name,const VanillaPrepare::ClientExtension &extension) {
        ContentTransfer task;
        return VanillaPrepare::install(Mode::Client,"1.20.1",root.filePath(name),source,task,{},extension);
    };
    const auto ok=extensionRun("loader",[](const QString &base,int java,ContentTransfer &) {
        QFile extra(QDir(base).filePath("wither-loader.json"));
        if(java!=17 || !QFileInfo::exists(QDir(base).filePath("versions/1.20.1/1.20.1.jar")) ||
           !extra.open(QIODevice::WriteOnly|QIODevice::NewOnly) || extra.write("{}")!=2) return VanillaPrepare::Result{"bad fixture"};
        return VanillaPrepare::Result{{},java,1};
    });
    if(!ok.error.isEmpty() || ok.files!=5 || !QFileInfo::exists(root.filePath("loader/wither-loader.json"))) return 9;
    if(extensionRun("loader-error",[](const QString &,int,ContentTransfer &) {
        return VanillaPrepare::Result{"installer error"};
    }).error!="installer error" || QFileInfo::exists(root.filePath("loader-error"))) return 10;
    if(extensionRun("loader-cancel",[](const QString &,int,ContentTransfer &task) {
        task.cancel();
        return VanillaPrepare::Result{};
    }).error.isEmpty() || QFileInfo::exists(root.filePath("loader-cancel"))) return 11;
    bool modified=false;
    const auto result=extensionRun("loader-modified",[&](const QString &base,int,ContentTransfer &) {
        QFile vanilla(QDir(base).filePath("versions/1.20.1/1.20.1.jar"));
        modified=vanilla.open(QIODevice::WriteOnly|QIODevice::Truncate) && vanilla.write("replaced")==8;
        return VanillaPrepare::Result{};
    });
    if(!modified || result.error.isEmpty() || QFileInfo::exists(root.filePath("loader-modified"))) return 12;
    if(QDir(root.path()).entryList(QDir::Dirs|QDir::NoDotAndDotDot|QDir::Hidden).size()!=4) return 13;
    auto cached=source;
    cached.cacheRoot=root.filePath("cache-a");
    const auto cacheRun=[&](const QString &name,const QString &key=QString{}) {
        ContentTransfer task;
        auto scoped=cached;
        if(!key.isEmpty()) scoped.cacheRoot=root.filePath(key);
        const auto result=VanillaPrepare::install(Mode::Client,"1.20.1",root.filePath(name),scoped,task);
        if(result.error.isEmpty() && task.copied!=task.expected) return VanillaPrepare::Result{"wrong byte count"};
        return result;
    };
    reads=0;
    const auto cold=cacheRun("cold");
    if(!cold.error.isEmpty() || cold.files!=4 || cold.cacheFiles!=1 || reads!=3) return 14;
    const auto write=[](const QString &path,const QByteArray &data) {
        QFile f(path);
        return f.open(QIODevice::WriteOnly|QIODevice::Truncate) && f.write(data)==data.size() && f.flush();
    };
    const auto assetRel="assets/objects/"+sha(resource).left(2)+"/"+sha(resource);
    if(!write(root.filePath("cold/"+assetRel),"modded")) return 15;
    const auto warm=cacheRun("warm");
    if(!warm.error.isEmpty() || warm.cacheFiles!=4 || reads!=3) return 16;
    {
        QFile f(root.filePath("warm/"+assetRel));
        if(!f.open(QIODevice::ReadOnly) || f.readAll()!=resource) return 17;
    }
    const auto resourceEntry=QDir(cached.cacheRoot).filePath(sha(resource).left(2)+"/"+sha(resource)+"-"+QString::number(resource.size())+".blob");
    if(!write(resourceEntry,QByteArray(resource.size(),'?'))) return 18;
    const auto repaired=cacheRun("repaired");
    if(!repaired.error.isEmpty() || repaired.cacheFiles!=3 || reads!=4) return 19;
    const auto reuse=cacheRun("after-repair");
    if(!reuse.error.isEmpty() || reuse.cacheFiles!=4 || reads!=4) return 20;
    broken=true;
    if(cacheRun("other-profile","cache-b").error.isEmpty() || reads!=5 ||
       QFileInfo::exists(root.filePath("other-profile"))) return 21;
    tamper=true;
    if(cacheRun("untrusted-metadata").error.isEmpty() || reads!=5 ||
       QFileInfo::exists(root.filePath("untrusted-metadata"))) return 22;
    tamper=false;
    broken=false;
    cancelMid=true;
    if(cacheRun("cancelled-cache","cache-c").error.isEmpty() || reads!=6 ||
       QFileInfo::exists(root.filePath("cancelled-cache"))) return 23;
    cancelMid=false;
    if(!write(root.filePath("unavailable-cache"),"not a directory")) return 24;
    const auto unavailable=cacheRun("without-cache","unavailable-cache");
    if(!unavailable.error.isEmpty() || unavailable.cacheFiles!=0 || reads!=10) return 25;
    auto serverPath=source;
    int serverReads=0;
    bool badServerBytes=false;
    serverPath.serverArtifact=[&](const QUrl &u,qint64 expected,QFile &file,ContentTransfer &meter) {
        ++serverReads;
        if(u.toString()!=serverUrl || expected!=jar.size() || file.pos()!=0) return false;
        const auto bytes=badServerBytes?QByteArray(jar.size(),'?'):jar;
        const auto written=file.write(bytes);
        if(written!=expected) return false;
        meter.copied.fetch_add(written);
        return true;
    };
    ContentTransfer freshServer;
    const auto officialServer=VanillaPrepare::install(Mode::Server,"1.20.1",root.filePath("server-exact"),serverPath,freshServer);
    if(!officialServer.error.isEmpty() || serverReads!=1 || reads!=10 ||
       freshServer.copied!=jar.size() || QFileInfo::exists(root.filePath("server-exact/eula.txt"))) return 26;
    badServerBytes=true;
    ContentTransfer wrongDigest;
    if(VanillaPrepare::install(Mode::Server,"1.20.1",root.filePath("wrong-server-digest"),serverPath,wrongDigest).error.isEmpty() ||
       serverReads!=2 || QFileInfo::exists(root.filePath("wrong-server-digest"))) return 27;
    return 0;
}