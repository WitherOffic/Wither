#pragma once
#include "packcontentfiles.h"
#include <QSysInfo>
#include "macappabi.h"
#ifdef Q_OS_MACOS
#include <sys/sysctl.h>
#endif

namespace PackReadiness {
constexpr qint64 Budget=4LL*1024*1024*1024;
constexpr int EntryCap=50000;
enum State { Match, Missing, Unreadable, Limit };
inline bool safeRelative(const QString &path) {
    if(path.size()>700) return false;
    const auto parts=path.split('/');
    return parts.size()<=24 && std::all_of(parts.cbegin(),parts.cend(),WorldZip::safeName);
}
inline bool sha1(const QString &value) {
    static const QRegularExpression hex(QStringLiteral("\\A[0-9a-f]{40}\\z"));
    return hex.match(value).hasMatch();
}
inline State check(const QString &root,const QString &rel,qint64 size,const QString &digest,qint64 &budget,
                   ContentTransfer &meter,QByteArray *payload=nullptr) {
    if(!safeRelative(rel) || !sha1(digest) || size<0) return Unreadable;
    if(meter.cancelled()) return Limit;
    const auto path=QDir(root).filePath(rel);
    const QFileInfo info(path);
    if(PackFiles::redirected(info)) return Unreadable;
    if(!info.exists()) return Missing;
    if(!info.isFile() || !PackFiles::plainDirectoryTree(info.absolutePath()) || info.size()!=size) return Unreadable;
    if(size>budget || (payload && size>16*1024*1024)) return Limit;
    budget-=size;
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)) return Unreadable;
    QCryptographicHash sum(QCryptographicHash::Sha1);
    QByteArray bytes(256*1024,Qt::Uninitialized);
    qint64 left=size;
    while(left>0) {
        if(meter.cancelled()) return Limit;
        const auto n=file.read(bytes.data(),qMin<qint64>(left,bytes.size()));
        if(n<=0) return Unreadable;
        sum.addData(QByteArrayView(bytes.constData(),n));
        if(payload) payload->append(bytes.constData(),n);
        left-=n;
    }
    const QFileInfo after(path);
    return file.atEnd() && after.isFile() && !PackFiles::redirected(after) && after.size()==size &&
        after.lastModified()==info.lastModified() && sum.result().toHex()==digest.toLatin1()?Match:Unreadable;
}
struct Count {
    int ok=0,missing=0,bad=0,skip=0;
    void add(State state) {
        if(state==Match) ++ok;
        else if(state==Missing) ++missing;
        else if(state==Unreadable) ++bad;
        else ++skip;
    }
    QVariantMap row(const QString &key,const QString &label) const {
        return {{"key",key},{"label",label},{"matched",ok},{"missing",missing},{"bad",bad},{"skipped",skip}};
    }
};

