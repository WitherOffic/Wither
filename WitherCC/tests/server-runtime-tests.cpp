#include "../src/serverruntime.h"
#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QDebug>
#include <QThread>
#include <cstdio>

static bool put(QString path,QByteArray bytes) {
    QFile f(path);
    return f.open(QIODevice::NewOnly|QIODevice::WriteOnly) && f.write(bytes)==bytes.size();
}
static QByteArray read(QString path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
}
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <QScopeGuard>
static int lifetimeOwner(const QString &root,const QString &home,int major) {
    ServerRuntime runtime;
    const auto config=QJsonObject{{"Entry","lifetime.jar"},{"MinRam",32},{"MaxRam",128},{"Threads",2},{"EulaApproved",true}};
    const auto manifest=QJsonObject{{"javaVersion",QJsonObject{{"majorVersion",major}}}};
    if(!runtime.start(root,config,manifest,{home})) return 81;
    QTimer::singleShot(19000,QCoreApplication::instance(),&QCoreApplication::quit);
    return QCoreApplication::exec();
}
static bool tool(const QString &exe,const QString &dir,QStringList args);
static int lifetime(QCoreApplication &app,bool real) {
    QTemporaryDir tmp;
    if(!tmp.isValid()) return 82;
    const auto root=tmp.filePath("server");
    auto home=tmp.filePath("jre");
    int major=21;
    if(!QDir().mkpath(root) ||
       !put(root+"/server.properties","server-ip=127.0.0.1\nenable-query=false\n")) return 83;
    if(real) {
        const auto javac=QStandardPaths::findExecutable("javac");
        if(javac.isEmpty()) return 77;
        home=QDir::cleanPath(QFileInfo(javac).absolutePath()+"/..");
        major=0;
        for(const auto &row:read(home+"/release").split('\n'))
            if(row.startsWith("JAVA_VERSION=\"")) major=row.mid(14).split('.').value(0).toInt();
        const auto jar=QStandardPaths::findExecutable("jar",{home+"/bin"});
        if(major<17 || jar.isEmpty()) return 77;
        if(!put(root+"/LifetimeStub.java",R"(import java.nio.file.*;
public class LifetimeStub {
    public static void main(String[] args) throws Exception {
        if(args.length==1 && "child".equals(args[0])) { Thread.sleep(15000); return; }
        var java=Path.of(System.getProperty("java.home"),"bin","java.exe").toString();
        var child=new ProcessBuilder(java,"-cp","lifetime.jar","LifetimeStub","child").start();
        Files.writeString(Path.of("processes"),ProcessHandle.current().pid()+" "+child.pid()+"\n");
        System.out.println("[Server thread/INFO]: Done (0.1s)! For help");
        Thread.sleep(12000);
    }
})") || !tool(javac,root,{"-proc:none","LifetimeStub.java"}) ||
           !tool(jar,root,{"cfe","lifetime.jar","LifetimeStub","LifetimeStub.class"})) return 83;
    } else if(!QDir().mkpath(home+"/bin") || !put(root+"/lifetime.jar","stub") ||
       !put(home+"/release","JAVA_VERSION=\"21.0.1\"\n") ||
       !QFile::copy(app.applicationFilePath(),home+"/bin/java.exe")) return 83;
    QProcess unrelated;
    unrelated.start(app.applicationFilePath(),{"--lifetime-wait"});
    if(!unrelated.waitForStarted(4000)) return 84;
    const auto stopUnrelated=qScopeGuard([&]{unrelated.kill(); unrelated.waitForFinished(4000);});
    QProcess owner;
    owner.start(app.applicationFilePath(),{"--lifetime-owner",root,home,QString::number(major)});
    if(!owner.waitForStarted(4000)) return 85;
    const auto stopOwner=qScopeGuard([&]{
        if(owner.state()!=QProcess::NotRunning) {owner.kill(); owner.waitForFinished(4000);}
    });
    QElapsedTimer clock;
    clock.start();
    QList<QByteArray> ids;
    while(clock.elapsed()<5000 && owner.state()==QProcess::Running) {
        ids=read(root+"/processes").trimmed().split(' ');
        if(ids.size()==2 && ids[0].toULong()>0 && ids[1].toULong()>0) break;
        QThread::msleep(25);
    }
    if(ids.size()!=2) return 86;
    const auto server=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,ids[0].toULong());
    const auto descendant=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,ids[1].toULong());
    const auto closeHandles=qScopeGuard([&]{if(server) CloseHandle(server); if(descendant) CloseHandle(descendant);});
    if(!server || !descendant || WaitForSingleObject(server,0)!=WAIT_TIMEOUT ||
       WaitForSingleObject(descendant,0)!=WAIT_TIMEOUT) return 87;
    owner.kill(); // Terminate only the Wither surrogate, never its Java fixture.
    if(!owner.waitForFinished(4000) || WaitForSingleObject(server,4000)!=WAIT_OBJECT_0 ||
       WaitForSingleObject(descendant,4000)!=WAIT_OBJECT_0) return 88;
    if(unrelated.waitForFinished(150) || unrelated.state()!=QProcess::Running) return 89;
    qInfo()<<"PASS launcher-only forced termination ends the server and its descendant, not unrelated processes";
    return 0;
}
#endif
static int child(const QStringList &args) {
#ifdef Q_OS_WIN
    if(args.contains("lifetime.jar")) {
        qint64 pid=0;
        if(!QProcess::startDetached(QCoreApplication::applicationFilePath(),{"--lifetime-wait"},{},&pid) ||
           !put("processes",QByteArray::number(QCoreApplication::applicationPid())+' '+QByteArray::number(pid)+'\n')) return 90;
        QThread::sleep(12);
        return 0;
    }
#endif
    if(args.contains("status.jar")) {
        std::printf("pid=%lld\n",static_cast<long long>(QCoreApplication::applicationPid()));
        std::fflush(stdout);
        char line[64];
        return std::fgets(line,sizeof line,stdin) && QByteArray(line).trimmed()=="stop"?0:61;
    }
    if(args.mid(1,3)!=QStringList{"-Xms32M","-Xmx128M","-XX:ActiveProcessorCount=2"} ||
        args.last()!="nogui" || !QFile::exists("server.properties")) return 21;
    if(args.contains("error.jar")) {
        const auto longLine=QByteArray(65536,'x')+"Done (0.12s)! incomplete sample\n";
        std::fwrite(longLine.constData(),1,size_t(longLine.size()),stdout);
        std::fputs("password=sample-one\nfatal tail",stderr);
        std::fputs("Authorization: Bearer sample-two\n",stdout);
        return 17;
    }
    if(args.contains("metrics.jar")) {
        QElapsedTimer clock;
        clock.start();
        volatile quint64 work=1;
        while(clock.elapsed()<1400) work=(work*1664525u+1013904223u)&0xffffffffu;
        if(!work) std::fputs("busy\n",stdout);
    }
    std::fputs("[Server thread/INFO]: Do",stdout);
    std::fflush(stdout);
    QThread::msleep(15);
    std::fputs("ne (0.12s)! For help\r\n",stdout);
    std::fflush(stdout);
    if(args.contains("hang.jar")) {QThread::sleep(5); return 22;}
    std::fputs("warning\n",stderr);
    char line[64];
    if(!std::fgets(line,sizeof line,stdin) || QByteArray(line).trimmed()!="stop") return 23;
    std::fputs("saved",stdout);
    return 0;
}
static bool tool(const QString &exe,const QString &dir,QStringList args) {
    QProcess p;
    auto env=QProcessEnvironment::systemEnvironment();
    for(auto key:{"JAVA_TOOL_OPTIONS","JDK_JAVA_OPTIONS","_JAVA_OPTIONS","CLASSPATH"}) env.remove(key);
    p.setProcessEnvironment(env);
    p.setWorkingDirectory(dir);
    p.start(exe,args);
    if(p.waitForFinished(15000) && p.exitCode()==0 && p.exitStatus()==QProcess::NormalExit) return true;
    qWarning()<<p.readAllStandardError();
    return false;
}
#include "serverloaderchecks.h"
#include "serverrepairchecks.h"

