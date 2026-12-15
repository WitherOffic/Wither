#include "../src/clientcontinue.h"
#include "../src/vanillalaunchplan.h"
#include "../src/forgeserverprep.h"
#include "../src/javagamepath.h"
#include "../src/fabricprofile.h"
#include "../src/packreadiness.h"
#include "../src/offlinelaunch.h"
#include "../src/packgamerepair.h"
#include "../src/packshareruntime.h"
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
    {
        const auto cache=tmp.filePath("offline-docs.json");
        const auto url=QUrl("https://piston-meta.mojang.com/cache-fixture.json");
        VanillaPrepare::Source upstream;
        int reads=0;
        upstream.document=[&](const QUrl &,qint64,ContentTransfer &){
            ++reads;return QByteArray("trusted fixture");
        };
        ContentTransfer meter;
        OfflineLaunch::Documents docs;
        // Parseable cache with a missing requested document used to block refresh.
        if(!put(cache,R"({"https://example.invalid/old.json":"b2xk"})")) return 70;
        auto stale=docs.forLaunch(cache,upstream,true,false);
        if(!stale.document || !stale.document(url,1024,meter).isEmpty() || reads!=0) return 71;
        auto refresh=docs.forLaunch(cache,upstream,true,true);
        if(!refresh.document || refresh.document(url,1024,meter)!="trusted fixture" || reads!=1 || !docs.save(cache)) return 72;
        upstream.document={};
        auto offline=docs.forLaunch(cache,upstream,true,false);
        if(!offline.document || offline.document(url,1024,meter)!="trusted fixture" || reads!=1) return 73;
        auto missing=docs.forLaunch(tmp.filePath("missing.json"),upstream,true,false);
        if(missing.document) return 74;
    }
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
        const QString classicVersion="1.12.2";
        auto classic=m;
        classic.remove("arguments");
        classic.insert("id",classicVersion);
        const auto classicBase=game+"/versions/"+classicVersion+"/"+classicVersion;
        const QString officialClassic=
            "--username ${auth_player_name} --version ${version_name} --gameDir ${game_directory} "
            "--assetsDir ${assets_root} --assetIndex ${assets_index_name} --uuid ${auth_uuid} "
            "--accessToken ${auth_access_token} --userType ${user_type} --versionType ${version_type}";
        if(!put(classicBase+".jar",client)) return 75;
        auto classicPlan=[&](const QString &arguments,bool offline=false) {
            classic.insert("minecraftArguments",arguments);
            const auto payload=QJsonDocument(classic).toJson();
            QFile meta(classicBase+".json");
            if(!meta.open(QIODevice::WriteOnly|QIODevice::Truncate) || meta.write(payload)!=payload.size()) {
                VanillaLaunch::Plan failed;failed.error="fixture write failed";return failed;
            }
            meta.close();
            return VanillaLaunch::prepare(game,classicVersion,payload,{home},2048,t,nullptr,{},nullptr,offline);
        };
        const auto vintage=classicPlan(officialClassic);
        if(!vintage.error.isEmpty() || !vintage.jvm.contains("-cp") ||
           !vintage.game.contains("${auth_access_token}") || vintage.multiplayerQuickPlay ||
           classicPlan(officialClassic+" --unexpected 42").error.isEmpty() ||
           classicPlan(officialClassic+" --accessToken ${auth_access_token}").error.isEmpty() ||
           classicPlan(officialClassic,true).error.isEmpty()) return 76;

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
    const auto sharedRuntime=tmp.filePath("vanilla-runtime-0123456789abcdef01234567");
    if(!QDir().mkpath(working) || !QDir().mkpath(unrelated) || !QDir().rename(game,sharedRuntime)) return 26;
    {
        const auto shared=VanillaLaunch::prepare(sharedRuntime,version,raw,{home},2048,t,nullptr,working);
        const auto ready=PackReadiness::scan(tmp.path(),version,"Vanilla",{},t,sharedRuntime);
        if(ready.value("rows").toList().isEmpty() || ready.value("java").toInt()!=17 ||
           !PackReadiness::scan(tmp.path(),version,"Vanilla",{},t).value("rows").toList().isEmpty() ||
           !PackReadiness::scan(tmp.filePath("other"),version,"Vanilla",{},t,sharedRuntime).value("rows").toList().isEmpty()) return 29;
        if(!shared.error.isEmpty() || shared.workingDirectory!=working || !shared.game.contains(working) ||
           !shared.classpath.contains(sharedRuntime+"/"+base+".jar") ||
           VanillaLaunch::prepare(sharedRuntime,version,raw,{home},2048,t,nullptr,unrelated).error.isEmpty()) return 27;
    }
    if(!QDir().rename(sharedRuntime,game)) return 28;
#ifdef Q_OS_WIN
    {
        const auto namedHome=tmp.filePath(QStringLiteral("\u0418\u0433\u0440\u043E\u043A"));
        const auto namedPack=QDir(namedHome).filePath(QStringLiteral("\u0421\u0431\u043E\u0440\u043A\u0430"));
        const auto namedGame=QDir(namedPack).filePath("game");
        const auto namedRuntime=QDir(namedPack).filePath("vanilla-runtime-0123456789abcdef01234567");
        if(!QDir().mkpath(namedPack) || !QDir().rename(game,namedGame)) return 30;
        const auto paths=[&](const VanillaLaunch::Plan &plan,const QString &prefix) {
            return plan.error.isEmpty() && plan.workingDirectory==namedGame &&
                plan.jvm.value(plan.jvm.indexOf("-cp")+1).contains(prefix+base+".jar") &&
                plan.game.value(plan.game.indexOf("--gameDir")+1)=="." &&
                plan.jvm.filter(QRegularExpression("\\A-Djava[.]library[.]path=[.][.]/[.]natives-")).size()==1;
        };
        {
            const auto local=VanillaLaunch::prepare(namedGame,version,raw,{home},2048,t);
            if(!paths(local,QString{}) || local.classpath.value(0)!=namedGame+"/"+base+".jar") return 31;
        }
        if(!QDir().rename(namedGame,namedRuntime) || !QDir().mkpath(namedGame)) return 32;
        {
            const auto shared=VanillaLaunch::prepare(namedRuntime,version,raw,{home},2048,t,nullptr,namedGame);
            if(!paths(shared,"../vanilla-runtime-0123456789abcdef01234567/") ||
               shared.classpath.value(0)!=namedRuntime+"/"+base+".jar") return 33;
        }
        const auto namedForge=QDir(namedPack).filePath("forge-runtime-0123456789abcdef01234567");
        const QString module="libraries/com/wither/module/1/module-1.jar";
        if(!QDir().rename(namedRuntime,namedForge) || !put(namedForge+"/"+module,"fixture module")) return 34;
        {
            const ForgeClientPrep::Profile forge{"1.20.1-forge-47.4.13","cpw.mods.bootstraplauncher.BootstrapLauncher",{module},
                QJsonObject{{"jvm",QJsonArray{"-p","${library_directory}/com/wither/module/1/module-1.jar",
                    "-DlibraryDirectory=${library_directory}"}},{"game",QJsonArray{"--launchTarget","forgeclient"}}},false};
            const auto plan=VanillaLaunch::prepare(namedForge,version,raw,{home},2048,t,nullptr,namedGame,&forge);
            const auto prefix="../forge-runtime-0123456789abcdef01234567/";
            if(!plan.error.isEmpty() || plan.workingDirectory!=namedGame ||
               plan.jvm.value(plan.jvm.indexOf("-p")+1)!=prefix+module ||
               !plan.jvm.contains(QStringLiteral("-DlibraryDirectory=")+prefix+"libraries") ||
               plan.jvm.value(plan.jvm.indexOf("-cp")+1)!=prefix+module) return 35;
        }
        const auto otherDrive=QString(namedPack.startsWith("Z:",Qt::CaseInsensitive)?"Y:":"Z:");
        if(!JavaGamePath::argument(namedGame,otherDrive+QStringLiteral("/\u0418\u0433\u0440\u043E\u043A/runtime.jar")).isEmpty() ||
           JavaGamePath::argument(namedGame,otherDrive+"/ASCII/runtime.jar")!=otherDrive+"/ASCII/runtime.jar" ||
           !JavaGamePath::argument(namedGame,QDir(namedPack).filePath(QStringLiteral("\u0418\u0433\u0440\u043E\u043A/runtime.jar"))).isEmpty()) return 36;
        if(!QDir().rename(namedForge,game)) return 37;
    }
#endif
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
    const auto damaged=VanillaLaunch::prepare(game,version,raw,{home},2048,t);
    if(damaged.error.isEmpty() || !damaged.damagedManagedFiles ||
       VanillaLaunch::prepare(game,version,raw,{},2048,t).damagedManagedFiles) return 9;
    {
        const auto pack=tmp.filePath("split repair");
        const auto runtime=PackShareRuntime::path(pack,version,"Vanilla",{});
        const auto target=runtime+"/versions/"+version+"/"+version+".jar";
        const auto modrinth=PackShareRuntime::path(pack,version,"Fabric","0.16.10","Modrinth");
        const auto previousKey=QCryptographicHash::hash((version+"|0.16.10").toUtf8(),QCryptographicHash::Sha256).toHex().left(24);
        if(modrinth!=pack+"/fabric-runtime-"+QString::fromLatin1(previousKey) ||
           modrinth==PackShareRuntime::path(pack,version,"Fabric","0.16.10","Wither")) return 81;
        const auto world=pack+"/game/saves/test/level.dat";
        const auto verified=tmp.filePath("verified-copy.jar");
        QFile originalFile(game+"/versions/"+version+"/"+version+".jar");
        if(runtime.isEmpty() || !originalFile.open(QIODevice::ReadOnly)) return 75;
        const auto clean=originalFile.readAll();
        if(!put(world,"world sentinel") || !put(runtime+"/versions/"+version+"/"+version+".json",raw) ||
           !put(target,"broken") || !put(verified,clean)) return 76;
        ContentTransfer repair;
        if(!PackGameRepair::copyMissing(pack,version,"Vanilla",{},"client",QUrl::fromLocalFile(verified),
                                       repair,nullptr,true,runtime).isEmpty()) return 77;
        const auto read=[](const QString &p){QFile f(p);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};};
        auto points=PackGameRepair::listRescues(runtime);
        if(read(target)!=clean || read(world)!="world sentinel" || points.size()!=1 ||
           QFileInfo::exists(pack+"/game/versions/"+version+"/"+version+".jar")) return 78;
        ContentTransfer undo;
        if(!PackGameRepair::undoReplacement(pack,version,"Vanilla",{},points.first().toMap().value("id").toString(),
                                             undo,runtime).isEmpty() || read(target)!="broken" ||
           read(world)!="world sentinel") return 79;
        ContentTransfer wrong;
        if(PackGameRepair::copyMissing(pack,version,"Vanilla",{},"client",QUrl::fromLocalFile(verified),
                                      wrong,nullptr,true,game).isEmpty() || read(target)!="broken") return 80;
    }
    return 0;
}
