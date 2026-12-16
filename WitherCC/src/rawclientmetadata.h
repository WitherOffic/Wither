#pragma once
#include "modmetadata.h"
#include "rawforgemetadata.h"
#include "worldzip.h"
#include <QScopeGuard>
#include <QBuffer>
#include <QTemporaryFile>
#include <QVersionNumber>
#include <algorithm>

namespace RawClientMetadata {
struct Hint { QString game,loader; QStringList loaderConstraints; };
struct Evidence {
    enum Status { None, Fabric, Forge, NeoForge, Conflict } status=None;
    QString gameAnchor;
    QString gameConstraint, loaderConstraint, apiTarget;
    QStringList forgeGameRanges, forgeLoaderRanges;
};
inline bool stable(const QString &value) {
    static const QRegularExpression rule(R"(\A(?:0|[1-9][0-9]{0,5})(?:\.(?:0|[1-9][0-9]{0,5})){1,3}\z)");
    return rule.match(value).hasMatch();
}
inline bool gameRelease(const QString &value) {
    const auto major=QVersionNumber::fromString(value).majorVersion();
    return stable(value) && (major==1 || major>=26) && value.count('.')<=2;
}
inline QStringList predicates(const QString &text) {
    if(text.isEmpty() || text.size()>240 || text.contains(QChar(0x0001))) return {};
    return text.split(QRegularExpression("\\s+"),Qt::SkipEmptyParts);
}
inline bool matchesTerm(const QString &version,const QString &token,bool *valid=nullptr) {
    if(valid) *valid=false;
    if(token=="*") {if(valid) *valid=true; return true;}
    // Fabric ignores valid SemVer build metadata when testing dependency versions.
    static const QRegularExpression tokenRule(
        R"(\A(>=|<=|>|<|=|~|\^)?((?:0|[1-9][0-9]{0,5})(?:\.(?:0|[1-9][0-9]{0,5})){0,3})(-(?:[A-Za-z0-9]+(?:\.[A-Za-z0-9]+)*)?)?(?:\+[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)*)?\z)");
    static const QRegularExpression wildcard(
        R"(\A((?:0|[1-9][0-9]{0,5})(?:\.(?:0|[1-9][0-9]{0,5})){0,2})\.(?:x|X|\*)\z)");
    const auto wc=wildcard.match(token);
    if(wc.hasMatch()) {
        if(valid) *valid=true;
        const auto prefix=wc.captured(1);
        return (version+".").startsWith(prefix+".");
    }
    const auto match=tokenRule.match(token);
    if(!match.hasMatch()) return false;
    const auto op=match.captured(1),value=match.captured(2);
    const bool pre=!match.captured(3).isEmpty();
    if(pre && (op.isEmpty() || op=="=")) return false;
    if(valid) *valid=true;
    const auto left=QVersionNumber::fromString(version), right=QVersionNumber::fromString(value);
    const int numeric=QVersionNumber::compare(left.normalized(),right.normalized());
    const int cmp=(pre && numeric==0) ? 1 : numeric;
    if(op==">=") return cmp>=0;
    if(op=="<=") return cmp<=0;
    if(op==">") return cmp>0;
    if(op=="<") return cmp<0;
    if(op=="~") return cmp>=0 && left.majorVersion()==right.majorVersion() && left.minorVersion()==right.minorVersion();
    if(op=="^") return cmp>=0 && left.majorVersion()==right.majorVersion() &&
        (right.majorVersion()!=0 || (left.minorVersion()==right.minorVersion() &&
            (right.minorVersion()!=0 || left.microVersion()==right.microVersion())));
    return cmp==0;
}
inline bool expression(const QString &version,const QString &encoded,bool *valid=nullptr) {
    if(valid) *valid=false;
    bool accepted=false;
    for(const auto &variant:encoded.split(QChar(1))) {
        const auto parts=predicates(variant);
        if(parts.isEmpty() || parts.size()>12) return false;
        bool branch=true;
        for(const auto &token:parts) {
            bool supported=false;
            const auto one=matchesTerm(version,token,&supported);
            if(!supported) return false;
            branch=branch && one;
        }
        accepted=accepted || branch;
    }
    if(valid) *valid=true;
    return accepted;
}
inline std::optional<QString> constraint(const QJsonValue &value) {
    if(value.isUndefined()) return QStringLiteral("*");
    QStringList rows;
    if(value.isString()) rows.append(value.toString());
    else if(value.isArray()) {
        if(value.toArray().isEmpty() || value.toArray().size()>12) return {};
        for(const auto &row:value.toArray()) {if(!row.isString()) return {};rows.append(row.toString());}
    } else return {};
    for(auto &row:rows) {
        row=row.simplified();
        if(predicates(row).isEmpty()) return {};
    }
    const auto encoded=rows.join(QChar(1));
    bool valid=false;
    expression("1.20.1",encoded,&valid);
    if(!valid) return {};
    return encoded;
}
inline QString exactGame(const QString &expr) {
    if(expr.contains(QChar(1))) return {};
    static const QRegularExpression exact(R"(\A=?([0-9]+\.[0-9]+(?:\.[0-9]+)?)\z)");
    for(const auto &term:predicates(expr)) {
        const auto m=exact.match(term.section('+',0,0));
        if(m.hasMatch() && gameRelease(m.captured(1))) return m.captured(1);
    }
    return {};
}
inline Evidence fabricMetadata(const QByteArray &bytes) {
    QJsonParseError error;
    auto parsed=QJsonDocument::fromJson(bytes,&error);
    if(error.error==QJsonParseError::IllegalUTF8String) {
        // Fabric's UTF-8 reader replaces bad bytes. Only tolerate replacement
        // in descriptive fields, never in names of keys or in launch metadata.
        parsed=QJsonDocument::fromJson(QString::fromUtf8(bytes).toUtf8(),&error);
        if(error.error!=QJsonParseError::NoError || !parsed.isObject()) return {Evidence::Conflict};
        const auto repaired=parsed.object();
        static const QSet<QString> descriptive{"name","description","authors","contributors","contact"};
        const auto bad=QString(QChar(0xfffd)).toUtf8();
        for(auto it=repaired.begin();it!=repaired.end();++it) {
            if(it.key().contains(QChar(0xfffd))) return {Evidence::Conflict};
            if(!descriptive.contains(it.key()) &&
               QJsonDocument(QJsonArray{it.value()}).toJson(QJsonDocument::Compact).contains(bad))
                return {Evidence::Conflict};
        }
    }
    const auto obj=parsed.object();
    const auto id=obj["id"].toString();
    static const QRegularExpression idPattern(R"(\A[a-z][a-z0-9_-]{1,63}\z)");
    if(obj["schemaVersion"].toInt(-1)!=1 || !idPattern.match(id).hasMatch() ||
       (obj.contains("depends") && !obj["depends"].isObject()) ||
       obj["environment"]=="server") return {Evidence::Conflict};
    const auto dep=obj["depends"].toObject();
    const auto game=constraint(dep.value("minecraft")),loader=constraint(dep.value("fabricloader"));
    if(!game || !loader || dep.contains("quilt_loader")) return {Evidence::Conflict};
    const auto anchor=exactGame(*game);
    QString apiTarget;
    static const QRegularExpression apiVersion(R"(\A[0-9]+(?:\.[0-9]+){1,3}\+([0-9]+\.[0-9]+(?:\.[0-9]+)?)\z)");
    if(id=="fabric-api") {
        const auto fromApi=apiVersion.match(obj["version"].toString()).captured(1);
        if(gameRelease(fromApi)) apiTarget=fromApi;
    }
    return {Evidence::Fabric,anchor,*game,*loader,apiTarget};
}
inline Evidence inspectJar(QFile &file) {
    const std::array<QByteArray,5> names{"fabric.mod.json","quilt.mod.json","META-INF/mods.toml",
                                        "META-INF/neoforge.mods.toml","mcmod.info"};
    std::array<std::optional<ModMetadata::Member>,5> members;
    const auto dir=ModMetadata::readMembers(file,names,members);
    if(dir<0) return {Evidence::Conflict};
    if(!members[0]) {
        if(members[1] || (!members[2] && !members[3] && members[4]) || (members[2] && members[3]))
            return {Evidence::Conflict};
        if(!members[2] && !members[3]) return {};
        const bool neo=members[3].has_value();
        const int index=neo?3:2;
        const auto forge=RawForgeMetadata::parse(ModMetadata::payload(file,names[index],*members[index],dir,128*1024),neo);
        if(forge.status==RawForgeMetadata::Evidence::Conflict) return {Evidence::Conflict};
        return {neo?Evidence::NeoForge:Evidence::Forge,{},{},{},{},forge.minecraft,forge.loader};
    }
    return fabricMetadata(ModMetadata::payload(file,names[0],*members[0],dir));
}
inline std::optional<Hint> infer(const QList<Evidence> &mods,const QString &labelledMinecraft={}) {
    Hint hint;
    auto family=Evidence::None;
    QStringList forgeGameRanges;
    for(const auto &mod:mods) {
        if(mod.status==Evidence::Conflict) return {};
        if(mod.status==Evidence::None) continue;
        if(family!=Evidence::None && family!=mod.status) return {};
        family=mod.status;
        if(family==Evidence::Forge || family==Evidence::NeoForge) {
            for(const auto &range:mod.forgeGameRanges) if(!forgeGameRanges.contains(range)) forgeGameRanges.append(range);
            for(const auto &range:mod.forgeLoaderRanges) if(!hint.loaderConstraints.contains(range)) hint.loaderConstraints.append(range);
        }
    }
    if(family==Evidence::Forge || family==Evidence::NeoForge) {
        for(const auto &text:forgeGameRanges) {
            const auto r=RawForgeMetadata::parseRange(text);
            if(!r) return {};
            if(!r->low || !r->high || !r->includeLow || !r->includeHigh ||
               RawForgeMetadata::compare(*r->low,*r->high)!=0 || r->low->prerelease) continue;
            const auto pinned=r->low->number.toString();
            if(!gameRelease(pinned) || (!hint.game.isEmpty() && hint.game!=pinned)) return {};
            hint.game=pinned;
        }
        if(!labelledMinecraft.isEmpty()) {
            if(!gameRelease(labelledMinecraft) || (!hint.game.isEmpty() && hint.game!=labelledMinecraft)) return {};
            hint.game=labelledMinecraft;
        }
        if(hint.game.isEmpty() || hint.loaderConstraints.isEmpty() || !RawForgeMetadata::matches(forgeGameRanges,hint.game)) return {};
        hint.loader=family==Evidence::Forge?"Forge":"NeoForge";
        return hint;
    }
    if(family!=Evidence::Fabric) return {};
    for(const auto &mod:mods) {
        if(mod.status==Evidence::Conflict) return {};
        if(mod.status!=Evidence::Fabric) continue;
        if(!mod.gameAnchor.isEmpty()) {
            if(!hint.game.isEmpty() && hint.game!=mod.gameAnchor) return {};
            hint.game=mod.gameAnchor;
        }
        if(!hint.loaderConstraints.contains(mod.loaderConstraint)) hint.loaderConstraints.append(mod.loaderConstraint);
    }
    if(hint.game.isEmpty()) {
        // API build target is a fallback hint, not stronger than an exact dependency
        // declared by a different mod. For example API built against 26.1.2 may allow 26.1.
        for(const auto &mod:mods) if(!mod.apiTarget.isEmpty()) {
            if(!hint.game.isEmpty() && hint.game!=mod.apiTarget) return {};
            hint.game=mod.apiTarget;
        }
    }
    if(hint.game.isEmpty()) return {};
    for(const auto &mod:mods)
        if(mod.status==Evidence::Fabric && !expression(hint.game,mod.gameConstraint)) return {};
    hint.loader="Fabric";
    return hint;
}
inline bool acceptsBuild(const Hint &hint,const QString &candidate) {
    if(!stable(candidate)) return false;
    if(hint.loader=="Forge" || hint.loader=="NeoForge") return RawForgeMetadata::matches(hint.loaderConstraints,candidate);
    if(hint.loader!="Fabric") return false;
    for(const auto &rule:hint.loaderConstraints) if(!expression(candidate,rule)) return false;
    return true;
}
inline QString candidateBuild(const Hint &hint) {
    QStringList candidates;
    for(const auto &rule:hint.loaderConstraints) {
        if(hint.loader=="Forge" || hint.loader=="NeoForge") {
            if(rule.startsWith('[')) {
                const auto lower=rule.sliced(1,rule.size()-2).section(',',0,0).trimmed();
                if(stable(lower) && !candidates.contains(lower)) candidates.append(lower);
            }
            continue;
        }
        if(rule.contains(QChar(1))) continue;
        for(auto term:predicates(rule)) {
            if(term.startsWith(">=")) term.remove(0,2);
            else if(term.startsWith('=')) term.remove(0,1);
            term=term.section('+',0,0);
            if(stable(term) && !candidates.contains(term)) candidates.append(term);
        }
    }
    std::sort(candidates.begin(),candidates.end(),[](const auto &a,const auto &b){
        return QVersionNumber::compare(QVersionNumber::fromString(a),QVersionNumber::fromString(b))<0;
    });
    for(const auto &candidate:candidates) if(acceptsBuild(hint,candidate)) return candidate;
    return {};
}
inline std::optional<QString> labelledGame(QFile &archive,const WorldZip::Layout &layout,
                                           const QString &prefix,ContentTransfer &meter) {
    // Only direct, well-known README paths and complete, labelled version lines.
    static const QRegularExpression label(QStringLiteral(
        R"(\A\s*(?:[-*]\s+)?(?:Версия Minecraft для сборки\s+|Minecraft\s*:\s*)([0-9]+(?:\.[0-9]+){1,2})\s*\z)"),
        QRegularExpression::CaseInsensitiveOption);
    QString chosen;
    for(const auto &entry:layout.entries) {
        if(meter.cancelled()) return {};
        if(entry.directory || !entry.path.startsWith(prefix) || entry.size==0 || entry.size>32*1024) continue;
        const auto leaf=entry.path.sliced(prefix.size()).toLower();
        if(leaf!="readme" && leaf!="readme.md" && leaf!="readme.txt") continue;
        QBuffer bytes;
        qint64 count=0;
        if(!bytes.open(QIODevice::WriteOnly) || !WorldZip::extract(archive,bytes,entry,meter,count)) return {};
        QStringDecoder decoder(QStringDecoder::Utf8);
        const QString text=decoder.decode(bytes.data());
        if(decoder.hasError()) continue;
        for(const auto &line:text.split('\n')) {
            const auto token=label.match(line).captured(1);
            if(token.isEmpty()) continue;
            if(!gameRelease(token) || (!chosen.isEmpty() && chosen!=token)) return {};
            chosen=token;
        }
    }
    return chosen;
}
inline std::optional<Hint> infer(QFile &archive,const WorldZip::Layout &layout,const QString &prefix,
                                 bool bareJars,ContentTransfer &meter) {
    constexpr qint64 maxJar=256LL*1024*1024,maxBytes=1024LL*1024*1024;
    const auto original=meter.copied.load();
    const auto restore=qScopeGuard([&]{meter.copied=original;});
    QList<Evidence> mods;
    qint64 total=0;
    for(const auto &entry:layout.entries) {
        if(meter.cancelled()) return {};
        if(entry.directory || !entry.path.startsWith(prefix)) continue;
        auto name=entry.path.sliced(prefix.size());
        if(!bareJars) {
            if(!name.startsWith("mods/")) continue;
            name.remove(0,5);
        }
        if(name.contains('/') || !name.endsWith(".jar",Qt::CaseInsensitive)) continue;
        if(mods.size()>=512 || entry.size<22 || entry.size>maxJar || entry.size>maxBytes-total) return {};
        total+=entry.size;
        QTemporaryFile nested;
        qint64 written=0;
        if(!nested.open() || !WorldZip::extract(archive,nested,entry,meter,written) ||
           written!=entry.size || !nested.flush()) return {};
        const auto evidence=inspectJar(nested);
        if(evidence.status==Evidence::Conflict) return {};
        mods.append(evidence);
    }
    const bool usesForge=std::any_of(mods.cbegin(),mods.cend(),[](const auto &mod){return mod.status==Evidence::Forge || mod.status==Evidence::NeoForge;});
    const auto labelled=usesForge?labelledGame(archive,layout,prefix,meter):std::optional<QString>{QString{}};
    return labelled?infer(mods,*labelled):std::nullopt;
}
}