#include "packmodbackup_p.h"
#include "packmodstaging_p.h"
#include <QDirIterator>
#include <vector>

namespace PackModUpdate {
namespace Journal = PackModInstall::Journal;
namespace Staging = PackModInstall::Staging;

struct CleanupPlan {
    Scope scope;
    QDateTime cutoff;
    QMap<QString,QByteArray> mods;
    QVariantList rows;
    mutable std::atomic_bool current{true}, used{false};
};

namespace {
constexpr auto flags = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;

struct Locks {
    QLockFile restore, content, importing;
    explicit Locks(const QString &dir) : restore(dir+"/.withercc-restore.lock"),
        content(dir+"/.withercc-content.lock"),importing(dir+"/game/mods/.withercc-import.lock") {}
    bool acquire(const QString &dir) {
        return Journal::lockNow(restore,dir+"/.withercc-restore.lock") &&
               Journal::lockNow(content,dir+"/.withercc-content.lock") &&
               Journal::lockNow(importing,dir+"/game/mods/.withercc-import.lock");
    }
};

struct Group {
    Backup::Receipt input;
    QJsonArray entries;
    QDateTime saved;
    QStringList projects;
    QString reason = "unverified";
    qint64 bytes = 0;
    QFile marker;
    std::vector<std::unique_ptr<QFile>> originals, targets;
    bool eligible() const { return reason == "expired"; }
    QVariantMap row() const {
        return {{"backupPath",input.path},{"saved",saved},{"projects",projects},
                {"bytes",bytes},{"reason",reason},{"remove",eligible()},
                {"receiptId",input.receiptId},
                {"digest",QString::fromLatin1(QCryptographicHash::hash(input.receipt,QCryptographicHash::Sha512).toHex())}};
    }
};

// Exact, nonrecursive allowlist. Empty directories are removed separately.
// A hidden sidecar, extra JAR, symlink or partial journal protects the group.
bool exactTree(const Group &group) {
    const auto &path = group.input.path;
    if (!PackFiles::plainDirectoryTree(path+"/originals")) return false;
    QSet<QString> expected{"originals","backup.json"};
    QDirIterator top(path,flags);
    while (top.hasNext()) {
        const auto info = top.nextFileInfo();
        if (PackFiles::redirected(info) || !expected.remove(info.fileName())) return false;
    }
    if (!expected.isEmpty()) return false;
    for (const auto &value : group.entries) expected.insert(value.toObject().value("old").toString());
    QDirIterator files(path+"/originals",flags);
    while (files.hasNext()) {
        const auto info = files.nextFileInfo();
        if (!info.isFile() || PackFiles::redirected(info) || !expected.remove(info.fileName())) return false;
    }
    return expected.isEmpty();
}

bool checkedFile(QFile &file, const QString &path, const QJsonObject &row, const QString &side,
                 bool deleting, ContentTransfer &task) {
    ModrinthContent::Asset asset{row.value(side).toString(),{},row.value(side+"Bytes").toInteger(),
                                QByteArray::fromHex(row.value(side+"Sha512").toString().toLatin1())};
    return Journal::openRegular(file,path,deleting) &&
           Journal::identity(file,false) == row.value(side+"Id").toString() &&
           Staging::digestMatches(file,asset,task);
}

bool removable(const QFile &file) {
#ifdef Q_OS_WIN
    BY_HANDLE_FILE_INFORMATION info{};
    const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(file.handle()));
    return GetFileInformationByHandle(handle,&info) && info.nNumberOfLinks == 1 &&
           !(info.dwFileAttributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_REPARSE_POINT));
#else
    Q_UNUSED(file)
    return false;
#endif
}

bool pin(Group &group, const QString &mods, bool current, bool deleting, ContentTransfer &task) {
    const auto &input = group.input;
    if (!exactTree(group) || !Journal::openRegular(group.marker,input.path+"/backup.json",deleting) ||
        Journal::identity(group.marker) != input.receiptId || group.marker.size() != input.receipt.size() ||
        group.marker.read(input.receipt.size()+1) != input.receipt || (!current && !removable(group.marker))) return false;
    qint64 expanded = 0;
    for (const auto &value : group.entries) {
        const auto row = value.toObject();
        auto &file = *group.originals.emplace_back(std::make_unique<QFile>());
        if (!checkedFile(file,input.path+"/originals/"+row.value("old").toString(),row,"old",deleting,task)) return false;
        if (!current) {
            if (!removable(file)) return false;
            continue;
        }
        // A copy whose original isn't a usable JAR must never be the reason
        // another copy gets deleted, even if its own receipt has a matching hash.
        WorldZip::Layout layout;
        if (!file.seek(0) || !WorldZip::inspect(file,layout,task,false) || !Staging::hasJarContent(layout) ||
            layout.payloadBytes > WorldZip::ByteLimit-expanded || !WorldZip::verifyWorldPayload(file,layout,task))
            return false;
        expanded += layout.payloadBytes;
        auto &target = *group.targets.emplace_back(std::make_unique<QFile>());
        if (!checkedFile(target,mods+"/"+row.value("new").toString(),row,"new",false,task)) return false;
    }
    return true;
}

