#pragma once
#include "packfiles.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <optional>
#include <utility>
#include <zlib.h>

namespace ModMetadata {
struct Label { QString name, version; };
inline QString clean(const QString &source) {
    QString text;
    for(const QChar ch:source.left(240))
        if(ch.category()!=QChar::Other_Control && ch.category()!=QChar::Other_Format) text+=ch;
    return text.simplified();
}
inline QString fallback(const QString &stem) {
    static const QRegularExpression prefix(R"(^\[[^\]]{1,40}\]\s*)");
    static const QRegularExpression suffix(
        R"((?i)(?:[\s_+\-]+(?:fabric|quilt|neo?forge|forge))?(?:[\s_+\-]+v?\d+(?:\.\d+){1,4})+(?:[\s_+\-]+(?:fabric|quilt|neo?forge|forge))?$)");
    auto title=stem;
    title.remove(prefix).remove(suffix);
    if(title.trimmed().isEmpty()) title=stem;
    title=clean(title.replace('_',' ').replace('-',' '));
    return title.isEmpty()?QStringLiteral("Mod"):title;
}

inline quint16 u16(const QByteArray &b,qsizetype offset) { return qFromLittleEndian<quint16>(b.constData()+offset); }
inline quint32 u32(const QByteArray &b,qsizetype offset) { return qFromLittleEndian<quint32>(b.constData()+offset); }

struct Member { quint16 method=0, flags=0; quint32 crc=0, compressed=0, plain=0, offset=0; };
inline QByteArray payload(QIODevice &file,const QByteArray &name,const Member &m,qint64 directory,quint32 limit=64*1024) {
    if(m.plain==0 || m.plain>limit || m.compressed==0 || m.compressed>limit ||
       (m.method!=0 && m.method!=Z_DEFLATED) || (m.flags & ~(0x0800|0x000e)) ||
       qint64(m.offset)+30>directory || !file.seek(m.offset)) return {};
    const auto local=file.read(30);

    if(local.size()!=30 || u32(local,0)!=0x04034b50 || u16(local,8)!=m.method ||
       u16(local,26)!=name.size()) return {};
    const auto flagDelta=u16(local,6)^m.flags;
    // Some legal JAR tools disagree only on the text-encoding flag between
    // local and central headers. Known ASCII names are identical either way.
    // Keep rejecting differences in compression, descriptors, encryption, or
    // ambiguous non-ASCII names, and always verify the exact bytes and CRC.
    if(flagDelta && (flagDelta!=0x0800 ||
       !std::all_of(name.cbegin(),name.cend(),[](unsigned char value){return value<=0x7f;}))) return {};
    if(!(m.flags&8) && (u32(local,14)!=m.crc || u32(local,18)!=m.compressed || u32(local,22)!=m.plain)) return {};
    const qint64 at=qint64(m.offset)+30+name.size()+u16(local,28);
    if(at+m.compressed>directory || file.read(name.size())!=name || !file.seek(at)) return {};
    auto bytes=file.read(m.compressed);
    if(bytes.size()!=m.compressed) return {};
    if(m.method==0) {
        if(m.compressed!=m.plain) return {};
    } else {
        QByteArray expanded(m.plain,Qt::Uninitialized);
        z_stream stream{};
        stream.next_in=reinterpret_cast<Bytef *>(bytes.data());
        stream.avail_in=m.compressed;
        stream.next_out=reinterpret_cast<Bytef *>(expanded.data());
        stream.avail_out=m.plain;
        if(inflateInit2(&stream,-MAX_WBITS)!=Z_OK) return {};
        const int status=inflate(&stream,Z_FINISH);
        const bool ok=status==Z_STREAM_END && stream.total_out==m.plain && stream.total_in==m.compressed;
        inflateEnd(&stream);
        if(!ok) return {};
        bytes=std::move(expanded);
    }
    const auto sum=crc32(0,reinterpret_cast<const Bytef *>(bytes.constData()),static_cast<uInt>(bytes.size()));
    return sum==m.crc?bytes:QByteArray{};
}
inline Label decode(const QByteArray &bytes,int slot) {
    if(bytes.isEmpty()) return {};
    const auto json=QJsonDocument::fromJson(bytes);
    auto object=json.object();
    if(slot==1) {
        const auto loader=object.value("quilt_loader").toObject();
        return {clean(loader.value("metadata").toObject().value("name").toString()),
                clean(loader.value("version").toString())};
    }
    if(slot==2) {
        const auto mods=json.isArray()?json.array():object.value("modList").toArray();
        object=mods.isEmpty()?QJsonObject{}:mods.first().toObject();
    }
    return {clean(object.value("name").toString()),clean(object.value("version").toString())};
}


inline QList<QString> tomlLines(const QString &source) {
    QList<QString> result;
    QString current;
    QChar quote;
    bool multiline=false;
    for(qsizetype i=0;i<source.size();++i) {
        const auto ch=source[i];
        if(!quote.isNull()) {
            if(ch==QChar('\\') && quote==QChar('"') && i+1<source.size()) {
                if(!multiline) current+=ch;
                if(!multiline) current+=source[i+1];
                ++i;
            } else if(ch==quote && (!multiline || (i+2<source.size() && source[i+1]==quote && source[i+2]==quote))) {
                if(!multiline) current+=ch;
                else {
                    i+=2;
                    for(int extra=0;extra<2 && i+1<source.size() && source[i+1]==quote;++extra) ++i;
                }
                quote={}; multiline=false;
            } else if(!multiline) {
                if(ch==QChar('\n')) return {};
                current+=ch;
            }
        } else if(ch=='\n') {
            result.append(current.trimmed()); current.clear();
        } else if(ch=='#') {
            while(i+1<source.size() && source[i+1]!='\n') ++i;
        } else if(ch=='"' || ch=='\'') {
            quote=ch;
            multiline=i+2<source.size() && source[i+1]==ch && source[i+2]==ch;
            if(multiline) {current+=QStringLiteral("''"); i+=2;}
            else current+=ch;
        } else current+=ch;
    }
    if(!quote.isNull()) return {};
    result.append(current.trimmed());
    return result;
}
inline QString tomlString(const QString &s) {
    if(s.size()<2) return {};
    if(s.startsWith('\'') && s.endsWith('\'') && !s.sliced(1,s.size()-2).contains('\''))
        return clean(s.sliced(1,s.size()-2));
    if(!s.startsWith('"') || !s.endsWith('"')) return {};
    const auto value=QJsonDocument::fromJson(("["+s+"]").toUtf8()).array();
    return value.size()==1?clean(value.first().toString()):QString{};
}
inline QString implementationVersion(const QByteArray &manifest) {
    QByteArray previous;
    for(auto line:manifest.split('\n')) {
        if(line.endsWith('\r')) line.chop(1);
        if(line.isEmpty()) break; // Named entries are not main manifest attributes.
        if(line.startsWith(' ')) { if(!previous.isEmpty()) previous+=line.mid(1); continue; }
        if(previous.startsWith("implementation-version: ")) return clean(QString::fromUtf8(previous.mid(24)));
        const auto colon=line.indexOf(':');
        previous=colon>0?line.left(colon).toLower()+line.mid(colon):QByteArray{};
    }
    return previous.startsWith("implementation-version: ")?clean(QString::fromUtf8(previous.mid(24))):QString{};
}
inline Label decodeToml(const QByteArray &bytes) {
    if(bytes.isEmpty()) return {};
    auto source=QString::fromUtf8(bytes);
    if(source.startsWith(QChar(0xfeff))) source.remove(0,1);
    QString id, name, version;
    bool inMod=false;
    static const QRegularExpression table(QStringLiteral("\\A\\[\\[\\s*mods\\s*\\]\\]\\z"));
    static const QRegularExpression modId(QStringLiteral("\\A[a-z][a-z0-9_]{1,63}\\z"));
    const auto lines=tomlLines(source);
    for(const auto &line:lines) {
        if(line.startsWith('[')) {
            if(inMod && modId.match(id).hasMatch()) break;
            inMod=table.match(line).hasMatch();
            id.clear(); name.clear(); version.clear();
            continue;
        }
        if(!inMod) continue;
        const auto equal=line.indexOf('=');
        if(equal<0) continue;
        const auto key=line.left(equal).trimmed();
        if(key=="modId") id=tomlString(line.mid(equal+1).trimmed());
        else if(key=="displayName") name=tomlString(line.mid(equal+1).trimmed());
        else if(key=="version") version=tomlString(line.mid(equal+1).trimmed());
    }
    if(!modId.match(id).hasMatch()) return {};
    return {name.isEmpty()?id:name,version};
}

template<size_t N>
inline qint64 readMembers(QIODevice &file,const std::array<QByteArray,N> &names,std::array<std::optional<Member>,N> &members) {
    const qint64 tailAt=qMax<qint64>(0,file.size()-65557);
    if(!file.seek(tailAt)) return -1;
    const auto tail=file.read(65557);
    qsizetype end=tail.size()-22;
    while(end>=0 && (u32(tail,end)!=0x06054b50 || end+22+u16(tail,end+20)!=tail.size())) --end;
    if(end<0 || u16(tail,end+4)!=0 || u16(tail,end+6)!=0) return -1;
    const auto count=u16(tail,end+10);
    const auto length=u32(tail,end+12);
    const auto start=u32(tail,end+16);
    if(count==0 || count!=u16(tail,end+8) || length>2*1024*1024 ||
       qint64(start)+length!=tailAt+end || !file.seek(start)) return -1;
    const auto dir=file.read(length);
    if(dir.size()!=length) return -1;
    qsizetype at=0;
    for(int i=0;i<count;++i) {
        if(dir.size()-at<46 || u32(dir,at)!=0x02014b50) return -1;
        const auto size=u16(dir,at+28);
        const auto next=at+46+size+u16(dir,at+30)+u16(dir,at+32);
        if(next>dir.size() || u16(dir,at+34)!=0) return -1;
        const auto name=QByteArrayView(dir).sliced(at+46,size);
        for(size_t j=0;j<names.size();++j) if(!names[j].isEmpty() && name==names[j]) {
            if(members[j]) return -1;
            members[j]=Member{u16(dir,at+10),u16(dir,at+8),u32(dir,at+16),u32(dir,at+20),
                              u32(dir,at+24),u32(dir,at+42)};
        }
        at=next;
    }
    if(at!=dir.size()) return -1;
    return start;
}

// Read only known, small metadata members; never extract or run a mod.
inline Label read(const QFileInfo &info,const QString &loader={}) {
    if(!info.isFile() || PackFiles::redirected(info) || !PackFiles::plainDirectoryTree(info.absolutePath()) ||
       info.size()<22 || info.size()>512LL*1024*1024) return {};
    QFile file(info.absoluteFilePath());
    if(!file.open(QIODevice::ReadOnly) || file.size()!=info.size()) return {};
    const std::array<QByteArray,6> names{"fabric.mod.json","quilt.mod.json","mcmod.info","META-INF/mods.toml","META-INF/neoforge.mods.toml","META-INF/MANIFEST.MF"};
    std::array<std::optional<Member>,6> members;
    const auto start=readMembers(file,names,members);
    if(start<0) return {};
    const auto order=loader.compare("NeoForge",Qt::CaseInsensitive)==0?std::array<int,5>{4,3,2,0,1}:
        loader.compare("Forge",Qt::CaseInsensitive)==0?std::array<int,5>{3,2,4,0,1}:
        loader.compare("Quilt",Qt::CaseInsensitive)==0?std::array<int,5>{1,0,4,3,2}:
        std::array<int,5>{0,1,4,3,2};
    for(const int i:order) if(members[i]) {
        const auto bytes=payload(file,names[i],*members[i],start);
        auto label=i>=3?decodeToml(bytes):decode(bytes,i);
        if(i>=3 && label.version==QStringLiteral("$" "{file.jarVersion}"))
            label.version=members[5]?implementationVersion(payload(file,names[5],*members[5],start)):QString{};
        if(label.version=="-" || label.version==QStringLiteral("—") || label.version==QStringLiteral("–") ||
           label.version.startsWith(QStringLiteral("$" "{"))) label.version.clear();
        if(!label.name.isEmpty() || !label.version.isEmpty()) {
            const QFileInfo now(info.absoluteFilePath());
            if(!now.isFile() || PackFiles::redirected(now) || now.size()!=info.size() || now.lastModified()!=info.lastModified())
                return {};
            return label;
        }
    }
    return {};
}
}
