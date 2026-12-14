#include "serverloader.h"
#include "worldzip.h"
#include "packreadiness.h"
#include "serverresources.h"
#include <QJsonDocument>
#include <QVersionNumber>

namespace ServerLoader {
namespace {
struct Family { QString name,base; };
const Family families[]={
    {"Forge","libraries/net/minecraftforge/forge"},
    {"NeoForge","libraries/net/neoforged/neoforge"}
};
constexpr int limit=128*1024;

bool safeRelative(const QString &name) {
    auto parts=name.split('/');
    return name.size()<=1024 && std::all_of(parts.cbegin(),parts.cend(),WorldZip::safeName);
}
bool regular(const QFileInfo &f) {
    return PackFiles::plainDirectoryTree(f.absolutePath()) && !PackFiles::redirected(f) && f.isFile();
}
bool read(const QDir &root,const QString &name,QByteArray &data) {
    const QFileInfo f(root.filePath(name));
    QFile file(f.absoluteFilePath());
    if(!regular(f) || f.size()>limit || !file.open(QIODevice::ReadOnly)) return false;
    data=file.read(limit+1);
    return file.error()==QFileDevice::NoError && file.atEnd() && data.size()==f.size();
}

int gameJava(const QString &game) {
    const auto v=QVersionNumber::fromString(game);
    if(v.majorVersion()>=26) return 25;
    if(v.majorVersion()!=1 || v.minorVersion()<17) return 0;
    if(v>=QVersionNumber(1,20,5)) return 21;
    return v.minorVersion()>=18?17:16;
}

QString resolve(const QDir &root,const QJsonObject &server,const QJsonObject &version,Plan &plan) {
    auto entry=QDir::fromNativeSeparators(server["Entry"].toString().trimmed());
    QJsonObject recipe;
    const auto managed=QStringLiteral(".wither-managed.json");
    const QFileInfo marker(root.filePath(managed));
    if(entry.isEmpty() && (PackFiles::redirected(marker) || marker.exists())) {
        QByteArray bytes;
        if(!read(root,managed,bytes) || (recipe=QJsonDocument::fromJson(bytes).object()).isEmpty() ||
           recipe["Loader"].toString().isEmpty() || recipe["Minecraft"].toString().isEmpty() ||
           recipe["LoaderVersion"].toString().isEmpty() || (recipe.contains("Entry") && !recipe["Entry"].isString()))
            return QStringLiteral("Не удалось прочитать .wither-managed.json.");
        entry=QDir::fromNativeSeparators(recipe["Entry"].toString());
    }
    const auto loader=server["Loader"].toString(recipe.value("Loader").toString(version["Loader"].toString()));
    const auto game=server["Minecraft"].toString(recipe.value("Minecraft").toString(version["Minecraft"].toString()));
    const auto build=server["LoaderVersion"].toString(recipe.value("LoaderVersion").toString(version["LoaderVersion"].toString()));
    for(const auto key:{"Loader","Minecraft","LoaderVersion"})
        if(server.contains(key) && (!server[key].isString() ||
           (recipe.contains(key) && recipe[key].toString().compare(server[key].toString(),Qt::CaseInsensitive)!=0)))
            return QStringLiteral("Метаданные сервера не согласованы с версией загрузчика.");
    if(!entry.isEmpty() && !safeRelative(entry)) return QStringLiteral("Недопустимый путь к файлу аргументов.");
    const auto leaf=entry.section('/',-1).toLower();
    if(!entry.isEmpty() && leaf!="win_args.txt" && leaf!="unix_args.txt")
        return QStringLiteral("Нужен серверный JAR либо win_args.txt или unix_args.txt загрузчика.");
    static const QRegularExpression forge(R"(\A([0-9]+(?:\.[0-9]+){1,2})-([0-9][a-zA-Z0-9._+-]{0,80})\z)");
    static const QRegularExpression neo(R"(\A(2[0-9]|[1-9][0-9]{2})\.([0-9]+)\.([0-9]+)[a-zA-Z0-9._+-]{0,60}\z)");
    for(const auto &family:families) {
        if(!loader.isEmpty() && family.name.compare(loader,Qt::CaseInsensitive)!=0) continue;
        const QDir base(root.filePath(family.base));
        if(!PackFiles::plainDirectoryTree(base.absolutePath())) continue;
        QStringList builds;
        if(!entry.isEmpty()) {
            if(entry.section('/',0,-3).compare(family.base,Qt::CaseInsensitive)!=0) continue;
            builds.append(entry.section('/',-2,-2));
        } else builds=base.entryList(QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks);
        for(const auto &folder:builds) {
            if(!WorldZip::safeName(folder)) continue;
            const bool isForge=family.name=="Forge";
            const auto m=(isForge?forge:neo).match(folder);
            if(!m.hasMatch()) continue;
            QString mc=m.captured(1),revision=m.captured(2);
            if(!isForge) {
                revision=folder;
                const bool calendar=m.captured(1).toInt()>=26;
                mc=calendar?m.captured(1)+"."+m.captured(2):"1."+m.captured(1);
                const auto patch=m.captured(calendar?3:2);
                if(patch!="0") mc+="."+patch;
            }
            if((!game.isEmpty() && game!=mc) || (!build.isEmpty() && build!=folder && build!=revision)) continue;
            const auto dir=family.base+"/"+folder+"/";
            if(!PackFiles::plainDirectoryTree(root.filePath(dir))) continue;
            const QFileInfo win(root.filePath(dir+"win_args.txt"));
            if(PackFiles::redirected(win)) return QStringLiteral("Ссылка вместо win_args.txt недопустима.");
            const auto file=dir+(win.exists()?"win_args.txt":"unix_args.txt");
            if(!regular(QFileInfo(root.filePath(file)))) {
                if(win.exists()) return QStringLiteral("Не удалось открыть win_args.txt.");
                continue;
            }
            if(!plan.entry.isEmpty()) return QStringLiteral("Найдено несколько сборок загрузчика. Укажи точный Entry.");
            plan.entry=file;
            plan.family=family.name;
            plan.game=mc;
            plan.build=revision;
        }
    }
    if(plan.entry.isEmpty()) return QStringLiteral("Не найден совместимый win_args.txt или unix_args.txt для Forge или NeoForge. Проверь Entry и версию загрузчика.");
    const int minimum=gameJava(plan.game);
    const int requested=server.contains("Java")?server["Java"].toInt(-1):0;
    const int manifest=PackReadiness::javaMajor(version);
    const int managedJava=recipe.contains("Java")?recipe["Java"].toInt(-1):0;
    if(!minimum || (version.contains("javaVersion") && !manifest) || managedJava<0 || managedJava>100)
        return QStringLiteral("Некорректные требования Java для загрузчика.");
    plan.java=requested?requested:std::max({minimum,manifest,managedJava});
    if(plan.java<minimum || plan.java>100)
        return QStringLiteral("Для Minecraft %1 требуется Java %2 или новее.").arg(plan.game).arg(minimum);
    return {};
}

// Installer files use simple quoted tokens and line comments. Unsupported
// Java escape syntax is rejected instead of being reinterpreted by the JVM.
bool tokens(QByteArray data,QStringList &out) {
    if(data.startsWith("\xef\xbb\xbf")) data.remove(0,3);
    for(const auto &raw:data.split('\n')) {
        const auto line=raw.trimmed();
        if(line.startsWith('#')) continue;
        char quote=0;
        QString word;
        for(char c:line) {
            if(!quote && c=='#') break;
            if(!quote && (c==' ' || c=='\t')) {
                if(!word.isEmpty()) out.append(word);
                word.clear();
            } else if(c=='"' || c=='\'') {
                if(!quote) quote=c;
                else if(quote==c) quote=0;
                else return false;
            } else {
                if(c<32 || c>126 || (quote && c=='\\') || c=='@' || c=='#') return false;
                word+=QLatin1Char(c);
            }
        }
        if(quote) return false;
        if(!word.isEmpty()) out.append(word);
        if(out.size()>4096) return false;
    }
    return true;
}

struct Heap { int min=0,max=0; };
bool jvmFlag(const QString &arg,Heap &heap) {
    static const QRegularExpression memory(R"(\A-Xm([sx])([1-9][0-9]{0,6})([mMgG])\z)");
    const auto m=memory.match(arg);
    if(m.hasMatch()) {
        int &field=m.captured(1)=="s"?heap.min:heap.max;
        const qint64 mib=m.captured(2).toLongLong()*(m.captured(3).toLower()=="g"?1024:1);
        if(field || mib>1048576) return false;
        field=int(mib);
        return true;
    }
    static const QRegularExpression tuning(R"(\A-XX:(?:[+-](?:UseG1GC|UseZGC|UseParallelGC|AlwaysPreTouch|DisableExplicitGC|ParallelRefProcEnabled|UnlockExperimentalVMOptions|UseStringDeduplication|PerfDisableSharedMem|UseNUMA|UseLargePages|G1UseAdaptiveIHOP)|(?:ActiveProcessorCount|MaxGCPauseMillis|G1[A-Za-z]+|InitiatingHeapOccupancyPercent|MaxTenuringThreshold|SurvivorRatio|ParallelGCThreads|ConcGCThreads)=[0-9]+[mMgG]?)\z)");
    return tuning.match(arg).hasMatch() || arg=="-server" || arg=="-ea" ||
           arg=="-Dfile.encoding=UTF-8" || arg=="-Djava.awt.headless=true" ||
           arg=="-Dlog4j2.formatMsgNoLookups=true";
}

QString inspectLibrary(const QDir &root,const QString &path,Plan &plan) {
    const auto parts=path.split('/');
    QString parent=root.absolutePath();
    for(int i=0;i<parts.size()-1;++i) {
        parent+="/"+parts[i];
        const QFileInfo dir(parent);
        if(PackFiles::redirected(dir) || (dir.exists() && !dir.isDir()))
            return QStringLiteral("Небезопасный каталог библиотеки %1.").arg(path);
    }
    const QFileInfo file(root.filePath(path));
    if(PackFiles::redirected(file) || (file.exists() && !regular(file)))
        return QStringLiteral("Недоступный путь библиотеки %1.").arg(path);
    if(!file.exists() && !plan.missing.contains(path)) plan.missing.append(path);
    return {};
}

QString paths(const QDir &root,QString &value,bool unixFile,Plan &plan) {
    if(!unixFile) value.replace('\\','/');
    auto entries=value.split(unixFile?':':';');
    if(entries.size()>4096) return QStringLiteral("Слишком много путей библиотек.");
    for(const auto &path:entries) {
        if(!safeRelative(path) || path.contains(';') || !path.startsWith("libraries/") ||
           !path.endsWith(".jar",Qt::CaseInsensitive)) return QStringLiteral("Недопустимый путь библиотеки загрузчика.");
        if(const auto problem=inspectLibrary(root,path,plan); !problem.isEmpty()) return problem;
    }
    value=entries.join(QDir::listSeparator());
    return {};
}

QString checkLoader(const QDir &root,Plan &plan,Heap &heap) {
    auto &args=plan.loader;
    const bool unixFile=plan.entry.endsWith("unix_args.txt");
    const auto bad=QStringLiteral("Некорректная команда загрузчика в %1.").arg(plan.entry);
    const QStringList pathKeys={"-p","--module-path","--upgrade-module-path","-cp","-classpath","--class-path","-DlegacyClassPath"};
    const QStringList moduleKeys={"--add-opens","--add-exports","--add-reads","--add-modules","--enable-native-access","--limit-modules"};
    const QStringList propertyKeys={"-DignoreList","-DmergeModules","-Djava.net.preferIPv6Addresses","-Djava.net.preferIPv4Stack",
                                    "-Dforge.logging.console.level","-Dforge.logging.markers","-DlibraryDirectory"};
    bool shim=false,main=false,modules=false;
    QSet<QString> neoEmptyProperties;
    int i=0;
    for(;i<args.size();++i) {
        const auto arg=args.at(i);
        if(arg=="cpw.mods.bootstraplauncher.BootstrapLauncher" || arg=="net.minecraftforge.bootstrap.ForgeBootstrap") {
            main=true;
            ++i;
            break;
        }
        if(arg=="-jar") {
            const auto jar="forge-"+plan.game+"-"+plan.build+"-shim.jar";
            if(plan.family!="Forge" || ++i>=args.size() || args.at(i)!=jar) return bad;
            if(const auto problem=inspectLibrary(root,jar,plan); !problem.isEmpty()) return problem;
            shim=true;
            ++i;
            break;
        }
        if(jvmFlag(arg,heap)) continue;
        if(plan.family=="NeoForge" && (arg=="-Dfml.pluginLayerLibraries=" || arg=="-Dfml.gameLayerLibraries=")) {
            if(neoEmptyProperties.contains(arg)) return bad;
            neoEmptyProperties.insert(arg);
            continue;
        }
        const auto key=arg.section('=',0,0);
        const bool inlineValue=arg.contains('=');
        if(key.startsWith("-D") && !inlineValue) return bad;
        if(!inlineValue && ++i>=args.size()) return bad;
        auto value=inlineValue?arg.mid(key.size()+1):args.at(i);
        if(value.isEmpty() || value.startsWith('-')) return bad;
        if(pathKeys.contains(key)) {
            modules|=key=="-p" || key=="--module-path";
            const auto error=paths(root,value,unixFile,plan);
            if(!error.isEmpty()) return error;
            args[i]=inlineValue?key+"="+value:value;
        } else if(value.contains('\\')) return bad;
        else if(propertyKeys.contains(key)) {
            if(key=="-DlibraryDirectory" && value!="libraries") return bad;
        } else if(!moduleKeys.contains(key)) return bad;
    }
    if(!main && !shim) return bad;
    QHash<QString,QString> options;
    static const QRegularExpression fml(R"(\A--fml\.[A-Za-z0-9]+\z)");
    static const QRegularExpression version(R"(\A[A-Za-z0-9][A-Za-z0-9._+-]{0,127}\z)");
    for(;i<args.size();++i) {
        const auto key=args.at(i);
        if(key=="nogui" || key=="--nogui") {
            if(plan.nogui) return bad;
            plan.nogui=true;
            continue;
        }
        if((key!="--launchTarget" && !fml.match(key).hasMatch()) || options.contains(key) ||
           ++i>=args.size() || !version.match(args.at(i)).hasMatch()) return bad;
        options.insert(key,args.at(i));
    }
    const auto target=options.value("--launchTarget");
    const bool forge=plan.family=="Forge";
    if(!shim || options.contains("--launchTarget")) {
        // Earlier NeoForge server packs still declare the Forge launch target.
        if(target!="forgeserver" && target!="forge_server" && (forge || target!="neoforgeserver"))
            return QStringLiteral("Неверная серверная цель --launchTarget для %1.").arg(plan.family);
    }
    const QString flag=forge?"--fml.forgeVersion":"--fml.neoForgeVersion";
    if(options.value("--fml.mcVersion",plan.game)!=plan.game || options.value(flag,plan.build)!=plan.build ||
       options.contains(forge?"--fml.neoForgeVersion":"--fml.forgeVersion"))
        return QStringLiteral("Версии Minecraft и %1 не совпадают с путём загрузчика.").arg(plan.family);
    plan.exactBuild=shim || (modules && options.contains("--fml.mcVersion") && options.contains(flag));
    return {};
}
}

QString prepare(const QDir &root,const QJsonObject &server,const QJsonObject &version,Plan &plan,bool collectMissing) {
    plan=Plan{};
    if(const auto problem=resolve(root,server,version,plan); !problem.isEmpty()) return problem;
    const QString user="user_jvm_args.txt";
    const QFileInfo f(root.filePath(user));
    QByteArray data;
    Heap personal,loader;
    if(PackFiles::redirected(f) || f.exists()) {
        if(!read(root,user,data) || !tokens(data,plan.user))
            return QStringLiteral("Не удалось безопасно прочитать user_jvm_args.txt.");
        plan.userHash=QCryptographicHash::hash(data,QCryptographicHash::Sha256);
        for(const auto &arg:plan.user)
            if(!jvmFlag(arg,personal)) return QStringLiteral("Неподдерживаемый параметр в user_jvm_args.txt.");
    }
    if(!read(root,plan.entry,data) || !tokens(data,plan.loader))
        return QStringLiteral("Не удалось безопасно прочитать %1.").arg(plan.entry);
    plan.argumentsHash=QCryptographicHash::hash(data,QCryptographicHash::Sha256);
    if(const auto problem=checkLoader(root,plan,loader); !problem.isEmpty()) return problem;
    const int min=server["MinRam"].toInt(),max=server["MaxRam"].toInt();
    if((loader.min && min && min!=loader.min) || (loader.max && max && max!=loader.max))
        return QStringLiteral("Значения Xms или Xmx в файле загрузчика конфликтуют с настройками сервера.");
    const auto low=loader.min?loader.min:(min?min:personal.min);
    const auto high=loader.max?loader.max:(max?max:personal.max);
    if(high && low>high) return QStringLiteral("Итоговое значение Xms превышает Xmx.");
    const int memoryLimit=LauncherMemory::safeLimitMiB();
    if(!ServerResources::withinMemoryLimit(low,high,memoryLimit))
        return QStringLiteral("Настройки Java загрузчика превышают лимит %1 МБ на этом ПК.").arg(memoryLimit);
    if(!plan.missing.isEmpty()) {
        if(!collectMissing) return QStringLiteral("Не найдена библиотека %1.").arg(plan.missing.first());
        if(!plan.exactBuild) return QStringLiteral("Для восстановления %1 нужна точная версия загрузчика и Minecraft.").arg(plan.missing.first());
    }
    return {};
}

bool Plan::write(const QTemporaryDir &folder,QStringList &command) const {
    // Each token is quoted separately. The parser excludes quotes, backslashes,
    // @-references and controls so Java cannot reinterpret token boundaries.
    auto snapshot=[&](const QStringList &args,const QString &leaf) {
        QFile file(folder.filePath(leaf));
        if(!file.open(QIODevice::NewOnly|QIODevice::WriteOnly)) return QString{};
        const auto bytes=("\""+args.join("\"\n\"")+"\"\n").toLatin1();
        if(file.write(bytes)!=bytes.size() || !file.flush()) return QString{};
        return "@"+file.fileName();
    };
    if(!folder.isValid()) return false;
    if(!user.isEmpty()) {
        const auto ref=snapshot(user,"user_jvm_args.txt");
        if(ref.isEmpty()) return false;
        command.prepend(ref);
    }
    const auto ref=snapshot(loader,"win_args.txt");
    if(ref.isEmpty()) return false;
    command.append(ref);
    if(!nogui) command.append("nogui");
    return true;
}
}
