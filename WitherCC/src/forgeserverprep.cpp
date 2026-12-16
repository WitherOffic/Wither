#include "forgeserverprep.h"
#include "forgeclientcache.h"
#include "classicforgeprofile.h"
#include "packreadiness.h"
#include "serverloader.h"
#include "localjava.h"
#include "managedjava.h"
#include "witherhttp.h"
#include <QElapsedTimer>
#include <QBuffer>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include "forgeinstallertemp.h"
#include "forgeinstallerjob.h"
#include "importstage.h"
#include <memory>

namespace ForgeServerPrep {
namespace {
constexpr qint64 MiB=1024*1024;
const char *markerFor(const QString &family) {return family=="NeoForge"?"wither-neoforge-server.json":"wither-forge-server.json";}
const char *serverConfig="server-ip=127.0.0.1\nserver-port=25565\nonline-mode=true\nenable-rcon=false\nenable-query=false\n";
bool write(const QString &path,const QByteArray &bytes) {
    QFile f(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && f.open(QIODevice::NewOnly|QIODevice::WriteOnly) &&
           f.write(bytes)==bytes.size() && f.flush();
}
QString serverJar(const QString &game) {return "libraries/net/minecraft/server/"+game+"/server-"+game+".jar";}
QJsonObject recipe(const QString &game,const QString &build,const QString &family) {
    return {{"Loader",family},{"Minecraft",game},{"LoaderVersion",build},{"MaxRam",2048}};
}
QString javaExe(const QStringList &homes,int major) {
    for(const auto &home:homes) {
        const auto candidate=LocalJava::inspect(QUrl::fromLocalFile(home),major);
        if(candidate["state"]=="match") return candidate["executable"].toString();
    }
    return {};
}
QJsonObject inventory(const QString &root,const ServerLoader::Plan &plan,ContentTransfer &task) {
    const auto &entry=plan.entry;
    const QDir base(root);
    QStringList folders{"libraries"};
    QJsonObject files;
    qint64 budget=2048LL*MiB;
    const auto add=[&](const QString &path) {
        const QFileInfo f(base.filePath(path));
        QFile file(f.absoluteFilePath());
        if(task.cancelled() || !PackReadiness::safeRelative(path) || !f.isFile() ||
           PackFiles::redirected(f) || !PackFiles::plainDirectoryTree(f.absolutePath()) || !file.open(QIODevice::ReadOnly) ||
           file.size()<=0 || file.size()>256*MiB || file.size()>budget || files.size()>=3000) return false;
        budget-=file.size();
        QCryptographicHash sha(QCryptographicHash::Sha256);
        while(!file.atEnd()) {
            if(task.cancelled()) return false;
            const auto part=file.read(256*1024);
            if(part.isEmpty()) return false;
            sha.addData(part);
        }
        files.insert(path,QString::fromLatin1(sha.result().toHex()));
        return true;
    };
    if(!PackFiles::plainDirectoryTree(base.filePath("libraries"))) return {};
    for(int i=0;i<folders.size();++i) {
        if(task.cancelled() || folders.size()>3000) return {};
        const auto dir=folders.at(i);
        for(const auto &f:QDir(base.filePath(dir)).entryInfoList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System)) {
            const auto path=dir+"/"+f.fileName();
            if(PackFiles::redirected(f) || !PackReadiness::safeRelative(path)) return {};
            if(f.isDir()) folders.append(path);
            else if((path==entry || path.endsWith(".jar",Qt::CaseInsensitive)) && !add(path)) return {};
        }
    }
    if(!files.contains(entry)) return {};
    const auto shim=plan.loader.indexOf("-jar");
    if(shim>=0 && !add(plan.loader.value(shim+1))) return {};
    const QFileInfo user(base.filePath("user_jvm_args.txt"));
    if((user.exists() || PackFiles::redirected(user)) && !add("user_jvm_args.txt")) return {};
    return files;
}
bool verifyGame(const QString &root,const QJsonObject &metadata,ContentTransfer &task) {
    const auto jar=metadata["downloads"].toObject()["server"].toObject();
    qint64 budget=256*MiB;
    return PackReadiness::check(root,serverJar(metadata["id"].toString()),jar["size"].toInteger(-1),
                                jar["sha1"].toString(),budget,task)==PackReadiness::Match;
}
QString fetchInstaller(const QString &game,const QString &build,const QString &family,const QString &installerPath,ContentTransfer &task) {
    const bool neo=family=="NeoForge";
    const QString full=game+"-"+build;
    const auto url=neo?"https://maven.neoforged.net/releases/net/neoforged/neoforge/"+build+"/neoforge-"+build+"-installer.jar":
        "https://maven.minecraftforge.net/net/minecraftforge/forge/"+full+"/forge-"+full+"-installer.jar";
    const auto digest=WitherHttp::publicDocument(QUrl(url+(neo?".sha256":".sha1")),1024,task).trimmed().toLower();
    static const QRegularExpression sha256(QStringLiteral(R"(\A[0-9a-f]{64}\z)"));
    if(neo?!sha256.match(QString::fromLatin1(digest)).hasMatch():!PackReadiness::sha1(QString::fromLatin1(digest)))
        return QStringLiteral("Не получена контрольная сумма установщика %1.").arg(family);
    const auto installer=WitherHttp::publicDocument(QUrl(url),16*MiB,task);
    
    if(installer.isEmpty() || QCryptographicHash::hash(installer,neo?QCryptographicHash::Sha256:QCryptographicHash::Sha1).toHex()!=digest ||
       !write(installerPath,installer))
        return QStringLiteral("Установщик %1 не прошёл проверку контрольной суммы.").arg(family);
    return {};
}
QString runInstaller(const QString &exe,const QString &installerPath,const QString &root,const QString &action,
                     const QString &family,ContentTransfer &task) {
    // Destroy the child process before removing only its own JVM scratch.
    const QFileInfo installerDirectory(QFileInfo(installerPath).absolutePath());
    ForgeInstallerTemp::Scratch scratch(installerDirectory.absoluteFilePath());
    QProcess process;
    auto env=QProcessEnvironment::systemEnvironment();
    for(const auto &key:env.keys()) {
        const auto k=key.toUpper();
        if(k=="JAVA_TOOL_OPTIONS" || k=="JDK_JAVA_OPTIONS" || k=="_JAVA_OPTIONS" || k=="CLASSPATH" ||
           k.contains("TOKEN") || k.contains("PASSWORD") || k.contains("SECRET")) env.remove(key);
    }
    JavaGamePath::selectRuntime(env,exe);
    // Java 8/17 Windows launchers may narrow argv, while QProcess sets cwd and
    // environment with Unicode APIs. Rebase only verified private installer paths.
    const auto installerArgument=JavaGamePath::argument(root,installerPath);
    const auto targetArgument=JavaGamePath::argument(root,root);
    const auto pathError=QStringLiteral("\u0421\u0440\u0435\u0434\u0435 Java \u043d\u0435\u0434\u043e\u0441\u0442\u0443\u043f\u0435\u043d \u043f\u0443\u0442\u044c \u0443\u0441\u0442\u0430\u043d\u043e\u0432\u043a\u0438 %1.").arg(family);
    if(installerArgument.isEmpty() || targetArgument.isEmpty()) return pathError;
    QStringList args{"-Djava.awt.headless=true"};
    if(action=="--installClient") {
        const auto privateHome=QFileInfo(installerPath).absolutePath();
        env.insert("APPDATA",privateHome);
        const auto homeArgument=JavaGamePath::argument(root,privateHome);
        if(homeArgument.isEmpty()) return pathError;
        args.append("-Duser.home="+homeArgument);
    }
    if(!scratch.configure(env,args,root)) return QStringLiteral("Не удалось создать временную папку установщика %1.").arg(family);
    args.append({"-jar",installerArgument,action,targetArgument});
    process.setProcessEnvironment(env);
    process.setWorkingDirectory(root);
    // Keep distinct inheritable handles when supplying the Windows job handle list.
    process.setProcessChannelMode(QProcess::SeparateChannels);
#ifdef Q_OS_MACOS
    if(!LocalJava::binary(QFileInfo(exe)).contains(PackReadiness::gameArchitecture()))
        return QStringLiteral("Для установщика %1 нужна Java архитектуры %2.").arg(family,PackReadiness::gameArchitecture());
#endif
    const auto launch=LocalJava::nativeInvocation(exe,args);
#ifdef Q_OS_WIN
    // Do not launch an uncontained installer: its work directory can
    // be recovered after abrupt launcher termination.
    std::unique_ptr<ForgeInstallerJob::Scope> serverJob;
    if(action=="--installServer" || action=="--installClient") {
        serverJob=std::make_unique<ForgeInstallerJob::Scope>();
        if(!serverJob->ready()) return QStringLiteral("Could not contain the Forge installer.");
        process.setCreateProcessArgumentsModifier([&](QProcess::CreateProcessArguments *call){
            if(!serverJob->configure(call)) {
                // Refuse the launch rather than retrying outside the job.
                call->applicationName=nullptr;
                call->arguments=nullptr;
            }
        });
    }
#endif
    process.start(launch.executable,launch.arguments);
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier({});
#endif
    if(!process.waitForStarted(8000)) return QStringLiteral("Не удалось запустить официальный установщик %1.").arg(family);
    QElapsedTimer clock; clock.start();
    QByteArray tail;
    auto drain=[&]{tail=(tail+process.readAllStandardOutput()+process.readAllStandardError()).right(16384);};
    while(process.state()!=QProcess::NotRunning && clock.elapsed()<240000 && !task.cancelled()) {
        process.waitForFinished(180);drain();
    }
    if(process.state()!=QProcess::NotRunning) {
        process.kill();process.waitForFinished(7000);
        return QStringLiteral("Установщик %1 не завершился вовремя.").arg(family);
    }
    drain();
    if(task.cancelled()) return QStringLiteral("Подготовка отменена.");
    if(process.exitStatus()!=QProcess::NormalExit || process.exitCode()!=0) {
        const auto last=QString::fromUtf8(tail).simplified().right(500);
        return QStringLiteral("Установщик %1 завершился с кодом %2. %3").arg(family).arg(process.exitCode()).arg(last);
    }
    return {};
}

}

bool supported(const QString &game,const QString &build,const QString &family) {
    if(family=="NeoForge") {
        static const QRegularExpression neo(QStringLiteral(R"(\A(2[1-5])\.([0-9]{1,2})\.[0-9]{1,4}\z)"));
        const auto m=neo.match(build);
        if(!m.hasMatch()) return false;
        return game=="1."+m.captured(1)+(m.captured(2)=="0"?QString{}:"."+m.captured(2));
    }
    if(family!="Forge") return false;
    static const QRegularExpression versions(QStringLiteral(R"(\A1\.(?:18|19|20|21)(?:\.[0-9]{1,2})?\z)"));
    static const QRegularExpression forge(QStringLiteral(R"(\A[0-9]{2,3}\.[0-9]{1,3}\.[0-9]{1,4}\z)"));
    return versions.match(game).hasMatch() && forge.match(build).hasMatch();
}

bool verify(const QString &root,const QJsonObject &metadata,const QString &build,ContentTransfer &task,QString &error,const QString &family) {
    const auto game=metadata["id"].toString();
    if(!supported(game,build,family) || !verifyGame(root,metadata,task)) {
        error=QStringLiteral("Серверный JAR Forge/Minecraft не прошёл проверку.");
        return false;
    }
    ServerLoader::Plan plan;
    error=ServerLoader::prepare(QDir(root),recipe(game,build,family),metadata,plan);
    if(!error.isEmpty()) return false;
    const QFileInfo info(QDir(root).filePath(markerFor(family)));
    QFile file(info.absoluteFilePath());
    if(!info.isFile() || PackFiles::redirected(info) || !file.open(QIODevice::ReadOnly) || file.size()>1024*1024) {
        error=QStringLiteral("Не найден манифест локального Forge-сервера.");return false;
    }
    const auto manifest=QJsonDocument::fromJson(file.read(1024*1024+1)).object();
    const auto files=inventory(root,plan,task);
    if(files.isEmpty() || manifest["game"]!=game || manifest["build"]!=build || manifest["files"].toObject()!=files) {
        error=QStringLiteral("Библиотеки или аргументы сервера изменились после подготовки.");return false;
    }
    return true;
}

VanillaPrepare::Result install(const QString &game,const QString &build,const QString &target,const QStringList &homes,
                               ContentTransfer &task,const QString &family,const VanillaPrepare::ClientExtension &serverContent) {
    const auto fail=[](const QString &reason){return VanillaPrepare::Result{reason};};
    const auto cancelled=[&]{return fail(QStringLiteral("Подготовка Forge отменена."));};
    const QFileInfo dest(target);
    if(!supported(game,build,family) || !QDir::isAbsolutePath(target) || dest.exists() || PackFiles::redirected(dest) ||
       !PackFiles::plainDirectoryTree(dest.absolutePath())) return fail(QStringLiteral("Нужны поддерживаемая версия Forge и новая папка сервера."));
    const auto source=VanillaPrepare::official();
    QString error;
    const auto raw=VanillaPrepare::versionMetadata(game,source,task,error);
    if(raw.isEmpty()) return task.cancelled()?cancelled():fail(error);
    const auto metadata=QJsonDocument::fromJson(raw).object();
    const auto java=PackReadiness::javaMajor(metadata);
    const auto exe=javaExe(homes,java);
    if(exe.isEmpty()) return fail(QStringLiteral("Для установки %1 нужна Java %2.").arg(family).arg(java));
#ifdef Q_OS_WIN
    ImportStage::Directory stage(QDir(dest.absolutePath()).filePath(".forge-XXXXXX"));
#else
    QTemporaryDir stage(QDir(dest.absolutePath()).filePath(".forge-XXXXXX"));
#endif
    if(!stage.isValid()) return fail(QStringLiteral("Не удалось создать временную папку Forge."));
    const auto jar=metadata["downloads"].toObject()["server"].toObject();
    const QUrl gameUrl(jar["url"].toString(),QUrl::StrictMode);
    const auto size=jar["size"].toInteger(-1);
    const auto gamePath=stage.filePath(serverJar(game));
    if(size<1 || size>256*MiB || !PackReadiness::sha1(jar["sha1"].toString()) ||
       !QDir().mkpath(QFileInfo(gamePath).absolutePath())) return fail(QStringLiteral("Серверный JAR Minecraft недоступен."));
    {
        QFile file(gamePath);
        if(!file.open(QIODevice::NewOnly|QIODevice::WriteOnly)) return fail(QStringLiteral("Не удалось создать серверный JAR Minecraft."));
        if(!source.serverArtifact(gameUrl,size,file,task)) return task.cancelled()?cancelled():fail(QStringLiteral("Не удалось скачать JAR Minecraft."));
    }
    if(!verifyGame(stage.path(),metadata,task)) return task.cancelled()?cancelled():fail(QStringLiteral("Серверный JAR Minecraft не прошёл сверку."));
    // Keep the downloaded installer and its adjacent diagnostic log out of the
    // finished server folder. The JVM working directory below remains the server stage.
#ifdef Q_OS_WIN
    ImportStage::Directory installer(QDir(dest.absolutePath()).filePath(".forge-installer-XXXXXX"));
#else
    QTemporaryDir installer(QDir(dest.absolutePath()).filePath(".forge-installer-XXXXXX"));
#endif
    if(!installer.isValid() || !PackFiles::plainDirectoryTree(installer.path()))
        return fail(QStringLiteral("Не удалось создать временную папку установщика Forge."));
    const auto installerPath=installer.filePath(family=="NeoForge"?"neoforge-installer.jar":"forge-installer.jar");
    error=fetchInstaller(game,build,family,installerPath,task);
    if(!error.isEmpty()) return task.cancelled()?cancelled():fail(error);
    error=runInstaller(exe,installerPath,stage.path(),"--installServer",family,task);
    if(!error.isEmpty()) return task.cancelled()?cancelled():fail(error);
    ServerLoader::Plan plan;
    error=ServerLoader::prepare(QDir(stage.path()),recipe(game,build,family),metadata,plan);
    if(!error.isEmpty()) return fail(error);
    const auto files=inventory(stage.path(),plan,task);
    if(task.cancelled()) return cancelled();
    if(files.isEmpty() || !verifyGame(stage.path(),metadata,task) ||
       QFileInfo::exists(stage.filePath("eula.txt")) || !write(stage.filePath("server.properties"),serverConfig) ||
       !write(stage.filePath("version.json"),raw) ||
       !write(stage.filePath(markerFor(family)),QJsonDocument(QJsonObject{{"game",game},{"build",build},{"files",files}}).toJson(QJsonDocument::Compact)))
        return fail(QStringLiteral("Не удалось проверить результат установки Forge."));
    int extraFiles=0;
    if(serverContent) {
        const auto extra=serverContent(stage.path(),java,task);
        if(task.cancelled()) return cancelled();
        if(!extra.error.isEmpty()) return extra;
        extraFiles=extra.files;
    }
    if(!task.beginCommit()) return cancelled();
    if(QFileInfo::exists(target) || PackFiles::redirected(QFileInfo(target)) ||
       !PackFiles::plainDirectoryTree(dest.absolutePath()) ||
       !QDir(dest.absolutePath()).rename(QFileInfo(stage.path()).fileName(),dest.fileName()))
        return fail(QStringLiteral("Папка сервера уже занята или недоступна."));
#ifndef Q_OS_WIN
    stage.setAutoRemove(false);
#endif
    return {{},java,int(files.size())+extraFiles};
}
}

