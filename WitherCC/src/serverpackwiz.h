#pragma once
#include "servermrpack.h"
#include "packreadiness.h"

namespace ServerPackwiz {
using Table=QHash<QString,QString>;
struct Doc { QHash<QString,Table> tables; QList<Table> files; bool ok=false; };
inline Doc parse(const QByteArray &bytes) {
    Doc out;
    if(bytes.isEmpty() || bytes.contains('\0')) return {};
    auto current=QString{};
    QSet<QString> sections;
    for(auto line:QString::fromUtf8(bytes).split('\n')) {
        line=line.trimmed();
        if(line.isEmpty() || line.startsWith('#')) continue;
        if(line=="[[files]]"){current="@file";out.files.append(Table{});if(out.files.size()>5000)return {};continue;}
        static const QRegularExpression table(R"(\A\[([a-zA-Z0-9_-]+)\]\s*(?:#.*)?\z)");
        auto m=table.match(line);
        if(m.hasMatch()){
            current=m.captured(1);if(sections.contains(current))return {};
            sections.insert(current);continue;
        }
        // Packwiz's generated files use scalar basic/literal strings and bools only.
        static const QRegularExpression key(QStringLiteral(R"rx(\A([a-zA-Z0-9_-]+)\s*=\s*(?:"([^"\\]*)"|'([^']*)'|(true|false))\s*(?:#.*)?\z)rx"));
        m=key.match(line);
        if(!m.hasMatch())return {};
        auto &values=current=="@file"?out.files.last():out.tables[current];
        if(values.contains(m.captured(1)))return {};
        values.insert(m.captured(1),m.capturedStart(2)>=0?m.captured(2):m.capturedStart(3)>=0?m.captured(3):m.captured(4));
    }
    out.ok=true;return out;
}
inline QByteArray read(const QDir &root,const QString &rel,qint64 max) {
    const QFileInfo f(root.filePath(rel));
    QFile in(f.absoluteFilePath());
    if(!PackReadiness::safeRelative(rel) || !f.isFile() || PackFiles::redirected(f) ||
       !PackFiles::plainDirectoryTree(f.absolutePath()) || !in.open(QIODevice::ReadOnly) || in.size()>max) return {};
    auto bytes=in.read(max+1);return bytes.size()<=max?bytes:QByteArray{};
}
inline std::optional<QCryptographicHash::Algorithm> algorithm(const QString &name) {
    if(name=="sha256")return QCryptographicHash::Sha256;
    if(name=="sha512")return QCryptographicHash::Sha512;
    if(name=="sha1")return QCryptographicHash::Sha1;
    return {};
}

inline bool validDigest(const QString &type,const QString &digest) {
    if(type=="murmur2"){
        static const QRegularExpression decimal(R"(\A[0-9]{1,10}\z)");
        bool ok=false;digest.toUInt(&ok);
        return ok && decimal.match(digest).hasMatch();
    }
    const auto a=algorithm(type);
    return a && digest.size()==2*QCryptographicHash::hashLength(*a) &&
        QRegularExpression(R"(\A[0-9A-Fa-f]+\z)").match(digest).hasMatch();
}
// Packwiz/CurseForge compatibility checksum, not a cryptographic signature.
// Two bounded passes count non-whitespace bytes then hash words across chunks.
inline std::optional<quint32> murmur2(QIODevice &in,ContentTransfer &task) {
    constexpr quint32 factor=0x5bd1e995;
    constexpr qint64 limit=128LL*1024*1024;
    const auto start=in.pos();
    if(in.isSequential() || start<0 || in.size()<start || in.size()-start>limit) return {};
    const auto ignored=[](uchar b){return b==9 || b==10 || b==13 || b==32;};
    quint32 length=0,h=1,word=0;
    int shift=0;
    for(int pass=0;pass<2;++pass){
        if(!in.seek(start))return {};
        qint64 scanned=0;
        while(!in.atEnd()){
            if(task.cancelled())return {};
            const auto part=in.read(128*1024);
            if(part.isEmpty() || (scanned+=part.size())>limit)return {};
            for(const auto c:part){
                const auto byte=uchar(c);
                if(ignored(byte))continue;
                if(pass==0){++length;continue;}
                word|=quint32(byte)<<shift;shift+=8;
                if(shift!=32)continue;
                word*=factor;word^=word>>24;
                h=(h*factor)^(word*factor);
                word=0;shift=0;
            }
        }
        if(pass==0)h^=length;
    }
    if(task.cancelled())return {};
    if(shift)h=(h^word)*factor;
    h=(h^(h>>13))*factor;
    return h^(h>>15);
}
inline bool hashMatches(const QByteArray &bytes,const QString &type,const QString &expected,ContentTransfer &task) {
    if(!validDigest(type,expected) || task.cancelled())return false;
    if(type=="murmur2"){
        QBuffer in;in.setData(bytes);
        if(!in.open(QIODevice::ReadOnly))return false;
        const auto actual=murmur2(in,task);
        return actual && *actual==expected.toUInt();
    }
    return QCryptographicHash::hash(bytes,*algorithm(type)).toHex()==expected.toLatin1().toLower();
}
inline bool allowedUrl(const QUrl &u) {
    static const QStringList hosts{"cdn.modrinth.com","cdn-raw.modrinth.com","edge.forgecdn.net","media.forgecdn.net","mediafilez.forgecdn.net"};
    return u.isValid() && u.scheme()=="https" && (u.port()==-1 || u.port()==443) &&
        u.userInfo().isEmpty() && !u.hasFragment() && hosts.contains(u.host());
}
struct File { QString path,local,algorithm,digest; QUrl url; };
struct Pack { QString game,loader,build,name,error; QList<File> files; };
inline Pack inspect(const QString &path,ContentTransfer &task) {
    const QFileInfo selected(path);
    const QDir root(selected.isDir()?selected.absoluteFilePath():selected.absolutePath());
    const auto bad=[](const QString &message){ Pack p;p.error=message;return p; };
    const auto invalid=QStringLiteral("Invalid or unsupported Packwiz server manifest.");
    const auto conflict=QStringLiteral("Unsafe or conflicting file in Packwiz.");
    if(!selected.isAbsolute() || PackFiles::redirected(selected) || !PackFiles::plainDirectoryTree(root.absolutePath()) ||
       (!selected.isDir() && selected.fileName()!="pack.toml"))return bad(invalid);
    const auto manifest=parse(read(root,"pack.toml",256*1024));
    const auto main=manifest.tables.value(QString{}), versions=manifest.tables.value("versions");
    const auto ix=manifest.tables.value("index");
    static const QRegularExpression version(R"(\Apackwiz:1\.[0-9]+\.[0-9]+(?:[-+][0-9A-Za-z.+-]+)?\z)");
    Pack p; p.game=versions.value("minecraft");p.name=main.value("name");
    if(!manifest.ok || (!main.value("pack-format").isEmpty() && !version.match(main.value("pack-format")).hasMatch()) ||
       !FabricProfile::safeVersion(p.game) || versions.size()>2)return bad(invalid);
    for(auto i=versions.cbegin();i!=versions.cend();++i) if(i.key()!="minecraft"){
        if(!QStringList{"fabric","quilt","forge","neoforge"}.contains(i.key()) || !FabricProfile::safeVersion(i.value()))return bad(invalid);
        p.loader=i.key();p.build=i.value();
    }
    const auto indexPath=ix.value("file");
    if(indexPath.compare("pack.toml",Qt::CaseInsensitive)==0)return bad(conflict);
    const auto indexBytes=read(root,indexPath,4*1024*1024);
    if(!hashMatches(indexBytes,ix.value("hash-format"),ix.value("hash"),task))return bad(invalid);
    const auto index=parse(indexBytes);
    if(!index.ok)return bad(invalid);
    const auto prefix=indexPath.contains('/')?indexPath.section('/',0,-2)+"/":QString{};
    const auto defaultType=index.tables.value(QString{}).value("hash-format");
    const auto noHashes=manifest.tables.value("options").value("no-internal-hashes")=="true";
    QSet<QString> inputs,outputs;
    for(const auto &row:index.files) {
        if(task.cancelled())return bad(ContentTransfer::cancelMessage());
        const auto indexed=prefix+row.value("file"), key=WorldZip::portableKey(indexed);
        if(row.value("file").isEmpty() || !PackReadiness::safeRelative(indexed) || inputs.contains(key) ||
           key==WorldZip::portableKey(indexPath) || key=="pack.toml")return bad(conflict);
        inputs.insert(key);
        auto file=File{indexed,indexed,row.value("hash-format",defaultType),row.value("hash"),{}};
        if(row.value("metafile")=="true") {
            const auto bytes=read(root,indexed,256*1024);
            if(!hashMatches(bytes,file.algorithm,file.digest,task))return bad(invalid);
            const auto meta=parse(bytes);
            const auto data=meta.tables.value(QString{}), opt=meta.tables.value("option"), dl=meta.tables.value("download");
            const auto side=data.value("side");
            if(!meta.ok || !QStringList{"","both","client","server"}.contains(side) || !row.value("alias").isEmpty())return bad(invalid);
            if(side=="client" || (opt.value("optional")=="true" && opt.value("default")!="true"))continue;
            const auto leaf=data.value("filename");
            if(leaf.isEmpty() || leaf.contains('/'))return bad(conflict);
            file.path=(indexed.contains('/')?indexed.section('/',0,-2)+"/":QString{})+leaf;
            file.local=file.path;
            file.algorithm=dl.value("hash-format");file.digest=dl.value("hash");
            if(!QFileInfo::exists(root.filePath(file.local))) {
                const auto mode=dl.value("mode");
                file.url=QUrl(dl.value("url"),QUrl::StrictMode);
                if((!mode.isEmpty() && mode!="url") || !allowedUrl(file.url))return bad(QStringLiteral("Packwiz dependency needs a verified direct download or a local file."));
            }
        } else {
            if(!row.value("alias").isEmpty()) file.path=prefix+row.value("alias");
            if(file.digest.isEmpty() && noHashes)file.algorithm.clear();
        }
        if(!file.algorithm.isEmpty() && !validDigest(file.algorithm,file.digest))return bad(invalid);
        if(file.algorithm.isEmpty() && (!noHashes || row.value("metafile")=="true"))return bad(invalid);
        const auto dest=WorldZip::portableKey(file.path);
        if(!ServerMrpack::allowed(file.path) || dest==WorldZip::portableKey(indexPath) || outputs.contains(dest) ||
           file.path.endsWith(".sh",Qt::CaseInsensitive) || file.path.endsWith(".fish",Qt::CaseInsensitive))return bad(conflict);
        outputs.insert(dest);p.files.append(file);
    }
    for(const auto &f:p.files){
        auto path=f.path;
        while(path.contains('/')){
            path=path.section('/',0,-2);
            if(outputs.contains(WorldZip::portableKey(path)))return bad(conflict);
        }
    }
    return p;
}
inline VanillaPrepare::Result install(const QString &path,const QString &destination,
        const VanillaPrepare::Source &official,const ContentDownload::Source &download,
        ContentTransfer &meter,const QStringList &javaHomes={}) {
    const auto p=inspect(path,meter);
    if(!p.error.isEmpty())return {p.error};
    const QFileInfo input(path);
    const QDir root(input.isDir()?input.absoluteFilePath():input.absolutePath());
    const auto content=[&](const QString &stage,int,ContentTransfer &task)->VanillaPrepare::Result {
        constexpr qint64 maxFile=128LL*1024*1024;
        qint64 total=0;
        for(const auto &f:p.files){
            const auto err=QStringLiteral("Unable to verify Packwiz file: %1").arg(f.path);
            if(task.cancelled())return {ContentTransfer::cancelMessage()};
            const auto target=QDir(stage).filePath(f.path);
            const QFileInfo dest(target);
            if(dest.exists() || PackFiles::redirected(dest) || !QDir().mkpath(dest.absolutePath()) ||
               !PackFiles::plainDirectoryTree(dest.absolutePath()))return {err};
            QFile out(target);
            if(!out.open(QIODevice::NewOnly|QIODevice::ReadWrite))return {err};
            if(!f.url.isEmpty()){
                ContentDownload::Sink sink(out,task,maxFile);
                if(!download || !download(f.url,maxFile,sink,task) || sink.failed)return {err};
            }else{
                const QFileInfo src(root.filePath(f.local));
                QFile source(src.absoluteFilePath());
                if(!PackReadiness::safeRelative(f.local) || !src.isFile() || PackFiles::redirected(src) ||
                   !PackFiles::plainDirectoryTree(src.absolutePath()) ||
                   !source.open(QIODevice::ReadOnly) || source.size()>maxFile)return {err};
                while(!source.atEnd()) {
                    if(task.cancelled())return {ContentTransfer::cancelMessage()};
                    auto bytes=source.read(256*1024);
                    if(bytes.isEmpty() || out.size()+bytes.size()>maxFile || out.write(bytes)!=bytes.size())return {err};
                }
            }
            if(!out.flush() || out.size()>WorldZip::ByteLimit-total)return {err};
            total+=out.size();
            if(f.algorithm=="murmur2") {
                if(!out.seek(0))return {err};
                const auto actual=murmur2(out,task);
                if(!actual || *actual!=f.digest.toUInt())return {err};
            }else if(const auto hash=algorithm(f.algorithm); hash) {
                if(!out.seek(0))return {err};
                QCryptographicHash calc(*hash);
                while(!out.atEnd()){
                    if(task.cancelled())return {ContentTransfer::cancelMessage()};
                    auto bytes=out.read(256*1024);if(bytes.isEmpty())return {err};calc.addData(bytes);
                }
                if(calc.result().toHex()!=f.digest.toLatin1().toLower())return {err};
            }
        }
        return {{},0,int(p.files.size())};
    };
    if(p.loader=="forge" || p.loader=="neoforge")
        return ForgeServerPrep::install(p.game,p.build,destination,javaHomes,meter,p.loader=="forge"?"Forge":"NeoForge",content);
    return VanillaPrepare::install(VanillaPrepare::Mode::Server,p.game,destination,official,meter,p.build,{},
        p.loader=="quilt"?FabricProfile::Family::Quilt:FabricProfile::Family::Fabric,content);
}
}