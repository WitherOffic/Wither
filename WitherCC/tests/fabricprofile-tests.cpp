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
    bool damagedLibrary=false;
    if(FabricProfile::verify(root.path(),*profile,task,error,&damagedLibrary) || !damagedLibrary) return 5;
    QTemporaryDir repair;
    int repairDownloads=0;
    const FabricProfile::Document repairSource=[&](const QUrl &url,qint64,ContentTransfer &){
        ++repairDownloads;
        return url==profile->libraries.first().url ? jar : QByteArray{};
    };
    if(!repair.isValid() || !FabricProfile::install(repair.path(),*profile,repairSource,task,error,root.path()) ||
       repairDownloads!=1 || !FabricProfile::verify(repair.path(),*profile,task,error)) return 26;
    // The failed source file remains in the previous runtime, untouched by staging.
    if(!file.open(QIODevice::ReadOnly) || file.readAll()!="bad") return 27;
    file.close();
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
    quiltProfile["arguments"]=QJsonObject{{"game",QJsonArray{}}};
    const auto noJvm=resolveQuilt();
    if(!noJvm || !noJvm->jvm.isEmpty() || noJvm->mainClass!=quilt->mainClass) return 41;
    for(const auto &bad:QJsonArray{QJsonValue(QJsonValue::Null),QJsonValue(false),QJsonValue(""),
                                  QJsonArray{"-javaagent:untrusted.jar"}}) {
        quiltProfile["arguments"]=QJsonObject{{"game",QJsonArray{}},{"jvm",bad}};
        if(resolveQuilt()) return 42;
    }
    quiltProfile["arguments"]=QJsonObject{{"game",QJsonArray{"--custom"}}};
    if(resolveQuilt()) return 43;
    quiltProfile["arguments"]=QJsonObject{};
    if(resolveQuilt()) return 44;
    quiltProfile["arguments"]=base["arguments"].toObject();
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
    // Modern Fabric Meta profiles contain the checked loader and its
    // libraries, but no Intermediary JAR. Use official coordinates with
    // fixture-only bytes; no sockets or downloaded code are used here.
    const QString modernLoader="0.20.1";
    const auto modernProfile=[&](const QString &version){
        auto modern=base;
        modern["id"]="fabric-loader-"+modernLoader+"-"+version;
        modern["inheritsFrom"]=version;
        modern["libraries"]=QJsonArray{
            rowOf("org.ow2.asm:asm:9.9",fabricRepo),rowOf("org.ow2.asm:asm-analysis:9.9",fabricRepo),
            rowOf("org.ow2.asm:asm-commons:9.9",fabricRepo),rowOf("org.ow2.asm:asm-tree:9.9",fabricRepo),
            rowOf("org.ow2.asm:asm-util:9.9",fabricRepo),rowOf("net.fabricmc:sponge-mixin:0.17.0+mixin.0.8.7",fabricRepo),
            rowOf("net.fabricmc:fabric-loader:"+modernLoader,fabricRepo)};
        return modern;
    };
    for(const QString version : {QStringLiteral("26.1"),QStringLiteral("26.2"),QStringLiteral("26.2.1")}){
        data=modernProfile(version);
        const auto p=FabricProfile::resolve(version,modernLoader,source,task,error);
        if(!p || p->libraries.size()!=7 || p->id!="fabric-loader-"+modernLoader+"-"+version) return 20;
        QTemporaryDir temp;
        if(!temp.isValid() || !FabricProfile::install(temp.path(),*p,source,task,error) ||
           !FabricProfile::verify(temp.path(),*p,task,error)) return 21;
    }
    for(const QString version : {QStringLiteral("1.21.11"),QStringLiteral("26.0"),QStringLiteral("26.2-pre-1")}){
        data=modernProfile(version);
        if(FabricProfile::resolve(version,modernLoader,source,task,error)) return 22;
    }
    data=modernProfile("26.2");
    auto noLoader=data["libraries"].toArray();
    noLoader.removeLast();
    data["libraries"]=noLoader;
    if(FabricProfile::resolve("26.2",modernLoader,source,task,error)) return 23;
    data=modernProfile("26.2");
    auto foreign=data["libraries"].toArray();
    auto badLibrary=foreign.at(0).toObject();
    badLibrary["url"]="https://example.invalid/";
    foreign[0]=badLibrary;
    data["libraries"]=foreign;
    if(FabricProfile::resolve("26.2",modernLoader,source,task,error)) return 24;
    data=modernProfile("26.2");
    const auto verifiedModern=FabricProfile::resolve("26.2",modernLoader,source,task,error);
    QTemporaryDir tampered;
    broken=true;
    if(!verifiedModern || !tampered.isValid() || FabricProfile::install(tampered.path(),*verifiedModern,source,task,error) ||
       QFile::exists(tampered.filePath("wither-fabric.json"))) return 25;
    std::puts("Fabric/Quilt checked profiles: legacy mappings, modern stable Fabric, exact loader, official origin and byte verification.");
    return 0;
}
