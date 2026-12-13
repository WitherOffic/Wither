#pragma once
#include "packfiles.h"
#include <QCryptographicHash>
#include <QMap>
#include <QRegularExpression>
#include <QSaveFile>
#include <QVariantMap>
#include <cmath>
#include <algorithm>
#include <optional>

namespace ServerWorld {
struct Option {
    const char *key;
    QVariant fallback;
    int min=0,max=0;
    QByteArrayList choices;
};
inline const QList<Option> &options() {
    static const QList<Option> all{
        {"gamemode",0,0,3,{"survival","creative","adventure","spectator"}},
        {"difficulty",1,0,3,{"peaceful","easy","normal","hard"}},
        {"view-distance",10,3,32},{"simulation-distance",10,3,32},
        {"pvp",true},{"hardcore",false},{"spawn-protection",16,0,29999984},
        {"motd",QStringLiteral("A Minecraft Server")},{"max-players",20,1,2147483647},
        {"allow-flight",false},{"force-gamemode",false}
    };
    return all;
}
inline QString decode(const QByteArray &v,bool &ok) {
    QString out;
    for(qsizetype i=0;i<v.size();++i) {
        const auto c=static_cast<uchar>(v[i]);
        if(c!='\\'){out+=QChar(c);continue;}
        if(++i>=v.size()){ok=false;return {};}
        switch(v[i]){
            case 't': out+='\t'; break;
            case 'n': out+='\n'; break;
            case 'r': out+='\r'; break;
            case 'f': out+='\f'; break;
            case 'u': {
                if(i+4>=v.size()){ok=false;return {};}
                const auto digits=v.mid(i+1,4);
                for(const char d:digits)
                    if(!((d>='0'&&d<='9')||(d>='a'&&d<='f')||(d>='A'&&d<='F'))){ok=false;return {};}
                out+=QChar(digits.toUShort(nullptr,16)); i+=4;break;
            }
            default: out+=QChar(static_cast<uchar>(v[i]));
        }
    }
    return out;
}
inline QByteArray encode(const QString &value) {
    QByteArray out;
    for(auto c:value) {
        const auto n=c.unicode();
        if(n=='\\') out+="\\u005c";
        else if(n==' ' && out.isEmpty()) out+="\\ ";
        else if(n<32 || n>126) out+="\\u"+QByteArray::number(n,16).rightJustified(4,'0');
        else out+=char(n);
    }
    return out;
}
inline bool supportsSimulation(const QString &version) {
    static const QRegularExpression r(R"(^1\.([0-9]+)(?:\.[0-9]+)?$)");
    const auto m=r.match(version);
    return m.hasMatch() && m.captured(1).toInt()>=18;
}
struct Line { QByteArray raw,key,prefix,value,ending; };
struct Document {
    bool ok=false,simulation=false;
    QByteArray bytes,ending="\n";
    QList<Line> lines;
    QVariantMap initial;
    QByteArray digest() const {return QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex();}
};
inline Document parse(const QByteArray &bytes,bool simulation) {
    Document d;
    if(bytes.size()>65536 || bytes.contains('\0')) return d;
    QMap<QByteArray,QByteArray> values;
    static const QRegularExpression keyPattern(R"(^[A-Za-z0-9_.-]+[ \t]*[=:][ \t]*)");
    qsizetype start=0;
    while(start<bytes.size()){
        const auto end=bytes.indexOf('\n',start);
        Line l;
        l.raw=bytes.mid(start,end<0?-1:end-start+1);
        auto body=l.raw;
        if(body.endsWith("\r\n")) {l.ending="\r\n";body.chop(2);}
        else if(body.endsWith('\n')) {l.ending="\n";body.chop(1);}
        if(d.lines.isEmpty() && !l.ending.isEmpty()) d.ending=l.ending;
        if(body.contains('\r') || body.contains('\f')) return {};
        const auto trimmed=body.trimmed();
        if(!trimmed.isEmpty() && !trimmed.startsWith('#') && !trimmed.startsWith('!')){
            qsizetype slashes=0;
            for(qsizetype i=body.size();i>0 && body[i-1]=='\\';--i) ++slashes;
            if(slashes%2) return {};
            qsizetype offset=0;
            while(offset<body.size() && (body[offset]==' ' || body[offset]=='\t')) ++offset;
            const auto m=keyPattern.match(QString::fromLatin1(body.mid(offset)));
            if(!m.hasMatch()) return {};
            l.prefix=body.left(offset+m.capturedLength());
            const auto k=QString::fromLatin1(l.prefix).indexOf(QRegularExpression("[=:]")); // separator lies after a plain key
            l.key=l.prefix.left(k).trimmed();
            l.value=body.mid(l.prefix.size());
            if(values.contains(l.key)) return {};
            values.insert(l.key,l.value);
        }
        d.lines.append(std::move(l));
        if(end<0) break;
        start=end+1;
    }
    for(const auto &spec:options()) {
        if(QByteArrayView(spec.key)=="simulation-distance" && !simulation) continue;
        const auto key=QString::fromLatin1(spec.key);
        if(!values.contains(spec.key)){d.initial[key]=spec.fallback;continue;}
        bool good=true;
        const auto decoded=decode(values.value(spec.key),good);
        if(!good) return {};
        if(spec.fallback.typeId()==QMetaType::QString) d.initial[key]=decoded;
        else if(spec.fallback.typeId()==QMetaType::Bool) {
            if(decoded!="true" && decoded!="false") return {};
            d.initial[key]=decoded=="true";
        } else {
            bool number=false;
            const auto n=spec.choices.isEmpty()?decoded.toInt(&number):int(spec.choices.indexOf(decoded.toLatin1()));
            if((spec.choices.isEmpty() && !number) || n<spec.min || n>spec.max) return {};
            d.initial[key]=n;
        }
    }
    d.simulation=simulation;
    d.bytes=bytes;
    d.ok=true;
    return d;
}
inline std::optional<QByteArray> updated(const Document &d,const QVariantMap &patch) {
    if(!d.ok || patch.isEmpty() || patch.size()>d.initial.size()) return std::nullopt;
    QMap<QByteArray,QByteArray> changes;
    for(auto it=patch.cbegin();it!=patch.cend();++it) {
        if(!d.initial.contains(it.key())) return std::nullopt;
        const auto &v=it.value();
        const auto spec=std::find_if(options().cbegin(),options().cend(),[&](const Option &o){return it.key()==QLatin1String(o.key);});
        if(spec==options().cend()) return std::nullopt;
        QByteArray encoded;
        if(spec->fallback.typeId()==QMetaType::QString) {
            if(v.typeId()!=QMetaType::QString || v.toString().size()>512) return std::nullopt;
            encoded=encode(v.toString());
        } else if(spec->fallback.typeId()==QMetaType::Bool) {
            if(v.typeId()!=QMetaType::Bool) return std::nullopt;
            encoded=v.toBool()?"true":"false";
        } else {
            if(v.typeId()!=QMetaType::Int && v.typeId()!=QMetaType::Double) return std::nullopt;
            const auto n=v.toDouble();
            if(!std::isfinite(n) || n!=std::floor(n) || n<spec->min || n>spec->max) return std::nullopt;
            encoded=spec->choices.isEmpty()?QByteArray::number(int(n)):spec->choices.at(int(n));
        }
        if(d.initial.value(it.key())!=v) changes.insert(spec->key,encoded);
    }
    if(changes.isEmpty()) return d.bytes;
    QByteArray out;
    for(const auto &l:d.lines)
        out+=changes.contains(l.key)?l.prefix+changes.take(l.key)+l.ending:l.raw;
    for(auto it=changes.cbegin();it!=changes.cend();++it) {
        if(!out.isEmpty() && !out.endsWith('\n')) out+=d.ending;
        out+=it.key()+"="+it.value()+d.ending;
    }
    if(out.size()>65536) return std::nullopt;
    return out;
}
}