#pragma once
#include "../src/packsharezip.h"
#include <stdexcept>

namespace JarFixture {
inline QByteArray jar(const QByteArray &payload, QByteArray name = "fabric.mod.json", bool deflated = false) {
    using namespace PackShareZip;
    Item entry{name,0,quint32(payload.size()),quint32(crc32(0,
        reinterpret_cast<const Bytef *>(payload.constData()),payload.size()))};
    QByteArray stored = payload;
    if (deflated) {
        z_stream z{};
        if (deflateInit2(&z,6,Z_DEFLATED,-MAX_WBITS,8,Z_DEFAULT_STRATEGY) != Z_OK)
            throw std::runtime_error("deflateInit2");
        stored.resize(deflateBound(&z,payload.size()));
        z.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(payload.constData()));
        z.avail_in = uInt(payload.size());
        z.next_out = reinterpret_cast<Bytef *>(stored.data());
        z.avail_out = uInt(stored.size());
        const auto status = deflate(&z,Z_FINISH);
        const auto size = z.total_out;
        deflateEnd(&z);
        if (status != Z_STREAM_END) throw std::runtime_error("deflate");
        stored.resize(size);
        entry.method = Z_DEFLATED;
        entry.compressed = quint32(size);
    }
    auto data = local(entry)+stored;
    const auto offset = data.size();
    const auto directory = central(entry);
    data += directory;
    put32(data,0x06054b50);
    put16(data,0); put16(data,0); put16(data,1); put16(data,1);
    put32(data,directory.size()); put32(data,offset); put16(data,0);
    return data;
}
inline QByteArray sha(const QByteArray &data) { return QCryptographicHash::hash(data,QCryptographicHash::Sha512); }
inline bool put(const QString &name, const QByteArray &data) {
    QFile f(name);
    return f.open(QIODevice::NewOnly | QIODevice::WriteOnly) && f.write(data) == data.size();
}
inline QByteArray readFile(const QString &name) {
    QFile f(name);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray{};
}
}