enum Applicability { Applies, OtherPlatform, UnknownRule };
inline QString hostOs() {
#if defined(Q_OS_WIN)
    return "windows";
#elif defined(Q_OS_MACOS)
    return "osx";
#elif defined(Q_OS_LINUX)
    return "linux";
#else
    return {};
#endif
}
inline QString canonicalArch(const QString &name) {
    if(name=="x86_64" || name=="x64" || name=="amd64") return "x86_64";
    if(name=="x86" || name=="i386" || name=="i686") return "x86";
    if(name=="arm64" || name=="aarch64") return "arm64";
    return {};
}
// Game artifacts normally follow macOS hardware. A proven translated Intel
// launcher keeps Java and natives together in the Intel ABI.
inline QString gameArchitectureForHost(const QString &build,bool mac,bool armHardware,bool translated) {
    return MacAppAbi::useArm(canonicalArch(build),mac,armHardware,translated) ? QStringLiteral("arm64") : canonicalArch(build);
}
inline bool macProcessTranslated() {
#ifdef Q_OS_MACOS
    int value=0;
    size_t bytes=sizeof(value);
    return sysctlbyname("sysctl.proc_translated",&value,&bytes,nullptr,0)==0 && bytes==sizeof(value) && value==1;
#else
    return false;
#endif
}
inline QString gameArchitecture() {
    const auto build=QSysInfo::buildCpuArchitecture();
#ifdef Q_OS_MACOS
    const auto flag=[](const char *name){
        int value=0;
        size_t bytes=sizeof(value);
        return sysctlbyname(name,&value,&bytes,nullptr,0)==0 && bytes==sizeof(value) && value==1;
    };
    static const bool translated=macProcessTranslated();
    static const bool armHardware=flag("hw.optional.arm64");
    return gameArchitectureForHost(build,true,armHardware,translated);
#else
    return gameArchitectureForHost(build,false,false,false);
#endif
}
// Unknown selectors are not evaluated; a regex or feature flag from a local manifest cannot run in this scan.
inline Applicability applicable(const QJsonObject &spec,const QString &os,const QString &arch) {
    if(!spec.contains("rules")) return Applies;
    if(!spec["rules"].isArray() || spec["rules"].toArray().size()>64) return UnknownRule;
    bool allowed=false;
    for(const auto &value:spec["rules"].toArray()) {
        const auto rule=value.toObject();
        const auto action=rule["action"].toString();
        if(action!="allow" && action!="disallow") return UnknownRule;
        if(rule.contains("os")) {
            if(!rule["os"].isObject()) return UnknownRule;
            const auto select=rule["os"].toObject();
            if(select.contains("name")) {
                if(!select["name"].isString() || select["name"].toString().isEmpty() || os.isEmpty()) return UnknownRule;
                if(select["name"].toString()!=os) continue;
            }
            if(select.contains("arch")) {
                const auto wanted=canonicalArch(select["arch"].toString());
                if(wanted.isEmpty() || arch.isEmpty()) return UnknownRule;
                if(wanted!=arch) continue;
            }
            for(auto it=select.begin();it!=select.end();++it) if(it.key()!="name" && it.key()!="arch") return UnknownRule;
        }
        for(auto it=rule.begin();it!=rule.end();++it) if(it.key()!="action" && it.key()!="os") return UnknownRule;
        allowed=action=="allow";
    }
    return allowed?Applies:OtherPlatform;
}

inline QString nativeClassifier(const QJsonObject &spec,const QString &os,const QString &arch) {
    auto classifier=spec["natives"].toObject()[os].toString();
    if(classifier.contains(QStringLiteral("$" "{arch}"))) {
        if(arch!="x86" && arch!="x86_64") return {};
        classifier.replace(QStringLiteral("$" "{arch}"),arch=="x86"?"32":"64");
    }
    if(os=="osx" && arch=="arm64" && !classifier.isEmpty() && !classifier.endsWith("-arm64")) {
        const auto candidate=classifier+"-arm64";
        if(spec["downloads"].toObject()["classifiers"].toObject().contains(candidate)) return candidate;
    }
    return classifier;
}

inline QJsonObject manifestFor(const QString &instance,const QString &version,const QString &loader,QString &notice,const QString &runtime={}) {
    const auto fail=[&](const QString &message){notice=message; return QJsonObject{};};
    if(!WorldZip::safeName(version)) return fail(QStringLiteral("Версия Minecraft не подходит для проверки."));
    if(loader.compare("Vanilla",Qt::CaseInsensitive)!=0)
        return fail(QStringLiteral("Проверка загрузчика %1 ещё не подключена.").arg(loader));
    if(instance.isEmpty() || !PackFiles::plainDirectoryTree(instance))
        return fail(QStringLiteral("Файлы игры в этой сборке ещё не подготовлены."));
    static const QRegularExpression sharedRuntimeName(QStringLiteral(R"(\A(?:vanilla|fabric|quilt|forge|neoforge)-runtime-[0-9a-f]{24}\z)"));
    const QFileInfo shared(runtime);
    if(!runtime.isEmpty() && (!shared.isAbsolute() || shared.absolutePath()!=QDir(instance).absolutePath() ||
       !sharedRuntimeName.match(shared.fileName()).hasMatch())) return fail(QStringLiteral("Недопустимый путь локального Minecraft."));
    const auto game=runtime.isEmpty()?QDir(instance).filePath("game"):runtime;
    if(!PackFiles::plainDirectoryTree(game))
        return fail(QStringLiteral("Папка игры пуста или недоступна."));
    const auto base="versions/"+version+"/"+version;
    const auto manifest=QDir(game).filePath(base+".json");
    QFile meta(manifest);
    const QFileInfo info(manifest);
    if(PackFiles::redirected(info) || (!info.exists() && !PackFiles::plainDirectoryTree(info.absolutePath())))
        return fail(QStringLiteral("Не найден локальный манифест версии Minecraft."));
    if(!info.exists()) return fail(QStringLiteral("Не найден локальный манифест версии Minecraft."));
    if(!info.isFile() || !PackFiles::plainDirectoryTree(info.absolutePath()) || info.size()>2*1024*1024 ||
       !meta.open(QIODevice::ReadOnly)) return fail(QStringLiteral("Манифест версии недоступен."));
    const auto raw=meta.read(2*1024*1024+1);
    const auto obj=QJsonDocument::fromJson(raw).object();
    if(raw.size()>2*1024*1024 || !meta.atEnd() || obj["id"].toString()!=version || obj.contains("inheritsFrom") ||
       !obj["downloads"].toObject()["client"].isObject() || !obj["assetIndex"].isObject() || !obj["libraries"].isArray())
        return fail(QStringLiteral("Манифест повреждён или относится к другой версии."));
    return obj;
}
struct LoaderProfile {
    QString path,notice,clientJar;
    QJsonObject data;
    State state=Unreadable;
};

