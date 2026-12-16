#pragma once
#include "vanillaprepare.h"
#include "worldzip.h"
#include <QBuffer>
#include <QJsonDocument>
#include <QMutex>
#include <QSaveFile>

namespace OfflineLaunch {
// Created only from responses already resolved through the official preparation path.
class Documents {
    QMutex gate_;
    QMap<QString,QByteArray> docs_;
    qsizetype bytes_=0;
public:
    static constexpr qsizetype Limit=16*1024*1024;
    VanillaPrepare::Source record(VanillaPrepare::Source source) {
        auto upstream=source.document;
        source.document=[this,upstream](const QUrl &u,qint64 max,ContentTransfer &task) {
            if(!upstream || task.cancelled()) return QByteArray{};
            const auto response=upstream(u,max,task);
            if(u.path().endsWith(".jar",Qt::CaseInsensitive) || u.path().endsWith(".zip",Qt::CaseInsensitive)) return response;
            QMutexLocker lock(&gate_);
            const auto key=u.toString(QUrl::FullyEncoded);
            if(!response.isEmpty() && response.size()<=max && docs_.size()<256 &&
               bytes_+response.size()<=Limit && !docs_.contains(key)) {
                bytes_+=response.size();docs_.insert(key,response);
            }
            return response;
        };
        return source;
    }
    // A user-requested refresh must not read the possibly damaged offline cache.
    // Strict offline mode must never receive the upstream document source.
    VanillaPrepare::Source forLaunch(const QString &path,VanillaPrepare::Source upstream,
                                     bool offline,bool refresh) {
        return !offline || refresh ? record(std::move(upstream)) : read(path);
    }
    bool save(const QString &path) {
        QMutexLocker lock(&gate_);
        const QFileInfo f(path);
        if(docs_.isEmpty() || !QDir().mkpath(f.absolutePath()) || !PackFiles::plainDirectoryTree(f.absolutePath()) ||
           PackFiles::redirected(f)) return false;
        QJsonObject rows;
        for(auto it=docs_.cbegin();it!=docs_.cend();++it) rows[it.key()]=QString::fromLatin1(it.value().toBase64());
        const auto data=QJsonDocument(rows).toJson(QJsonDocument::Compact);
        QSaveFile out(path);
        return data.size()<=2*Limit && out.open(QIODevice::WriteOnly) && out.write(data)==data.size() && out.commit();
    }
    static VanillaPrepare::Source read(const QString &path) {
        const QFileInfo f(path);
        if(!f.isFile() || PackFiles::redirected(f) || !PackFiles::plainDirectoryTree(f.absolutePath()) ||
           f.size()<=0 || f.size()>2*Limit) return {};
        QFile input(path);
        if(!input.open(QIODevice::ReadOnly)) return {};
        const auto data=QJsonDocument::fromJson(input.read(2*Limit+1)).object();
        if(data.isEmpty() || data.size()>256) return {};
        return {[data](const QUrl &u,qint64 cap,ContentTransfer &task) {
            if(task.cancelled() || cap<1 || cap>Limit) return QByteArray{};
            const auto raw=data.value(u.toString(QUrl::FullyEncoded)).toString().toLatin1();
            if(raw.size()>((cap+2)/3)*4) return QByteArray{};
            const auto v=QByteArray::fromBase64Encoding(raw,QByteArray::AbortOnBase64DecodingErrors);
            return v && v.decoded.size()<=cap ? v.decoded : QByteArray{};
        },{},{},{}};
    }
};
inline QString unsupportedMessage() {
    return QStringLiteral("Для этой версии Minecraft недоступен запуск без входа: игра не поддерживает принудительный одиночный режим. Войдите в Microsoft-аккаунт с Minecraft: Java Edition или выберите другую версию.");
}
inline bool flags(const QString &jar,ContentTransfer &task) {
    QFile f(jar);
    WorldZip::Layout layout;
    if(!f.open(QIODevice::ReadOnly) || !WorldZip::inspect(f,layout,task,false)) return false;
    for(const auto &entry:layout.entries) if(!entry.directory && entry.path=="net/minecraft/client/main/Main.class") {
        if(entry.size<5 || entry.size>256*1024) return false;
        QBuffer klass;
        qint64 written=0;
        if(!klass.open(QIODevice::WriteOnly) || !WorldZip::extract(f,klass,entry,task,written)) return false;
        const auto bytes=klass.data();
        return bytes.startsWith(QByteArray::fromHex("cafebabe")) &&
            bytes.contains(QByteArray::fromHex("010012")+"disableMultiplayer") &&
            bytes.contains(QByteArray::fromHex("01000b")+"disableChat");
    }
    return false;
}
}
