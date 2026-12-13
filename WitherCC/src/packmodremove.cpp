#include "packmodremove.h"
#include "packmodinventory_p.h"
#include "packmodbackup_p.h"
#include "packmodstaging_p.h"
#include <QTemporaryDir>
#include <vector>

namespace PackModRemove {
namespace Journal = PackModInstall::Journal;
namespace Staging = PackModInstall::Staging;

struct Plan {
    Scope scope;
    QStringList files;
    QMap<QString,QByteArray> snapshot;
    QJsonArray entries;
    mutable std::atomic_bool current{true}, used{false};
};

namespace {
QVariantMap failure(const QString &code, const QString &detail = {}) {
    return {{"verified",false},{"error",code},{"detail",detail}};
}

QVariantMap inspect(Scope scope, const QStringList &files, const Metadata &metadata,
                    ContentTransfer &task, Ticket &out) {
    if (task.cancelled()) return failure("cancelled");
    if (files.isEmpty() || files.size() > 64) return failure("selection");
    QSet<QString> selected;
    for (const auto &file : files) {
        if (!WorldZip::safeName(file) || !PackContentFiles::isMod(file) || selected.contains(file))
            return failure("selection",file);
        selected.insert(file);
    }
    const auto instance = PackModUpdate::Backup::backupInstance(scope);
    if (instance.isEmpty() || !PackFiles::plainDirectoryTree(instance+"/game/mods")) return failure("path");
    PackModUpdate::Scan scan;
    const auto listing = PackModUpdate::installedVersions(scope,metadata,task,scan);
    if (task.cancelled()) return failure("cancelled");
    if (!scan) return listing;
    QMap<QString,QString> byFile, byVersion;
    for (const auto &mod : scan->known) {
        byFile.insert(mod.file,mod.current.project);
        byVersion.insert(mod.current.version,mod.current.project);
    }
    auto plan = std::make_shared<Plan>();
    plan->scope = scan->scope;
    plan->files = files;
    plan->snapshot = scan->files;
    QVariantList rows, problems;
    qint64 bytes = 0;
    QStringList active;
    for (const auto &name : files) {
        if (task.cancelled()) return failure("cancelled");
        if (!byFile.contains(name)) return failure(scan->files.contains(name) ? "unidentified" : "selection",name);
        const auto &mod = scan->known.constFind(byFile.value(name)).value();
        const auto &release = mod.current;
        if ((bytes += release.jar.size) > (1LL<<30)) return failure("limit",name);
        QFile source;
        if (!Journal::openRegular(source,instance+"/game/mods/"+name,false) ||
            !Staging::digestMatches(source,release.jar,task)) return failure(task.cancelled() ? "cancelled" : "changed",name);
        const auto id = Journal::identity(source,false);
        if (id.isEmpty()) return failure("original",name);
        const auto hash = QString::fromLatin1(release.jar.hash.toHex());
        plan->entries.append(QJsonObject{{"project",release.project},{"version",release.version},{"file",name},
            {"bytes",release.jar.size},{"sha512",hash},{"id",id}});
        rows.append(QVariantMap{{"project",release.project},{"version",release.version},{"label",release.label},
            {"file",name},{"enabled",mod.enabled},{"bytes",release.jar.size},{"sha512",hash}});
        if (mod.enabled) active.append(release.project);
    }
    if (!active.isEmpty() && !scan->unknownActive.isEmpty()) return failure("unidentified",scan->unknownActive.first());

    // Reverse required edges, including dependencies specified by version only.
    // A project requirement still protects the provider when its version is
    // already out of date. Disabled consumers do not participate.
    QMap<QString,QSet<QString>> consumers;
    for (const auto &mod : scan->known) {
        if (!mod.enabled || active.isEmpty()) continue;
        for (const auto &need : mod.current.needs) {
            if (need.incompatible) continue;
            const auto pinned = byVersion.value(need.version);
            if (!pinned.isEmpty() && !need.project.isEmpty() && pinned != need.project)
                return failure("dependency-metadata",mod.file);
            const auto provider = need.project.isEmpty() ? pinned : need.project;
            if (provider.isEmpty()) continue;
            consumers[provider].insert(mod.current.project);
            if (active.contains(provider) && !selected.contains(mod.file) && problems.size() < 64)
                problems.append(QVariantMap{{"code","required"},{"project",mod.current.project},{"file",mod.file},
                    {"related",provider},{"version",need.version}});
        }
    }
    // Report the full reverse closure for display only. Never expand selection.
    QSet<QString> reached(active.begin(),active.end());
    QStringList queue = active, affected;
    for (int i = 0; i < queue.size(); ++i) {
        const auto next = consumers.value(queue.at(i));
        for (const auto &project : next) {
            if (reached.contains(project)) continue;
            reached.insert(project);
            queue.append(project);
            affected.append(scan->known.constFind(project)->file);
        }
    }
    affected.sort();
    if (task.cancelled()) return failure("cancelled");
    if (Journal::interrupted(instance)) return failure("interrupted");
    if (problems.isEmpty()) out = plan;
    return {{"verified",bool(out)},{"rows",rows},{"bytes",bytes},{"problems",problems},{"affected",affected}};
}

struct Move {
    QString name, id;
    ModrinthContent::Asset asset;
    QFile file;
    bool saved = false;
    explicit Move(const QJsonObject &entry) : name(entry.value("file").toString()),id(entry.value("id").toString()),
        asset{name,{},entry.value("bytes").toInteger(),QByteArray::fromHex(entry.value("sha512").toString().toLatin1())} {}
    bool verified(const ContentTransfer &task) {
        return Journal::identity(file,false) == id && Staging::digestMatches(file,asset,task);
    }
};

class Transaction {
    const Plan &plan;
    const QString instance, mods;
    ContentTransfer &task;
    const Editable &editable;
    QString stage, originals, stageId, originalsId;
    std::vector<std::unique_ptr<Move>> moves;
    QFile marker;
    bool marked = false;

