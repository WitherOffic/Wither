#pragma once
#include "rawclientmetadata.h"
#include <QDirIterator>
#include <QBuffer>

namespace MrpackClientDependencies {
struct Mod {
    QHash<QString,QString> provides, needs, rulesAgainst;
    QString version;
};
inline bool modId(const QString &id) {
    static const QRegularExpression rule(R"(\A[a-z][a-z0-9_-]{1,63}\z)");
    return rule.match(id).hasMatch();
}
inline bool directJar(const QString &relative) {
    return relative.count('/')==1 && relative.section('/',0,0)=="mods" &&
        relative.endsWith(".jar",Qt::CaseInsensitive) && PackFiles::portableName(relative.section('/',1));
}
// Inspect only the bounded root metadata member; never load the JAR.
inline std::optional<Mod> read(const QString &path,bool withEmbedded=false) {
    const QFileInfo info(path);
    if(!info.isFile() || info.size()<22 || info.size()>64LL*1024*1024 ||
       PackFiles::redirected(info) || !PackFiles::plainDirectoryTree(info.absolutePath())) return {};
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)) return {};
    const std::array<QByteArray,1> names{"fabric.mod.json"};
    std::array<std::optional<ModMetadata::Member>,1> member;
    const auto at=ModMetadata::readMembers(file,names,member);
    if(at<0 || !member[0]) return {};
    const auto json=QJsonDocument::fromJson(ModMetadata::payload(file,names[0],*member[0],at)).object();
    const auto side=json.value("environment").toString();
    const auto id=json.value("id").toString();
    const auto ver=json.value("version").toString();
    if(json.value("schemaVersion").toInt()!=1 || !modId(id) || ver.isEmpty() || ver.size()>160 ||
       (json.contains("environment") && side!="*" && side!="client")) return {};
    Mod result;
    result.version=ver;
    result.provides.insert(id,ver);
    const auto aliases=json.value("provides");
    if(!aliases.isUndefined() && (!aliases.isArray() || aliases.toArray().size()>64)) return {};
    for(const auto &row:aliases.toArray()) {
        const auto alias=row.toString();
        if(!modId(alias)) return {};
        result.provides.insert(alias,ver);
    }
    for(const auto &field:{"depends","breaks","conflicts"}) {
        const auto rules=json.value(field);
        if(rules.isUndefined()) continue;
        if(!rules.isObject() || rules.toObject().size()>128) return {};
        const auto obj=rules.toObject();
        auto &target=QByteArrayView(field)=="depends"?result.needs:result.rulesAgainst;
        for(auto it=obj.constBegin();it!=obj.constEnd();++it) {
            if(!modId(it.key())) return {};
            const auto expr=RawClientMetadata::constraint(it.value());
            if(!expr) {
                if(QByteArrayView(field)!="depends") target.insert(it.key(),QStringLiteral("*"));
                else target.insert(it.key(),QString{});
            } else if(target.contains(it.key()) && target[it.key()]!=*expr) {
                // Both conflicts and breaks are conservative stop signals.
                target[it.key()]=QStringLiteral("*");
            } else target.insert(it.key(),*expr);
        }
    }

    if(withEmbedded) {
        // Fabric knows these modules from the already installed parent JAR.
        // Read its explicitly declared, bounded nested members in memory.
        // Do not infer modules from names or execute/extract the embedded JAR.
        const auto rows=json.value("jars").toArray();
        if(!rows.isEmpty() && rows.size()<=64) {
            std::array<QByteArray,64> embedded;
            std::array<std::optional<ModMetadata::Member>,64> nodes;
            QSet<QString> paths;
            bool valid=true;
            for(qsizetype i=0;i<rows.size();++i) {
                const auto path=rows.at(i).toObject().value("file").toString();
                const auto leaf=path.section('/',2,2);
                if(!path.startsWith("META-INF/jars/") || path.count('/')!=2 ||
                   !leaf.endsWith(".jar",Qt::CaseInsensitive) ||
                   !PackFiles::portableName(leaf) || paths.contains(path)) {valid=false;break;}
                paths.insert(path);
                embedded[i]=path.toUtf8();
            }
            const auto directory=valid?ModMetadata::readMembers(file,embedded,nodes):-1;
            qint64 budget=8*1024*1024;
            constexpr quint32 MaxEmbeddedJar=2*1024*1024; // e.g. verified embedded Cloth Config 4.16.91
            QSet<QString> ambiguous;
            if(directory>=0) for(qsizetype i=0;i<rows.size();++i) {
                if(!nodes[i] || nodes[i]->plain>budget || nodes[i]->plain>MaxEmbeddedJar) continue;
                budget-=nodes[i]->plain;
                auto bytes=ModMetadata::payload(file,embedded[i],*nodes[i],directory,MaxEmbeddedJar);
                if(bytes.isEmpty()) continue;
                QBuffer nested(&bytes);
                if(!nested.open(QIODevice::ReadOnly)) continue;
                std::array<std::optional<ModMetadata::Member>,1> exact;
                const auto nestedAt=ModMetadata::readMembers(nested,names,exact);
                if(nestedAt<0 || !exact[0]) continue;
                const auto m=QJsonDocument::fromJson(ModMetadata::payload(nested,names[0],*exact[0],nestedAt)).object();
                const auto id=m.value("id").toString(), version=m.value("version").toString();
                const auto side=m.value("environment").toString();
                if(m.value("schemaVersion").toInt()!=1 || !modId(id) || version.isEmpty() || version.size()>160 ||
                   id==json.value("id").toString() ||
                   (m.contains("environment") && side!="*" && side!="client") || ambiguous.contains(id)) continue;
                if(result.provides.contains(id) && result.provides.value(id)!=version) {
                    result.provides.remove(id);
                    ambiguous.insert(id);
                } else result.provides.insert(id,version);
            }
        }
    }
    return result;
}
inline bool matches(const QString &version,const QString &rule) {
    if(rule=="*") return !version.isEmpty();
    const auto core=version.section('+',0,0);
    const auto numeric=QVersionNumber::fromString(core);
    // Unsupported comparisons do not license a guess (including pre-releases).
    return !numeric.isNull() && numeric.toString()==core &&
        RawClientMetadata::expression(core,rule);
}
inline QHash<QString,QString> runtime(const QString &game,const QString &loader) {
    QHash<QString,QString> result{{"minecraft",game},{"fabricloader",loader}};
    // Fabric Loader has bundled MixinExtras since 0.15. Never offer a
    // separate installation just because it is not in the mods directory.
    // Unknown bundled versions are present but indeterminate, not a match
    // for a version constraint. Exact known versions come from official
    // verified artifacts, not comparison against the loader's version.
    const auto parsedLoader=QVersionNumber::fromString(loader);
    if(!parsedLoader.isNull() && parsedLoader.toString()==loader && parsedLoader>=QVersionNumber(0,15,0))
        result.insert("mixinextras",loader=="0.19.2"?QStringLiteral("0.5.4"):QString{});
    if(!RawClientMetadata::gameRelease(game)) return result;
    const auto v=QVersionNumber::fromString(game);
    int java=0;
    if(v.majorVersion()==1 && v>=QVersionNumber(1,18) && v<QVersionNumber(1,20,5)) java=17;
    else if(v.majorVersion()==1 && v>=QVersionNumber(1,20,5) && v<QVersionNumber(1,22)) java=21;
    if(java) result.insert("java",QString::number(java));
    return result;
}
using Versions=QHash<QString,QString>;
inline Versions installed(const QList<Mod> &mods,Versions current) {
    for(const auto &mod:mods)
        for(auto it=mod.provides.constBegin();it!=mod.provides.constEnd();++it)
            if(!current.contains(it.key())) current.insert(it.key(),it.value());
    return current;
}
inline bool hasMissing(const QList<Mod> &mods,const Versions &current) {
    for(const auto &mod:mods)
        for(auto it=mod.needs.constBegin();it!=mod.needs.constEnd();++it)
            if(!it.value().isEmpty() && !current.contains(it.key()) && it.key()!="java") return true;
    return false;
}

