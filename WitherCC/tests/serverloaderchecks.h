// Fixtures for the ServerRuntime entry point. No Minecraft libraries are executed.
namespace LoaderChecks {
static int child(const QStringList &args) {
    const auto home=QDir::cleanPath(QCoreApplication::applicationDirPath()+"/..");
    const auto release=read(home+"/release");
    if(args.size()<5 || !args.at(1).startsWith('@') || !args.at(1).endsWith("user_jvm_args.txt") ||
       !read(args.at(1).mid(1)).contains("-Xms16M") || args.at(2)!="-Xms32M" || args.at(3)!="-Xmx128M" ||
       !args.at(4).startsWith('@') || !args.at(4).endsWith("win_args.txt") || !QFile::exists("server.properties"))
        return 31;
    const auto file=read(args.at(4).mid(1));
    const bool neo=file.contains("neoforgeserver") || file.contains("--add-exports");
    const bool shim=file.contains("forge-26.3-66.0.1-shim.jar");
    if(!release.contains(shim?"25.0.1":neo?"21.0.1":"17.0.1")) return 32;
    if(file.contains("99.0.0")) {std::fputs("loader error tail",stderr);return 24;}
    if(shim) {
        if(!file.contains("\"-jar\"") || args.last()!="nogui") return 36;
    } else if(!file.contains("libraries/path one/a.jar"+QByteArray(1,QDir::listSeparator().toLatin1())+"libraries/b.jar") ||
       !file.contains("-DlegacyClassPath=libraries/b.jar") ||
       (neo?(args.size()!=5 || !file.contains("\"nogui\"")):
            (args.size()!=6 || args.last()!="nogui" || !file.contains("forgeserver")))) return 33;
    std::fputs("loader diagnostic\n",stderr);
    std::fputs("[Server thread/INFO]: Done (0.2s)! For help\n",stdout);
    std::fflush(stdout);
    char line[64];
    if(!std::fgets(line,sizeof line,stdin) || QByteArray(line).trimmed()!="stop") return 34;
    std::fputs("stopped",stdout);
    return 0;
}

static int javaFixture(const QString &root,QStringList &homes,QJsonObject &version) {
    const auto javac=QStandardPaths::findExecutable("javac");
    if(javac.isEmpty()) return 77;
    const auto home=QDir::cleanPath(QFileInfo(javac).absolutePath()+"/..");
    int major=0;
    for(const auto &row:read(home+"/release").split('\n')) if(row.startsWith("JAVA_VERSION=\""))
        major=row.mid(14).split('.').value(0).toInt();
    const auto jar=QStandardPaths::findExecutable("jar",{home+"/bin"});
    if(major<17 || jar.isEmpty()) return 77;
    homes.append(home);
    version["javaVersion"]=QJsonObject{{"majorVersion",major}};
    if(!put(root+"/BootstrapLauncher.java",R"JAVA(package cpw.mods.bootstraplauncher;
import java.io.*;
public class BootstrapLauncher {
  public static void main(String[] args) throws Exception {
    if(args.length!=7 || !args[0].equals("--launchTarget") || !args[1].equals("forgeserver") ||
       !args[6].equals("nogui") || !"UTF-8".equals(System.getProperty("file.encoding")) ||
       !"libraries/b.jar".equals(System.getProperty("legacyClassPath")) ||
       !new File("server.properties").exists()) System.exit(40);
    System.err.println("loader diagnostic");
    System.out.println("[Server thread/INFO]: Done (0.2s)! For help");
    if(!"stop".equals(new BufferedReader(new InputStreamReader(System.in)).readLine())) System.exit(41);
    System.out.print("stopped");
  }
})JAVA") || !tool(javac,root,{"-proc:none","-d",".","BootstrapLauncher.java"}) ||
      !tool(jar,root,{"cf","libraries/path one/a.jar","cpw"}) ||
      !QFile::copy(root+"/libraries/path one/a.jar",root+"/libraries/b.jar")) return 35;
    return 0;
}
#define REQUIRE_LOADER(test) do {if(!(test)) {std::fprintf(stderr,"line %d %s\n",__LINE__,#test);return 1;}} while(false)
static int run(bool jdk) {
    QTemporaryDir tmp;
    REQUIRE_LOADER(tmp.isValid());
    const auto root=tmp.filePath("server stub");
    const QString forge="libraries/net/minecraftforge/forge/1.20.1-47.2.0/";
    const QString neo="libraries/net/neoforged/neoforge/21.1.172/";
    const auto win=forge+"win_args.txt",unixFile=neo+"unix_args.txt";
    const auto props="server-ip=127.0.0.1\nenable-rcon=false\n";
    const QByteArray user="# user options\r\n-Xms16M\n-Dfile.encoding=UTF-8\n";
    REQUIRE_LOADER(QDir(root).mkpath(forge) && QDir(root).mkpath(neo) && QDir(root).mkpath("libraries/path one"));
    REQUIRE_LOADER(put(root+"/server.properties",props) && put(root+"/user_jvm_args.txt",user));
    const auto base=QByteArray("# Generated\n-cp \"libraries/path one/a.jar;libraries/b.jar\"\r\n"
        "-DlegacyClassPath=libraries/b.jar\n-DlibraryDirectory=libraries\n"
        "cpw.mods.bootstraplauncher.BootstrapLauncher\n--launchTarget ");
    const auto forgeData=base+"forgeserver\n--fml.mcVersion 1.20.1\n--fml.forgeVersion 47.2.0\n";
    auto neoData=QByteArray(base).replace(';',':').replace("-cp ","-p ")+"neoforgeserver\n"
        "--fml.mcVersion 1.21.1\n--fml.neoForgeVersion 21.1.172\nnogui\n";
    REQUIRE_LOADER(put(root+"/"+win,forgeData) && put(root+"/"+forge+"unix_args.txt","not a command") &&
                   put(root+"/"+unixFile,neoData));
    QStringList homes;
    QJsonObject version;
    if(jdk) {
        const int result=javaFixture(root,homes,version);
        if(result) return result;
    } else {
        for(const auto &major:{"21","17","25"}) {
            const auto home=tmp.filePath(QString("java ")+major);
            REQUIRE_LOADER(QDir().mkpath(home+"/bin") && put(home+"/release",QByteArray("JAVA_VERSION=\"")+major+".0.1\"\n"));
#ifdef Q_OS_WIN
            REQUIRE_LOADER(QFile::copy(QCoreApplication::applicationFilePath(),home+"/bin/java.exe"));
#else
            REQUIRE_LOADER(QFile::copy(QCoreApplication::applicationFilePath(),home+"/bin/java"));
#endif
            homes.append(home);
        }
        REQUIRE_LOADER(put(root+"/libraries/path one/a.jar","a") && put(root+"/libraries/b.jar","b"));
    }
    ServerRuntime runtime,other;
    QJsonObject server{{"EulaApproved",true},{"Entry",forge+"unix_args.txt"},{"MinRam",32},{"MaxRam",128}};
    QEventLoop loop;
    bool stopped=false,ended=false;
    int exit=-1;
    QObject::connect(&runtime,&ServerRuntime::readyChanged,&loop,[&]{
        if(runtime.ready()) stopped=runtime.stop(2000);
    });
    QObject::connect(&runtime,&ServerRuntime::finished,&loop,[&](int code,bool requested,bool ready,QString error){
        exit=code;
        ended=requested && ready && error.isEmpty();
        loop.quit();
    });
    auto clean=[&]{
        return !runtime.running() && !QFile::exists(root+"/.wither-server.lock") &&
            QDir(root).entryList({".wither-args-*"},QDir::Dirs|QDir::Hidden).isEmpty();
    };
    auto start=[&](){return runtime.start(root,server,version,homes);};
    auto launch=[&](QString text){
        stopped=ended=false;
        if(!start()) {qWarning()<<runtime.lastError();return false;}
        if(start() || other.start(root,server,version,homes)) return false;
        loop.exec();
        const auto log=read(runtime.journalPath());
        if(!ended || !stopped || exit || !clean() || !log.contains(text.toUtf8()) ||
           !log.contains("[stderr] loader diagnostic") || !log.contains("[stdout] stopped")) {
            qWarning()<<exit<<log;return false;
        }
        return true;
    };
    REQUIRE_LOADER(launch(jdk?QString("Forge 47.2.0"):QString("Java 17")));
    REQUIRE_LOADER(read(runtime.journalPath()).contains("win_args.txt") && read(root+"/"+win)==forgeData);
    if(jdk) return 0;
    auto refuse=[&](QString part){
        if(start()) return false;
        if(!runtime.lastError().contains(part) || !clean() ||
           !read(runtime.journalPath()).contains(runtime.lastError().toUtf8())) {
            qWarning()<<runtime.lastError()<<part;return false;
        }
        return true;
    };
    server["Entry"]="";
    REQUIRE_LOADER(refuse("несколько"));
    server["Loader"]="NeoForge";
    REQUIRE_LOADER(launch("NeoForge 21.1.172") && read(runtime.journalPath()).contains("unix_args.txt"));
    REQUIRE_LOADER(read(root+"/"+unixFile)==neoData);
    server["Java"]=17;
    REQUIRE_LOADER(refuse("Java 21"));
    server["Java"]=22;
    REQUIRE_LOADER(refuse("Java 22"));
    server["Java"]=21;
    server["Entry"]=neo+"win_args.txt";
    REQUIRE_LOADER(launch("Java 21"));
    server.remove("Java");
    server.remove("Loader");
    server["Entry"]="";
    REQUIRE_LOADER(put(root+"/.wither-managed.json",R"({"Loader":"Forge","Minecraft":"1.20.1","LoaderVersion":"47.2.0","Java":17})"));
    REQUIRE_LOADER(launch("Forge 47.2.0"));
    server["Entry"]="../win_args.txt";
    REQUIRE_LOADER(refuse("путь"));
    server["Entry"]=win;
    auto replace=[&](QString path,QByteArray bytes){
        return QFile::remove(root+"/"+path) && put(root+"/"+path,bytes);
    };
    server["Entry"]=unixFile;
    const auto legacy=QByteArray(neoData).replace("neoforgeserver","forgeserver")
        .replace("-p ","--module-path ").prepend("--add-exports java.base/sun.security.util=cpw.mods.securejarhandler\n");
    REQUIRE_LOADER(replace(unixFile,legacy) && launch("Java 21") && read(root+"/"+unixFile)==legacy);
    REQUIRE_LOADER(replace(unixFile,"-Dfml.pluginLayerLibraries=\n-Dfml.gameLayerLibraries=\n"+legacy) && launch("Java 21"));
    REQUIRE_LOADER(replace(unixFile,"-Dfml.pluginLayerLibraries=outside.jar\n"+legacy) && refuse("команда"));
    REQUIRE_LOADER(replace(unixFile,"-Dfml.gameLayerLibraries=\n-Dfml.gameLayerLibraries=\n"+legacy) && refuse("команда"));
    REQUIRE_LOADER(!QFile::exists(root+"/"+neo+"win_args.txt"));
    const QString modern="libraries/net/minecraftforge/forge/26.3-66.0.1/";
    server["Entry"]=modern+"unix_args.txt";
    REQUIRE_LOADER(QDir(root).mkpath(modern) && put(root+"/"+modern+"unix_args.txt",
        "-Djava.net.preferIPv6Addresses=system -jar forge-26.3-66.0.1-shim.jar"));
    REQUIRE_LOADER(refuse("shim.jar"));
    REQUIRE_LOADER(put(root+"/forge-26.3-66.0.1-shim.jar","stub") && launch("Java 25"));
    server["Entry"]=win;
    REQUIRE_LOADER(replace(win,QByteArray(forgeData).replace("legacyClassPath=libraries/","legacyClassPath=libraries\\")) &&
                   launch("Java 17"));
    REQUIRE_LOADER(replace(win,QByteArray(forgeData).replace("forgeserver","forgeclient")) && refuse("launchTarget"));
    REQUIRE_LOADER(replace(win,QByteArray(forgeData).replace("1.20.1","1.20.2")) && refuse("Версии"));
    REQUIRE_LOADER(replace(win,QByteArray(forgeData).replace("libraries/b.jar","libraries/../outside.jar")) && refuse("путь"));
    REQUIRE_LOADER(replace(win,QByteArray(forgeData).replace("libraries/b.jar","libraries/missing.jar")) && refuse("missing.jar"));
    REQUIRE_LOADER(replace(win,"-Xmx3G\n"+forgeData) && refuse("Xmx"));
    REQUIRE_LOADER(replace(win,"@extra.txt\n"+forgeData) && refuse("прочитать"));
    REQUIRE_LOADER(replace(win,QByteArray(128*1024+1,' ')) && refuse("прочитать"));
    REQUIRE_LOADER(replace(win,forgeData) && replace("user_jvm_args.txt","-jar other.jar\n") && refuse("user_jvm_args"));
    server["MaxRam"]=0;
    REQUIRE_LOADER(replace("user_jvm_args.txt","-Xmx32769M\n") && refuse("лимит"));
    REQUIRE_LOADER(replace("user_jvm_args.txt","-Xmx9999999G\n") && refuse("user_jvm_args"));
    server["MaxRam"]=128;
    REQUIRE_LOADER(replace("user_jvm_args.txt",user));
    REQUIRE_LOADER(replace(win,forgeData+"--fml.fmlVersion 99.0.0\n") && start());
    loop.exec();
    const auto log=read(runtime.journalPath());
    REQUIRE_LOADER(exit==24 && !ended && clean() && log.contains("loader error tail") && log.contains("24"));
    REQUIRE_LOADER(read(root+"/server.properties")==props && read(root+"/user_jvm_args.txt")==user);
    return 0;
}
#undef REQUIRE_LOADER
}
