#pragma once
#include "packfiles.h"
#include "contenttransfer.h"
#include <QFile>
#include <QCryptographicHash>
#include <QHash>
#include <QSet>
#include <QStringDecoder>
#include <QtEndian>
#include <algorithm>
#include <zlib.h>

namespace WorldZip {
constexpr qint64 FileLimit=2LL*1024*1024*1024;
constexpr qint64 ByteLimit=8LL*1024*1024*1024;
constexpr int EntryLimit=50000;
inline quint16 read16(const QByteArray &b,qsizetype i) { return qFromLittleEndian<quint16>(b.constData()+i); }
inline quint32 read32(const QByteArray &b,qsizetype i) { return qFromLittleEndian<quint32>(b.constData()+i); }
inline bool safeName(const QString &name) {
    return PackFiles::portableName(name);
}
inline QString portableKey(const QString &path) {
    return path.normalized(QString::NormalizationForm_C).toCaseFolded();
}
struct Entry {
    QString path;
    QByteArray rawName;
    bool directory=false;
    quint16 method=0, flags=0;
    quint32 crc=0, compressed=0, size=0, offset=0;
    qint64 dataAt=0;
};
struct Layout { QVector<Entry> entries; QString prefix; qint64 payloadBytes=0; };

inline QString archiveName(const QByteArray &raw,quint16 flags,quint8 creator,bool compatibility) {
    QStringDecoder decoder(QStringDecoder::Utf8);
    QString name=decoder.decode(raw);
    const bool windowsLegacy=compatibility && !(flags&0x0800) && (creator==0 || creator==10);
    // Each ZIP name is complete. A buffered UTF-8 suffix or stripped BOM must not rename it.
    if(decoder.hasError() || name.toUtf8()!=raw) {
        if(!windowsLegacy || raw.startsWith(QByteArray::fromHex("efbbbf"))) return {};
        // Windows DOS-Cyrillic exports lack the UTF-8 flag. Restrict fallback to ASCII and
        // CP866 Russian letters, not arbitrary 8-bit names or locale-dependent conversions.
        name.clear();
        for(const auto byte:raw) {
            const auto code=quint8(byte);
            if(code<=0x7f) name.append(QChar(ushort(code)));
            else if(code>=0x80 && code<=0xaf) name.append(QChar(ushort(0x410+code-0x80)));
            else if(code>=0xe0 && code<=0xef) name.append(QChar(ushort(0x440+code-0xe0)));
            else if(code==0xf0 || code==0xf1) name.append(QChar(ushort(code==0xf0?0x401:0x451)));
            else return {};
        }
    }
    if(windowsLegacy && name.contains(QChar(0x15))) {
        // Old DOS writers use 0x15 for the Minecraft section glyph in a resource-pack title.
        // Never translate this control in a directory name or in executable/content paths.
        const auto parts=name.split('/');
        if((parts.size()!=2 && parts.size()!=3) || parts.at(parts.size()-2)!="resourcepacks" ||
           !parts.constLast().endsWith(".zip",Qt::CaseInsensitive) ||
           parts.mid(0,parts.size()-1).join('/').contains(QChar(0x15))) return {};
        for(qsizetype i=0;i<name.size();++i) if(name.at(i)==QChar(0x15)) {
            if(i+1==name.size() || !QStringLiteral("0123456789abcdefklmnor").contains(name.at(i+1).toLower())) return {};
            name[i]=QChar(0x00a7);
        }
    }
    return name;
}
inline bool inspect(QFile &file,Layout &out,const ContentTransfer &transfer,bool requireWorld=true) {
    if(file.size()<22 || file.size()>FileLimit) return false;
    const auto tailBase=qMax<qint64>(0,file.size()-65557);
    if(!file.seek(tailBase)) return false;
    const auto tail=file.read(65557);
    qsizetype end=tail.size()-22;
    while(end>=0 && (read32(tail,end)!=0x06054b50 || end+22+read16(tail,end+20)!=tail.size())) --end;
    if(end<0 || read16(tail,end+4) || read16(tail,end+6)) return false;
    const auto count=read16(tail,end+10);
    const auto size=read32(tail,end+12);
    const auto cd=read32(tail,end+16);
    if(!count || count>EntryLimit || count!=read16(tail,end+8) || size>16*1024*1024 ||
       qint64(cd)+size!=tailBase+end || !file.seek(cd)) return false;
    const auto records=file.read(size);
    if(records.size()!=size) return false;
    qsizetype pos=0;
    bool found=false;
    QHash<QString,QString> spelling;
    QHash<QString,bool> explicitEntries;
    QSet<QString> ancestorKeys;
    QVector<QPair<qint64,qint64>> sourceRanges;
    qint64 allSize=0;
    for(int i=0;i<count;++i) {
        if(transfer.cancelled() || records.size()-pos<46 || read32(records,pos)!=0x02014b50 || read16(records,pos+34))
            return false;
        const auto n=read16(records,pos+28);
        const auto next=pos+46+n+read16(records,pos+30)+read16(records,pos+32);
        if(n==0 || n>960 || next>records.size()) return false;
        Entry e;
        e.rawName=records.mid(pos+46,n);
        e.path=archiveName(e.rawName,read16(records,pos+8),quint8(records.at(pos+5)),!requireWorld);
        if(e.path.isEmpty()) return false;
        e.directory=e.path.endsWith('/');
        if(e.directory) e.path.chop(1);
        const auto parts=e.path.split('/');
        if(parts.size()>32 || e.path.size()>800 ||
           std::any_of(parts.cbegin(),parts.cend(),[](const QString &p){return !safeName(p);})) return false;
        const auto attrs=read32(records,pos+38);
        const auto mode=(attrs>>16)&0170000;
        if((mode!=0 && mode!=(e.directory?0040000:0100000)) || (attrs&0x0400) ||
           (!e.directory && (attrs&0x10))) return false;
        e.method=read16(records,pos+10); e.flags=read16(records,pos+8);
        e.crc=read32(records,pos+16); e.compressed=read32(records,pos+20);
        e.size=read32(records,pos+24); e.offset=read32(records,pos+42);
        if((e.method!=0 && e.method!=Z_DEFLATED) || (e.flags&~(0x0800|0x000e)) ||
           (e.method==0 && e.size!=e.compressed) ||
           (e.directory && e.size!=0) || e.size>ByteLimit-allSize || qint64(e.offset)+30>cd ||
           !file.seek(e.offset)) return false;
        allSize+=e.size;
        const auto local=file.read(30);
        if(local.size()!=30 || read32(local,0)!=0x04034b50 || read16(local,6)!=e.flags ||
           read16(local,8)!=e.method || read16(local,26)!=n ||
           (!(e.flags&8) && (read32(local,14)!=e.crc || read32(local,18)!=e.compressed || read32(local,22)!=e.size)) ||
           file.read(n)!=e.rawName) return false;
        e.dataAt=qint64(e.offset)+30+n+read16(local,28);
        if(e.dataAt+e.compressed>cd) return false;
        sourceRanges.append({e.offset,e.dataAt+e.compressed});
        QString prefix;
        for(int p=0;p<parts.size();++p) {
            if(p) prefix+='/';
            prefix+=parts[p];
            const auto key=portableKey(prefix);
            const auto shape=spelling.constFind(key);
            if(shape!=spelling.cend() && shape.value()!=prefix) return false;
            spelling.insert(key,prefix);
            if(spelling.size()>EntryLimit) return false;
            if(p+1!=parts.size()) {
                if(explicitEntries.contains(key) && !explicitEntries.value(key)) return false;
                ancestorKeys.insert(key);
            }
        }
        const auto key=portableKey(e.path);
        if(explicitEntries.contains(key) || (!e.directory && ancestorKeys.contains(key))) return false;
        explicitEntries.insert(key,e.directory);
        if(requireWorld && !e.directory && e.size && parts.last()=="level.dat") {
            if(found) return false;
            found=true;
            out.prefix=parts.size()==1?QString{}:e.path.left(e.path.size()-9);
        }
        out.entries.append(std::move(e));
        pos=next;
    }
    if((requireWorld && !found) || pos!=records.size()) return false;
    std::sort(sourceRanges.begin(),sourceRanges.end());
    for(int i=1;i<sourceRanges.size();++i)
        if(sourceRanges[i-1].second>sourceRanges[i].first) return false;
    for(const auto &e:out.entries) if(!e.directory && (out.prefix.isEmpty() || e.path.startsWith(out.prefix)))
        out.payloadBytes+=e.size;
    return !requireWorld || out.payloadBytes>0;
}

inline bool extract(QFile &file,QIODevice &to,const Entry &entry,ContentTransfer &transfer,qint64 &written,QCryptographicHash *hash=nullptr) {
    if(transfer.cancelled() || !file.seek(entry.dataAt)) return false;
    QByteArray in(128*1024,Qt::Uninitialized), expanded(128*1024,Qt::Uninitialized);
    qint64 remaining=entry.compressed, size=0;
    uLong checksum=crc32(0,Z_NULL,0);
    const auto deliver=[&](const char *bytes,qint64 n) {
        if(transfer.cancelled() || n>entry.size-size || to.write(bytes,n)!=n) return false;
        checksum=crc32(checksum,reinterpret_cast<const Bytef *>(bytes),static_cast<uInt>(n));
        if(hash) hash->addData(QByteArrayView(bytes,n));
        size+=n; written+=n; transfer.copied.store(written);
        return true;
    };
    if(entry.method==0) {
        while(remaining>0 && !transfer.cancelled()) {
            const auto n=file.read(in.data(),qMin<qint64>(remaining,in.size()));
            if(n<=0 || !deliver(in.constData(),n)) return false;
            remaining-=n;
        }
    } else {
        z_stream z{};
        if(inflateInit2(&z,-MAX_WBITS)!=Z_OK) return false;
        bool finished=false, valid=true;
        while(!finished && valid && !transfer.cancelled()) {
            if(z.avail_in==0 && remaining>0) {
                const auto n=file.read(in.data(),qMin<qint64>(remaining,in.size()));
                if(n<=0) {valid=false; break;}
                z.next_in=reinterpret_cast<Bytef *>(in.data());
                z.avail_in=static_cast<uInt>(n);
                remaining-=n;
            }
            z.next_out=reinterpret_cast<Bytef *>(expanded.data());
            z.avail_out=static_cast<uInt>(expanded.size());
            const auto code=inflate(&z,Z_NO_FLUSH);
            const auto n=expanded.size()-z.avail_out;
            finished=code==Z_STREAM_END;
            valid=(code==Z_OK || finished) && (!n || deliver(expanded.constData(),n));
        }
        valid=finished && valid && z.avail_in==0 && remaining==0;
        inflateEnd(&z);
        if(!valid) return false;
    }
    return !transfer.cancelled() && remaining==0 && size==entry.size && checksum==entry.crc;
}
inline bool verifyWorldPayload(QFile &file,const Layout &layout,ContentTransfer &transfer) {
    // Decompress into a discard device so verification creates no files.
    class Discard final : public QIODevice {
        qint64 readData(char *,qint64) override { return -1; }
        qint64 writeData(const char *,qint64 size) override { return size; }
    } discard;
    if(!discard.open(QIODevice::WriteOnly)) return false;
    transfer.expected.store(layout.payloadBytes);
    qint64 verified=0;
    for(const auto &entry:layout.entries) {
        if(transfer.cancelled()) return false;
        if(!entry.directory && (layout.prefix.isEmpty() || entry.path.startsWith(layout.prefix)) &&
           !extract(file,discard,entry,transfer,verified)) return false;
    }
    return !transfer.cancelled() && verified==layout.payloadBytes;
}
inline bool extractFile(QFile &file,QFile &to,const Entry &entry,ContentTransfer &transfer,qint64 &written,QCryptographicHash *hash=nullptr) {
    return extract(file,to,entry,transfer,written,hash) && to.flush();
}
}