inline QString mavenJar(const QString &coordinate) {
    if(coordinate.size()>350) return {};
    static const QRegularExpression part(QStringLiteral("\\A[A-Za-z0-9][A-Za-z0-9._+\\-]{0,99}\\z"));
    static const QRegularExpression groupPart(QStringLiteral("\\A[A-Za-z0-9_][A-Za-z0-9_\\-]{0,49}\\z"));
    const auto parts=coordinate.split(':');
    if(parts.size()!=3 && parts.size()!=4) return {};
    const auto group=parts.at(0).split('.');
    if(group.size()>12) return {};
    for(const auto &g:group) if(!groupPart.match(g).hasMatch()) return {};
    for(qsizetype i=1;i<parts.size();++i) if(!part.match(parts[i]).hasMatch() || !WorldZip::safeName(parts[i])) return {};
    const auto artifact=parts.at(1), version=parts.at(2);
    const auto rel=group.join('/')+"/"+artifact+"/"+version+"/"+artifact+"-"+version+
        (parts.size()==4?"-"+parts.at(3):QString{})+".jar";
    return safeRelative(rel)?rel:QString{};
}

inline QString loaderKind(const QString &loader) {
    if(loader.compare("Fabric",Qt::CaseInsensitive)==0) return "fabric";
    if(loader.compare("Quilt",Qt::CaseInsensitive)==0) return "quilt";
    if(loader.compare("Forge",Qt::CaseInsensitive)==0) return "forge";
    if(loader.compare("NeoForge",Qt::CaseInsensitive)==0) return "neoforge";
    return {};
}

inline bool exactGameArg(const QJsonArray &args,const QString &key,const QString &value) {
    if(args.size()>256) return false;
    int seen=0;
    for(qsizetype i=0;i<args.size();++i)
        if(args[i].toString()==key) {
            if(i+1==args.size() || args[i+1].toString()!=value) return false;
            ++seen;
        }
    return seen==1;
}