    bool safe() const {
        return !stageId.isEmpty() && !originalsId.isEmpty() && Journal::directoryId(stage) == stageId &&
               Journal::directoryId(originals) == originalsId && PackFiles::plainDirectoryTree(mods);
    }
    QString check() const {
        if (task.cancelled()) return "cancelled";
        if (!editable()) return "not-editable";
        if (!plan.current.load()) return "stale";
        if (!safe() || Journal::interrupted(instance,stage)) return "interrupted";
        return task.cancelled() ? "cancelled" : QString{};
    }
    bool unchanged(bool after) const {
        // On Windows a second reader may not share DELETE access with our
        // already verified move handles. After moving, do not skip those
        // names: a new file in a vacated slot must block the commit.
        QSet<QString> held;
        auto expected = plan.snapshot;
        for (const auto &name : plan.files) {
            expected.remove(name);
            if (!after) held.insert(name);
        }
        QDeadlineTimer deadline(30000);
        const auto local = PackModReview::inventory(plan.scope.root,plan.scope.pack,{},deadline,task,
                                                   PackModReview::HashMode::All,held);
        return !local.limited && local.rows.size() == expected.size() && PackModGraph::snapshot(local) == expected;
    }
    QString execute(const PackModInstall::Published &notify,Result &result) {
        if (auto reason = check(); !reason.isEmpty()) return reason;
        for (const auto &entry : plan.entries) {
            auto &item = *moves.emplace_back(std::make_unique<Move>(entry.toObject()));
            result.file = item.name;
            if (!Journal::openRegular(item.file,mods+"/"+item.name,true) || !item.verified(task)) return "original";
        }
        if (auto reason = check(); !reason.isEmpty()) return reason;
        if (!unchanged(false)) return "changed";
        const auto record = Journal::removalRecord(stage,plan.scope.pack,plan.entries);
        if (record.isEmpty() || !Journal::writeMarker(stage,record)) return "journal";
        if (!Journal::openRegular(marker,stage+"/commit.json",true) || marker.read(record.size()+1) != record)
            return "journal";
        marked = true;
        int count = 0;
        for (auto &item : moves) {
            result.file = item->name;
            if (auto reason = check(); !reason.isEmpty()) return reason;
            if (!Journal::renameNew(item->file,originals+"/"+item->name)) return "backup";
            item->saved = true;
            if (!item->verified(task)) return "sha512";
            ++count;
            if (notify) notify(item->name,count);
        }
        if (auto reason = check(); !reason.isEmpty()) return reason;
        if (!unchanged(true)) return "changed";
        if (!plan.current.load() || !safe() || Journal::interrupted(instance,stage)) return "interrupted";
        if (!task.beginCommit()) return "cancelled";
        if (!Journal::renameNew(marker,stage+"/removed.json")) return "journal";
        result.file.clear();
        result.removed = count;
        return "removed";
    }

