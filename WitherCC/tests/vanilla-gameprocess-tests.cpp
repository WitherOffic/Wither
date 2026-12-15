#include "../src/packfiles.h"
#include "../src/vanillagameprocess.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QTemporaryDir>
#include <QTimer>
#include <QThread>
#include <QDir>
#include <QFileInfo>
#include <QElapsedTimer>
#include <cstdio>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    const auto russian=QStringLiteral("\u0401\u0436\u0438\u043A_101");
    const bool bridgeMode=args.contains("dev.wither.offline.WitherOfflineNameBridge");
    if(bridgeMode || args.contains("fixture.Offline") || ((args.contains("net.minecraft.client.main.Main") || args.contains("net.fabricmc.loader.impl.launch.knot.KnotClient")) &&
            (args.contains("Local_Wither") || args.contains(russian)))) {
        const auto value=[&](const QString &key){return args.value(args.indexOf(key)+1);};
        if(bridgeMode) {
            const auto directory=value("-cp").section(QDir::listSeparator(),0,0);
            QFile bytecode(QDir(directory).filePath("dev/wither/offline/WitherOfflineNameBridge.class"));
            const auto entry=args.value(args.indexOf("dev.wither.offline.WitherOfflineNameBridge")+2);
            if((entry!="net.minecraft.client.main.Main" && entry!="net.fabricmc.loader.impl.launch.knot.KnotClient") ||
               args.value(args.indexOf("dev.wither.offline.WitherOfflineNameBridge")+1)!="040104360438043a005f003100300031" ||
               args.value(args.indexOf("dev.wither.offline.WitherOfflineNameBridge")-1)!="-Dfile.encoding=UTF-8" ||
               value("--username")!="WitherOfflinePlaceholder" || !bytecode.open(QIODevice::ReadOnly) ||
               QCryptographicHash::hash(bytecode.readAll(),QCryptographicHash::Sha256).toHex()!="9bcca8e1c1d8d572c4660c7c65cae6b3c1c65dd1bd523996e9d23a5c054c9b59") return 25;
        }
        const bool cyrillic=bridgeMode || value("--username")==russian;
        if((!cyrillic && value("--username")!="Local_Wither") || value("--accessToken")!="0" ||
           value("--uuid")!=(cyrillic?"cf82fc4a2aa23e2997c069ed2d8e362b":"7d8e1e76ad7c3fa79ada2680680195d2") ||
           value("--userType")!="legacy" || args.count("--disableMultiplayer")!=1 ||
           args.count("--disableChat")!=1 || args.contains("--server") || args.contains("test-secret")) return 24;
        std::puts(cyrillic?"offline Cyrillic verified":"offline verified"); return 0;
    }
    if(args.contains("fixture.Hold")) {QThread::msleep(750);return 0;}
    if(args.contains("fixture.Main")) {
        if(args.value(2)!="--accessToken" || args.value(3)!="test-secret" ||
           !QDir::currentPath().endsWith("/game") || qEnvironmentVariableIsSet("JAVA_TOOL_OPTIONS")) return 21;
        std::fputs("secret in chunks: test-",stdout);std::fflush(stdout);
        QThread::msleep(25);
        std::fputs("secret\n",stdout);std::fflush(stdout);
        std::fputs("stderr: test-secret",stderr);std::fflush(stderr);
        return 0;
    }
    QTemporaryDir root;
    if(!root.isValid()) return 1;
    const auto id=QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto instance=PackFiles::newInstancePath(root.path(),id,QString::fromUtf8("Террафирма Prime"));
    if(instance.isEmpty() || !QDir().mkpath(QDir(instance).filePath("game")) ||
       !PackFiles::bindInstanceOwner(instance,id) || PackFiles::instancePath(root.path(),id)!=instance) return 1;
    {
        ClientJournal journal;
        if(!journal.open(QDir(root.path()),"test-secret")) return 7;
        journal.append(0,QByteArray(65533,'x'));
        journal.append(0,"test-secret overflow\nstdout test-");
        journal.append(1,"stderr test-secret");
        journal.append(0,"secret\n");
        journal.append(1,{},true);
        journal.append(0,"refresh_");
        journal.append(0,"token=sample-one\nAuthorization: Bearer sample-two\n");
        journal.append(1,"--accessToken sample-three\nordinary output\n");
        for(int i=0;i<180;++i) journal.append(0,QByteArray(65000,'y')+"\n");
        journal.close();
        QFile check(journal.path());
        if(!check.open(QIODevice::ReadOnly) || check.size()>10*1024*1024) return 8;
        const auto text=check.readAll();
        if(text.contains("test-secret") || text.contains("overflow") || text.contains("sample-") ||
           !text.contains("ordinary output\n") || text.count("[REDACTED]")!=5 ||
           !text.startsWith("stdout [REDACTED]\nstderr [REDACTED]\n") ||
           text.size()<9*1024*1024 || !text.endsWith('\n')) return 9;
    }
    VanillaLaunch::Plan plan;
    plan.javaExecutable=app.applicationFilePath();
    plan.workingDirectory=QDir(PackFiles::instancePath(root.path(),id)).filePath("game");
    plan.mainClass="fixture.Main";
    plan.game={"--accessToken","${auth_access_token}"};
    plan.environment=QProcessEnvironment::systemEnvironment();
    plan.environment.remove("JAVA_TOOL_OPTIONS");
    MinecraftAuth::Identity signedIn{"TestAccount","1234567890ab4def8123456789ab0123","","test-secret",
        QDateTime::currentDateTimeUtc().addSecs(60)};
    auto expired=signedIn;
    expired.expires=QDateTime::currentDateTimeUtc().addSecs(-1);
    VanillaGameProcess process;
    if(process.start(plan,expired)) return 2;
    if(args.contains("--close-running")) {
        bool callback=false;
        auto closing=std::make_unique<VanillaGameProcess>();
        QObject::connect(closing.get(),&VanillaGameProcess::finished,&app,[&]{callback=true;});
        auto held=plan;
        held.mainClass="fixture.Hold";
        if(!closing->start(held,signedIn)) return 50;
        QElapsedTimer startup;startup.start();
        while(!closing->alive() && startup.elapsed()<2000) {app.processEvents();QThread::msleep(5);}
        if(!closing->alive() || callback) return 51;
        closing.reset();
        return callback?52:0;
    }
    if(args.contains("--offline")) {
        auto offline=plan;
        offline.localOnly=true;
        offline.mainClass="fixture.Offline";
        offline.game={"--username","${auth_player_name}","--uuid","${auth_uuid}","--accessToken","${auth_access_token}","--userType","legacy"};
        auto unsafe=offline;unsafe.game<<"--quickPlayMultiplayer"<<"localhost";
        if(process.startOffline(plan,"Local_Wither") || process.startOffline(offline,"invalid name") ||
           process.startOffline(unsafe,"Local_Wither") || process.start(offline,signedIn)) return 31;
        QObject::connect(&process,&VanillaGameProcess::finished,&app,[&](int code,const QString &error){
            QFile journal(process.journal());
            app.exit(code==0 && error.isEmpty() && journal.open(QIODevice::ReadOnly) &&
                     journal.readAll().contains(args.contains("--russian")?"offline Cyrillic verified":"offline verified")?0:32);
        });
        const auto nick=args.contains("--russian")?russian:QStringLiteral("Local_Wither");
#ifdef Q_OS_WIN
        if(args.contains("--russian")) {
            if(process.startOffline(offline,nick)) return 35; // Unverified loader must not receive a mangled name.
            offline.mainClass=args.contains("--fabric") ? "net.fabricmc.loader.impl.launch.knot.KnotClient"
                                                       : "net.minecraft.client.main.Main";
            offline.jvm<<"-cp"<<"fixture-classpath";
        }
#endif
        if(!process.startOffline(offline,nick) || process.startOffline(offline,nick)) return 33;
        QTimer::singleShot(4000,&app,[&]{app.exit(34);});
        return app.exec();
    }
    bool expectFailedStart=false;
    QString completedJournal;
    QObject::connect(&process,&VanillaGameProcess::finished,&app,[&](int code,const QString &error){
        QFile journal(process.journal());
        if(expectFailedStart) {
            if(code!=-1 || error.isEmpty() || process.error()!=error || process.running() ||
               journal.fileName()==completedJournal || !QFileInfo::exists(completedJournal) ||
               !journal.open(QIODevice::ReadOnly) || !journal.readAll().contains("Minecraft exit: -1")) {
                app.exit(14);return;
            }
            app.exit(0);return;
        }
        completedJournal=journal.fileName();
        if(code!=0 || !error.isEmpty() || !completedJournal.startsWith(instance+"/wither-journals/") || !journal.open(QIODevice::ReadOnly)) {app.exit(3);return;}
        const auto text=journal.readAll();
        if(text.contains("test-secret") || text.count("[REDACTED]")!=2 ||
           !text.contains("Minecraft exit: 0")) {app.exit(4);return;}
        QTimer::singleShot(0,&app,[&]{
            if(process.running() || process.start(plan,expired) || process.error().isEmpty()) {app.exit(10);return;}
            if(!process.journal().isEmpty()) {
                std::fputs("Refused launch still points to the preceding successful session.\n",stderr);
                app.exit(11);return;
            }
            const auto blocked=root.filePath("blocked-instance/game");
            QFile obstruction(root.filePath("blocked-instance/wither-journals"));
            if(!QDir().mkpath(blocked) || !obstruction.open(QIODevice::WriteOnly|QIODevice::NewOnly)) {app.exit(12);return;}
            obstruction.close();
            auto bad=plan;
            bad.workingDirectory=blocked;
            if(process.start(bad,signedIn) || process.error().isEmpty() || !process.journal().isEmpty() ||
               process.running()) {app.exit(13);return;}
            auto missing=plan;
            missing.javaExecutable=root.filePath("does-not-exist-java.exe");
            expectFailedStart=true;
            if(!process.start(missing,signedIn)) app.exit(15);
        });
    });
    if(!process.start(plan,signedIn) || process.start(plan,signedIn)) return 5;
    QTimer::singleShot(4000,&app,[&]{app.exit(6);});
    return app.exec();
}
