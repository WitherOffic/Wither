#pragma once
#include "packmodrecovery.h"
#include <QFile>
#include <QJsonArray>
#include <QLockFile>
#include <QMap>
#include <functional>

namespace PackModInstall::Journal {
bool sync(QFileDevice &file);
bool openRegular(QFile &file, const QString &path, bool movable);
inline constexpr auto cleanupName = "/.withercc-mod-cleanup.json";
inline constexpr qint64 cleanupLimit = 4LL<<20;
bool writeMarker(const QString &stage, const QByteArray &bytes, bool cleanup = false);
bool cleanupPending(const QString &instance);
bool otherPending(const QString &instance);
QString directoryId(const QString &path);
QByteArray inventoryHash(const QMap<QString,QByteArray> &files);
QByteArray cleanupRecord(const QString &pack, qint64 cutoff, const QByteArray &inventory, const QJsonArray &groups);
struct CleanupProgress {
    QStringList removed;
    qint64 bytes = 0;
    std::function<void(const QString &,int)> step;
};
Recovery resumeCleanup(const QString &instance, const QString &pack, const ContentTransfer *task,
                       CleanupProgress *progress = nullptr);
QByteArray updateRecord(const QString &stage, const QString &pack, const QJsonArray &entries);
QByteArray removalRecord(const QString &stage, const QString &pack, const QJsonArray &entries);
QByteArray restoreRecord(const QString &stage, const QString &pack, const QJsonArray &entries);
QString identity(const QFile &file, bool includeCreationTime = true);
bool write(const QString &stage, const QString &pack, const QJsonArray &entries,
           const QMap<QString,QByteArray> &required);
bool interrupted(const QString &instance, const QString &ownStage = {});
bool lockNow(QLockFile &lock, const QString &path);
bool renameNew(QFile &file, const QString &target, const QString &sourcePath = {});
// Removal journals require an atomic no-overwrite move, not the two-step
// hard link used by the installation transaction on POSIX.
QString removalDirectoryId(const QString &path);
bool moveRemovalFile(QFile &file,const QString &source,const QString &target,bool *moved=nullptr);
bool openCleanupFile(QFile &file,const QString &path,bool movable);
bool cleanupFileWritable(const QFile &file);
bool eraseCleanupFile(QFile &file,const QString &path,const QString &parentId);
bool eraseCleanupFolder(const QString &path,const QString &id,const QString &parentId);
bool syncCleanupFolder(const QString &path,const QString &id);
bool discardRemovalMarker(QFile &file,const QString &path);
}