enum class DependencyState { Missing, InstalledCompatible, InstalledConflict, Uncertain };
inline DependencyState dependencyState(const QString &id,const QString &rule,const Versions &current) {
    if(id=="java" || rule.isEmpty()) return DependencyState::Uncertain;
    if(!current.contains(id)) return DependencyState::Missing;
    const auto version=current.value(id);
    if(rule=="*") return version.isEmpty()?DependencyState::Uncertain:DependencyState::InstalledCompatible;
    const auto core=version.section('+',0,0);
    const auto numeric=QVersionNumber::fromString(core);
    if(numeric.isNull() || numeric.toString()!=core) return DependencyState::Uncertain;
    bool understood=false;
    const auto fits=RawClientMetadata::expression(core,rule,&understood);
    return !understood?DependencyState::Uncertain:
        fits?DependencyState::InstalledCompatible:DependencyState::InstalledConflict;
}
inline QStringList conflictingIds(const QList<Mod> &mods,const Versions &current) {
    QStringList conflicts;
    for(const auto &mod:mods)
        for(auto it=mod.needs.cbegin();it!=mod.needs.cend();++it)
            if(it.key()!="minecraft" && it.key()!="fabricloader" &&
               dependencyState(it.key(),it.value(),current)==DependencyState::InstalledConflict) {
                auto rule=it.value();
                rule.replace(QChar(1),QStringLiteral(" / "));
                const auto label=QStringLiteral("%1 %2 (%3)").arg(it.key(),current.value(it.key()),rule).left(225);
                if(!conflicts.contains(label) && conflicts.size()<15) conflicts.append(label);
            }
    conflicts.sort();
    return conflicts;
}
inline QStringList missingIds(const QList<Mod> &mods,const Versions &current) {
    QStringList missing;
    for(const auto &mod:mods)
        for(auto it=mod.needs.constBegin();it!=mod.needs.constEnd();++it)
            if(dependencyState(it.key(),it.value(),current)==DependencyState::Missing &&
               !missing.contains(it.key())) missing.append(it.key());
    missing.sort();
    return missing;
}
inline bool canEnable(const Mod &candidate,const QList<Mod> &mods,const Versions &current) {
    bool helps=false;
    for(auto it=candidate.provides.constBegin();it!=candidate.provides.constEnd();++it) {
        if(current.contains(it.key())) return false; // Never replace an active provider.
        for(const auto &mod:mods) {
            if(mod.rulesAgainst.contains(it.key())) return false;
            if(!mod.needs.contains(it.key())) continue;
            if(!matches(it.value(),mod.needs.value(it.key()))) return false;
            helps=true;
        }
    }
    if(!helps) return false;
    for(auto it=candidate.needs.constBegin();it!=candidate.needs.constEnd();++it)
        if(!matches(current.value(it.key(),candidate.provides.value(it.key())),it.value())) return false;
    for(auto it=candidate.rulesAgainst.constBegin();it!=candidate.rulesAgainst.constEnd();++it)
        if(current.contains(it.key()) || candidate.provides.contains(it.key())) return false;
    return true;
}
inline QList<int> select(const QList<Mod> &base,const QList<Mod> &optional,const Versions &runtime) {
    auto mods=base;
    QList<int> selected;
    // Do not guess which provider was intended or auto-enable cycles.
    while(selected.size()<8) {
        const auto current=installed(mods,runtime);
        int next=-1;
        for(int i=0;i<optional.size();++i) {
            if(selected.contains(i) || !canEnable(optional.at(i),mods,current)) continue;
            bool ambiguous=false;
            const auto &ids=optional.at(i).provides;
            for(int j=0;j<optional.size();++j) {
                if(j==i || selected.contains(j) || !canEnable(optional.at(j),mods,current)) continue;
                for(auto it=ids.constBegin();it!=ids.constEnd();++it)
                    if(optional.at(j).provides.contains(it.key())) ambiguous=true;
            }
            if(!ambiguous) {next=i;break;}
        }
        if(next<0) break;
        selected.append(next);
        mods.append(optional.at(next));
    }
    return selected;
}

