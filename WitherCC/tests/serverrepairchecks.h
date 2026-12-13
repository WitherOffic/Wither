#pragma once
#include "jarfixture.h"
#include <QTimer>
#include <QJsonArray>

namespace RepairChecks {
const QString first="org/example/extra/1.0/extra-1.0.jar";
const QString second="org/example/launch/2.0/launch-2.0.jar";
const QString forge="libraries/net/minecraftforge/forge/1.20.1-47.2.0/win_args.txt";
const QString neo="libraries/net/neoforged/neoforge/21.1.172/unix_args.txt";
const auto a=JarFixture::jar("Manifest-Version: 1.0\r\n\r\n","META-INF/MANIFEST.MF");
const auto b=JarFixture::jar("test class","org/example/Launcher.class");
static int child(const QStringList &args) {
    const auto file=read(args.value(1).mid(1));
    if(!file.contains(first.toLatin1()) || !file.contains(second.toLatin1()) ||
       read("libraries/"+first)!=a || read("libraries/"+second)!=b ||
       read("libraries/b.jar")!="kept" || args.last()!="nogui") return 51;
    std::fputs("[Server thread/INFO]: Done (0.1s)! For help\n",stdout);
    std::fflush(stdout);
    char line[64];
    if(!std::fgets(line,sizeof line,stdin) || QByteArray(line).trimmed()!="stop") return 52;
    std::fputs("stopped",stdout);
    return 0;
}

#define REPAIR_CHECK(expr) do { if(!(expr)) {std::fprintf(stderr,"failed at %d: %s\n",__LINE__,#expr);return 1;} } while(false)

static int run(bool real) {
    QTemporaryDir tmp;
    REPAIR_CHECK(tmp.isValid());
    QJsonObject version;
    QStringList homes;
    auto launcher=b;
    if(real) {
        const auto provider=tmp.filePath("provider");
        REPAIR_CHECK(QDir(provider).mkpath("libraries/path one"));
        const int result=LoaderChecks::javaFixture(provider,homes,version);
        if(result) return result;
        launcher=read(provider+"/libraries/path one/a.jar");
        REPAIR_CHECK(launcher.size()>100);
    } else {
        for(const auto &major:{"17","21"}) {
            const auto home=tmp.filePath(QString("java ")+major);
            REPAIR_CHECK(QDir().mkpath(home+"/bin") && put(home+"/release",QByteArray("JAVA_VERSION=\"")+major+".0.1\"\n"));
#ifdef Q_OS_WIN
            REPAIR_CHECK(QFile::copy(QCoreApplication::applicationFilePath(),home+"/bin/java.exe"));
#else
            REPAIR_CHECK(QFile::copy(QCoreApplication::applicationFilePath(),home+"/bin/java"));
#endif
            homes.append(home);
        }
    }

    enum Mode {Good,WrongBuild,Unknown,Duplicate,Untrusted,Weak,Corrupt,WrongSha256,BadJar,Short,
               TooLong,Network,Cancel,Changed,Race,NoPin,NoSource,ChangedConfig,Throw,Rollback};
    const QList<Mode> cases=real?QList<Mode>{Good}:QList<Mode>{WrongBuild,Unknown,Duplicate,Untrusted,Weak,
        Corrupt,WrongSha256,BadJar,Short,TooLong,Network,Cancel,Changed,Race,NoPin,NoSource,ChangedConfig,Throw,Rollback,Good};
    for(const auto mode:cases) {
        for(int variant=0;variant<(mode==Good && !real?2:1);++variant) {
            const bool isNeo=variant==1;
            const auto root=tmp.filePath(QString("work %1 %2").arg(mode).arg(variant));
            const auto entry=isNeo?neo:forge;
            const auto family=QString(isNeo?"NeoForge":"Forge");
            const auto build=QString(isNeo?"21.1.172":"47.2.0");
            const auto game=QString(isNeo?"1.21.1":"1.20.1");
            const auto repo=QString(isNeo?"https://maven.neoforged.net/releases/":"https://maven.minecraftforge.net/");
            // Both are valid Maven coordinates in isolation. After the first
            // rename the second would need a directory in place of that JAR.
            const auto pathA=mode==Rollback?QString("org/example/extra/1/extra-1.jar"):first;
            const auto pathB=mode==Rollback?pathA+"/2/extra-1.jar-2.jar":second;
            const auto one=root+"/libraries/"+pathA,two=root+"/libraries/"+pathB;
            const auto input=root+"/"+entry;
            const auto properties=root+"/server.properties";
            const QByteArray local="server-ip=127.0.0.1\n";
            auto command=QString("-p libraries/%1\n-cp libraries/%2\n-DlegacyClassPath=libraries/b.jar\n"
                "cpw.mods.bootstraplauncher.BootstrapLauncher\n--launchTarget %3\n")
                .arg(pathA,pathB,isNeo?"neoforgeserver":"forgeserver").toUtf8();
            if(mode!=NoPin) command+=QString("--fml.mcVersion %1\n--fml.%2Version %3\n")
                .arg(game,isNeo?"neoForge":"forge",build).toUtf8();
            REPAIR_CHECK(QDir().mkpath(QFileInfo(input).absolutePath()) && put(input,command) &&
                put(properties,local) && put(root+"/libraries/b.jar","kept"));
            ServerRuntime runtime,other;
            int calls=0,downloads=0,started=0,exitCode=0;
            bool requested=false,wasReady=false,gotProgress=false,stopped=false;
            const auto digest=[](const QByteArray &v,QCryptographicHash::Algorithm alg) {
                return QString::fromLatin1(QCryptographicHash::hash(v,alg).toHex());
            };
            auto artifact=[&](QString name,QString path,const QByteArray &payload,bool strong) {
                QJsonObject info{{"path",path},{"size",payload.size()},{"url",repo+path}};
                info["sha1"]=digest(payload,QCryptographicHash::Sha1);
                if(strong) {
                    if(mode!=Weak) info["sha512"]=digest(payload,QCryptographicHash::Sha512);
                    if(mode==Untrusted) info["url"]="https://maven.minecraftforge.net.invalid/"+path;
                } else info["sha256"]=digest(payload,QCryptographicHash::Sha256);
                return QJsonObject{{"name",name},{"downloads",QJsonObject{{"artifact",info}}}};
            };
            const auto data=mode==BadJar?QByteArray(launcher.size(),'x'):launcher;
            ServerLibraryRepair::Source source;
            source.catalogue=[&](QString loader,QString mc,QString revision,ContentTransfer &) {
                ++calls;
                if(loader!=family || mc!=game || revision!=build) return QJsonObject{};
                QJsonArray rows;
                rows.append(artifact(mode==Rollback?"org.example:extra:1":"org.example:extra:1.0",pathA,a,false));
                if(mode!=Unknown) rows.append(artifact(mode==Rollback?"org.example.extra.1:extra-1.jar:2":"org.example:launch:2.0",pathB,data,true));
                if(mode==Duplicate) rows.append(rows.first());
                // An unrelated catalogue item must never be published.
                rows.append(artifact("org.example:unused:3","org/example/unused/3/unused-3.jar",a,true));
                return QJsonObject{{"Loader",loader},{"Minecraft",mc},{"LoaderVersion",mode==WrongBuild?"999.0":build},
                                   {"libraries",rows}};
            };
            source.download=[&](QUrl url,qint64 size,QIODevice &sink,ContentTransfer &task) {
                ++downloads;
                if(url.toString()==repo+pathA) {
                    const auto bytes=mode==WrongSha256?QByteArray(a.size(),'x'):a;
                    return size==bytes.size() && sink.write(bytes)==size;
                }
                if(url.toString()!=repo+pathB || size!=data.size() || QFile::exists(one)) return false;
                if(mode==Throw) throw std::runtime_error("unavailable");
                if(mode==Network) return false;
                if(mode==Changed && (!QFile::remove(input) || !put(input,command+"# changed\n"))) return false;
                if(mode==ChangedConfig && (!QFile::remove(properties) || !put(properties,"server-ip=0.0.0.0\n"))) return false;
                if(mode==Race && (!QDir().mkpath(QFileInfo(two).absolutePath()) || !put(two,"foreign"))) return false;
                if(mode==Cancel) {
                    for(int i=0;i<500 && !task.cancelled();++i) QThread::msleep(5);
                    return false;
                }
                if(mode==Short) return sink.write(data.chopped(1))==size-1;
                if(mode==TooLong) {sink.write(data+"x");return true;}
                return sink.write(mode==Corrupt?QByteArray(size,'!'):data)==size;
            };
            if(mode!=NoSource) REPAIR_CHECK(runtime.setLibraryRepairSource(source));
            QEventLoop loop;
            QTimer cancel;
            QObject::connect(&cancel,&QTimer::timeout,&loop,[&]{
                const auto p=runtime.repairStatus();
                if(p["copied"].toLongLong()==a.size() && p["downloading"].toBool() &&
                   p["total"].toLongLong()==a.size()+data.size()) {
                    gotProgress=true;
                    runtime.stop();
                }
            });
            QObject::connect(&runtime,&ServerRuntime::started,&loop,[&]{++started;});
            QObject::connect(&runtime,&ServerRuntime::readyChanged,&loop,[&]{
                if(runtime.ready()) stopped=runtime.stop(2000);
            });
            QObject::connect(&runtime,&ServerRuntime::finished,&loop,[&](int code,bool stop,bool ready,QString){
                exitCode=code; requested=stop; wasReady=ready; loop.quit();
            });
            const QJsonObject server{{"Entry",entry},{"EulaApproved",true}};
            auto start=[&]{return runtime.start(root,server,version,homes);};
            const bool accepted=start();
            if(mode==NoPin || mode==NoSource) {
                REPAIR_CHECK(!accepted && calls==0 && !runtime.lastError().isEmpty() && !QFile::exists(one));
                continue;
            }
            REPAIR_CHECK(accepted && runtime.running() && runtime.repairing() && !start() &&
                         !other.start(root,server,version,homes) && !runtime.setLibraryRepairSource({}));
            if(mode==Cancel) cancel.start(2);
            loop.exec();
            cancel.stop();
            const auto log=read(runtime.journalPath());
            if(!runtime.lastError().isEmpty()) std::fprintf(stderr,"%s\n",runtime.lastError().toUtf8().constData());
            REPAIR_CHECK(!runtime.running() && !runtime.repairing() && calls==1 &&
                !QFile::exists(root+"/.wither-server.lock") && read(root+"/libraries/b.jar")=="kept" &&
                !QFile::exists(root+"/libraries/org/example/unused") &&
                QDir(root).entryList({".wither-libraries-*",".wither-args-*"},QDir::Dirs|QDir::Hidden).isEmpty());
            if(mode==Good) {
                REPAIR_CHECK(started==1 && stopped && wasReady && requested && exitCode==0 && downloads==2 &&
                    read(one)==a && read(two)==data && read(input)==command && read(properties)==local &&
                    log.contains("stopped") && log.contains("восстановлены"));
                REPAIR_CHECK(start() && !runtime.repairing());
                loop.exec();
                REPAIR_CHECK(started==2 && calls==1 && downloads==2 && !exitCode && wasReady);
            } else {
                REPAIR_CHECK(started==0 && !wasReady && exitCode==-1 && !runtime.lastError().isEmpty() &&
                    log.contains(runtime.lastError().toUtf8()) && !QFile::exists(one) &&
                    (mode==Race?read(two)=="foreign":!QFile::exists(two)));
                if(mode<=Weak) REPAIR_CHECK(downloads==0);
                if(mode==Corrupt) REPAIR_CHECK(log.contains("SHA-512"));
                if(mode==WrongSha256) REPAIR_CHECK(log.contains("SHA-256"));
                if(mode==BadJar) REPAIR_CHECK(log.contains("JAR"));
                if(mode==Cancel) REPAIR_CHECK(gotProgress && requested);
                if(mode==Rollback) REPAIR_CHECK(downloads==2 && log.contains("без замены") &&
                    log.contains(pathB.toUtf8()) && !QFile::exists(root+"/libraries/org"));
            }
        }
    }
    return 0;
}
#undef REPAIR_CHECK
}