bool inventory(const Scope &scope, ContentTransfer &task, QMap<QString,QByteArray> &files) {
    QDeadlineTimer deadline(30000);
    const auto local = PackModReview::inventory(scope.root,scope.pack,{},deadline,task,PackModReview::HashMode::All);
    if (local.limited || local.rows.size() > 2500 || task.cancelled()) return false;
    files = PackModGraph::snapshot(local);
    for (const auto &hash : std::as_const(files)) if (hash.size() != 64) return false;
    return files.size() == local.rows.size();
}

struct Inspection {
    std::vector<std::unique_ptr<Group>> groups;
    QMap<QString,QByteArray> mods;
    QVariantList rows;
    int count = 0;
    qint64 bytes = 0;

    QString inspect(const QString &dir, const Scope &scope, const QDateTime &cutoff,
                    const Metadata &metadata, ContentTransfer &task, bool applying) {
        if (Journal::interrupted(dir)) return "interrupted";
        if (!inventory(scope,task,mods)) return "inventory";
        QStringList paths;
        QDirIterator it(dir,{".withercc-mod-backup-*"},flags);
        while (it.hasNext()) {
            if (paths.size() >= 512) return "limit";
            paths.append(it.next());
        }
        paths.sort();
        QMap<QString,QDateTime> coverage;
        int handles = 0, checks = 0;
        qint64 budget = 4LL<<30;
        const auto now = QDateTime::currentDateTimeUtc();
        for (const auto &path : paths) {
            if (task.cancelled()) return "cancelled";
            auto &group = *groups.emplace_back(std::make_unique<Group>());
            group.input.path = path;
            group.entries = Backup::readReceipt(dir,scope.pack,group.input);
            if (group.entries.isEmpty() || !exactTree(group)) { group.reason = "protected"; continue; }
            group.saved = QFileInfo(path+"/backup.json").lastModified().toUTC();
            if (!group.saved.isValid() || group.saved > now) { group.reason = "timestamp"; continue; }
            int matching = 0;
            qint64 targetBytes = 0;
            for (const auto &value : group.entries) {
                const auto row = value.toObject();
                group.projects.append(row.value("project").toString());
                group.bytes += row.value("oldBytes").toInteger();
                targetBytes += row.value("newBytes").toInteger();
                if (mods.value(row.value("new").toString()).toHex() == row.value("newSha512").toString().toLatin1())
                    ++matching;
            }
            // Never prune a group that could still restore even one live JAR.
            const bool current = matching == group.entries.size();
            if (matching && !current) { group.reason = "partial"; continue; }
            if (!current && group.saved >= cutoff) { group.reason = "recent"; continue; }
            handles += 1 + int(group.entries.size())*(current ? 2 : 1);
            budget -= group.bytes + (current ? targetBytes : 0);
            if (handles > 1024 || budget < 0 || (current && ++checks > 32)) return "limit";
            if (!pin(group,dir+"/game/mods",current,applying && !current,task)) continue;
            if (!current) { group.reason = "stale"; continue; }
            if (!Backup::canRestore(scope,path,metadata,task,mods)) continue;
            group.reason = "rollback";
            for (const auto &project : group.projects)
                if (!coverage.contains(project) || coverage.value(project) < group.saved)
                    coverage.insert(project,group.saved);
        }
        for (const auto &item : groups) {
            auto &group = *item;
            if (group.reason == "stale") {
                group.reason = "expired";
                for (const auto &project : group.projects) {
                    if (!coverage.contains(project) || coverage.value(project) <= group.saved) {
                        group.reason = "no-rollback";
                        break;
                    }
                }
            }
            if (group.eligible()) { ++count; bytes += group.bytes; }
            rows.append(group.row());
        }
        return validate(dir,scope,task);
    }

    QString validate(const QString &dir, const Scope &scope, ContentTransfer &task) const {
        if (task.cancelled()) return "cancelled";
        if (!PackFiles::plainDirectoryTree(dir+"/game/mods") || Journal::interrupted(dir)) return "interrupted";
        QMap<QString,QByteArray> after;
        if (!inventory(scope,task,after) || after != mods) return "changed";
        for (const auto &group : groups) {
            if (!group->eligible() && group->reason != "rollback") continue;
            if (!exactTree(*group) ||
                QFileInfo(group->input.path+"/backup.json").lastModified().toUTC() != group->saved) return "changed";
        }
        return {};
    }
};

