#include "../src/clientcontinue.h"
#include "../src/vanillalaunchplan.h"
#include "../src/fabricprofile.h"
#include "../src/packreadiness.h"
#include "jarfixture.h"
#include "launcherupdateconfig.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QDebug>
#include <QProcess>

namespace {
bool put(const QString &path,const QByteArray &bytes) {
    QFile f(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) &&
        f.open(QIODevice::WriteOnly|QIODevice::NewOnly) && f.write(bytes)==bytes.size() && f.flush();
}
QString sha(const QByteArray &bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha1).toHex());
}
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QTemporaryDir tmp;
    if(!tmp.isValid()) return 1;
    const auto args=app.arguments();
    const bool real=args.value(1)=="--real-java-probe";
    if(real && args.size()!=4) return 2;
    const auto home=real?args.at(2):tmp.filePath("runtime with spaces");
    if(!real && (!put(home+"/release","JAVA_VERSION=\"17.0.12\"\n") || !QDir().mkpath(home+"/bin"))) return 2;
#ifdef Q_OS_WIN
    if(!real && !QFile::copy(app.applicationFilePath(),home+"/bin/java.exe")) return 2;
    const QString nativeName="fixture.dll";
#elif defined(Q_OS_MACOS)
    if(!real && !QFile::copy(app.applicationFilePath(),home+"/bin/java")) return 2;
    const QString nativeName="libfixture.dylib";
#else
    if(!real && !QFile::copy(app.applicationFilePath(),home+"/bin/java")) return 2;
    const QString nativeName="libfixture.so";
