#include "vanillalaunchplan.h"
#include "launcherupdateconfig.h"
#include "clientcontinue.h"
#include "fabricprofile.h"
#include "forgeserverprep.h"
#include "localjava.h"
#include "javagamepath.h"
#include <QTemporaryDir>
#include <QOperatingSystemVersion>
#include "offlinelaunch.h"
#include "mojangassetreceipt.h"

namespace {
constexpr qint64 MiB=1024*1024;
bool supportsQuickPlay(const QJsonArray &game,const QString &flag,const QString &placeholder,const QString &feature) {
    const QJsonObject rule{{"action","allow"},{"features",QJsonObject{{feature,true}}}};
    const QJsonArray pair{flag,placeholder};
    bool found=false;
    for(const auto &item:game) {
        const auto group=item.toObject();
        const auto args=group["value"].toArray();
        if(args.isEmpty() || args.first()!=flag) continue;
        if(found || args!=pair || group["rules"].toArray()!=QJsonArray{rule}) return false;
        found=true;
    }
    return found;
}
bool readRules(const QJsonObject &arg,const QString &os,const QString &arch,bool &active) {
    active=true;
    if(!arg.contains("rules")) return true;
    const auto list=arg["rules"];
    if(!list.isArray() || list.toArray().size()>64) return false;
    active=false;
    for(const auto &value:list.toArray()) {
        auto rule=value.toObject();
        if(rule.contains("features")) {
            if(!rule["features"].isObject()) return false;
            const auto features=rule.take("features").toObject();
            bool matches=true;
            for(auto it=features.begin();it!=features.end();++it) {
                if(!it.value().isBool()) return false;
                if(it.value().toBool()) matches=false; // Standard play, absent features are false, like WPF.
            }
            if(!matches) continue;
        }
        if(rule.value("os").isObject()) {
            auto select=rule["os"].toObject();
            if(select.contains("version")) {
                // Older signed-off Mojang metadata applies this exact NT 10 rule on Windows.
                // Do not execute arbitrary regular expressions from version metadata.
                if(select["name"]!="windows" || select.take("version")!=QStringLiteral("^10\\.")) return false;
                rule["os"]=select;
                if(os!="windows" || QOperatingSystemVersion::current().majorVersion()!=10) continue;
            }
        }
        const auto answer=PackReadiness::applicable(QJsonObject{{"rules",QJsonArray{rule}}},os,arch);
        if(answer==PackReadiness::UnknownRule) return false;
        if(rule.contains("os")) {
            auto select=rule["os"].toObject();
            if(select.contains("name") && select["name"].toString()!=os) continue;
            if(select.contains("arch") && PackReadiness::canonicalArch(select["arch"].toString())!=arch) continue;
        }
        active=rule["action"]=="allow";
    }
    return true;
}
bool textArgs(const QJsonValue &group,const QString &os,const QString &arch,QStringList &out) {
    if(!group.isArray() || group.toArray().size()>256) return false;
    const auto add=[&](const QJsonValue &v){
        const auto s=v.toString();
        if(!v.isString() || s.isEmpty() || s.size()>2048 || !PackFiles::plain(s) || s.startsWith('@'))
            return false;
        out.append(s);
        return true;
    };
    for(const auto &v:group.toArray()) {
        if(v.isString()) {if(!add(v)) return false; continue;}
        if(!v.isObject()) return false;
        const auto item=v.toObject();
        bool active;
        if(!readRules(item,os,arch,active)) return false;
        if(!active) continue;
        const auto value=item["value"];
        if(value.isString()) {if(!add(value)) return false; continue;}
        if(!value.isArray() || value.toArray().size()>32) return false;
        for(const auto &a:value.toArray()) if(!add(a)) return false;
    }
    return true;
}
bool legacyReleaseArgs(const QJsonValue &raw,QStringList &out) {
    // Official 1.8–1.12 profiles use a list of flag/placeholder pairs, not a shell command.
    const auto text=raw.toString();
    if(!raw.isString() || text.isEmpty() || text.size()>2048 || !PackFiles::plain(text)) return false;
    const auto args=text.split(QChar(' '),Qt::SkipEmptyParts);
    if(args.isEmpty() || args.size()%2 || args.size()>20) return false;
    static const QHash<QString,QString> expected{
        {"--username","${auth_player_name}"},{"--version","${version_name}"},
        {"--gameDir","${game_directory}"},{"--assetsDir","${assets_root}"},
        {"--assetIndex","${assets_index_name}"},{"--uuid","${auth_uuid}"},
        {"--accessToken","${auth_access_token}"},{"--userProperties","${user_properties}"},
        {"--userType","${user_type}"},{"--versionType","${version_type}"}};
    QSet<QString> seen;
    for(qsizetype i=0;i<args.size();i+=2) {
        const auto key=args.at(i);
        if(seen.contains(key) || !expected.contains(key) || args.at(i+1)!=expected.value(key)) return false;
        seen.insert(key);
    }
    for(const auto &key:{"--username","--version","--gameDir","--assetsDir","--assetIndex","--uuid","--accessToken","--userType"})
        if(!seen.contains(QString::fromLatin1(key))) return false;
    out=args;
    return true;
}
bool expand(QString &value,const QHash<QString,QString> &fixed,const QSet<QString> &unbound) {
    static const QRegularExpression mask(QStringLiteral(R"(\$\{([A-Za-z_][A-Za-z_0-9]*)\})"));
    const auto source=value;
    QString out;
    qsizetype at=0;
    for(auto m=mask.globalMatch(source);m.hasNext();) {
        const auto next=m.next();
        auto part=source.mid(at,next.capturedStart()-at);
        if(part.contains("${")) return false;
        out+=part;
        const auto key=next.captured(1);
        if(fixed.contains(key)) out+=fixed.value(key);
        else if(unbound.contains(key)) out+=next.captured(0);
        else return false;
        at=next.capturedEnd();
    }
    const auto rest=source.mid(at);
    if(rest.contains("${")) return false;
    value=out+rest;
    return !value.startsWith('@');
}
bool nativeBinary(const QString &leaf,const QString &os) {
    if(os=="windows") return leaf.endsWith(".dll",Qt::CaseInsensitive);
    if(os=="osx") return leaf.endsWith(".dylib",Qt::CaseInsensitive) || leaf.endsWith(".jnilib",Qt::CaseInsensitive);
    return leaf.endsWith(".so",Qt::CaseInsensitive);
}
}

