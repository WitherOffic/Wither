#pragma once
#include "packfiles.h"
#include "worldzip.h"
#include "contenttransfer.h"
#include <QCryptographicHash>
#include <QLockFile>
#include <QSaveFile>
#include <QStorageInfo>
#include <QScopeGuard>

// Optional cache of exact, transport-verified Modrinth JARs. The caller still
// resolves compatible versions and dependencies, and owns the pack transaction.
namespace ModJarCache {
constexpr qint64 MiB = 1024*1024;
constexpr qint64 shardLimit = 64*MiB;
constexpr qsizetype entryLimit = 512;

inline bool official(const QUrl &u) {
    return u.isValid() && u.scheme()=="https" && u.port(443)==443 && !u.authority().contains('@') &&
           !u.hasQuery() && !u.hasFragment() && !u.path().isEmpty() &&
           (u.host()=="cdn.modrinth.com" || u.host()=="cdn-raw.modrinth.com");
}
inline QString entry(const QString &profile,const QString &leaf,qint64 size,const QByteArray &digest) {
    if(profile.isEmpty() || !QDir::isAbsolutePath(profile) || profile.startsWith("//") ||
       !WorldZip::safeName(leaf) || !leaf.endsWith(".jar",Qt::CaseInsensitive) ||
       size<22 || size>shardLimit || digest.size()!=64) return {};
    const auto hex=QString::fromLatin1(digest.toHex());
    return QDir(profile).filePath("mod-cache-v1/"+hex.left(2)+"/"+hex+"-"+QString::number(size)+".blob");
}
inline bool copy(QFile &in,QIODevice &out,qint64 size,const QByteArray &digest,const ContentTransfer &task) {
    const auto pos=in.pos();
    if(in.size()!=size || !in.seek(0)) return false;
    const auto restore=qScopeGuard([&]{in.seek(pos);});
    QCryptographicHash sha(QCryptographicHash::Sha512);
    for(qint64 left=size;left>0;) {
        if(task.cancelled()) return false;
        const auto data=in.read(qMin<qint64>(left,256*1024));
        if(data.isEmpty() || out.write(data)!=data.size()) return false;
        sha.addData(data);
        left-=data.size();
    }
    return !task.cancelled() && in.size()==size && in.atEnd() && sha.result()==digest;
}
inline bool read(const QString &path,QIODevice &out,qint64 size,const QByteArray &digest,const ContentTransfer &task) {
    if(path.isEmpty() || task.cancelled()) return false;
    const QFileInfo p(path);
    QFile file(path);
    return p.isFile() && p.size()==size && !PackFiles::redirected(p) &&
           PackFiles::plainDirectoryTree(p.absolutePath()) && file.open(QIODevice::ReadOnly) &&
           copy(file,out,size,digest,task);
}
inline bool ensure(const QString &path) {
    const QFileInfo p(path);
    if(PackFiles::redirected(p) || !PackFiles::plainDirectoryTree(p.absolutePath())) return false;
    if(!p.exists() && !QDir(p.absolutePath()).mkdir(p.fileName()) && !QFileInfo(path).isDir()) return false;
    return PackFiles::plainDirectoryTree(path);
}
inline void remember(const QString &path,QFile &verified,qint64 size,const QByteArray &digest,const ContentTransfer &task) {
    if(path.isEmpty() || task.cancelled()) return;
    const QFileInfo p(path);
    const auto shard=p.absolutePath();
    if(!ensure(QFileInfo(shard).absolutePath()) || !ensure(shard)) return;
    const auto lockPath=QDir(shard).filePath(".write.lock");
    if(PackFiles::redirected(QFileInfo(lockPath))) return;
    QLockFile lock(lockPath);
    if(!lock.tryLock(1000) || task.cancelled() || !PackFiles::plainDirectoryTree(shard)) return;
    const QFileInfo current(path);
    if(PackFiles::redirected(current) || (current.exists() && !current.isFile())) return;
    qint64 remaining=shardLimit-size;
    qsizetype count=1;
    const auto others=QDir(shard).entryInfoList({"*.blob"},QDir::Files|QDir::Hidden|QDir::NoSymLinks,QDir::NoSort);
    for(const auto &candidate:others) {
        if(candidate.filePath()==path) continue;
        remaining-=candidate.size();
        if(remaining<0 || ++count>entryLimit) return;
    }
    const QStorageInfo disk(shard);
    if(!disk.isReady() || disk.bytesAvailable()<512*MiB+size) return;
    QSaveFile out(path);
    out.setDirectWriteFallback(false);
    if(out.open(QIODevice::WriteOnly) && copy(verified,out,size,digest,task) &&
       !task.cancelled() && PackFiles::plainDirectoryTree(shard) &&
       !PackFiles::redirected(QFileInfo(path))) out.commit();
}
}
