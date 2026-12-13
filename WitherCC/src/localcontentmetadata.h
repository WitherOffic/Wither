#pragma once
#include "modmetadata.h"
#include <QFile>
#include <QtEndian>
#include <optional>
#include <atomic>

namespace LocalContentMetadata {
inline bool ordinary(const QFileInfo &info,qint64 max) {
    return info.isFile() && info.size()>0 && info.size()<=max && !PackFiles::redirected(info) &&
        PackFiles::plainDirectoryTree(info.absolutePath());
}
inline int resourceFormat(const QFileInfo &entry) {
    if(PackFiles::redirected(entry)) return 0;
    QByteArray bytes;
    if(entry.isDir()) {
        const auto path=QDir(entry.absoluteFilePath()).filePath("pack.mcmeta");
        if(!ordinary(QFileInfo(path),64*1024)) return 0;
        QFile file(path);
        if(!file.open(QIODevice::ReadOnly)) return 0;
        bytes=file.read(64*1024+1);
        if(bytes.size()>64*1024 || !file.atEnd()) return 0;
    } else {
        if(!ordinary(entry,512LL*1024*1024)) return 0;
        QFile file(entry.absoluteFilePath());
        if(!file.open(QIODevice::ReadOnly)) return 0;
        const std::array<QByteArray,1> keys{"pack.mcmeta"};
        std::array<std::optional<ModMetadata::Member>,1> got;
        const auto at=ModMetadata::readMembers(file,keys,got);
        if(at<0 || !got[0]) return 0;
        bytes=ModMetadata::payload(file,keys[0],*got[0],at);
    }
    if(bytes.startsWith("\xef\xbb\xbf")) bytes.remove(0,3);
    const auto pack=QJsonDocument::fromJson(bytes).object().value("pack").toObject();
    const auto format=pack.value("pack_format").toInt();
    return format>0?format:0;
}
inline QByteArray gzipContents(const QFileInfo &info,const std::atomic_bool &obsolete) {
    constexpr int max=16*1024*1024;
    if(obsolete.load() || !ordinary(info,max)) return {};
    QFile file(info.absoluteFilePath());
    if(!file.open(QIODevice::ReadOnly)) return {};
    auto contents=file.read(max+1);
    if(contents.size()>max || !file.atEnd()) return {};
    z_stream state{};
    if(inflateInit2(&state,16+MAX_WBITS)!=Z_OK) return {};
    QByteArray bytes, buffer(64*1024,Qt::Uninitialized);
    state.next_in=reinterpret_cast<Bytef *>(contents.data());
    state.avail_in=static_cast<uInt>(contents.size());
    bool complete=false;
    while(!obsolete.load()) {
        state.next_out=reinterpret_cast<Bytef *>(buffer.data());
        state.avail_out=static_cast<uInt>(buffer.size());
        const int status=inflate(&state,Z_NO_FLUSH);
        const auto written=buffer.size()-state.avail_out;
        if(written>max-bytes.size()) break;
        bytes.append(buffer.constData(),written);
        if(status==Z_STREAM_END) {complete=state.avail_in==0; break;}
        if(status!=Z_OK) break;
    }
    inflateEnd(&state);
    return complete?bytes:QByteArray{};
}
class Nbt {
    QByteArrayView data;
    qsizetype i=0;
    int budget=200000;
    bool ok=true;
    QByteArrayView take(qsizetype n) {
        if(!ok || n<0 || n>data.size()-i) {ok=false; return {};}
        const auto chunk=data.sliced(i,n);
        i+=n;
        return chunk;
    }
    int byte() { const auto k=take(1);return k.isEmpty()?0:static_cast<unsigned char>(k.at(0)); }
    qint32 number() {const auto k=take(4);return k.isEmpty()?0:qFromBigEndian<qint32>(k.data());}
    QByteArrayView string() { const auto k=take(2);return k.isEmpty()?QByteArrayView{}:take(qFromBigEndian<quint16>(k.data()));}
    void skip(int kind,int depth) {
        if(!ok || depth>64 || --budget<0){ok=false;return;}
        switch(kind) {
        case 1: take(1); break;
        case 2: take(2); break;
        case 3: case 5: take(4); break;
        case 4: case 6: take(8); break;
        case 7: case 11: case 12: {
            const auto count=number();
            if(count<0) ok=false;
            else take(qint64(count)*(kind==7?1:kind==11?4:8));
            break;
        }
        case 8: string(); break;
        case 9: {
            const auto child=byte();
            const auto count=number();
            if(count<0 || count>data.size()-i || (count && (child<1 || child>12))) {ok=false; return;}
            for(int j=0;j<count && ok;++j) skip(child,depth+1);
            break;
        }
        case 10:
            for(int child;ok && (child=byte());){string();skip(child,depth+1);}
            break;
        default: ok=false;
        }
    }
public:
    explicit Nbt(QByteArrayView bytes):data(bytes){}
    int version() {
        if(byte()!=10) return 0;
        string();
        bool found=false, seenData=false;
        int value=0;
        for(int root;ok && (root=byte());) {
            if(string()!="Data"){skip(root,1);continue;}
            if(root!=10 || seenData) return 0;
            seenData=true;
            for(int child;ok && (child=byte());) {
                if(string()!="DataVersion") {skip(child,2);continue;}
                if(child!=3 || found) return 0;
                found=true;value=number();
            }
        }
        return ok && i==data.size() && value>0?value:0;
    }
};
inline int dataVersion(const QFileInfo &folder,const std::atomic_bool &obsolete) {
    if(!folder.isDir() || PackFiles::redirected(folder)) return 0;
    const auto bytes=gzipContents(QFileInfo(QDir(folder.absoluteFilePath()).filePath("level.dat")),obsolete);
    return obsolete.load()?0:Nbt(bytes).version();
}
}