namespace ForgeClientPrep {
namespace {
QString shortBuild(const QString &game,const QString &build) {
    return ClassicForgeProfile::releaseBuild(game,build);
}
QByteArray archiveEntry(QFile &jar,const WorldZip::Layout &layout,const QString &name,ContentTransfer &task) {
    for(const auto &entry:layout.entries) {
        if(entry.path!=name || entry.directory || entry.size==0 || entry.size>1024*1024) continue;
        QBuffer result;
        if(!result.open(QIODevice::WriteOnly)) return {};
        qint64 count=0;
        if(!WorldZip::extract(jar,result,entry,task,count)) return {};
        return result.data();
    }
    return {};
}
QString clientArtifact(const QString &spec) {
    static const QRegularExpression m(QStringLiteral(
        R"(\A\[([A-Za-z0-9_]+(?:\.[A-Za-z0-9_]+)*):([A-Za-z0-9_-]+):([0-9][A-Za-z0-9._-]{0,80}):([A-Za-z0-9_-]+)\]\z)"));
    const auto c=m.match(spec);
    if(!c.hasMatch()) return {};
    auto group=c.captured(1);
    group.replace('.','/');
    return "libraries/"+group+"/"+c.captured(2)+"/"+c.captured(3)+"/"+c.captured(2)+"-"+c.captured(3)+"-"+c.captured(4)+".jar";
}
struct Documents {
    QByteArray profile;
    QJsonObject version,processors;
};
bool readInstaller(const QString &path,const QString &game,const QString &build,const QString &family,
                   ContentTransfer &task,Documents &docs,QString &error) {
    QFile jar(path);
    WorldZip::Layout archive;
    const auto fail=[&](const QString &problem){error=problem;return false;};
    if(!jar.open(QIODevice::ReadOnly) || !WorldZip::inspect(jar,archive,task,false))
        return fail(QStringLiteral("Не удалось прочитать официальный архив Forge."));
    const auto checked=task.copied.load();
    const auto entry=archiveEntry(jar,archive,"net/minecraftforge/installer/SimpleInstaller.class",task);
    docs.profile=archiveEntry(jar,archive,"version.json",task);
    docs.processors=QJsonDocument::fromJson(archiveEntry(jar,archive,"install_profile.json",task)).object();
    task.copied=checked;
    if(!entry.contains("installClient")) return fail(QStringLiteral("Этот установщик Forge не поддерживает клиентский режим."));
    docs.version=QJsonDocument::fromJson(docs.profile).object();
    const auto id=family=="NeoForge"?QString("neoforge-"+build):game+"-forge-"+build;
    const auto libraries=docs.version["libraries"].toArray();
    if(docs.version["id"]!=id || docs.version["inheritsFrom"]!=game || docs.processors["minecraft"]!=game ||
       docs.processors["version"]!=id || docs.processors["json"]!="/version.json" ||
       docs.version["mainClass"]!="cpw.mods.bootstraplauncher.BootstrapLauncher" || libraries.isEmpty() || libraries.size()>256)
        return fail(QStringLiteral("Официальный профиль Forge не соответствует выбранной сборке."));
    return true;
}
bool verifiedSha256(const QString &root,const QString &relative,const QByteArray &digest,ContentTransfer &task) {
    if(!PackReadiness::safeRelative(relative) || digest.size()!=64 || task.cancelled()) return false;
    const QFileInfo info(QDir(root).filePath(relative));
    QFile file(info.absoluteFilePath());
    if(!info.isFile() || PackFiles::redirected(info) || !PackFiles::plainDirectoryTree(info.absolutePath()) ||
       info.size()<1 || info.size()>128LL*1024*1024 || !file.open(QIODevice::ReadOnly)) return false;
    QCryptographicHash sha(QCryptographicHash::Sha256);
    qint64 size=0;
    while(!file.atEnd()) {
        if(task.cancelled()) return false;
        const auto part=file.read(256*1024);
        if(part.isEmpty() || (size+=part.size())>info.size()) return false;
        sha.addData(part);
    }
    const QFileInfo after(info.absoluteFilePath());
    return size==info.size() && after.size()==info.size() && !PackFiles::redirected(after) &&
           after.lastModified()==info.lastModified() && sha.result().toHex()==digest;
}

bool classicRelease(const QString &game,const QString &build,const QString &family) {
    return family=="Forge" && !ClassicForgeProfile::librariesFor(game,build).isEmpty();
}
std::optional<ClassicForgeProfile::Plan> classicDocuments(const QString &installer,const QString &game,
                                                         const QString &build,ContentTransfer &task) {
    QFile jar(installer);
    WorldZip::Layout layout;
    if(!jar.open(QIODevice::ReadOnly) || !WorldZip::inspect(jar,layout,task,false)) return {};
    const auto count=task.copied.load();
    const auto profile=archiveEntry(jar,layout,"install_profile.json",task);
    const auto version=archiveEntry(jar,layout,"version.json",task);
    task.copied=count;
    return ClassicForgeProfile::parse(game,build,QJsonDocument::fromJson(profile).object(),
                                      QJsonDocument::fromJson(version).object());
}
bool classicLibraries(const QString &root,const QString &installer,const QString &game,const QString &build,
                      const ClassicForgeProfile::Plan &plan,ContentTransfer &task,bool preparing,
                      QStringList &out,QString &error,bool *damaged=nullptr) {
    const auto pins=ClassicForgeProfile::librariesFor(game,build);
    if(pins.isEmpty() || !PackFiles::plainDirectoryTree(root)) return false;
    QFile archive(installer);
    WorldZip::Layout layout;
    if(preparing && (!archive.open(QIODevice::ReadOnly) || !WorldZip::inspect(archive,layout,task,false))) return false;
    const QDir base(root);
    for(const auto &pin:pins) {
        const auto relative="libraries/"+pin.path;
        const QFileInfo target(base.filePath(relative));
        const auto fail=[&] {
            if(damaged && !task.cancelled()) *damaged=true;
            error=QStringLiteral("Classic Forge library is unavailable or failed verification: %1").arg(pin.coordinate);
            return false;
        };
        if(task.cancelled() || !PackReadiness::safeRelative(relative) || PackFiles::redirected(target)) return fail();
        if(preparing && !target.exists()) {
            if(!QDir().mkpath(target.absolutePath()) || !PackFiles::plainDirectoryTree(target.absolutePath())) return fail();
            QFile file(target.absoluteFilePath());
            if(!file.open(QIODevice::NewOnly|QIODevice::WriteOnly)) return fail();
            if(pin.source.isEmpty()) {
                const auto embedded=pin.coordinate==plan.coordinate && !plan.embeddedJar.isEmpty()?
                    plan.embeddedJar:"maven/"+pin.path;
                qsizetype found=0;
                for(const auto &entry:layout.entries) if(entry.path==embedded) {
                    if(++found!=1 || entry.directory || entry.size!=pin.size) return fail();
                    qint64 count=0;
                    if(!WorldZip::extract(archive,file,entry,task,count) || count!=pin.size) return fail();
                }
                if(found!=1) return fail();
            } else {
                const QUrl expected(pin.source);
                const auto transport=WitherHttp::download([expected](const QUrl &url){return url==expected;});
                ContentDownload::Sink sink(file,task,pin.size);
                if(!transport(expected,pin.size,sink,task) || sink.failed || file.size()!=pin.size) return fail();
            }
            if(!file.flush()) return fail();
            file.close();
        }
        if(QFileInfo(target.absoluteFilePath()).size()!=pin.size ||
           !verifiedSha256(root,relative,pin.sha256.toLatin1(),task)) return fail();
        out.append(relative);
    }
    error.clear();
    return true;
}
QList<QByteArray> neoPins(const QString &build) {
    // Measured on official installers from the verified Mojang input, see evidence/NeoForgeClient-01.
    static const QHash<QString,QByteArray> patched{
        {"21.1.65","a2af8118e627a05c0c49434426a3fc4c2a2ba69008b8c72e5f1719c067792f7a"},
        {"21.1.133","08c598b194b6b263826d87b5361115175d885b5c51cd974046305dac9bed1cd4"},
        {"21.1.168","dc03c6a0420455c5b5cc42187e84b5f41cc2830d327da696cdce6d6c1599415d"},
        {"21.1.209","70be619ec798e103e2b16d8c9643cc198ac40f11de05b8c5b92e36e78441a7b7"}
    };
    if(!patched.contains(build)) return {};
    return {"93224371dda52351038d0957e392729e692dce031f55ae29ea4b47d909433a5c",
            "fd02f80f4eec9dfaa1714cb62595d013cbac03d52d19dd0623d1922b999c40b7",
            "a649bd3ce77f122d0f83ae1b37b4b303e662470f928b9bee5fbc76580805ffd4",
            patched.value(build)};
}
bool verifyFiles(const QString &root,const Documents &docs,const QString &build,const QString &family,
                 ContentTransfer &task,QJsonObject &checks,QStringList &libs,QString &error,bool *damagedLibrary=nullptr) {
    const auto id=docs.version["id"].toString();
    const auto profilePath="versions/"+id+"/"+id+".json";
    const QFileInfo metadata(QDir(root).filePath(profilePath));
    QFile local(metadata.absoluteFilePath());
    const auto fail=[&](const QString &problem){error=problem;return false;};
    if(!metadata.isFile() || PackFiles::redirected(metadata) || !PackFiles::plainDirectoryTree(metadata.absolutePath()) ||
       metadata.size()!=docs.profile.size() || !local.open(QIODevice::ReadOnly) || local.read(docs.profile.size()+1)!=docs.profile)
        return fail(QStringLiteral("Установленный профиль Forge отличается от официального."));
    QSet<QString> keys;
    qint64 budget=1024LL*1024*1024;
    const auto verify=[&](const QString &rel,qint64 size,const QString &sha) {
        if(!PackReadiness::safeRelative(rel) || !PackReadiness::sha1(sha) || size<=0 ||
           size>256LL*1024*1024 || keys.contains(rel.toCaseFolded())) return false;
        const auto state=PackReadiness::check(root,rel,size,sha,budget,task);
        if(state!=PackReadiness::Match) {
            if(damagedLibrary && !task.cancelled() && (state==PackReadiness::Missing || state==PackReadiness::Unreadable)) {
                const QFileInfo target(QDir(root).filePath(rel));
                *damagedLibrary=!PackFiles::redirected(target) && PackFiles::plainDirectoryTree(target.absolutePath());
            }
            return false;
        }
        keys.insert(rel.toCaseFolded());
        checks.insert(rel,QJsonObject{{"size",size},{"sha1",sha}});
        return true;
    };
    for(const auto &record:docs.version["libraries"].toArray()) {
        const auto row=record.toObject();
        const auto applies=PackReadiness::applicable(row,PackReadiness::hostOs(),PackReadiness::gameArchitecture());
        if(applies==PackReadiness::UnknownRule) return fail(QStringLiteral("Не распознано правило платформы Forge."));
        if(applies==PackReadiness::OtherPlatform) continue;
        const auto artifact=row["downloads"].toObject()["artifact"].toObject();
        const auto path="libraries/"+artifact["path"].toString();
        if(!path.endsWith(".jar") || !verify(path,artifact["size"].toInteger(-1),artifact["sha1"].toString()))
            return fail(QStringLiteral("Библиотека клиентского Forge не прошла сверку: %1.").arg(path));
        libs.append(path);
    }
    const auto outputs=docs.processors["data"].toObject();
    const auto game=docs.version["inheritsFrom"].toString();
    if(const auto *recipe=ModernClientRecipes::find(family,game,build)) {
        static const QRegularExpression digest(QStringLiteral(R"(\A'([a-f0-9]{40})'\z)"));
        for(const auto &output:recipe->outputs) {
            const QString role=QLatin1String(output.role), expectedPath=QLatin1String(output.path);
            const auto rel=clientArtifact(outputs[role].toObject()["client"].toString());
            if(rel!=expectedPath || keys.contains(rel.toCaseFolded()) ||
               QFileInfo(QDir(root).filePath(rel)).size()!=output.size ||
               !verifiedSha256(root,rel,output.sha256,task))
                return fail(QStringLiteral("Verified loader output mismatch: %1.").arg(role));
            if(family=="Forge" && role!="MC_SRG") {
                const auto sha=digest.match(outputs[role+"_SHA"].toObject()["client"].toString());
                if(!sha.hasMatch() || !verify(rel,output.size,sha.captured(1)))
                    return fail(QStringLiteral("Official Forge output mismatch: %1.").arg(role));
            } else {
                keys.insert(rel.toCaseFolded());
                checks.insert(rel,QJsonObject{{"size",output.size},{"sha256",QString::fromLatin1(output.sha256)}});
            }
        }
        return true;
    }
    if(family=="NeoForge") {
        const auto pinned=neoPins(build);
        const QStringList generated{"MC_SLIM","MC_EXTRA","MC_SRG","PATCHED"};
        if(pinned.size()!=generated.size()) return fail(QStringLiteral("Эта версия клиентского NeoForge пока не проверена."));
        for(int i=0;i<generated.size();++i) {
            const auto key=generated.at(i);
            const auto path=clientArtifact(outputs[key].toObject()["client"].toString());
            if(!verifiedSha256(root,path,pinned.at(i),task)) return fail(QStringLiteral("Файл NeoForge %1 не прошёл проверку SHA‑256.").arg(key));
            checks.insert(path,QJsonObject{{"size",QFileInfo(QDir(root).filePath(path)).size()},
                {"sha256",QString::fromLatin1(pinned.at(i))}});
        }
        return true;
    }
    // Forge publishes hashes for the slim/extra and patched client, but not SRG.
    // These local recipes have reproducible SHA-256 from the exact pinned
    // installer and a verified Mojang input, never a hash learned from this install.
    QString srgPath;
    QByteArray srgHash;
    if(family=="Forge" && game=="1.20.1") {
        srgPath="libraries/net/minecraft/client/1.20.1-20230612.114412/client-1.20.1-20230612.114412-srg.jar";
        srgHash="e2e940fe7ca0a9fba5a5c11ad2cf3e2f7df91bbf51d12af22cdde7af18adc344";
    } else if(family=="Forge" && game=="1.18.2" && (build=="40.3.9" || build=="40.2.21")) {
        // Both pinned installers share the same MCP inputs and client
        // processors through SRG. PATCHED_SHA below is installer-specific.
        srgPath="libraries/net/minecraft/client/1.18.2-20220404.173914/client-1.18.2-20220404.173914-srg.jar";
        srgHash="c6cb2530269663ed0d4b9b53815abc521e26b4cc895aef58257763e1ae87a12f";
    }
    const auto declaredSrg=clientArtifact(outputs["MC_SRG"].toObject()["client"].toString());
    if(srgPath.isEmpty() || declaredSrg!=srgPath || !verifiedSha256(root,srgPath,srgHash,task))
        return fail(QStringLiteral("Forge SRG output did not match the verified recipe."));
    checks.insert(srgPath,QJsonObject{{"size",QFileInfo(QDir(root).filePath(srgPath)).size()},
        {"sha256",QString::fromLatin1(srgHash)}});
    for(const auto &key:QStringList{"MC_SLIM","MC_EXTRA","PATCHED"}) {
        const auto rel=clientArtifact(outputs[key].toObject()["client"].toString());
        static const QRegularExpression digest(QStringLiteral(R"(\A'([a-f0-9]{40})'\z)"));
        const auto sha=digest.match(outputs[key+"_SHA"].toObject()["client"].toString());
        if(!sha.hasMatch() || !verify(rel,QFileInfo(QDir(root).filePath(rel)).size(),sha.captured(1)))
            return fail(QStringLiteral("Результат обработки файлов клиентского Forge не прошёл сверку: %1.").arg(key));
    }
    return true;
}
}
bool supported(const QString &game,const QString &selectedBuild,const QString &family) {
    return ForgeClientCache::pin(game,shortBuild(game,selectedBuild),family).size>0;
}
bool launchSupported(const QString &game,const QString &selectedBuild,const QString &family) {
    return supported(game,selectedBuild,family);
}
bool cachedInstallerPresent(const QString &root,const QString &game,const QString &selectedBuild,const QString &family) {
    return QFileInfo(root).isAbsolute() &&
           ForgeClientCache::present(ForgeClientCache::archivePath(root,family),ForgeClientCache::pin(game,shortBuild(game,selectedBuild),family));
}
std::optional<Profile> resolve(const QString &root,const QString &game,const QString &selectedBuild,ContentTransfer &task,QString &error,const QString &family,bool allowNetwork,bool *damagedLibrary) {
    if(damagedLibrary) *damagedLibrary=false;
    const auto build=shortBuild(game,selectedBuild);
    const auto recipe=ForgeClientCache::pin(game,build,family);
    const auto fail=[&](const QString &problem)->std::optional<Profile>{error=problem;return std::nullopt;};
    if(recipe.size<=0 || task.cancelled() || !QDir::isAbsolutePath(root) ||
       !PackFiles::plainDirectoryTree(root)) return fail(QStringLiteral("Эта точная версия загрузчика не поддерживается для запуска."));
    const auto temp=QFileInfo(QDir::tempPath()).canonicalFilePath();
    if(temp.isEmpty()) return fail(QStringLiteral("Не удалось создать временную папку проверки загрузчика."));
    QTemporaryDir stage(QDir(temp).filePath("wither-forge-check-XXXXXX"));
    if(!stage.isValid()) return fail(QStringLiteral("Не удалось создать временную папку проверки загрузчика."));
    const auto jar=stage.filePath("forge-installer.jar");
    QString fetchError;
    const auto bytes=ForgeClientCache::obtain(ForgeClientCache::archivePath(root,family),recipe,task,allowNetwork,[&]() -> QByteArray {
        const auto downloaded=stage.filePath("official-download.jar");
        fetchError=ForgeServerPrep::fetchInstaller(game,build,family,downloaded,task);
        return fetchError.isEmpty()?ForgeClientCache::readVerified(downloaded,recipe,task):QByteArray{};
    });
    if(bytes.isEmpty())
        return fail(fetchError.isEmpty()?
            QStringLiteral("Проверенные файлы загрузчика отсутствуют или повреждены. Запустите сборку с интернетом один раз для подготовки."):fetchError);
    // Reconstitute the checked bytes in private scratch; never parse mutable
    // cache bytes directly, and never run the installer during game launch.
    if(!ForgeServerPrep::write(jar,bytes)) return fail(QStringLiteral("Не удалось открыть проверенные файлы загрузчика."));
    if(classicRelease(game,build,family)) {
        const auto plan=classicDocuments(jar,game,build,task);
        if(!plan) return fail(QStringLiteral("Invalid official Classic Forge metadata."));
        QStringList libraries;
        if(!classicLibraries(root,jar,game,build,*plan,task,false,libraries,error,damagedLibrary))
            return fail(error.isEmpty()?QStringLiteral("Classic Forge libraries failed verification."):error);
        return Profile{plan->versionId,plan->mainClass,libraries,{},false,plan->gameArguments};
    }
    Documents docs;
    if(!readInstaller(jar,game,build,family,task,docs,error)) return std::nullopt;
    QJsonObject checks;
    QStringList libraries;
    if(!verifyFiles(root,docs,build,family,task,checks,libraries,error,damagedLibrary)) return std::nullopt;
    error.clear();
    return Profile{docs.version["id"].toString(),docs.version["mainClass"].toString(),libraries,docs.version["arguments"].toObject(),family=="NeoForge"};
}

VanillaPrepare::Result install(const QString &game,const QString &selectedBuild,const QString &destination,
                               const VanillaPrepare::Source &source,const QStringList &javaHomes,ContentTransfer &task,const QString &family) {
    const auto build=shortBuild(game,selectedBuild);
    if(!supported(game,selectedBuild,family)) return {QStringLiteral("Эта версия загрузчика клиента пока не поддерживается.")};
    return VanillaPrepare::install(VanillaPrepare::Mode::Client,game,destination,source,task,{},
        [&](const QString &root,int java,ContentTransfer &task)->VanillaPrepare::Result {
        const auto fail=[](const QString &message){return VanillaPrepare::Result{message};};
        QString javaError;
        const auto exe=ManagedJava::ensure(javaHomes,source.javaCacheRoot,java,task,javaError);
        if(exe.isEmpty()) return fail(javaError);
        const QDir stage(root);
#ifdef Q_OS_WIN
        ImportStage::Directory installer(QFileInfo(root).absolutePath()+"/.forge-client-XXXXXX");
#else
        QTemporaryDir installer(QFileInfo(root).absolutePath()+"/.forge-client-XXXXXX");
#endif
        if(!installer.isValid()) return fail(QStringLiteral("Не удалось создать временную папку установщика Forge."));
        const auto jarPath=installer.filePath("forge-installer.jar");
        QString error;
        const auto recipe=ForgeClientCache::pin(game,build,family);
        const auto previous=source.reuseRuntime.isEmpty()?QString{}:ForgeClientCache::archivePath(source.reuseRuntime,family);
        const auto installerBytes=ForgeClientCache::prepare(ForgeClientCache::archivePath(root,family),previous,recipe,task,[&](){
            const auto officialPath=installer.filePath("official-download.jar");
            error=ForgeServerPrep::fetchInstaller(game,build,family,officialPath,task);
            return error.isEmpty()?ForgeClientCache::readVerified(officialPath,recipe,task):QByteArray{};
        });
        if(!error.isEmpty()) return fail(error);
        if(installerBytes.isEmpty() || task.cancelled() || !ForgeServerPrep::write(jarPath,installerBytes))
            return fail(QStringLiteral("Загрузчик не прошёл проверку или не удалось сохранить проверенную копию."));
        if(classicRelease(game,build,family)) {
            const auto plan=classicDocuments(jarPath,game,build,task);
            if(!plan) return fail(QStringLiteral("Invalid official Classic Forge metadata."));
            QStringList libraries;
            if(!classicLibraries(root,jarPath,game,build,*plan,task,true,libraries,error))
                return fail(error.isEmpty()?QStringLiteral("Classic Forge libraries could not be prepared."):error);
            const QJsonObject marker{{"game",game},{"build",build},{"classic",true}};
            if(!ForgeServerPrep::write(stage.filePath("wither-forge-client.json"),QJsonDocument(marker).toJson(QJsonDocument::Compact)))
                return fail(QStringLiteral("Classic Forge preparation could not be recorded."));
            return {{},java,int(libraries.size())};
        }
        Documents docs;
        if(!readInstaller(jarPath,game,build,family,task,docs,error)) return fail(error);
        const auto id=docs.version["id"].toString();
        const auto profilePath="versions/"+id+"/"+id+".json";
        const auto profiles=stage.filePath("launcher_profiles.json");
        if(!ForgeServerPrep::write(profiles,R"({"profiles":{},"settings":{},"version":3})"))
            return fail(QStringLiteral("Не удалось создать временный профиль установщика."));
        error=ForgeServerPrep::runInstaller(exe,jarPath,root,"--installClient",family,task);
        if(!error.isEmpty()) return fail(error);
        if(!QFile::remove(profiles)) return fail(QStringLiteral("Не удалось убрать временный профиль установщика Forge."));
        QJsonObject checks;
        QStringList libraries;
        if(!verifyFiles(root,docs,build,family,task,checks,libraries,error)) return fail(error);
        // Keep only launch material in the future trust manifest; processor logs aren't executable inputs.
        const QJsonObject marker{{"game",game},{"build",build},{"profile",profilePath},
            {"profileSha256",QString::fromLatin1(QCryptographicHash::hash(docs.profile,QCryptographicHash::Sha256).toHex())},
            {"files",checks}};
        if(!ForgeServerPrep::write(stage.filePath(family=="NeoForge"?"wither-neoforge-client.json":"wither-forge-client.json"),QJsonDocument(marker).toJson(QJsonDocument::Compact)))
            return fail(QStringLiteral("Не удалось записать список проверенных файлов Forge."));
        return {{},java,int(checks.size())};
    });
}
}




