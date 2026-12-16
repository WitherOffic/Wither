#pragma once
#include "packpending.h"

namespace PackExactRecovery {
using Lookup=std::function<QJsonDocument(const QStringList &,ContentTransfer &)>;
inline QList<QUrl> exactLinks(const PackPending::Row &row,const QJsonObject &byHash) {
    const auto digest=QString::fromLatin1(row.hash);
    const auto files=byHash.value(digest).toObject().value("files").toArray();
    QList<QUrl> urls;
    if(files.size()>128) return urls;
    for(const auto &value:files) {
        const auto info=value.toObject();
        const QUrl url(info["url"].toString(),QUrl::StrictMode);
        if(info["hashes"].toObject()["sha512"].toString()!=digest || info["size"].toInteger(-1)!=row.size ||
           !ModJarCache::official(url) || urls.contains(url)) continue;
        urls.append(url);
        if(urls.size()>=4) break;
    }
    return urls;
}
inline PackPending::Result download(const QString &instance,const QString &pack,const Lookup &lookup,
                                    const ContentDownload::Source &source,ContentTransfer &meter) {
    using namespace PackPending;
    const auto fail=[](const QString &reason){return Result{reason,-1};};
    if(meter.cancelled()) return fail(ContentTransfer::cancelMessage());
    const auto data=plan(instance);
    const auto game=QDir(instance).filePath("game");
    if(!data.valid || !lookup || !source || !PackFiles::plainDirectoryTree(game))
        return fail(QStringLiteral("The Modrinth manifest or instance is unavailable."));
    const PackModProvenance::Coverage history(instance,pack);
    QHash<QString,Row> wanted;
    QList<QString> order;
    constexpr qint64 limit=2LL*1024*1024*1024;
    qint64 bytes=0;
    for(const auto &r:data.rows) {
        if(meter.cancelled()) return fail(ContentTransfer::cancelMessage());
        const QFileInfo target(QDir(game).filePath(r.path));
        if((target.exists() || PackFiles::redirected(target)) || updated(r,history) ||
           intentionallyInactive(instance,r) || covered(instance,r,data.receipts,history)) continue;
        const auto hash=QString::fromLatin1(r.hash);
        if(wanted.contains(hash) || r.size>limit-bytes) continue;
        wanted.insert(hash,r);
        order.append(hash);
        bytes+=r.size;
        if(order.size()>=256) break;
    }
    if(order.isEmpty()) return fail(QStringLiteral("No missing, precisely identified Modrinth files were eligible for download."));
    QTemporaryDir downloads(QDir(instance).filePath(".withercc-exact-recovery-XXXXXX"));
    if(!downloads.isValid() || !PackFiles::plainDirectoryTree(downloads.path()))
        return fail(QStringLiteral("Could not open private staging for exact Modrinth files."));
    const QStorageInfo disk(instance);
    if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<bytes)
        return fail(QStringLiteral("Not enough disk space for exact Modrinth files."));
    meter.expected=bytes;
    qsizetype ready=0;
    for(qsizetype offset=0;offset<order.size();offset+=64) {
        const auto response=lookup(order.sliced(offset,qMin<qsizetype>(64,order.size()-offset)),meter).object();
        if(meter.cancelled()) return fail(ContentTransfer::cancelMessage());
        for(qsizetype i=offset;i<qMin<qsizetype>(offset+64,order.size());++i) {
            const auto &hash=order.at(i);
            const auto row=wanted.value(hash);
            const auto urls=exactLinks(row,response);
            if(urls.isEmpty()) continue;
            const QJsonObject pin{{"Path",row.path},{"Sha512",hash},{"Bytes",row.size}};
            const auto staged=downloads.filePath(hash);
            if(MrpackFiles::fetch(pin,urls,downloads.path(),staged,source,meter).isEmpty()) ++ready;
            if(meter.cancelled()) return fail(ContentTransfer::cancelMessage());
        }
    }
    if(!ready) return fail(QStringLiteral("No exact file was available on the official Modrinth CDN. No files were changed."));
    // The existing publisher reacquires the pack lock, re-reads the manifest,
    // rehashes staging sources, and cannot replace an existing destination.
    return addFolder(instance,QUrl::fromLocalFile(downloads.path()),meter,pack);
}
}