QByteArray batchRecord(const CleanupPlan &plan, const Inspection &inspection) {
    QJsonArray rows;
    for (const auto &group : inspection.groups) {
        if (!group->eligible() && group->reason != "rollback") continue;
        rows.append(QJsonObject{{"stage",QFileInfo(group->input.path).fileName()},
            {"directoryId",Journal::directoryId(group->input.path)},
            {"id",Journal::identity(group->marker,false)},{"saved",group->saved.toMSecsSinceEpoch()},
            {"remove",group->eligible()},{"entries",group->entries}});
    }
    return Journal::cleanupRecord(plan.scope.pack,plan.cutoff.toMSecsSinceEpoch(),
                                  Journal::inventoryHash(inspection.mods),rows);
}

bool valid(const Scope &scope, const QString &instance) {
    return !instance.isEmpty() && PackFiles::plainDirectoryTree(instance+"/game/mods") &&
           !ModrinthContent::clientLoader(scope.loader).isEmpty() && ModrinthContent::token(scope.game);
}
}

QVariantMap reviewCleanup(Scope scope, int keepDays, const Metadata &metadata, ContentTransfer &task, CleanupTicket &out) {
    if (out) out->current.store(false);
    out.reset();
    auto fail = [](const QString &code) -> QVariantMap { return {{"error",code},{"verified",false}}; };
    if (task.cancelled()) return fail("cancelled");
    const auto dir = Backup::backupInstance(scope);
    if (!metadata || !valid(scope,dir) || keepDays < 1 || keepDays > 3650) return fail("input");
    Locks locks(dir);
    if (!locks.acquire(dir)) return fail("busy");
    auto plan = std::make_shared<CleanupPlan>();
    plan->scope = scope;
    plan->cutoff = QDateTime::currentDateTimeUtc().addDays(-keepDays);
    Inspection inspection;
    const auto error = inspection.inspect(dir,scope,plan->cutoff,metadata,task,false);
    if (task.cancelled()) return fail("cancelled");
    if (!error.isEmpty()) return fail(error);
    if (inspection.count && batchRecord(*plan,inspection).isEmpty()) return fail("limit");
    plan->mods = inspection.mods;
    plan->rows = inspection.rows;
    if (inspection.count) out = plan;
    return {{"rows",plan->rows},{"cutoff",plan->cutoff},{"verified",bool(out)},
            {"count",inspection.count},{"bytes",inspection.bytes}};
}

CleanupResult cleanup(CleanupTicket ticket, Scope scope, const Metadata &metadata,
                      ContentTransfer &task, const Editable &editable, const PackModInstall::Published &progress) {
#ifndef Q_OS_WIN
    return {"unsupported"};
#else
    if (!ticket || ticket->scope != scope || !metadata || !editable ||
        task.phase.load() == ContentTransfer::Committing) return {"invalid-plan"};
    if (task.cancelled()) return {"cancelled"};
    if (!ticket->current.load()) return {"stale"};
    if (ticket->used.exchange(true)) return {"used-plan"};
    const auto dir = Backup::backupInstance(scope);
    if (!valid(scope,dir)) return {"path"};
    Locks locks(dir);
    if (!locks.acquire(dir)) return {"busy"};
    Inspection inspection;
    try {
        if (!editable()) return {"not-editable"};
        const auto error = inspection.inspect(dir,scope,ticket->cutoff,metadata,task,true);
        if (task.cancelled()) return {"cancelled"};
        if (!error.isEmpty()) return {error};
        if (!inspection.count || inspection.rows != ticket->rows || inspection.mods != ticket->mods) return {"changed"};
        if (!editable()) return {"not-editable"};
        if (!ticket->current.load()) return {"stale"};
        if (auto reason = inspection.validate(dir,scope,task); !reason.isEmpty()) return {reason};
    } catch (...) { return {"callback"}; }
    const auto record = batchRecord(*ticket,inspection);
    if (record.isEmpty()) return {"limit"};
    Journal::CleanupProgress result{{},0,progress};
    if (!task.beginCommit()) return {"cancelled"};
    if (!Journal::writeMarker(dir,record,true)) return {"journal",dir};
    // Both paths re-open and verify every file against the durable decision.
    // Keep the operation locks until the journal itself is gone.
    inspection.groups.clear();
    try {
        if (progress) progress("journal",0);
        const auto done = Journal::resumeCleanup(dir,scope.pack,nullptr,&result);
        return {done.ok() ? "cleaned" : "incomplete",done.path,result.removed,result.bytes};
    } catch (...) {
        return {"incomplete",dir,result.removed,result.bytes};
    }
#endif
}
}
