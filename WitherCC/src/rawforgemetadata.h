#pragma once
#include "modmetadata.h"
#include <QRegularExpression>
#include <QVersionNumber>
#include <QSet>
#include <optional>

namespace RawForgeMetadata {
struct Version {
    QVersionNumber number;
    bool prerelease=false;
};
inline std::optional<Version> version(const QString &text,bool prerelease) {
    static const QRegularExpression allowed(R"(\A((?:0|[1-9][0-9]{0,5})(?:\.(?:0|[1-9][0-9]{0,5})){0,3})(-(?:alpha|beta|rc|snapshot|pre)(?:[.-]?[0-9]{1,6})?)?\z)",
        QRegularExpression::CaseInsensitiveOption);
    const auto m=allowed.match(text);
    if(!m.hasMatch() || (!prerelease && !m.captured(2).isEmpty()))return {};
    return Version{QVersionNumber::fromString(m.captured(1)).normalized(),!m.captured(2).isEmpty()};
}
inline int compare(const Version &a,const Version &b) {
    const auto c=QVersionNumber::compare(a.number,b.number);
    return c?c:int(b.prerelease)-int(a.prerelease);
}
struct Interval {std::optional<Version> low,high;bool includeLow=false,includeHigh=false;};
inline std::optional<Interval> parseRange(const QString &text) {
    if(text.size()<3 || text.size()>120 || !(text.startsWith('[')||text.startsWith('(')) ||
       !(text.endsWith(']')||text.endsWith(')')))return {};
    const auto body=text.sliced(1,text.size()-2);
    const auto n=body.count(',');
    if(!n){
        const auto v=version(body.trimmed(),false);
        if(!v || !text.startsWith('[') || !text.endsWith(']'))return {};
        return Interval{v,v,true,true};
    }
    if(n!=1)return {}; // Maven unions need an exact parser; do not broaden them.
    const auto left=body.section(',',0,0).trimmed(),right=body.section(',',1,1).trimmed();
    const auto low=left.isEmpty()?std::optional<Version>{}:version(left,true);
    const auto high=right.isEmpty()?std::optional<Version>{}:version(right,true);
    const bool includeLow=text.startsWith('['),includeHigh=text.endsWith(']');
    if((!low && !left.isEmpty()) || (!high && !right.isEmpty()) || (!low && includeLow) || (!high && includeHigh) ||
       (!low && !high)) return {};
    if(low && high){
        const auto cmp=compare(*low,*high);
        // Unknown ordering of two prerelease suffixes is not inferred.
        if((low->prerelease && high->prerelease && cmp==0) || cmp>0 || (cmp==0 && !(includeLow && includeHigh)))return {};
    }
    return Interval{low,high,includeLow,includeHigh};
}
inline bool accepts(const Interval &r,const QString &release){
    const auto v=version(release,false);
    if(!v)return false;
    const auto l=r.low?compare(*v,*r.low):1;
    const auto h=r.high?compare(*v,*r.high):-1;
    return (l>0 || (l==0 && r.includeLow)) && (h<0 || (h==0 && r.includeHigh));
}
struct Evidence {
    enum Status { None, Forge, NeoForge, Conflict } status=None;
    QStringList minecraft,loader;
};
inline Evidence parse(const QByteArray &bytes,bool neo) {
    const auto fail=[] { return Evidence{Evidence::Conflict,{},{}}; };
    if(bytes.isEmpty() || bytes.size()>128*1024 || bytes.contains('\0'))return fail();
    auto source=QString::fromUtf8(bytes);
    if(source.contains(QChar(0xfffd)))return fail();
    if(source.startsWith(QChar(0xfeff)))source.remove(0,1);
    const auto lines=ModMetadata::tomlLines(source);
    if(lines.isEmpty() || lines.size()>6000)return fail();
    static const QRegularExpression table(R"(\A\[\[\s*dependencies\s*\.\s*([a-z][a-z0-9_]{1,63})\s*\]\]\z)");
    static const QRegularExpression key(R"(\A([a-zA-Z][a-zA-Z0-9_]*)\s*=\s*(.+)\z)");
    struct Dep {QString owner,id,type,mandatory,range;QSet<QString> keys;};
    QList<Dep> dependencies;
    QSet<QString> mods;
    bool top=true,inMod=false;
    QString language;
    Dep *current=nullptr;
    for(const auto &line:lines){
        if(line.startsWith('[')){
            top=false;inMod=line.simplified()=="[[mods]]";
            const auto m=table.match(line);
            if(m.hasMatch()){
                if(dependencies.size()>=256)return fail();
                dependencies.append({m.captured(1),{},{},{},{},{}});
                current=&dependencies.last();
            }else{
                current=nullptr;
                if(line.startsWith("[[dependencies"))return fail();
            }
            continue;
        }
        const auto m=key.match(line);
        if(!m.hasMatch())continue;
        const auto id=m.captured(1),raw=m.captured(2);
        if(top && id=="modLoader"){
            if(!language.isEmpty())return fail();
            language=ModMetadata::tomlString(raw);
        }
        if(inMod && id=="modId"){
            const auto name=ModMetadata::tomlString(raw);
            if(name.isEmpty() || mods.contains(name))return fail();
            mods.insert(name);
        }
        if(!current || (id!="modId" && id!="versionRange" && id!="mandatory" && id!="type"))continue;
        if(current->keys.contains(id))return fail();
        current->keys.insert(id);
        const auto text=id=="mandatory"?raw:ModMetadata::tomlString(raw);
        if(text.isEmpty())return fail();
        if(id=="modId")current->id=text;
        else if(id=="versionRange")current->range=text;
        else if(id=="mandatory")current->mandatory=text;
        else current->type=text;
    }
    if(mods.isEmpty() || language.isEmpty())return fail();
    Evidence out{neo?Evidence::NeoForge:Evidence::Forge,{},{}};
    for(const auto &d:dependencies) {
        if(d.id!="minecraft" && d.id!="forge" && d.id!="neoforge")continue;
        if(!mods.contains(d.owner))return fail();
        const bool required=d.mandatory=="true" || d.type=="required";
        const bool optional=d.mandatory=="false" || d.type=="optional";
        if(required==optional)return fail(); // missing, conflicting, or incompatibility ordering unsupported.
        if(optional)continue;
        if(d.id!="minecraft" && d.id!=(neo?"neoforge":"forge"))return fail();
        if(!parseRange(d.range))return fail();
        (d.id=="minecraft"?out.minecraft:out.loader).append(d.range);
    }
    return out;
}
inline Evidence inspect(QFile &file){
    static const std::array<QByteArray,2> names{"META-INF/neoforge.mods.toml","META-INF/mods.toml"};
    std::array<std::optional<ModMetadata::Member>,2> found;
    const auto directory=ModMetadata::readMembers(file,names,found);
    if(directory<0 || (found[0] && found[1]))return {Evidence::Conflict,{},{}};
    for(qsizetype i=0;i<2;++i)if(found[i])
        return parse(ModMetadata::payload(file,names[i],*found[i],directory,128*1024),i==0);
    return {};
}
inline bool matches(const QStringList &ranges,const QString &candidate){
    if(ranges.isEmpty())return false;
    for(const auto &text:ranges){
        const auto r=parseRange(text);
        if(!r || !accepts(*r,candidate))return false;
    }
    return true;
}
inline QStringList filter(const QStringList &official,const QStringList &ranges){
    QStringList out;
    for(const auto &x:official)if(matches(ranges,x) && !out.contains(x))out.append(x);
    return out;
}
}