inline LoaderProfile readLoader(const QString &game,const QString &kind,const QString &version,const QString &build) {
    LoaderProfile out;
    static const QRegularExpression component(QStringLiteral("\\A[A-Za-z0-9][A-Za-z0-9._+\\-]{0,79}\\z"));
    if(!component.match(build).hasMatch() || !WorldZip::safeName(version)) {
        out.notice=QStringLiteral("Не задана точная версия загрузчика.");
        return out;
    }
    const auto forge=kind=="forge", neo=kind=="neoforge";
    const auto release=forge && build.startsWith(version+"-")?build.mid(version.size()+1):build;
    if(!component.match(release).hasMatch()) {
        out.notice=QStringLiteral("Не задана точная версия загрузчика.");
        return out;
    }
    const auto id=forge?version+"-forge-"+release:neo?"neoforge-"+release:kind+"-loader-"+release+"-"+version;
    out.path="versions/"+id+"/"+id+".json";
    if(!safeRelative(out.path)) {
        out.notice=QStringLiteral("Недопустимый путь профиля загрузчика.");
        return out;
    }
    const auto invalid=QStringLiteral("Локальный профиль загрузчика повреждён или относится к другой версии.");
    const auto absolute=QDir(game).filePath(out.path);
    const QFileInfo info(absolute);
    if(PackFiles::redirected(info)) {out.notice=invalid;return out;}
    if(!info.exists()) {
        out.state=Missing;
        out.notice=QStringLiteral("Локальный профиль загрузчика не найден.");
        return out;
    }
    QFile file(absolute);
    constexpr auto max=512*1024;
    if(!info.isFile() || !PackFiles::plainDirectoryTree(info.absolutePath()) || info.size()>max || !file.open(QIODevice::ReadOnly)) {
        out.notice=invalid;
        return out;
    }
    const auto raw=file.read(max+1);
    const auto parsed=QJsonDocument::fromJson(raw).object();
    const auto quilt=kind=="quilt";
    const auto ns=quilt?QStringLiteral("org.quiltmc.loader."):QStringLiteral("net.fabricmc.loader.");
    const auto entry=parsed["mainClass"].toString();
    const auto declared=parsed["libraries"].toArray();
    const auto self=(quilt?QStringLiteral("org.quiltmc:quilt-loader:"):QStringLiteral("net.fabricmc:fabric-loader:"))+build;
    int own=0;
    for(const auto &lib:declared) {
        const auto row=lib.toObject();
        if(row["name"].toString()==self && !row.contains("rules")) ++own;
    }
    bool family=(entry==ns+"impl.launch.knot.KnotClient" || entry==ns+"launch.knot.KnotClient") && own==1;
    QString generated;
    if(forge || neo) {
        const auto args=parsed["arguments"].toObject()["game"].toArray();
        const auto lib=forge?"net.minecraftforge:forge:"+version+"-"+release+":client"
                            :"net.neoforged:neoforge:"+release+":client";
        generated=mavenJar(lib);
        family=(entry=="cpw.mods.bootstraplauncher.BootstrapLauncher" || entry=="cpw.mods.modlauncher.Launcher")
            && exactGameArg(args,"--launchTarget","forgeclient")
            && exactGameArg(args,"--fml.mcVersion",version)
            && exactGameArg(args,forge?"--fml.forgeVersion":"--fml.neoForgeVersion",release)
            && !generated.isEmpty() && !declared.isEmpty();
    }
    if(raw.size()>max || !file.atEnd() || parsed["id"].toString()!=id || parsed["inheritsFrom"].toString()!=version ||
       declared.size()>512 || !family) {
        out.notice=invalid;
        return out;
    }
    out.state=Match;
    out.data=parsed;
    if(!generated.isEmpty()) out.clientJar="libraries/"+generated;
    return out;
}

inline int javaMajor(const QJsonObject &base,const QJsonObject &profile={}) {
    const auto source=profile.contains("javaVersion")?profile:base;
    const auto n=source["javaVersion"].toObject()["majorVersion"].toInt();
    return n>0 && n<=100?n:0;
}

inline State presentJar(const QString &game,const QString &rel,qint64 expected) {
    const QFileInfo info(QDir(game).filePath(rel));
    if(PackFiles::redirected(info)) return Unreadable;
    if(!info.exists()) return Missing;
    return info.isFile() && PackFiles::plainDirectoryTree(info.absolutePath()) && info.size()>0 &&
        (expected<0 || info.size()==expected)?Match:Unreadable;
}