#endif
    const auto os=PackReadiness::hostOs();
    const auto game=tmp.filePath("my test game");
    QByteArray client="fixture jar";
    if(real) {
        QFile jar(args.at(3));
        if(!jar.open(QIODevice::ReadOnly) || jar.size()>1024*1024) return 2;
        client=jar.readAll();
    }
    const QByteArray resource="audio",dll="fixture platform contents";
    const auto native=JarFixture::jar(dll,nativeName.toUtf8());
    const auto index=QJsonDocument(QJsonObject{{"objects",QJsonObject{
        {"sound",QJsonObject{{"hash",sha(resource)},{"size",resource.size()}}}}}}).toJson();
    const QString version="1.20.1",nativePath="g/fixture/1/fixture-1-native.jar";
    const auto spec=[&](const QByteArray &v,const QString &path={}){
        return QJsonObject{{"size",v.size()},{"sha1",sha(v)},{"path",path}};
    };
    auto idx=spec(index);idx["id"]="5";
    const auto base="versions/"+version+"/"+version;
    const QJsonObject m{{"id",version},{"type","release"},{"mainClass",real?"fixture.VanillaLaunchProbe":"net.minecraft.client.main.Main"},
        {"javaVersion",QJsonObject{{"majorVersion",17}}},{"assetIndex",idx},
        {"downloads",QJsonObject{{"client",spec(client)}}},
        {"libraries",QJsonArray{QJsonObject{{"natives",QJsonObject{{os,"natives-fixture"}}},
            {"downloads",QJsonObject{{"classifiers",QJsonObject{{"natives-fixture",spec(native,nativePath)}}}}}}}},
        {"arguments",QJsonObject{
            {"jvm",QJsonArray{"-Djava.library.path=${natives_directory}","-cp","${classpath}"}},
            {"game",QJsonArray{"--gameDir","${game_directory}","--accessToken","${auth_access_token}","--versionType","${launcher_version}",
                QJsonObject{{"rules",QJsonArray{QJsonObject{{"action","allow"},{"features",QJsonObject{{"is_demo_user",true}}}}}},{"value","--demo"}}}}}}};
    const auto raw=QJsonDocument(m).toJson();
    if(!put(game+"/"+base+".json",raw) || !put(game+"/"+base+".jar",client) ||
       !put(game+"/assets/indexes/5.json",index) ||
       !put(game+"/assets/objects/"+sha(resource).left(2)+"/"+sha(resource),resource) ||
       !put(game+"/libraries/"+nativePath,native)) return 3;
    ContentTransfer t;
    qputenv("JAVA_TOOL_OPTIONS","unexpected");
    auto ok=VanillaLaunch::prepare(game,version,raw,{home},2048,t);
    if(!ok.error.isEmpty()) {qWarning().noquote()<<ok.error; return 4;}
    const auto versionIndex=ok.game.indexOf("--versionType");
    if(versionIndex<0 || ok.game.value(versionIndex+1)!=QStringLiteral(WITHER_CC_VERSION)) return 25;
    if(ok.multiplayerQuickPlay || ok.appendLocalServer(25565)) return 15;
    if(!real) {
        const QJsonObject feature{{"action","allow"},{"features",QJsonObject{{"is_quick_play_multiplayer",true}}}};
        const QJsonObject pair{{"rules",QJsonArray{feature}},{"value",QJsonArray{"--quickPlayMultiplayer","${quickPlayMultiplayer}"}}};
        auto variant=[&](QJsonArray extra) {
            auto doc=m;
            auto args=doc["arguments"].toObject();
            auto list=args["game"].toArray();
            for(const auto &item:extra) list.append(item);
            args["game"]=list;
            doc["arguments"]=args;
            const auto bytes=QJsonDocument(doc).toJson();
            QFile meta(game+"/"+base+".json");
            if(!meta.open(QIODevice::WriteOnly|QIODevice::Truncate) || meta.write(bytes)!=bytes.size()) return VanillaLaunch::Plan{};
            meta.close();
            return VanillaLaunch::prepare(game,version,bytes,{home},2048,t);
        };
        auto plan=variant({pair});
        if(!plan.multiplayerQuickPlay || plan.game!=ok.game || plan.appendLocalServer(0) ||
           !plan.appendLocalServer(65535) || plan.game.last()!="127.0.0.1:65535" || plan.appendLocalServer(1)) return 16;
        auto wrong=pair;
        wrong["value"]=QJsonArray{"--quickPlayMultiplayer","${quickPlaySingleplayer}"};
        auto restricted=feature;
        restricted["os"]=QJsonObject{{"name","unknown"}};
        auto other=pair;
        other["rules"]=QJsonArray{restricted};
        for(const auto &extra:QList<QJsonArray>{{other},{wrong},{pair,pair},{pair,"--QuickPlayPath=conflict"},
                                                {pair,"--server","example.invalid"},{pair,"--port=1"}}) {
            auto denied=variant(extra);
            if(!denied.error.isEmpty() || denied.game.isEmpty() || denied.appendLocalServer(25565)) return 17;
        }
        if(variant({}).game!=ok.game) return 18;
        const auto rule=[](const QString &flag,const QString &arg,const QString &featureName) {
            return QJsonObject{{"rules",QJsonArray{QJsonObject{{"action","allow"},{"features",QJsonObject{{featureName,true}}}}}},
                               {"value",QJsonArray{flag,arg}}};
        };
        const auto world=rule("--quickPlaySingleplayer","${quickPlaySingleplayer}","is_quick_play_singleplayer");
        const auto logger=rule("--quickPlayPath","${quickPlayPath}","has_quick_plays_support");
        auto quick=variant({world,pair,logger});
        const QString path=".wither-quickplay/00000000000040008000000000000001.json";
        if(!put(game+"/saves/Test world/level.dat","test") || !quick.singleplayerQuickPlay || !quick.logQuickPlay ||
           quick.appendQuickPlay("world","../outside",path) ||
           !quick.appendQuickPlay("world","Test world",path) ||
           !quick.game.contains("--quickPlayPath") || quick.game.last()!="Test world" ||
           quick.appendQuickPlay("server","mc.example.org:25565",{})) return 19;
        auto multiplayer=variant({pair,logger});
        if(multiplayer.appendQuickPlay("server","https://example.org",path) ||
           multiplayer.appendQuickPlay("server","example.org:65536",path) ||
           !multiplayer.appendQuickPlay("server","mc.example.org:25565",path)) return 20;
        const auto now=QDateTime::currentDateTimeUtc();
        if(!put(game+"/"+path,R"([{"type":"singleplayer","id":"Test world","name":"My world"}])")) return 21;
        const auto visit=ClientContinue::readLog(game,path,now.addSecs(-1),now.addSecs(1));
        const QVariantMap pack{{"game",version},{"loader","Vanilla"},{"build",""}};
        if(visit.kind!="world" || visit.id!="Test world" || visit.name!="My world" ||
           !ClientContinue::readLog(game,path,now.addSecs(60),now.addSecs(61)).kind.isEmpty()) return 22;
        ClientContinue::saveVisit(tmp.path(),pack,"111",visit);
        if(ClientContinue::loadVisit(tmp.path(),game,pack,"111").id!="Test world" ||
           !ClientContinue::loadVisit(tmp.path(),game,pack,"222").kind.isEmpty() ||
           ClientContinue::server("[2001:db8::1]:25565")!="[2001:db8::1]:25565" ||
           !ClientContinue::server("user@example.org").isEmpty()) return 23;
        if(variant({}).game!=ok.game) return 24; // Restore the official fixture before loader checks.
    }
    if(ok.javaMajor!=17 || ok.nativeFiles!=1 || ok.assets!=1 || ok.classpath.size()!=1 ||
       ok.jvm.first()!="-Xmx2048M" || !ok.game.contains("${auth_access_token}") || ok.game.contains("--demo") ||
       ok.environment.contains("JAVA_TOOL_OPTIONS")) return 5;
    QFile extracted(ok.natives->filePath(nativeName));
    if(!extracted.open(QIODevice::ReadOnly) || extracted.readAll()!=dll) return 6;
    if(real) {
        QProcess java;
        auto environment=ok.environment;
        environment.insert("WITHER_TEST_EXPECTED_VERSION",QStringLiteral(WITHER_CC_VERSION));
        java.setProcessEnvironment(environment);
        java.setWorkingDirectory(ok.workingDirectory);
        auto cmd=ok.jvm;
        cmd.append(ok.mainClass);
        cmd.append(ok.game);
        java.start(ok.javaExecutable,cmd);
        if(!java.waitForFinished(12000) || java.exitCode()!=0 || java.exitStatus()!=QProcess::NormalExit) {
            qWarning().noquote()<<java.readAllStandardError();
            return 10;
        }
        const auto output=java.readAllStandardOutput();
        if(!output.contains("Java launch fixture:")) return 11;
        qInfo().noquote()<<output;
    }
    if(VanillaLaunch::prepare(game,version,raw+" ",{home},2048,t).error.isEmpty() ||
       VanillaLaunch::prepare(game,version,raw,{},2048,t).error.isEmpty()) return 7;
    const auto working=tmp.filePath("game");
    const auto unrelated=tmp.filePath("other/game");
    const QByteArray mod="user mod bytes";
    const auto sha256=QCryptographicHash::hash(mod,QCryptographicHash::Sha256).toHex();
    const FabricProfile::Profile fabric{version,"0.16.10","fabric-loader-0.16.10-1.20.1",
        "net.fabricmc.loader.impl.launch.knot.KnotClient",{},{{"libraries/fabric.jar",sha256,mod.size(),{}}}};
    QString problem;
    if(!put(working+"/mods/user.jar",mod) || !QDir().mkpath(unrelated) ||
       !FabricProfile::install(game,fabric,[&](const QUrl &,qint64,ContentTransfer &){return mod;},t,problem)) return 12;
    const auto split=VanillaLaunch::prepare(game,version,raw,{home},3072,t,&fabric,working);
    if(!split.error.isEmpty() || split.workingDirectory!=working || !split.game.contains(working) ||
       split.jvm.value(0)!="-Xmx3072M" || !split.classpath.contains(game+"/libraries/fabric.jar") ||
       split.classpath.contains(working+"/mods/user.jar") ||
       VanillaLaunch::prepare(game,version,raw,{home},3072,t,&fabric,unrelated).error.isEmpty() ||
       VanillaLaunch::prepare(game,version,raw,{home},3072,t,nullptr,working).error.isEmpty()) return 13;
    QFile userMod(working+"/mods/user.jar");
    if(!userMod.open(QIODevice::ReadOnly) || userMod.readAll()!=mod) return 14;
    QFile changed(game+"/libraries/"+nativePath);
    if(!changed.open(QIODevice::WriteOnly|QIODevice::Truncate) || changed.write("bad")!=3) return 8;
    changed.close();
    if(VanillaLaunch::prepare(game,version,raw,{home},2048,t).error.isEmpty()) return 9;
    return 0;
}