static int metrics(QCoreApplication &app) {
#ifndef Q_OS_WIN
    Q_UNUSED(app);
    return 77;
#else
    QTemporaryDir tmp;
    if(!tmp.isValid()) return 31;
    const auto root=tmp.filePath("server");
    auto home=tmp.filePath("jre");
    int major=21;
    const bool real=app.arguments().contains("--jdk");
    if(!QDir().mkpath(root) || !put(root+"/server.properties","server-ip=127.0.0.1\nenable-query=false\n")) return 32;
    if(real) {
        const auto javac=QStandardPaths::findExecutable("javac");
        if(javac.isEmpty()) return 77;
        home=QDir::cleanPath(QFileInfo(javac).absolutePath()+"/..");
        major=0;
        for(const auto &row:read(home+"/release").split('\n'))
            if(row.startsWith("JAVA_VERSION=\"")) major=row.mid(14).split('.').value(0).toInt();
        const auto jar=QStandardPaths::findExecutable("jar",{home+"/bin"});
        if(major<17 || jar.isEmpty()) return 77;
        if(!put(root+"/MetricsStub.java",R"(import java.io.*;
public class MetricsStub {
    static volatile long work;
    public static void main(String[] args) throws Exception {
        long end = System.nanoTime() + 1800000000L;
        while (System.nanoTime() < end) work = work * 1664525L + 1013904223L;
        System.out.println("[Server thread/INFO]: Done (0.1s)! For help");
        if (!"stop".equals(new BufferedReader(new InputStreamReader(System.in)).readLine())) System.exit(3);
    }
})") || !tool(javac,root,{"-proc:none","MetricsStub.java"}) || !tool(jar,root,{"cfe","metrics.jar","MetricsStub","MetricsStub.class"}))
            return 36;
    } else if(!QDir().mkpath(home+"/bin") || !put(home+"/release","JAVA_VERSION=\"21.0.1\"\n") ||
              !QFile::copy(app.applicationFilePath(),home+"/bin/java.exe") || !put(root+"/metrics.jar","stub")) return 32;
    ServerRuntime runtime;
    auto *console=runtime.console();
    int measurements=0; bool stopped=false,clean=false,initial=false;
    QObject::connect(console,&ServerConsole::metricsChanged,&app,[&]{
        const auto m=console->processMetrics();
        if(m.isEmpty()) return;
        const double cpu=m["cpu"].toDouble(),ram=m["ramMiB"].toDouble();
        if(m["seconds"].toLongLong()==0 && cpu<0) initial=true;
        if(cpu>0 && cpu<=100 && ram>0 && m["cpuHistory"].toList().size()>0 && m["ramHistory"].toList().size()>1) {
            ++measurements;
            std::fprintf(stderr,"Observed %s child CPU %.2f%%, working set %.2f MiB\n",real?"Java":"fixture",cpu,ram);
            if(measurements==1) stopped=runtime.stop(4000);
        }
    });
    QObject::connect(&runtime,&ServerRuntime::finished,&app,[&](int code,bool requested,bool,const QString &error){
        clean=code==0 && requested && error.isEmpty() && console->processMetrics().isEmpty();
        app.exit(clean && initial && stopped && measurements>0?0:33);
    });
    const auto config=QJsonObject{{"Entry","metrics.jar"},{"MinRam",32},{"MaxRam",128},{"Threads",2},{"EulaApproved",true}};
    const auto manifest=QJsonObject{{"javaVersion",QJsonObject{{"majorVersion",major}}}};
    if(!runtime.start(root,config,manifest,{home})) return 34;
    QTimer::singleShot(7000,&app,[&]{app.exit(35);});
    return app.exec();
#endif
}

#include "localstatuschecks.h"

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
#ifdef Q_OS_WIN
    const auto a=app.arguments();
    if(a.size()==2 && a[1]=="--lifetime-wait") {QThread::sleep(15); return 0;}
    if(a.size()==5 && a[1]=="--lifetime-owner") return lifetimeOwner(a[2],a[3],a[4].toInt());
    if(a.size()==2 && (a[1]=="--lifetime" || a[1]=="--lifetime-java")) return lifetime(app,a[1]=="--lifetime-java");
#endif
    if(app.arguments().contains("--local-status")) return StatusChecks::run();
    if(app.arguments().contains("-jar")) return child(app.arguments());
    if(app.arguments().contains("--metrics")) return metrics(app);
    if(app.arguments().contains("-Dfabric.gameJarPath=server.jar")) {
        const auto cp=QString("libraries/loader.jar")+QDir::listSeparator()+"libraries/mappings.jar";
        if(app.arguments().mid(4)!=QStringList{"-XX:+UnlockDiagnosticVMOptions","-Dfabric.gameJarPath=server.jar",
           "-cp",cp,"net.fabricmc.loader.impl.launch.knot.KnotServer","nogui"}) return 24;
        return child(app.arguments());
    }
    if(app.arguments().value(1).endsWith("/win_args.txt")) return RepairChecks::child(app.arguments());
    if(app.arguments().contains("--repair")) return RepairChecks::run(false);
    if(app.arguments().contains("--repair-jdk")) return RepairChecks::run(true);
    if(app.arguments().value(1).startsWith('@')) return LoaderChecks::child(app.arguments());
    if(app.arguments().contains("--loaders")) return LoaderChecks::run(false);
    if(app.arguments().contains("--loader-jdk")) return LoaderChecks::run(true);
    const bool real=app.arguments().contains("--jdk");
    QTemporaryDir tmp;
    if(!tmp.isValid()) return 1;
    const auto root=tmp.filePath("local test");
    if(!QDir().mkpath(root)) return 2;
    const QByteArray props="server-ip=127.0.0.1\nenable-query=false\n";
    if(!put(root+"/server.properties",props)) return 3;
    QString home=tmp.filePath("java test");
    int major=21;
    const QString entry="local stub.jar";
    if(real) {
        const auto javac=QStandardPaths::findExecutable("javac");
        if(javac.isEmpty()) return 77;
        home=QDir::cleanPath(QFileInfo(javac).absolutePath()+"/..");
        const auto release=read(home+"/release");
        major=0;
        for(const auto &row:release.split('\n')) if(row.startsWith("JAVA_VERSION=\""))
            major=row.mid(14).split('.').value(0).toInt();
        const auto jar=QStandardPaths::findExecutable("jar",{home+"/bin"});
        if(major<11 || jar.isEmpty()) return 77;
        if(!put(root+"/Stub.java",R"(import java.io.*;
public class Stub {
    public static void main(String[] args) throws Exception {
        if(args.length!=1 || !args[0].equals("nogui") || !new File("server.properties").exists()) System.exit(2);
        System.err.println("warning");
        System.out.println("[Server thread/INFO]: Done (0.1s)! For help");
        if(!"stop".equals(new BufferedReader(new InputStreamReader(System.in)).readLine())) System.exit(3);
        System.out.print("saved");
    }
})") || !tool(javac,root,{"-proc:none","Stub.java"}) ||
             !tool(jar,root,{"cfe",entry,"Stub","Stub.class"})) return 4;
        qInfo()<<"JDK"<<major;
    } else {
#ifdef Q_OS_WIN
        const auto bin=home+"/bin/java.exe";
#else
        const auto bin=home+"/bin/java";
#endif
        if(!QDir().mkpath(home+"/bin") || !put(home+"/release","JAVA_VERSION=\"21.0.1\"\n") ||
           !QFile::copy(app.applicationFilePath(),bin)) return 5;
        for(auto name:{entry,QString("error.jar"),QString("hang.jar")}) if(!put(root+"/"+name,"stub")) return 6;
    }
    const QJsonObject version{{"javaVersion",QJsonObject{{"majorVersion",major}}}};
    QJsonObject metadata{{"Entry",entry},{"MinRam",32},{"MaxRam",128},{"Threads",2},{"EulaApproved",true}};
    ServerRuntime runtime,other;
    QEventLoop loop;
    const QStringList homes={tmp.filePath("missing"),home};
    auto start=[&]{return runtime.start(root,metadata,version,homes);};
    metadata["Java"]=major-1;
    if(start() || !runtime.lastError().contains("Java")) return 7;
    metadata["Java"]=0;
    metadata["Entry"]="../bad.jar";
    if(start()) return 8;
    metadata["Entry"]=entry;
    int code=-1;
    bool requested=false,ready=false,stopOk=false;
    QString error;
    QObject::connect(&runtime,&ServerRuntime::finished,&loop,[&](int c,bool stop,bool wasReady,QString msg){
        code=c;requested=stop;ready=wasReady;error=msg;loop.quit();
    });
    QObject::connect(&runtime,&ServerRuntime::readyChanged,&loop,[&]{
        if(runtime.ready()) stopOk=runtime.stop(1500) && !runtime.stop();
    });
    if(!start()) {qWarning()<<runtime.lastError();return 9;}
    if(start() || other.start(root,metadata,version,homes)) return 10;
    loop.exec();
    const auto log=read(runtime.journalPath());
    if(code || !stopOk || !requested || !ready || !error.isEmpty() || runtime.running() ||
       !log.contains("[stderr] warning") || !log.contains("[stdout] saved") || read(root+"/server.properties")!=props) {
        qWarning()<<error<<log;
        return 11;
    }
    runtime.console()->setQuery("warning");
    runtime.console()->setLevel(3);
    if(runtime.console()->count()!=1 || runtime.console()->running()) return 12;
    if(real) return 0;
    metadata["Entry"]="error.jar";
    bool privateLine=false;
    QObject::connect(&runtime,&ServerRuntime::line,&loop,[&](const QString &line,bool){
        if(line.contains("sample-") || line.contains("incomplete sample")) privateLine=true;
    });
    if(!start()) return 13;
    loop.exec();
    if(code!=17 || requested || ready || !error.contains("17") || !read(runtime.journalPath()).contains("fatal tail")) return 14;
    const auto errorLog=read(runtime.journalPath());
    if(privateLine || errorLog.contains("sample-") || errorLog.contains("incomplete sample") ||
       errorLog.count("[REDACTED]")!=2 || errorLog.size()>=65536) return 14;
    metadata["Entry"]="hang.jar";
    if(!start()) return 15;
    loop.exec();
    if(!requested || !ready || !error.contains("принудительно")) return 16;
    if(!QFile::remove(root+"/server.properties") || !put(root+"/server.properties",props+"server-ip=0.0.0.0\n") ||
       start() || !runtime.lastError().contains("127.0.0.1")) return 17;
    if(!QFile::remove(root+"/server.properties") || !put(root+"/server.properties",props+"online-mode=true\n")) return 18;
    const auto sha=QCryptographicHash::hash(QByteArray("stub"),QCryptographicHash::Sha256).toHex();
    const FabricProfile::Profile profile{"1.20.1","0.16.10","fabric-loader-0.16.10-1.20.1",
        "net.fabricmc.loader.impl.launch.knot.KnotServer",{"-XX:+UnlockDiagnosticVMOptions"},
        {{"libraries/loader.jar",sha,4,QUrl("https://maven.fabricmc.net/loader.jar")},
         {"libraries/mappings.jar",sha,4,QUrl("https://maven.fabricmc.net/mappings.jar")}},FabricProfile::Side::Server};
    ContentTransfer transfer;
    QString prompt;
    if(!put(root+"/server.jar","stub") ||
       !FabricProfile::install(root,profile,[](const QUrl &,qint64,ContentTransfer &){return QByteArray("stub");},transfer,prompt)) return 19;
    auto manifest=version;
    manifest["id"]="1.20.1";
    const auto serverSha=QString::fromLatin1(QCryptographicHash::hash(QByteArray("stub"),QCryptographicHash::Sha1).toHex());
    manifest["downloads"]=QJsonObject{{"server",QJsonObject{{"size",4},{"sha1",serverSha}}}};
    metadata["Entry"]="server.jar";
    metadata["EulaApproved"]=false;
    if(runtime.start(root,metadata,manifest,homes,profile)) return 20;
    metadata["EulaApproved"]=true;
    if(!runtime.start(root,metadata,manifest,homes,profile)) {qWarning()<<runtime.lastError();return 25;}
    loop.exec();
    if(code || !ready || !requested || !error.isEmpty()) return 26;
    if(!QFile::remove(root+"/libraries/mappings.jar") || !put(root+"/libraries/mappings.jar","fake") ||
       runtime.start(root,metadata,manifest,homes,profile) || !runtime.lastError().contains("mappings.jar")) return 27;
    return 0;
}