inline QVariantMap scan(const QString &instance,const QString &version,const QString &loader,const QString &build,ContentTransfer &meter,const QString &runtime={}) {
    if(meter.cancelled()) return {};
    QString notice;
    const auto kind=loaderKind(loader);
    const auto obj=manifestFor(instance,version,kind.isEmpty()?loader:QStringLiteral("Vanilla"),notice,runtime);
    if(obj.isEmpty()) return {{"notice",notice}};
    const auto game=runtime.isEmpty()?QDir(instance).filePath("game"):runtime;
    const auto base="versions/"+version+"/"+version;
    const auto profile=kind.isEmpty()?LoaderProfile{}:readLoader(game,kind,version,build);
    qint64 budget=Budget;
    Count client,index,libraries,assets,natives;
    QVariantList issues;
    QStringList copyPaths,replacePaths;
    const auto copyable=[&](State state,const QString &rel,qint64 size,const QString &digest) {
        if(size<=0 || size>512LL*1024*1024 || !sha1(digest)) return;
        if(state==Missing && copyPaths.size()<60 && !copyPaths.contains(rel)) copyPaths.append(rel);
        if(state==Unreadable && replacePaths.size()<60 && !replacePaths.contains(rel)) {
            const QFileInfo current(QDir(game).filePath(rel));
            if(current.isFile() && current.size()<=512LL*1024*1024 && !PackFiles::redirected(current) &&
               PackFiles::plainDirectoryTree(current.absolutePath())) replacePaths.append(rel);
        }
    };
    int omitted=0;
    const auto issue=[&](State state,const QString &relative) {
        if(state==Match || state==Limit || !safeRelative(relative)) return;
        if(issues.size()>=60) {++omitted;return;}
        issues.append(QVariantMap{{"state",state==Missing?QStringLiteral("Нет файла"):QStringLiteral("Не совпал или не читается")},
                                   {"path",relative}});
    };
    const auto item=[&](const QString &file,const QJsonObject &spec,QByteArray *payload=nullptr) {
        const auto state=check(game,file,spec["size"].toInteger(-1),spec["sha1"].toString(),budget,meter,payload);
        issue(state,file);
        return state;
    };
    const auto clientMetadata=obj["downloads"].toObject()["client"].toObject();
    const auto clientState=item(base+".jar",clientMetadata);
    client.add(clientState);
    if(clientState==Unreadable) copyable(clientState,base+".jar",clientMetadata["size"].toInteger(-1),clientMetadata["sha1"].toString());
    const auto idx=obj["assetIndex"].toObject();
    const auto idxId=idx["id"].toString();
    QByteArray indexBytes;
    auto indexState=WorldZip::safeName(idxId)?item("assets/indexes/"+idxId+".json",idx,&indexBytes):Unreadable;
    const auto indexIntegrity=indexState;
    if(indexState==Match) {
        const auto parsed=QJsonDocument::fromJson(indexBytes).object();
        if(!parsed["objects"].isObject()) indexState=Unreadable;
        else {
            const auto objects=parsed["objects"].toObject();
            QSet<QString> hashes;
            for(auto it=objects.constBegin();it!=objects.constEnd();++it) {
                if(meter.cancelled()) return {};
                const auto row=it.value().toObject();
                const auto hash=row["hash"].toString();
                if(!sha1(hash)) {assets.add(Unreadable);continue;}
                const auto size=row["size"].toInteger(-1);
                const auto id=hash+":"+QString::number(size);
                if(hashes.contains(id)) continue;
                if(hashes.size()>=EntryCap) {assets.skip+=objects.size()-hashes.size();break;}
                hashes.insert(id);
                const auto path="assets/objects/"+hash.left(2)+"/"+hash;
                const auto state=check(game,path,size,hash,budget,meter);
                issue(state,path);
                copyable(state,path,size,hash);
                assets.add(state);
            }
        }
    }
    index.add(indexState);
    if(indexIntegrity==Unreadable && WorldZip::safeName(idxId) && idx["size"].toInteger(-1)<=16*1024*1024)
        copyable(indexState,"assets/indexes/"+idxId+".json",idx["size"].toInteger(-1),idx["sha1"].toString());
    const auto declared=obj["libraries"].toArray();
    QSet<QString> libPaths;
    const auto os=hostOs(), arch=gameArchitecture();
    for(qsizetype i=0;i<declared.size();++i) {
        if(meter.cancelled()) return {};
        if(i>=10000) {libraries.skip+=declared.size()-i;break;}
        const auto raw=declared.at(i).toObject();
        const auto downloads=raw["downloads"].toObject();
        const auto artifact=downloads["artifact"].toObject();
        const auto supported=applicable(raw,os,arch);
        if(supported!=Applies) {
            if(supported==UnknownRule) libraries.add(Limit);
            continue;
        }
        const auto library=[&](const QJsonObject &row,Count &count) {
            const auto rel=row["path"].toString();
            if(!safeRelative(rel)){count.add(Unreadable);return;}
            if(libPaths.contains(rel)){count.add(Limit);return;}
            libPaths.insert(rel);
            const auto path="libraries/"+rel;
            const auto state=item(path,row);
            copyable(state,path,row["size"].toInteger(-1),row["sha1"].toString());
            count.add(state);
        };
        if(!artifact.isEmpty()) library(artifact,libraries);
        if(raw.contains("natives")) {
            const auto classifier=nativeClassifier(raw,os,arch);
            if(classifier.isEmpty() && !raw["natives"].toObject()[os].toString().isEmpty()) natives.add(Limit);
            if(!classifier.isEmpty()) {
                const auto native=downloads["classifiers"].toObject()[classifier].toObject();
                if(native.isEmpty()) natives.add(Limit);
                else library(native,natives);
            }
        } else if(artifact.isEmpty()) libraries.add(Limit);
    }
    if(meter.cancelled()) return {};
    QVariantList rows{client.row("client",QStringLiteral("Клиентский JAR")),
                       libraries.row("libraries",QStringLiteral("Обычные библиотеки")),
                       index.row("index",QStringLiteral("Индекс ресурсов")),
                       assets.row("assets",QStringLiteral("Объекты ресурсов")),
                       natives.row("natives",QStringLiteral("Нативные архивы"))};
    if(!kind.isEmpty()) {
        Count profileCount, checkedJars, presentJars;
        profileCount.add(profile.state);
        issue(profile.state,profile.path);
        const auto profileLibraries=profile.data["libraries"].toArray();
        QSet<QString> visited;
        for(const auto &value:profileLibraries) {
            if(meter.cancelled()) return {};
            const auto spec=value.toObject();
            const auto rule=applicable(spec,os,arch);
            if(rule==OtherPlatform) continue;
            const auto dest=mavenJar(spec["name"].toString());
            if(rule==UnknownRule || spec.contains("natives") || spec["extract"].isObject()) {
                checkedJars.add(Limit);
                continue;
            }
            if(dest.isEmpty()) {checkedJars.add(Unreadable);continue;}
            const auto key=WorldZip::portableKey(dest);
            if(visited.contains(key)) {checkedJars.add(Limit);continue;}
            visited.insert(key);
            const auto rel="libraries/"+dest;
            const auto artifact=spec["downloads"].toObject()["artifact"].toObject();
            if((artifact.contains("path") && artifact["path"].toString()!=dest) ||
               (artifact.contains("sha1") && !sha1(artifact["sha1"].toString()))) {
                checkedJars.add(Unreadable);
                issue(Unreadable,rel);
                continue;
            }
            if(artifact.contains("sha1") && artifact["size"].toInteger(-1)>=0) {
                const auto state=item(rel,artifact);
                copyable(state,rel,artifact["size"].toInteger(-1),artifact["sha1"].toString());
                checkedJars.add(state);
            }
            else if(artifact.contains("sha1")) {
                checkedJars.add(Unreadable);
                issue(Unreadable,rel);
            } else {
                const auto state=presentJar(game,rel,artifact["size"].toInteger(-1));
                presentJars.add(state);
                issue(state,rel);
            }
        }
        rows.prepend(presentJars.row("loaderPresent",QStringLiteral("Библиотеки загрузчика: только наличие")));
        if(checkedJars.ok || checkedJars.missing || checkedJars.bad || checkedJars.skip)
            rows.prepend(checkedJars.row("loaderChecked",QStringLiteral("Библиотеки загрузчика: контрольные суммы")));
        if(!profile.clientJar.isEmpty()) {
            Count generated;
            const auto state=presentJar(game,profile.clientJar,-1);
            generated.add(state);
            issue(state,profile.clientJar);
            rows.prepend(generated.row("loaderClient",QStringLiteral("Изменённый клиент: только наличие")));
        }
        rows.prepend(profileCount.row("loaderProfile",QStringLiteral("Профиль %1 %2").arg(loader,build)));
    }
    const auto java=kind.isEmpty() || profile.state==Match?javaMajor(obj,profile.data):0;
    const auto limitation=QStringLiteral("Нативные архивы не распаковывались. Вход и запуск не проверялись. Правила с версией ОС или функциями пропущены.");
    const auto canCopy=[&](State state,const QJsonObject &spec,qint64 maxMb) {
        const auto size=spec["size"].toInteger(-1);
        return (kind.isEmpty() || profile.state==Match) && state==Missing && sha1(spec["sha1"].toString()) &&
            size>0 && size<=maxMb*1024*1024;
    };
    return {{"rows",rows},{"java",java},{"issues",issues},{"omitted",omitted},
        {"copyClient",canCopy(clientState,clientMetadata,512)},{"copyIndex",canCopy(indexState,idx,16)},
        {"copyPaths",kind.isEmpty() || profile.state==Match?copyPaths:QStringList{}},
        {"replacePaths",kind.isEmpty() || profile.state==Match?replacePaths:QStringList{}},
        {"clientPath",base+".jar"},{"indexPath","assets/indexes/"+idxId+".json"},
        {"platform",os+" "+arch},{"loaderNotice",profile.notice},{"notice",limitation}};
}
}