bool VanillaLaunch::Plan::appendQuickPlay(const QString &kind,const QString &target,const QString &log) {
    if(localOnly || !error.isEmpty() || (!log.isEmpty() && (!logQuickPlay || !ClientContinue::validLog(log)))) return false;
    QString flag;
    if(kind=="server" && multiplayerQuickPlay && !target.isEmpty() && ClientContinue::server(target)==target)
        flag="--quickPlayMultiplayer";
    else if(kind=="world" && singleplayerQuickPlay && ClientContinue::worldExists(workingDirectory,target))
        flag="--quickPlaySingleplayer";
    else if(!kind.isEmpty() || !target.isEmpty()) return false;
    for(const auto &arg:game) {
        const auto key=arg.section('=',0,0).toLower();
        if(key.startsWith("--quickplay") || key=="--server" || key=="--port" || key=="--") return false;
    }
    if(!log.isEmpty()) game<<"--quickPlayPath"<<log;
    if(!flag.isEmpty()) game<<flag<<target;
    return true;
}
bool VanillaLaunch::Plan::appendLocalServer(quint16 port) {
    return port && appendQuickPlay("server",QStringLiteral("127.0.0.1:%1").arg(port),{});
}

VanillaLaunch::Plan VanillaLaunch::prepare(const QString &gameRoot,const QString &version,
    const QByteArray &officialMetadata,const QStringList &javaHomes,int memoryMiB,ContentTransfer &task,const FabricProfile::Profile *fabric,const QString &instanceGame,const ForgeClientPrep::Profile *forge,bool localOnly) {
    const auto failure=[](const QString &text){ Plan r;r.error=text;return r; };
    if((fabric && forge) || task.cancelled() || !QDir::isAbsolutePath(gameRoot) || gameRoot.startsWith("//") ||
       !PackFiles::plainDirectoryTree(gameRoot) || !WorldZip::safeName(version) || memoryMiB<512 || memoryMiB>32768)
        return failure(QStringLiteral("Недоступна папка Minecraft или некорректен объём памяти."));
    const auto os=PackReadiness::hostOs(), arch=PackReadiness::gameArchitecture();
    if(os.isEmpty() || arch.isEmpty() || gameRoot.contains(QDir::listSeparator()) || !PackFiles::plain(gameRoot))
        return failure(QStringLiteral("Неподдерживаемая платформа или путь к игре."));
    const auto data=QJsonDocument::fromJson(officialMetadata).object();
    const auto base="versions/"+version+"/"+version;
    const QDir game(gameRoot);
    const auto localPath=game.filePath(base+".json");
    QFile local(localPath);
    if(officialMetadata.isEmpty() || officialMetadata.size()>2*MiB || data["id"]!=version ||
       data["type"]!="release" || data.contains("inheritsFrom"))
        return failure(QStringLiteral("Недействительное описание версии от Mojang; запуск остановлен."));
    const QFileInfo installed(localPath);
    if(!PackFiles::plainDirectoryTree(installed.absolutePath()) || PackFiles::redirected(installed) ||
       !installed.isFile() || !local.open(QIODevice::ReadOnly))
        return failure(QStringLiteral("Не удалось безопасно прочитать описание установленной версии Minecraft."));
    if(local.size()!=officialMetadata.size() || local.read(2*MiB+1)!=officialMetadata) {
        auto stale=failure(QStringLiteral("Описание установленной версии Minecraft не совпадает с проверенным описанием Mojang. Проверьте файлы игры перед запуском."));
        stale.damagedManagedFiles=true;
        return stale;
    }
    Plan plan;
    plan.javaMajor=PackReadiness::javaMajor(data);
    for(const auto &home:javaHomes) {
        const auto candidate=LocalJava::inspect(QUrl::fromLocalFile(home),plan.javaMajor);
        if(candidate["state"]!="match") continue;
        plan.javaExecutable=candidate["executable"].toString();
        break;
    }
    if(plan.javaExecutable.isEmpty()) return failure(os=="osx" && arch=="arm64"
        ? QStringLiteral("Нужна Java %1 для Apple Silicon (arm64). Intel Java через Rosetta не запускается.").arg(plan.javaMajor)
        : QStringLiteral("Не найдена Java %1 нужной архитектуры.").arg(plan.javaMajor));
    plan.workingDirectory=game.absolutePath();
    if(!instanceGame.isEmpty()) {
        const QFileInfo target(instanceGame);
        const QFileInfo runtime(gameRoot);
        // A shared Wither ZIP stores content separately from newly resolved local runtime files.
        static const QRegularExpression vanillaRuntime(QStringLiteral(R"(\Avanilla-runtime-[0-9a-f]{24}\z)"));
        const bool sharedVanilla=!forge && !fabric && vanillaRuntime.match(runtime.fileName()).hasMatch();
        if((!forge && !sharedVanilla && (!fabric || fabric->side!=FabricProfile::Side::Client)) || !target.isAbsolute() || target.fileName()!="game" ||
           (forge && !runtime.fileName().startsWith(forge->neo?"neoforge-runtime-":"forge-runtime-")) || target.absolutePath()!=runtime.absolutePath() ||
           !PackFiles::plainDirectoryTree(instanceGame))
            return failure(QStringLiteral("Папка импортированной сборки недоступна."));
        plan.workingDirectory=target.absoluteFilePath();
    }
    static const QRegularExpression mainClass(QStringLiteral(R"(\A[A-Za-z_$][A-Za-z0-9_$]*(\.[A-Za-z_$][A-Za-z0-9_$]*)+\z)"));
    plan.mainClass=data["mainClass"].toString();
    if(plan.mainClass.size()>256 || !mainClass.match(plan.mainClass).hasMatch())
        return failure(QStringLiteral("Некорректный главный класс Minecraft."));
    qint64 budget=PackReadiness::Budget;
    auto lastCheck=PackReadiness::Match;
    const auto verifyManaged=[&](const QString &path,qint64 size,const QString &digest,QByteArray *payload=nullptr){
        lastCheck=!PackReadiness::safeRelative(path) || !PackReadiness::sha1(digest) || size<0
            ? PackReadiness::Limit : PackReadiness::check(gameRoot,path,size,digest,budget,task,payload);
        return lastCheck==PackReadiness::Match;
    };
    const auto check=[&](const QString &path,const QJsonObject &item,QByteArray *payload=nullptr){
        return verifyManaged(path,item["size"].toInteger(-1),item["sha1"].toString(),payload);
    };
    const auto managedFailure=[&](const QString &text){
        auto failurePlan=failure(text);
        failurePlan.damagedManagedFiles=!task.cancelled() &&
            (lastCheck==PackReadiness::Missing || lastCheck==PackReadiness::Unreadable);
        return failurePlan;
    };
    QSet<QString> added,extractArchives;
    const auto library=[&](const QJsonObject &row,bool explicitNative){
        const auto path="libraries/"+row["path"].toString();
        if(!check(path,row)) return false;
        const auto full=game.filePath(path);
        if(explicitNative) extractArchives.insert(path);
        else if(!added.contains(path.toCaseFolded())) {added.insert(path.toCaseFolded()); plan.classpath.append(full);}
        return true;
    };
    const auto libraries=data["libraries"].toArray();
    if(!data["libraries"].isArray() || libraries.size()>1500) return failure(QStringLiteral("Некорректный список библиотек."));
    for(const auto &item:libraries) {
        bool active;
        const auto row=item.toObject();
        if(!item.isObject() || !readRules(row,os,arch,active))
            return failure(QStringLiteral("Некорректные правила платформы в метаданных лаунчера."));
        if(!active) continue;
        const auto d=row["downloads"].toObject();
        if(d.contains("artifact") && !library(d["artifact"].toObject(),false))
            return managedFailure(QStringLiteral("Нужная библиотека отсутствует или не прошла проверку."));
        if(row["natives"].toObject().contains(os)){
            lastCheck=PackReadiness::Match;
            const auto native=PackReadiness::nativeClassifier(row,os,arch);
            if(native.isEmpty() || !library(d["classifiers"].toObject()[native].toObject(),true))
                return managedFailure(QStringLiteral("Не найдена нативная библиотека для этой платформы."));
        }
    }
    if(!check(base+".jar",data["downloads"].toObject()["client"].toObject()))
        return managedFailure(QStringLiteral("Minecraft JAR отсутствует или повреждён."));
    static const QRegularExpression classicVersion(QStringLiteral(R"(\A1\.(8|9|10|11|12)(\.[0-9]{1,2})?\z)"));
    const bool classic=!data.contains("arguments") && (version=="1.7.10" || classicVersion.match(version).hasMatch()) &&
        !forge && !fabric && plan.mainClass=="net.minecraft.client.main.Main";
    const bool classicForge=forge && !forge->classicArguments.isEmpty();
    if((classic || classicForge) && localOnly)
        return failure(QStringLiteral("Для этого старого клиента пока доступен только запуск с профилем Microsoft."));
    if(localOnly && !OfflineLaunch::flags(game.filePath(base+".jar"),task))
        return failure(OfflineLaunch::unsupportedMessage());
    plan.localOnly=localOnly;
    if(fabric) {
        QString error;
        bool damagedLibrary=false;
        if(fabric->side!=FabricProfile::Side::Client || fabric->version!=version ||
           !FabricProfile::verify(gameRoot,*fabric,task,error,&damagedLibrary)) {
            auto result=failure(error.isEmpty()?QStringLiteral("%1 рассчитан на другую версию Minecraft.").arg(fabric->familyName()):error);
            result.damagedManagedFiles=damagedLibrary;
            return result;
        }
        for(const auto &library:fabric->libraries) {
            if(added.contains(library.path.toCaseFolded()))
                continue; // Exact path passed both official digest checks; add it only once.
            plan.classpath.append(game.filePath(library.path));
        }
        plan.mainClass=fabric->mainClass;
    }
    if(forge) {
        const auto coordinate=[](const QString &relative) {
            const auto parts=relative.split('/');
            return parts.size()>3 && parts.first()=="libraries" ? parts.mid(1,parts.size()-3).join('/').toCaseFolded():QString{};
        };
        QSet<QString> replaced;
        QStringList merged;
        const bool validProfile=classicForge ?
            !forge->neo && forge->mainClass=="net.minecraft.launchwrapper.Launch" &&
            ((version=="1.7.10" && forge->id=="1.7.10-Forge10.13.4.1614-1.7.10") ||
             (version=="1.12.2" && (forge->id=="1.12.2-forge-14.23.5.2859" || forge->id=="1.12.2-forge-14.23.5.2860"))) :
            forge->id.startsWith(forge->neo?QStringLiteral("neoforge-"):version+"-forge-") &&
            forge->mainClass=="cpw.mods.bootstraplauncher.BootstrapLauncher";
        if(!validProfile ||
           forge->libraries.isEmpty())
            return failure(QStringLiteral("Профиль запуска Forge не подходит к версии игры."));
        for(const auto &rel:forge->libraries) {
            const auto key=coordinate(rel);
            // Multiple variants of the same coordinate can be present in Forge's own pinned library list.
            if(key.isEmpty() || !PackReadiness::safeRelative(rel) || !rel.endsWith(".jar") ||
               !PackFiles::plainDirectoryTree(QFileInfo(game.filePath(rel)).absolutePath()))
                return failure(QStringLiteral("Некорректная библиотека Forge."));
            replaced.insert(key);
            merged.append(game.filePath(rel));
        }
        for(const auto &path:std::as_const(plan.classpath))
            if(!replaced.contains(coordinate(game.relativeFilePath(path)))) merged.append(path);
        plan.classpath=std::move(merged);
        plan.mainClass=forge->mainClass;
    }
    // The official client is still checked above and is required to prepare the
    // patched runtime. Running both JARs exports Minecraft packages twice.
    if(!forge || classicForge) plan.classpath.append(game.filePath(base+".jar"));
    const auto index=data["assetIndex"].toObject();
    const auto indexId=index["id"].toString();
    QByteArray payload;
    if(!WorldZip::safeName(indexId) || !check("assets/indexes/"+indexId+".json",index,&payload))
        return managedFailure(QStringLiteral("Индекс игровых ресурсов не прошёл проверку."));
    const auto assetIndex=QJsonDocument::fromJson(payload).object();
    const auto objectList=assetIndex["objects"];
    if(!objectList.isObject() || assetIndex["virtual"].toBool() || assetIndex["map_to_resources"].toBool())
        return failure(QStringLiteral("Этот профиль ресурсов пока не поддерживается."));
    const auto objects=objectList.toObject();
    QHash<QString,qint64> hashes;
    if(objects.size()>50000) return failure(QStringLiteral("Слишком много объектов ресурсов."));
    for(auto it=objects.begin();it!=objects.end();++it) {
        const auto item=it.value().toObject();
        const auto hash=item["hash"].toString();
        const auto size=item["size"].toInteger(-1);
        if(!PackReadiness::sha1(hash) || size<0 || (hashes.contains(hash) && hashes.value(hash)!=size))
            return failure(QStringLiteral("Некорректная запись ресурса."));
        if(hashes.contains(hash)) continue;
        hashes.insert(hash,size);
    }
    MojangAssetReceipt::Session assetSession(gameRoot);
    const auto verifyObjects=[&]() {
        for(auto it=hashes.cbegin();it!=hashes.cend();++it) {
            const auto &hash=it.key();
            const auto size=it.value();
            const auto fast=assetSession.check(gameRoot,hash,size,budget,task);
            if(fast) {
                lastCheck=*fast;
                if(lastCheck!=PackReadiness::Match) return false;
            } else if(!verifyManaged("assets/objects/"+hash.left(2)+"/"+hash,size,hash)) return false;
        }
        return true;
    };
    if(!verifyObjects()) return managedFailure(QStringLiteral("Не прошли проверку файлы игровых ресурсов."));
    if(assetSession.reused) {
        qInfo("Minecraft assets: reused %lld/%lld SHA-1 receipts backed by NTFS file identity and change time",
              static_cast<long long>(assetSession.reused),static_cast<long long>(hashes.size()));
    }
    plan.assets=int(hashes.size());
    plan.natives=std::make_shared<QTemporaryDir>(QDir(QFileInfo(gameRoot).absolutePath()).filePath(".natives-XXXXXX"));
    if(!plan.natives->isValid()) return failure(QStringLiteral("Не удалось создать временную папку платформенных библиотек."));
    QSet<QString> names;
    qint64 written=0;
    for(const auto &rel:extractArchives) {
        QFile jar(game.filePath(rel));
        WorldZip::Layout layout;
        if(!jar.open(QIODevice::ReadOnly) || !WorldZip::inspect(jar,layout,task,false) || layout.entries.size()>2048)
            return failure(QStringLiteral("Нативный архив не прошёл проверку."));
        for(const auto &entry:layout.entries) {
            if(entry.directory || entry.path.startsWith("META-INF/",Qt::CaseInsensitive)) continue;
            const auto leaf=entry.path.section('/',-1);
            if(!nativeBinary(leaf,os)) continue;
            const auto key=WorldZip::portableKey(leaf);
            if(names.contains(key) || entry.size==0 || entry.size>64*MiB || written+entry.size>256*MiB)
                return failure(QStringLiteral("Нативные библиотеки конфликтуют или слишком велики."));
            QFile out(plan.natives->filePath(leaf));
            if(!out.open(QIODevice::WriteOnly|QIODevice::NewOnly) || !WorldZip::extractFile(jar,out,entry,task,written) || !out.flush())
                return failure(QStringLiteral("Не удалось распаковать платформенную библиотеку."));
            out.close();
            if(os=="osx" && arch=="arm64" && !LocalJava::binary(QFileInfo(out)).contains(arch))
                return failure(QStringLiteral("Нативная библиотека %1 не поддерживает Apple Silicon (arm64). Требуется версия Minecraft или мода с поддержкой macOS arm64.").arg(leaf));
            names.insert(key);
            ++plan.nativeFiles;
        }
    }
    // Recent LWJGL versions provide platform jars as normal classpath artifacts;
    // just like WPF, Java loads their resource binaries from the verified jars.
    const auto args=data["arguments"].toObject();
    const auto officialGame=args["game"].toArray();
    plan.multiplayerQuickPlay=supportsQuickPlay(officialGame,"--quickPlayMultiplayer", "${quickPlayMultiplayer}","is_quick_play_multiplayer");
    plan.singleplayerQuickPlay=supportsQuickPlay(officialGame,"--quickPlaySingleplayer", "${quickPlaySingleplayer}","is_quick_play_singleplayer");
    plan.logQuickPlay=supportsQuickPlay(officialGame,"--quickPlayPath", "${quickPlayPath}","has_quick_plays_support");
    if(classic || classicForge) {
        if(classicForge) plan.game=forge->classicArguments;
        else if(!legacyReleaseArgs(data["minecraftArguments"],plan.game))
            return failure(QStringLiteral("Старый клиент Minecraft содержит неподдерживаемые параметры запуска."));
        plan.jvm={"-Djava.library.path=${natives_directory}","-cp","${classpath}"};
        if(os=="osx") plan.jvm.prepend("-XstartOnFirstThread");
    } else if(!textArgs(args["jvm"],os,arch,plan.jvm) || !textArgs(args["game"],os,arch,plan.game) || plan.game.isEmpty())
        return failure(QStringLiteral("Некорректные или неподдерживаемые параметры запуска."));
    if(fabric) plan.jvm.append(fabric->jvm);
    if(forge && !classicForge) {
        QStringList jvm, gameArgs;
        if(!textArgs(forge->arguments["jvm"],os,arch,jvm) || !textArgs(forge->arguments["game"],os,arch,gameArgs) ||
           gameArgs.count("--launchTarget")!=1 || gameArgs.value(gameArgs.indexOf("--launchTarget")+1)!="forgeclient" ||
           jvm.count("-p")!=1)
            return failure(QStringLiteral("Официальные аргументы Forge не распознаны."));
        const auto module=jvm.value(jvm.indexOf("-p")+1);
        const auto paths=module.split("${classpath_separator}");
        for(auto path:paths) {
            if(!path.startsWith("${library_directory}/"))
                return failure(QStringLiteral("Модуль Forge не относится к проверенному списку."));
            path.replace(0,QString("${library_directory}/").size(),"libraries/");
            if(!forge->libraries.contains(path)) return failure(QStringLiteral("Модуль Forge не относится к проверенному списку."));
        }
        plan.jvm.append(jvm);
        plan.game.append(gameArgs);
    }
    const auto javaPath=[&](const QString &p){return JavaGamePath::argument(plan.workingDirectory,p);};
    QStringList javaClasspath;
    for(const auto &item:std::as_const(plan.classpath)) {
        const auto relative=javaPath(item);
        if(relative.isEmpty()) return failure(QStringLiteral("\u0421\u0440\u0435\u0434\u0435 Java \u043d\u0435\u0434\u043e\u0441\u0442\u0443\u043f\u0435\u043d \u043f\u0443\u0442\u044c Minecraft."));
        javaClasspath.append(relative);
    }
    const auto javaGame=javaPath(plan.workingDirectory), javaAssets=javaPath(game.filePath("assets")),
        javaNatives=javaPath(plan.natives->path()), javaLibraries=javaPath(game.filePath("libraries"));
    if(javaGame.isEmpty() || javaAssets.isEmpty() || javaNatives.isEmpty() || javaLibraries.isEmpty())
        return failure(QStringLiteral("\u0421\u0440\u0435\u0434\u0435 Java \u043d\u0435\u0434\u043e\u0441\u0442\u0443\u043f\u0435\u043d \u043f\u0443\u0442\u044c Minecraft."));
    const auto log=data["logging"].toObject()["client"].toObject();
    if(!log.isEmpty()){
        const auto row=log["file"].toObject();
        const auto id=row["id"].toString();
        lastCheck=PackReadiness::Match;
        if(!WorldZip::safeName(id) || !check("assets/log_configs/"+id,row))
            return managedFailure(QStringLiteral("Конфигурация журнала Minecraft не прошла проверку."));
        const auto logPath=JavaGamePath::loggingFileUri(game.filePath("assets/log_configs/"+id));
        auto argument=log["argument"].toString();
        if(!argument.startsWith("-Dlog4j.configurationFile=") ||
           logPath.isEmpty() || !expand(argument,{{"path",logPath}},{}))
            return failure(QStringLiteral("Некорректный параметр журнала Minecraft."));
        plan.jvm.append(argument);
    }
    const QHash<QString,QString> fixed{{"game_directory",javaGame},{"version_name",forge?forge->id:fabric?fabric->id:version},
        {"assets_root",javaAssets},{"assets_index_name",indexId},{"game_assets",javaAssets},
        {"natives_directory",javaNatives},{"launcher_name","Wither"},{"launcher_version",QStringLiteral(WITHER_CC_VERSION)},
        {"classpath",javaClasspath.join(QDir::listSeparator())},{"classpath_separator",QString(QDir::listSeparator())},
        {"library_directory",javaLibraries},{"version_type","release"},{"user_type",localOnly?"legacy":"msa"},{"user_properties","{}"}};
    const QSet<QString> account{"auth_player_name","auth_uuid","auth_access_token","auth_session","auth_xuid","clientid"};
    for(auto &arg:plan.jvm) if(!expand(arg,fixed,{})) return failure(QStringLiteral("Не распознан аргумент Java."));
    for(auto &arg:plan.game) if(!expand(arg,fixed,account)) return failure(QStringLiteral("Не распознан аргумент Minecraft."));
    if(plan.jvm.isEmpty() || !plan.jvm.contains("-cp") || !plan.game.contains("${auth_access_token}"))
        return failure(QStringLiteral("Отсутствует classpath или параметр подтверждённого аккаунта."));
    plan.jvm.prepend(QString("-Xmx%1M").arg(memoryMiB));
    plan.environment=QProcessEnvironment::systemEnvironment();
    for(const auto &key:plan.environment.keys()) {
        const auto norm=key.toUpper();
        if(norm=="_JAVA_OPTIONS" || norm=="JAVA_TOOL_OPTIONS" || norm=="JDK_JAVA_OPTIONS" || norm=="CLASSPATH")
            plan.environment.remove(key);
    }
    JavaGamePath::selectRuntime(plan.environment,plan.javaExecutable);
    if(task.cancelled()) return failure(QStringLiteral("Подготовка запуска остановлена."));
    return plan;
}
