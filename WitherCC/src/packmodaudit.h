#pragma once
#include "packcontentfiles.h"

namespace PackModAudit {
inline bool modId(const QString &id) {
    static const QRegularExpression allowed(QStringLiteral("\\A[a-z][a-z0-9_\\-]{1,63}\\z"));
    return allowed.match(id).hasMatch();
}

inline QStringList fromMetadata(const QByteArray &raw,int slot) {
    QStringList ids;
    const auto add=[&](const QString &id){if(modId(id) && !ids.contains(id) && ids.size()<64) ids.append(id);};
    if(raw.isEmpty()) return {};
    if(slot>=3) {
        auto source=QString::fromUtf8(raw);
        if(source.startsWith(QChar(0xfeff))) source.remove(0,1);
        static const QRegularExpression section(QStringLiteral("\\A\\[\\[\\s*mods\\s*\\]\\]\\z"));
        bool mod=false;
        for(const auto &line:ModMetadata::tomlLines(source)) {
            if(line.startsWith('[')) {mod=section.match(line).hasMatch();continue;}
            if(!mod) continue;
            const auto eq=line.indexOf('=');
            if(eq>=0 && line.first(eq).trimmed()=="modId") add(ModMetadata::tomlString(line.mid(eq+1).trimmed()));
        }
    } else {
        const auto json=QJsonDocument::fromJson(raw);
        if(slot==0) add(json.object()["id"].toString());
        if(slot==1) add(json.object()["quilt_loader"].toObject()["id"].toString());
        if(slot==2) {
            const auto mods=json.isArray()?json.array():json.object()["modList"].toArray();
            for(const auto &value:mods) add(value.toObject()["modid"].toString());
        }
    }
    return ids;
}

struct ClientDescriptor {
    QStringList provides, required;
    bool client=false, nested=false, limited=false;
    int skipped=0;
};
inline ClientDescriptor fabricDescriptor(const QByteArray &raw) {
    ClientDescriptor result;
    const auto json=QJsonDocument::fromJson(raw).object();
    const auto environment=json.value("environment").toString();
    if(json.value("schemaVersion").toInt()!=1 ||
       (json.contains("environment") && environment!="*" && environment!="client")) return result;
    result.client=true;
    result.nested=!json.value("jars").toArray().isEmpty();
    const auto add=[&](QStringList &target,const QString &id) {
        if(!modId(id) || target.contains(id)) return;
        if(target.size()>=64) result.limited=true;
        else target.append(id);
    };
    for(const auto &alias:json.value("provides").toArray()) add(result.provides,alias.toString());
    const auto dependencies=json.value("depends").toObject();
    for(auto it=dependencies.constBegin();it!=dependencies.constEnd();++it) {
        const auto range=it.value();
        const auto alternatives=range.toArray();
        if((!range.isString() || range.toString().trimmed().isEmpty()) &&
           (alternatives.isEmpty() || !std::all_of(alternatives.constBegin(),alternatives.constEnd(),
                [](const QJsonValue &v){return v.isString() && !v.toString().trimmed().isEmpty();}))) continue;
        if(it.key()=="minecraft" || it.key()=="fabricloader" || it.key()=="java") continue;
        add(result.required,it.key());
    }
    return result;
}

inline ClientDescriptor quiltDescriptor(const QByteArray &raw) {
    ClientDescriptor result;
    const auto json=QJsonDocument::fromJson(raw).object();
    const auto game=json.value("minecraft").toObject();
    const auto environment=game.contains("environment") ? game.value("environment").toString() :
        json.value("environment").toString("*");
    if(json.value("schema_version").toInt()!=1 || (environment!="*" && environment!="client")) return result;
    const auto mod=json.value("quilt_loader").toObject();
    result.client=true;
    result.nested=!mod.value("jars").toArray().isEmpty();
    const auto add=[&](QStringList &target,const QString &id) {
        if(!modId(id) || target.contains(id)) return;
        if(target.size()>=64) result.limited=true;
        else target.append(id);
    };
    for(const auto &item:mod.value("provides").toArray()) {
        const auto id=item.isString()?item.toString():item.toObject().value("id").toString();
        add(result.provides,id);
    }
    const auto dependencies=mod.value("depends");
    if(mod.contains("depends") && !dependencies.isArray()) ++result.skipped;
    const auto parts=dependencies.toArray();
    for(const auto &part:parts) {
        const auto fields=part.toObject();
        if(fields.value("optional").toBool()) continue;
        const auto side=fields.value("environment").toString("*");
        if(side=="dedicated_server" || side=="server") continue;
        const auto id=part.isString()?part.toString():fields.value("id").toString();
        if(id=="quilt_loader" || id=="minecraft" || id=="java" || id=="builtin:java") continue;
        bool outsideSubset=fields.contains("unless") ||
            (fields.contains("optional") && !fields.value("optional").isBool()) ||
            (fields.contains("environment") && !fields.value("environment").isString());
        for(auto it=fields.constBegin();it!=fields.constEnd();++it) {
            if(it.key()!="id" && it.key()!="versions" && it.key()!="reason" &&
               it.key()!="optional" && it.key()!="environment") outsideSubset=true;
        }
        if(!modId(id) || outsideSubset || (side!="*" && side!="client")) {++result.skipped;continue;}
        add(result.required,id);
    }
    return result;
}

// Read only the flat dependency arrays that belong to [[mods]] in the same JAR.
inline ClientDescriptor forgeDescriptor(const QByteArray &raw,const QStringList &owners,bool neo) {
    ClientDescriptor result;
    result.client=true;
    auto source=QString::fromUtf8(raw);
    if(source.startsWith(QChar(0xfeff))) source.remove(0,1);
    static const QRegularExpression table(QStringLiteral(
        "\\A\\[\\[\\s*dependencies\\s*\\.\\s*(?:([a-z][a-z0-9_\\-]{1,63})|\"([a-z][a-z0-9_\\-]{1,63})\"|'([a-z][a-z0-9_\\-]{1,63})')\\s*\\]\\]\\z"));
    bool inDependencies=false, duplicate=false;
    QHash<QString,QString> fields;
    const auto flush=[&] {
        if(!inDependencies || duplicate) return;
        const auto id=ModMetadata::tomlString(fields.value("modId"));
        const auto side=fields.contains("side")?ModMetadata::tomlString(fields.value("side")):QString("BOTH");
        if(side!="BOTH" && side!="CLIENT") return;
        const bool required=neo
            ? (!fields.contains("type") || ModMetadata::tomlString(fields.value("type"))=="required") &&
                !fields.contains("mandatory")
            : fields.value("mandatory")=="true" && !fields.contains("type");
        if(!required || !modId(id) || id=="minecraft" || id==(neo?"neoforge":"forge") ||
           result.required.contains(id)) return;
        if(result.required.size()<64) result.required.append(id);
        else result.limited=true;
    };
    for(const auto &line:ModMetadata::tomlLines(source)) {
        if(line.startsWith('[')) {
            flush();
            fields.clear();
            duplicate=false;
            const auto m=table.match(line);
            inDependencies=m.hasMatch() && (owners.contains(m.captured(1)) || owners.contains(m.captured(2)) ||
                                             owners.contains(m.captured(3)));
            continue;
        }
        if(!inDependencies) continue;
        const auto eq=line.indexOf('=');
        if(eq<0) continue;
        auto key=line.first(eq).trimmed();
        if(key.startsWith('"') || key.startsWith('\'')) key=ModMetadata::tomlString(key);
        if(key!="modId" && key!="side" && key!="type" && key!="mandatory") continue;
        if(fields.contains(key)) duplicate=true;
        fields.insert(key,line.mid(eq+1).trimmed());
    }
    flush();
    return result;
}

inline QStringList declaredIds(const QFileInfo &info,const QString &kind,ClientDescriptor &descriptor) {
    if(info.size()<22 || info.size()>512LL*1024*1024 || PackFiles::redirected(info) ||
       !PackFiles::plainDirectoryTree(info.absolutePath())) return {};
    QFile file(info.absoluteFilePath());
    if(!file.open(QIODevice::ReadOnly) || file.size()!=info.size()) return {};
    const std::array<QByteArray,6> names{"fabric.mod.json","quilt.mod.json","mcmod.info","META-INF/mods.toml","META-INF/neoforge.mods.toml","META-INF/jarjar/metadata.json"};
    std::array<std::optional<ModMetadata::Member>,6> entries;
    const auto position=ModMetadata::readMembers(file,names,entries);
    if(position<0) return {};
    const auto order=kind=="quilt"?QList<int>{1,0}:kind=="forge"?QList<int>{3,2}:kind=="neoforge"?QList<int>{4}:QList<int>{0};
    for(const auto type:order) {
        if(!entries[type]) continue;
        const auto raw=ModMetadata::payload(file,names[type],*entries[type],position);
        const auto ids=fromMetadata(raw,type);
        const QFileInfo after(info.absoluteFilePath());
        if(after.isFile() && !PackFiles::redirected(after) && after.size()==info.size() &&
           after.lastModified()==info.lastModified()) {
            if(!ids.isEmpty()) {
                if(type==0) descriptor=fabricDescriptor(raw);
                if(type==1) descriptor=quiltDescriptor(raw);
                if(type>=3) {
                    descriptor=forgeDescriptor(raw,ids,type==4);
                    descriptor.nested=entries[5].has_value();
                }
            }
            return ids;
        }
        return {};
    }
    return {};
}

inline QVariantMap scan(const QString &instance,const QString &loader,ContentTransfer &meter) {
    const auto kind=loader.toLower();
    if(kind!="fabric" && kind!="quilt" && kind!="forge" && kind!="neoforge")
        return {{"notice",QStringLiteral("Для этого загрузчика чтение идентификаторов пока не поддерживается.")}};
    const auto path=PackContentFiles::folder(instance,1,false);
    if(path.isEmpty()) return {{"notice",QStringLiteral("Локальная папка модов отсутствует или недоступна.")}};
    QDirIterator input(path,QDir::Files|QDir::Hidden|QDir::NoSymLinks);
    QMap<QString,QStringList> byId,required;
    QList<QFileInfo> inactive;
    QSet<QString> provided;
    int clientDescriptors=0,skippedRequirements=0;
    bool dependencyLimited=false,nested=false;
    QStringList unreadable;
    int checked=0,disabled=0,unknown=0,visited=0;
    bool limited=false;
    while(input.hasNext()) {
        if(meter.cancelled()) return {};
        if(visited++>=4000 || checked>=500) {limited=true;break;}
        input.next();
        const auto info=input.fileInfo();
        const auto leaf=info.fileName();
        if(!PackContentFiles::validLeaf(leaf) || PackFiles::redirected(info) || !PackContentFiles::isMod(leaf)) continue;
        if(leaf.endsWith(".jar.disabled",Qt::CaseInsensitive)) {
            ++disabled;
            if(inactive.size()<150) inactive.append(info);
            continue;
        }
        ++checked;
        ClientDescriptor descriptor;
        const auto ids=declaredIds(info,kind,descriptor);
        // mcmod.info IDs can be observed but legacy dependency syntax is not interpreted.
        if(descriptor.client || kind=="forge" || kind=="neoforge")
            for(const auto &id:ids) provided.insert(id);
        if(descriptor.client) {
            ++clientDescriptors;
            skippedRequirements+=descriptor.skipped;
            for(const auto &id:descriptor.provides) provided.insert(id);
            for(const auto &id:descriptor.required) required[id].append(leaf);
            dependencyLimited|=descriptor.limited;
            nested|=descriptor.nested;
        }
        if(ids.isEmpty()) {
            ++unknown;
            if(unreadable.size()<25) unreadable.append(leaf);
        } else {
            for(const auto &id:ids) byId[id].append(leaf);
        }
    }
    QVariantList duplicates;
    int groups=0;
    for(auto it=byId.constBegin();it!=byId.constEnd();++it) {
        if(it.value().size()<2) continue;
        ++groups;
        if(duplicates.size()<50) {
            auto files=it.value();
            files.sort(Qt::CaseInsensitive);
            duplicates.append(QVariantMap{{"id",it.key()},{"files",files.mid(0,12)},{"count",files.size()}});
        }
    }
    // Disabled JARs never satisfy dependencies. Read only enough metadata to hint
    // where an otherwise unresolved ID may already be available locally.
    QMap<QString,QStringList> inactiveProviders;
    QSet<QString> wanted;
    for(auto it=required.constBegin();it!=required.constEnd();++it)
        if(!provided.contains(it.key())) wanted.insert(it.key());
    if(!wanted.isEmpty()) {
        for(const auto &candidate:inactive) {
            if(meter.cancelled()) return {};
            ClientDescriptor descriptor;
            auto ids=declaredIds(candidate,kind,descriptor);
            if((kind=="fabric" || kind=="quilt") && !descriptor.client) continue;
            ids.append(descriptor.provides);
            ids.removeDuplicates();
            for(const auto &id:ids)
                if(wanted.contains(id)) inactiveProviders[id].append(candidate.fileName());
        }
    }
    QVariantList missing;
    int missingCount=0,disabledMatches=0;
    for(auto it=required.constBegin();it!=required.constEnd();++it) {
        if(meter.cancelled()) return {};
        if(provided.contains(it.key())) continue;
        ++missingCount;
        auto candidates=inactiveProviders.value(it.key());
        if(!candidates.isEmpty()) ++disabledMatches;
        if(missing.size()>=50) continue;
        candidates.sort(Qt::CaseInsensitive);
        auto files=it.value();
        files.sort(Qt::CaseInsensitive);
        missing.append(QVariantMap{{"id",it.key()},{"files",files.mid(0,12)},{"count",files.size()},
            {"disabledFiles",candidates.mid(0,3)},{"disabledCount",candidates.size()}});
    }
    return {{"checkDependencies",true},{"clientDescriptors",clientDescriptors},{"nested",nested},
        {"skippedRequirements",skippedRequirements},
        {"missingCount",missingCount},{"disabledMatches",disabledMatches},
        {"disabledLimited",!wanted.isEmpty() && disabled>inactive.size()},{"missingDependencies",missing},{"dependencyLimited",dependencyLimited},
        {"checked",checked},{"disabled",disabled},{"unknown",unknown},{"unknownFiles",unreadable},
        {"groups",groups},{"duplicates",duplicates},{"limited",limited}};
}
}
