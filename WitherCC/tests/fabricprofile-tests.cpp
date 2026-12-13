#include "../src/fabricprofile.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <cstdio>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    static const QString game="1.20.1",loader="0.16.10";
    const QByteArray jar="fixture library";
    const auto sha=QCryptographicHash::hash(jar,QCryptographicHash::Sha256).toHex();
    QJsonObject base{{"id","fabric-loader-0.16.10-1.20.1"},{"inheritsFrom",game},
        {"mainClass","net.fabricmc.loader.impl.launch.knot.KnotClient"},
        {"arguments",QJsonObject{{"game",QJsonArray{}},{"jvm",QJsonArray{"-XX:+UnlockDiagnosticVMOptions"}}}},
        {"libraries",QJsonArray{QJsonObject{{"name","net.fabricmc:intermediary:1.20.1"},{"url","https://maven.fabricmc.net/"}},
            QJsonObject{{"name","net.fabricmc:fabric-loader:0.16.10"},{"url","https://maven.fabricmc.net/"},
                {"size",jar.size()},{"sha256",QString::fromLatin1(sha)}}}}};
    auto data=base;
    bool broken=false;
    bool serverEndpoint=false;
    const auto source=[&](const QUrl &url,qint64,ContentTransfer &)->QByteArray{
        if(url.host()=="meta.fabricmc.net") {serverEndpoint=url.path().endsWith("/server/json");return QJsonDocument(data).toJson();}
        if(url.host()!="maven.fabricmc.net") return {};
        if(url.path().endsWith(".sha256")) return sha+"\n";
        return broken ? QByteArray("tampered library") : jar;
    };
    ContentTransfer task;
    QString error;
    if(FabricProfile::safeVersion("../bad") || FabricProfile::officialUrl(QUrl("https://x@maven.fabricmc.net/")) ||
       FabricProfile::officialUrl(QUrl("http://maven.fabricmc.net/"))) return 1;
    const auto profile=FabricProfile::resolve(game,loader,source,task,error);
    if(!profile || profile->libraries.size()!=2 || profile->libraries.first().hash!=sha) return 2;
    QTemporaryDir root,brokenRoot;
    if(!root.isValid() || !brokenRoot.isValid() ||
       !FabricProfile::install(root.path(),*profile,source,task,error) || !FabricProfile::verify(root.path(),*profile,task,error) ||
       FabricProfile::install(root.path(),*profile,source,task,error)) return 3;
    QFile file(root.filePath(profile->libraries.first().path));
    if(!file.open(QIODevice::WriteOnly|QIODevice::Truncate) || file.write("bad")!=3) return 4;
    file.close();
    if(FabricProfile::verify(root.path(),*profile,task,error)) return 5;
    broken=true;
    if(FabricProfile::install(brokenRoot.path(),*profile,source,task,error) || QFile::exists(brokenRoot.filePath("wither-fabric.json"))) return 6;
    data["inheritsFrom"]="1.21";
    if(FabricProfile::resolve(game,loader,source,task,error)) return 7;
    data=base;
    data["arguments"]=QJsonObject{{"game",QJsonArray{}},{"jvm",QJsonArray{"-javaagent:custom.jar"}}};
    if(FabricProfile::resolve(game,loader,source,task,error)) return 8;
    data=base;
    auto unsafe=data["libraries"].toArray();
    auto row=unsafe.at(0).toObject();row["url"]="https://example.invalid/";
    unsafe[0]=row;data["libraries"]=unsafe;
    if(FabricProfile::resolve(game,loader,source,task,error)) return 9;
    data=base;
    if(FabricProfile::resolve(game,loader,source,task,error,FabricProfile::Side::Server) || !serverEndpoint) return 10;
    data["mainClass"]="net.fabricmc.loader.impl.launch.knot.KnotServer";
    const auto server=FabricProfile::resolve(game,loader,source,task,error,FabricProfile::Side::Server);
    if(!server || !serverEndpoint || FabricProfile::resolve(game,loader,source,task,error)) return 11;
    QTemporaryDir serverRoot;
    broken=false;
    if(!serverRoot.isValid() || !FabricProfile::install(serverRoot.path(),*server,source,task,error) ||
       !FabricProfile::verify(serverRoot.path(),*server,task,error) ||
       FabricProfile::verify(serverRoot.path(),*profile,task,error) ||
       !QFile::exists(serverRoot.filePath("wither-fabric-server.json"))) return 12;
    const auto quiltFamily=FabricProfile::Family::Quilt;
    const auto clientSide=FabricProfile::Side::Client;
    const QString fabricRepo="https://maven.fabricmc.net/",quiltRepo="https://maven.quiltmc.org/repository/release/";
    const auto rowOf=[](const QString &coordinate,const QString &repo){return QJsonObject{{"name",coordinate},{"url",repo}};};
    const QJsonArray quiltLibs{rowOf("net.fabricmc:intermediary:1.20.1",fabricRepo),
        rowOf("org.quiltmc:quilt-loader:0.28.1",quiltRepo),rowOf("org.quiltmc:hashed:1.20.1",quiltRepo)};
    QJsonObject quiltProfile{{"id","quilt-loader-0.28.1-1.20.1"},{"inheritsFrom",game},
        {"mainClass","org.quiltmc.loader.impl.launch.knot.KnotClient"},{"arguments",base["arguments"].toObject()},
        {"libraries",quiltLibs}};
    int quiltRequests=0,alienRequests=0;
    bool serverQuilt=false;
    const auto quiltSource=[&](const QUrl &url,qint64,ContentTransfer &)->QByteArray{
        if(url.host()=="meta.quiltmc.org"){
            if(url.path()!=QString("/v3/versions/loader/1.20.1/0.28.1")+(serverQuilt?"/server/json":"/profile/json")) return {};
            ++quiltRequests;
            return QJsonDocument(quiltProfile).toJson();
        }
        if(!FabricProfile::officialUrl(url)) {++alienRequests;return {};}
        return url.path().endsWith(".sha256") ? sha+"\n" : jar;
    };
    const auto resolveQuilt=[&]{return FabricProfile::resolve(game,"0.28.1",quiltSource,task,error,clientSide,quiltFamily);};
    QTemporaryDir quiltRoot;
    const auto quilt=resolveQuilt();
    if(!quilt || quiltRequests!=1 || quilt->familyName()!="Quilt" || quilt->markerName()!="wither-quilt.json" ||
       !quiltRoot.isValid() || !FabricProfile::install(quiltRoot.path(),*quilt,quiltSource,task,error) ||
       !FabricProfile::verify(quiltRoot.path(),*quilt,task,error) ||
       FabricProfile::verify(quiltRoot.path(),*profile,task,error)) return 13;
    serverQuilt=true;
    const auto resolveQuiltServer=[&]{return FabricProfile::resolve(game,"0.28.1",quiltSource,task,error,FabricProfile::Side::Server,quiltFamily);};
    if(resolveQuiltServer() || quiltRequests!=2) return 14; // Client main class is never accepted on the server.
    quiltProfile["mainClass"]="org.quiltmc.loader.impl.launch.knot.KnotServer";
    quiltProfile["arguments"]=QJsonObject{{"game",QJsonArray{}}}; // Quilt Meta server profiles omit jvm.
    const auto quiltServer=resolveQuiltServer();
    QTemporaryDir quiltServerRoot;
    if(!quiltServer || quiltServer->markerName()!="wither-quilt-server.json" ||
       !quiltServer->serverArguments().contains("-Dloader.gameJarPath=server.jar") ||
       !server->serverArguments().contains("-Dfabric.gameJarPath=server.jar") ||
       !quilt->serverArguments().isEmpty() || !quiltServerRoot.isValid() ||
       !FabricProfile::install(quiltServerRoot.path(),*quiltServer,quiltSource,task,error) ||
       !FabricProfile::verify(quiltServerRoot.path(),*quiltServer,task,error) ||
       FabricProfile::verify(quiltServerRoot.path(),*quilt,task,error)) return 18;
    if(!quiltServer->jvm.isEmpty()) return 19;
    quiltProfile["arguments"]=QJsonObject{{"game",QJsonArray{}},{"jvm",QJsonValue(QJsonValue::Null)}};
    if(resolveQuiltServer()) return 19;
    quiltProfile["mainClass"]=quilt->mainClass;
    quiltProfile["arguments"]=base["arguments"].toObject();
    serverQuilt=false;
    auto wrongMapping=quiltLibs;
    wrongMapping[2]=rowOf("org.quiltmc:hashed:1.21.1",quiltRepo);
    quiltProfile["libraries"]=wrongMapping;
    if(resolveQuilt()) return 15;
    auto wrongOrigin=quiltLibs;
    wrongOrigin[1]=rowOf("org.quiltmc:quilt-loader:0.28.1",fabricRepo);
    quiltProfile["libraries"]=wrongOrigin;
    if(resolveQuilt() || alienRequests!=0) return 16;
    quiltProfile["libraries"]=quiltLibs;
    quiltProfile["mainClass"]="net.fabricmc.loader.impl.launch.knot.KnotClient";
    if(resolveQuilt()) return 17;
    std::puts("Fabric/Quilt client and server profiles are isolated; exact mappings, official checksums and wrong profiles verified.");
    return 0;
}