    void rollback(Result &result) {
        const ContentTransfer restore;
        for (auto it = moves.rbegin(); it != moves.rend(); ++it) {
            auto &item = **it;
            if (!item.saved) continue;
            if (!safe() || !item.verified(restore) || !Journal::renameNew(item.file,mods+"/"+item.name))
                result.rollbackFailed.append(item.name);
        }
        if (!result.rollbackFailed.isEmpty() || !safe()) return;
        // Never unlink a path that may have been occupied by somebody else.
        if (marked) {
#ifdef Q_OS_WIN
            if (!marker.isOpen()) return;
            FILE_DISPOSITION_INFO drop{TRUE};
            const auto h = reinterpret_cast<HANDLE>(_get_osfhandle(marker.handle()));
            if (!SetFileInformationByHandle(h,FileDispositionInfo,&drop,sizeof(drop))) return;
            marker.close();
#endif
        }
        if (QDir().rmdir(originals) && QDir().rmdir(stage)) result.backupPath.clear();
    }
public:
    Transaction(const Plan &plan,const QString &instance,ContentTransfer &task,const Editable &editable)
        : plan(plan),instance(instance),mods(instance+"/game/mods"),task(task),editable(editable) {}
    Result run(const PackModInstall::Published &notify) {
        QTemporaryDir directory(instance+"/.withercc-mod-removal-XXXXXX");
        if (!directory.isValid()) return {"stage"};
        directory.setAutoRemove(false);
        stage = directory.path();
        originals = stage+"/originals";
        if (!QDir().mkdir(originals)) { QDir().rmdir(stage); return {"stage"}; }
        stageId = Journal::directoryId(stage);
        originalsId = Journal::directoryId(originals);
        Result result;
        result.backupPath = stage;
        try { result.code = execute(notify,result); }
        catch (...) { result.code = "callback"; }
        if (task.cancelled()) result.code = "cancelled";
        if (!result.ok()) rollback(result);
        return result;
    }
};
}

QVariantMap review(Scope scope, const QStringList &files, const Metadata &metadata,
                   ContentTransfer &task, Ticket &out) {
    if (out) out->current.store(false);
    out.reset();
    return inspect(scope,files,metadata,task,out);
}

Result apply(Ticket ticket, Scope scope, const Metadata &metadata, ContentTransfer &task,
             const Editable &editable, const PackModInstall::Published &moved) {
#ifndef Q_OS_WIN
    return {"unsupported"};
#else
    scope.loader = ModrinthContent::clientLoader(scope.loader);
    if (!ticket || ticket->scope != scope || !metadata || !editable ||
        task.phase.load() == ContentTransfer::Committing) return {"invalid-plan"};
    if (task.cancelled()) return {"cancelled"};
    if (!ticket->current.load()) return {"stale"};
    if (ticket->used.exchange(true)) return {"used-plan"};
    const auto instance = PackModUpdate::Backup::backupInstance(scope);
    const auto mods = instance+"/game/mods";
    if (instance.isEmpty() || !PackFiles::plainDirectoryTree(mods)) return {"path"};
    const auto restorePath = instance+"/.withercc-restore.lock", contentPath = instance+"/.withercc-content.lock";
    const auto importPath = mods+"/.withercc-import.lock";
    QLockFile restore(restorePath), content(contentPath), importing(importPath);
    if (!Journal::lockNow(restore,restorePath) || !Journal::lockNow(content,contentPath) ||
        !Journal::lockNow(importing,importPath)) return {"busy"};
    if (Journal::interrupted(instance)) return {"interrupted"};
    try { if (!editable()) return {"not-editable"}; }
    catch (...) { return {"callback"}; }
    Ticket fresh;
    const auto check = inspect(scope,ticket->files,metadata,task,fresh);
    if (task.cancelled()) return {"cancelled"};
    if (!fresh) return {check.value("problems").toList().isEmpty() ? check.value("error").toString() : "required",
                        check.value("detail").toString()};
    if (fresh->entries != ticket->entries || fresh->snapshot != ticket->snapshot) return {"changed"};
    return Transaction(*ticket,instance,task,editable).run(moved);
#endif
}
}
