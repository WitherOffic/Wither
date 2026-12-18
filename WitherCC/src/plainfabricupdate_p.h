#pragma once
#include "mrpackclientdependencies.h"
namespace PlainFabricUpdate {
using Mod=MrpackClientDependencies::Mod;
struct Budget { qint64 bytes=24*1024*1024; int nodes=64; };
inline std::optional<Mod> readDeclared(QIODevice &f,Budget &budget,int depth) {
    if(depth>4 || --budget.nodes<0) return {};
    if(f.size()<22 || f.size()>64LL*1024*1024) return {};
    const std::array<QByteArray,1> names{"fabric.mod.json"};
    std::array<std::optional<ModMetadata::Member>,1> member;
    const auto at=ModMetadata::readMembers(f,names,member);
    if(at<0 || !member[0]) return {};
    const auto doc=QJsonDocument::fromJson(ModMetadata::payload(f,names[0],*member[0],at));
    if(!doc.isObject()) return {};
    const auto j=doc.object();
    const auto id=j.value("id").toString(), version=j.value("version").toString();
    if(j.value("schemaVersion").toInt()!=1 || !MrpackClientDependencies::modId(id) ||
       version.isEmpty() || version.size()>160 ||
       (j.contains("environment") && j.value("environment")!="*" && j.value("environment")!="client")) return {};
    Mod result; result.version=version; result.provides.insert(id,version);
    const auto aliases=j.value("provides");
    if(!aliases.isUndefined() && (!aliases.isArray() || aliases.toArray().size()>64)) return {};
    for(const auto &row:aliases.toArray()) {
        const auto alias=row.toString();
        if(!MrpackClientDependencies::modId(alias) || result.provides.contains(alias)) return {};
        result.provides.insert(alias,version);
    }
    for(const auto &field:{"depends","breaks","conflicts"}) {
        const auto raw=j.value(field);
        if(raw.isUndefined()) continue;
        const auto o=raw.toObject();
        if(!raw.isObject() || o.size()>128) return {};
        auto &target=QByteArrayView(field)=="depends"?result.needs:result.rulesAgainst;
        for(auto it=o.constBegin();it!=o.constEnd();++it) {
            const auto expr=RawClientMetadata::constraint(it.value());
            if(!expr || expr->isEmpty() || !MrpackClientDependencies::modId(it.key()) ||
               (target.contains(it.key()) && target[it.key()]!=*expr)) return {};
            target[it.key()]=*expr;
        }
    }
    const auto declared=j.value("jars");
    if(!declared.isUndefined()) {
        const auto rows=declared.toArray();
        if(!declared.isArray() || rows.size()>24) return {};
        std::array<QByteArray,24> files;
        std::array<std::optional<ModMetadata::Member>,24> members;
        QSet<QString> seen;
        for(qsizetype i=0;i<rows.size();++i) {
            const auto o=rows.at(i).toObject();
            const auto path=o.value("file").toString();
            const auto leaf=path.section('/',2);
            if(o.size()!=1 || !path.startsWith("META-INF/jars/") || path.count('/')!=2 ||
               !leaf.endsWith(".jar",Qt::CaseSensitive) || !PackFiles::portableName(leaf) ||
               seen.contains(path.toCaseFolded())) return {};
            files[i]=path.toUtf8();
            seen.insert(path.toCaseFolded());
        }
        if(!rows.isEmpty()) {
            const auto directory=ModMetadata::readMembers(f,files,members);
            if(directory<0) return {};
            constexpr quint32 MaxNested=8*1024*1024;
            const auto addRules=[](auto &to,const auto &from) {
                for(auto it=from.cbegin();it!=from.cend();++it) {
                    if(to.contains(it.key()) && to.value(it.key())!=it.value()) return false;
                    to.insert(it.key(),it.value());
                }
                return true;
            };
            for(qsizetype i=0;i<rows.size();++i) {
                if(!members[i] || members[i]->plain>MaxNested || members[i]->plain>budget.bytes) return {};
                budget.bytes-=members[i]->plain;
                auto bytes=ModMetadata::payload(f,files[i],*members[i],directory,MaxNested);
                if(bytes.isEmpty()) return {};
                QBuffer nested(&bytes);
                if(!nested.open(QIODevice::ReadOnly)) return {};
                const auto mod=readDeclared(nested,budget,depth+1);
                if(!mod) return {};
                // Multiple candidate providers require Fabric's full selection algorithm.
                // Do not infer the selected version or a provider from a filename.
                for(auto it=mod->provides.cbegin();it!=mod->provides.cend();++it) {
                    if(result.provides.contains(it.key())) return {};
                    result.provides.insert(it.key(),it.value());
                }
                if(!addRules(result.needs,mod->needs) || !addRules(result.rulesAgainst,mod->rulesAgainst)) return {};
            }
        }
    }
    return result;
}
inline std::optional<Mod> read(QIODevice &f) {
    Budget budget;
    return readDeclared(f,budget,0);
}
inline QString validate(const QMap<QString,Mod> &before,const QMap<QString,Mod> &after,const QSet<QString> &updated) {
    using namespace MrpackClientDependencies;
    Versions oldIds, ids;
    QHash<QString,QString> oldOwners, owners;
    const auto collect=[](const QMap<QString,Mod> &mods, Versions &out, QHash<QString,QString> &owner) {
        for(auto it=mods.cbegin();it!=mods.cend();++it)
            for(auto p=it->provides.cbegin();p!=it->provides.cend();++p) {
                if(out.contains(p.key()) || p.key()=="java" || p.key()=="minecraft" || p.key()=="fabricloader") return it.key();
                out.insert(p.key(),p.value()); owner.insert(p.key(),it.key());
            }
        return QString{};
    };
    if(const auto problem=collect(before,oldIds,oldOwners); !problem.isEmpty()) return problem;
    if(const auto problem=collect(after,ids,owners); !problem.isEmpty()) return problem;
    for(auto it=after.cbegin();it!=after.cend();++it) {
        const auto relevant=[&](const QString &id) {
            return updated.contains(it.key()) || oldIds.value(id)!=ids.value(id) || oldOwners.value(id)!=owners.value(id);
        };
        for(auto rule=it->needs.cbegin();rule!=it->needs.cend();++rule) {
            if(rule.key()=="java" || rule.key()=="minecraft" || rule.key()=="fabricloader") {
                if(updated.contains(it.key()) && before.value(it.key()).needs.value(rule.key())!=rule.value()) return it.key();
                continue;
            }
            if(relevant(rule.key()) && dependencyState(rule.key(),rule.value(),ids)!=DependencyState::InstalledCompatible)
                return it.key();
        }
        for(auto rule=it->rulesAgainst.cbegin();rule!=it->rulesAgainst.cend();++rule) {
            if(rule.key()=="java" || rule.key()=="minecraft" || rule.key()=="fabricloader") {
                if(updated.contains(it.key()) && before.value(it.key()).rulesAgainst.value(rule.key())!=rule.value()) return it.key();
                continue;
            }
            if(relevant(rule.key()) && ids.contains(rule.key()) &&
               dependencyState(rule.key(),rule.value(),ids)!=DependencyState::InstalledConflict) return it.key();
        }
    }
    return {};
}
} // namespace PlainFabricUpdate