// Catalog candidates can reference each other. Plan a whole acyclic, compatible
// chain before enabling any member. Fail closed on competing providers.
inline QList<int> selectCatalog(const QList<Mod> &base,const QList<Mod> &available,const Versions &builtins) {
    if(base.size()>256 || available.size()>12) return {};
    QList<int> selected;
    const auto active=[&](const QList<int> &chosen) {
        auto mods=base;
        for(const auto i:chosen) mods.append(available.at(i));
        return mods;
    };
    const auto ensure=[&](auto &&self,const QString &id,const QString &range,QList<int> &trial,QSet<int> visiting)->bool {
        const auto mods=active(trial);
        const auto current=installed(mods,builtins);
        if(current.contains(id)) return matches(current.value(id),range);
        if(range.isEmpty() || id=="java" || visiting.size()>=8 || trial.size()>=8) return false;
        int pick=-1;
        for(int i=0;i<available.size();++i) {
            const auto &mod=available.at(i);
            if(!mod.provides.contains(id) || !matches(mod.provides.value(id),range)) continue;
            bool permitted=true;
            for(auto key=mod.provides.cbegin();key!=mod.provides.cend();++key) {
                if(current.contains(key.key())) {permitted=false;break;}
                for(const auto &installedMod:mods) {
                    if(installedMod.rulesAgainst.contains(key.key()) ||
                       (installedMod.needs.contains(key.key()) &&
                        !matches(key.value(),installedMod.needs.value(key.key())))) {permitted=false;break;}
                }
                if(!permitted) break;
            }
            if(!permitted) continue;
            for(auto key=mod.rulesAgainst.cbegin();key!=mod.rulesAgainst.cend();++key)
                if(current.contains(key.key()) || mod.provides.contains(key.key())) {permitted=false;break;}
            if(!permitted) continue;
            if(pick>=0) return false;
            pick=i;
        }
        if(pick<0 || visiting.contains(pick)) return false;
        visiting.insert(pick);
        const auto &mod=available.at(pick);
        auto needs=mod.needs.keys();
        needs.sort();
        for(const auto &dep:needs) {
            const auto rule=mod.needs.value(dep);
            if(mod.provides.contains(dep)) {
                if(!matches(mod.provides.value(dep),rule)) return false;
            } else if(!self(self,dep,rule,trial,visiting)) return false;
        }
        const auto after=active(trial);
        const auto installedAfter=installed(after,builtins);
        for(auto key=mod.provides.cbegin();key!=mod.provides.cend();++key) {
            if(installedAfter.contains(key.key())) return false;
            for(const auto &entry:after)
                if(entry.rulesAgainst.contains(key.key()) ||
                   (entry.needs.contains(key.key()) && !matches(key.value(),entry.needs.value(key.key())))) return false;
        }
        for(auto key=mod.rulesAgainst.cbegin();key!=mod.rulesAgainst.cend();++key)
            if(installedAfter.contains(key.key())) return false;
        if(trial.size()>=8) return false;
        trial.append(pick);
        return true;
    };
    const auto start=installed(base,builtins);
    for(const auto &root:base) {
        auto needs=root.needs.keys();
        needs.sort();
        for(const auto &id:needs) {
            if(start.contains(id) || root.needs.value(id).isEmpty()) continue;
            auto trial=selected;
            if(ensure(ensure,id,root.needs.value(id),trial,{})) selected=trial;
        }
    }
    return selected;
}

}
