#include "packmodjournal_p.h"
#include "packmodprovenance.h"
#include "worldzip.h"
#include <QDirIterator>
#include <QJsonObject>
#include <QSet>
#include <memory>
#include <vector>
#ifdef Q_OS_WIN
#include <io.h>
#endif

namespace PackModInstall::Journal {
namespace {
constexpr auto flags = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;
constexpr auto pattern = ".withercc-mod-backup-*";
constexpr qint64 receiptLimit = 128*1024;
bool present(const QString &path) {
    const QFileInfo f(path);
    return f.exists() || PackFiles::redirected(f);
}
bool stageName(const QString &name) {
    static const QRegularExpression allowed(R"(\A\.withercc-mod-backup-[a-zA-Z0-9]{6}\z)");
    return allowed.match(name).hasMatch();
}
QByteArray digest(const QJsonObject &obj) {
    return QCryptographicHash::hash(QJsonDocument(obj).toJson(QJsonDocument::Compact),
                                    QCryptographicHash::Sha512).toHex();
}
}

QString directoryId(const QString &path) {
#ifdef Q_OS_WIN
    if (!PackFiles::plainDirectoryTree(path)) return {};
    HANDLE dir = CreateFileW(QDir::toNativeSeparators(path).toStdWString().c_str(),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if (dir == INVALID_HANDLE_VALUE) return {};
    BY_HANDLE_FILE_INFORMATION info{};
    const bool ok = GetFileInformationByHandle(dir,&info);
    CloseHandle(dir);
    if (ok && (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
        !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return QString("%1-%2-%3").arg(info.dwVolumeSerialNumber).arg(info.nFileIndexHigh).arg(info.nFileIndexLow);
#else
    Q_UNUSED(path)
#endif
    return {};
}

QByteArray inventoryHash(const QMap<QString,QByteArray> &files) {
    QJsonObject obj;
    for (auto it = files.cbegin(); it != files.cend(); ++it)
        obj.insert(it.key(),QString::fromLatin1(it.value().toHex()));
    return digest(obj);
}

QByteArray cleanupRecord(const QString &pack, qint64 cutoff, const QByteArray &inventory, const QJsonArray &groups) {
    if (groups.isEmpty() || groups.size() > 512 || cutoff <= 0 || inventory.size() != 128) return {};
    for (const auto &group : groups)
        if (group.toObject().value("directoryId").toString().isEmpty()) return {};
    QJsonObject body{{"format",1},{"type","cleanup"},{"pack",pack},{"cutoff",cutoff},
                     {"inventory",QString::fromLatin1(inventory)},{"groups",groups}};
    body.insert("checksum",QString::fromLatin1(digest(body)));
    const auto raw = QJsonDocument(body).toJson(QJsonDocument::Compact);
    return raw.size() <= cleanupLimit ? raw : QByteArray{};
}

bool cleanupPending(const QString &instance) {
    if (present(instance+cleanupName)) return true;
    QDirIterator list(instance,{pattern},flags);
    while (list.hasNext()) {
        const auto info = list.nextFileInfo();
        if (!PackFiles::redirected(info) && present(info.absoluteFilePath()+"/cleanup.json")) return true;
    }
    return false;
}

#ifdef Q_OS_WIN
namespace {
bool writable(const QFile &file) {
    BY_HANDLE_FILE_INFORMATION info{};
    const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(file.handle()));
    return GetFileInformationByHandle(handle,&info) && info.nNumberOfLinks == 1 &&
           !(info.dwFileAttributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_REPARSE_POINT));
}

bool discard(QFile &file) {
    FILE_DISPOSITION_INFO drop{TRUE};
    const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(file.handle()));
    if (!writable(file) || !SetFileInformationByHandle(handle,FileDispositionInfo,&drop,sizeof(drop))) return false;
    file.close();
    return true;
}

QByteArray readLog(QFile &file, const QString &path, qint64 limit, bool remove) {
    if (!openRegular(file,path,remove) || (remove && !writable(file)) ||
        file.size() <= 0 || file.size() > limit) return {};
    const auto raw = file.read(limit+1);
    return raw.size() == file.size() ? raw : QByteArray{};
}

QByteArray sha(QFile &file, const ContentTransfer *task) {
    const auto size = file.size();
    QCryptographicHash hash(QCryptographicHash::Sha512);
    for (qint64 left = size; left > 0;) {
        if (task && task->cancelled()) return {};
        const auto bytes = file.read(qMin<qint64>(left,128*1024));
        if (bytes.isEmpty()) return {};
        hash.addData(bytes);
        left -= bytes.size();
    }
    return file.size() == size ? hash.result() : QByteArray{};
}

struct Group {
    QString path, marker, folderId;
    QFile receipt;
    QJsonArray entries;
    qint64 saved = 0, bytes = 0;
    bool remove = false, done = false;
    std::vector<std::unique_ptr<QFile>> originals, targets;
};

struct Replay {
    QString dir, pack;
    const ContentTransfer *task;
    QMap<QString,QByteArray> live;
    QMap<QString,qint64> coverage;
    QSet<QString> active;
    std::vector<std::unique_ptr<Group>> groups;
    qint64 budget = 4LL<<30;
    int handles = 0;

    bool cancelled() const { return task && task->cancelled(); }

    bool inventory() {
        const auto mods = dir+"/game/mods";
        if (!PackFiles::plainDirectoryTree(mods)) return false;
        int seen = 0;
        qint64 remaining = 4LL<<30;
        QDirIterator list(mods,flags);
        while (list.hasNext()) {
            if (++seen > 4096 || cancelled()) return false;
            const auto info = list.nextFileInfo();
            const auto name = info.fileName();
            if (!name.endsWith(".jar",Qt::CaseInsensitive) && !name.endsWith(".jar.disabled",Qt::CaseInsensitive)) continue;
            QFile file;
            if (live.size() >= 2500 || !WorldZip::safeName(name) ||
                !openRegular(file,info.absoluteFilePath(),false) || (remaining -= file.size()) < 0) return false;
            const auto hash = sha(file,task);
            if (hash.size() != 64) return false;
            live.insert(name,hash);
        }
        return true;
    }

    bool checkFile(QFile &file,const QString &path,const QJsonObject &entry,const QString &side,bool remove) {
        const qint64 size = entry.value(side+"Bytes").toInteger();
        return ++handles <= 1024 && (budget -= size) >= 0 && openRegular(file,path,remove) &&
               (!remove || writable(file)) && file.size() == size &&
               identity(file,false) == entry.value(side+"Id").toString() &&
               sha(file,task).toHex() == entry.value(side+"Sha512").toString().toLatin1();
    }

    // Only a prefix of the original ordered list can already be gone.
    // The marker is always the last file removed from the group.
    bool verify(Group &g, const QJsonObject &row, qint64 cutoff) {
        const auto name = row.value("stage").toString();
        if (!stageName(name) || row.size() != 6 || !row.value("remove").isBool()) return false;
        g.path = dir+"/"+name;
        g.folderId = row.value("directoryId").toString();
        g.remove = row.value("remove").toBool();
        g.saved = row.value("saved").toInteger();
        g.entries = row.value("entries").toArray();
        const auto expected = updateRecord(g.path,pack,g.entries);
        if (expected.isEmpty() || expected.size() > receiptLimit || g.saved <= 0 ||
            (g.remove && g.saved >= cutoff) || row.value("id").toString().isEmpty()) return false;
        if (g.remove) for (const auto &value : g.entries) {
            const auto entry = value.toObject();
            if (live.value(entry.value("new").toString()).toHex() == entry.value("newSha512").toString().toLatin1())
                return false;
        }
        if (!present(g.path)) { g.done = true; return g.remove; }
        if (g.folderId.isEmpty() || directoryId(g.path) != g.folderId) return false;
        QSet<QString> top;
        QDirIterator list(g.path,flags);
        while (list.hasNext()) {
            const auto info = list.nextFileInfo();
            if (PackFiles::redirected(info) || top.size() >= 2) return false;
            top.insert(info.fileName());
        }
        if (top.isEmpty()) return g.remove;
        const bool started = top.contains("cleanup.json");
        g.marker = started ? "cleanup.json" : "backup.json";
        if ((started && !g.remove) || !top.remove(g.marker) ||
            (!top.isEmpty() && !top.contains("originals")) || (!started && top.isEmpty())) return false;
        const auto marker = g.path+"/"+g.marker;
        if (++handles > 1024 || readLog(g.receipt,marker,receiptLimit,g.remove) != expected ||
            identity(g.receipt,false) != row.value("id").toString() ||
            QFileInfo(marker).lastModified().toMSecsSinceEpoch() != g.saved) return false;
        if (started) active.insert(name);
        QSet<QString> found;
        const auto originals = g.path+"/originals";
        if (top.contains("originals")) {
            if (!PackFiles::plainDirectoryTree(originals)) return false;
            QDirIterator files(originals,flags);
            while (files.hasNext()) {
                const auto info = files.nextFileInfo();
                if (found.size() >= g.entries.size() || !info.isFile() || PackFiles::redirected(info)) return false;
                found.insert(info.fileName());
            }
        }
        for (const auto &value : g.entries) {
            const auto entry = value.toObject();
            const auto old = entry.value("old").toString();
            if (!found.remove(old)) {
                if (!started || !g.originals.empty() || present(originals+"/"+old)) return false;
                continue;
            }
            auto &file = *g.originals.emplace_back(std::make_unique<QFile>());
            if (!checkFile(file,originals+"/"+old,entry,"old",g.remove)) return false;
            g.bytes += file.size();
            if (g.remove) continue;
            const auto current = entry.value("new").toString();
            auto &target = *g.targets.emplace_back(std::make_unique<QFile>());
            if (!checkFile(target,dir+"/game/mods/"+current,entry,"new",false)) return false;
        }
        if (!found.isEmpty()) return false;
        if (!g.remove) for (const auto &value : g.entries) {
            const auto project = value.toObject().value("project").toString();
            coverage[project] = qMax(coverage.value(project),g.saved);
        }
        return true;
    }

    bool covered() const {
        bool deleting = false;
        for (const auto &g : groups) if (g->remove) {
            deleting = true;
            for (const auto &value : g->entries)
                if (coverage.value(value.toObject().value("project").toString()) <= g->saved) return false;
        }
        return deleting;
    }

    bool erase(Group &g,CleanupProgress *progress) {
        if (g.done) return true;
        if (directoryId(g.path) != g.folderId || otherPending(dir)) return false;
        if (!g.marker.isEmpty()) {
            if (g.marker == "backup.json" && !renameNew(g.receipt,g.path+"/cleanup.json")) return false;
            const auto step = [&](const QString &phase,int count) {
                if (progress && progress->step) progress->step(phase,count);
            };
            step("marker",0);
            int removed = 0;
            for (auto &file : g.originals) {
                if (present(g.path+"/commit.json") || present(g.path+"/backup.json") ||
                    present(g.path+"/rolled-back.json") || !discard(*file)) return false;
                step("file",++removed);
            }
            const auto originals = g.path+"/originals";
            if (present(originals) && (!PackFiles::plainDirectoryTree(originals) || !QDir().rmdir(originals))) return false;
            step("originals",removed);
            if (!discard(g.receipt)) return false;
            step("receipt",removed);
        }
        if (directoryId(g.path) != g.folderId || !QDir().rmdir(g.path)) return false;
        if (progress) {
            progress->removed.append(g.path);
            progress->bytes += g.bytes;
            if (progress->step) progress->step("group",int(progress->removed.size()));
        }
        return true;
    }
};

// Older releases renamed the original backup receipt without writing a
// batch decision. Only that one already-started directory is in scope.
QJsonObject legacyRow(const QString &path,const QString &pack,bool remove) {
    const auto marker = path+(remove ? "/cleanup.json" : "/backup.json");
    QFile file;
    const auto raw = readLog(file,marker,receiptLimit,false);
    const auto entries = QJsonDocument::fromJson(raw).object().value("entries").toArray();
    if (raw.isEmpty() || updateRecord(path,pack,entries) != raw) return {};
    return {{"stage",QFileInfo(path).fileName()},{"id",identity(file,false)},{"remove",remove},
            {"directoryId",directoryId(path)},
            {"saved",QFileInfo(marker).lastModified().toMSecsSinceEpoch()},{"entries",entries}};
}
}
#endif

Recovery resumeCleanup(const QString &dir,const QString &pack,const ContentTransfer *task,CleanupProgress *progress) {
#ifndef Q_OS_WIN
    return {"unsupported",dir};
#else
    const auto path = dir+cleanupName;
    if (otherPending(dir)) return {"blocked",dir};
    Replay replay{dir,pack,task};
    if (!replay.inventory()) return {replay.cancelled() ? "cancelled" : "inventory",dir};
    QStringList active, history;
    QDirIterator list(dir,{pattern},flags);
    while (list.hasNext()) {
        const auto info = list.nextFileInfo();
        if (PackFiles::redirected(info) || history.size() >= 512) return {"blocked",dir};
        history.append(info.absoluteFilePath());
        if (present(info.absoluteFilePath()+"/cleanup.json")) active.append(info.fileName());
    }
    if (active.size() > 1) return {"blocked",dir};
    QFile journal;
    QJsonArray rows;
    auto cutoff = QDateTime::currentMSecsSinceEpoch();
    const bool batch = present(path);
    if (batch) {
        const auto raw = readLog(journal,path,cleanupLimit,true);
        const auto body = QJsonDocument::fromJson(raw).object();
        rows = body.value("groups").toArray();
        cutoff = body.value("cutoff").toInteger();
        if (raw.isEmpty() || cutoff > QDateTime::currentMSecsSinceEpoch() ||
            raw != cleanupRecord(pack,cutoff,inventoryHash(replay.live),rows)) return {"journal",path};
    } else {
        if (active.size() != 1 || !stageName(active.first())) return {"journal",dir};
        const auto stage = dir+"/"+active.first();
        const auto old = legacyRow(stage,pack,true);
        if (old.isEmpty()) return {"journal",stage};
        rows.append(old);
        for (const auto &candidate : history) {
            if (candidate == stage || !stageName(QFileInfo(candidate).fileName())) continue;
            const auto row = legacyRow(candidate,pack,false);
            if (row.isEmpty() || row.value("saved").toInteger() <= old.value("saved").toInteger()) continue;
            bool current = true;
            for (const auto &item : row.value("entries").toArray()) {
                const auto entry = item.toObject();
                current &= replay.live.value(entry.value("new").toString()).toHex() ==
                           entry.value("newSha512").toString().toLatin1();
            }
            if (current) rows.append(row);
        }
    }
    QSet<QString> stages;
    bool reachedRemaining = false;
    for (const auto &value : rows) {
        auto &group = *replay.groups.emplace_back(std::make_unique<Group>());
        if (!replay.verify(group,value.toObject(),cutoff))
            return {replay.cancelled() ? "cancelled" : "mismatch",group.path};
        const auto key = WorldZip::portableKey(group.path);
        if (stages.contains(key)) return {"journal",group.path};
        stages.insert(key);
        if (group.remove) {
            if (reachedRemaining && group.marker != "backup.json") return {"blocked",group.path};
            if (!group.done) reachedRemaining = true;
        }
    }
    if (active.size() != replay.active.size() || !replay.covered() || otherPending(dir)) return {"blocked",dir};
    if (replay.cancelled()) return {"cancelled",dir};
    int removed = 0;
    for (auto &group : replay.groups) if (group->remove && !group->done) {
        if (!PackModProvenance::preserve(dir,pack,QFileInfo(group->path).fileName(),group->saved,group->entries))
            return {"retry",group->path,{},0,removed};
        if (!replay.erase(*group,progress)) return {"retry",group->path,{},0,removed};
        ++removed;
    }
    if (batch && !discard(journal)) return {"retry",path,{},0,removed};
    return {"cleaned",dir,{},0,removed};
#endif
}
}
