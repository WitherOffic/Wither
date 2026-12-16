#pragma once
#include "contenttransfer.h"
#include "packfiles.h"
#include <QJsonDocument>
#include <QSaveFile>

namespace OfficialClientMetadata {
enum class Repair { NoChange, Restored, Unavailable };
// Caller must first verify the bytes against Mojang's official release manifest.
// This repairs one managed JSON only. No cache-derived bytes, jars, mods or game
// data are written by this helper.
inline Repair restore(const QString &runtime,const QString &version,const QByteArray &verified,ContentTransfer &task) {
    constexpr qsizetype Limit=2*1024*1024;
    if(task.cancelled() || !PackFiles::portableName(version) || verified.isEmpty() || verified.size()>Limit ||
       !PackFiles::plainDirectoryTree(runtime)) return Repair::Unavailable;
    const auto release=QJsonDocument::fromJson(verified).object();
    if(release["id"]!=version || release["type"]!="release" || release.contains("inheritsFrom")) return Repair::Unavailable;
    const auto path=QDir(runtime).filePath("versions/"+version+"/"+version+".json");
    QFileInfo metadata(path);
    if(!metadata.isFile() || PackFiles::redirected(metadata) || !PackFiles::plainDirectoryTree(metadata.absolutePath()))
        return Repair::Unavailable;
    QFile existing(path);
    if(!existing.open(QIODevice::ReadOnly)) return Repair::Unavailable;
    const auto previous=existing.read(Limit+1);
    if(existing.error()!=QFile::NoError) return Repair::Unavailable;
    existing.close();
    if(previous==verified) return Repair::NoChange;
    QSaveFile target(path);
    target.setDirectWriteFallback(false);
    if(task.cancelled() || !target.open(QIODevice::WriteOnly) || target.write(verified)!=verified.size())
        return Repair::Unavailable;
    metadata.refresh();
    QFile recheck(path);
    if(task.cancelled() || !metadata.isFile() || PackFiles::redirected(metadata) ||
       !PackFiles::plainDirectoryTree(metadata.absolutePath()) || !recheck.open(QIODevice::ReadOnly) ||
       recheck.read(Limit+1)!=previous || recheck.error()!=QFile::NoError) return Repair::Unavailable;
    recheck.close();
    return !task.cancelled() && target.commit()?Repair::Restored:Repair::Unavailable;
}
}