#include "packmodremove.h"
#include "packmodinventory_p.h"
#include "packmodbackup_p.h"
#include "packmodstaging_p.h"
#include <QDirIterator>
#include <QTemporaryDir>
#include <vector>

namespace PackModRemove {
namespace Journal = PackModInstall::Journal;
namespace Staging = PackModInstall::Staging;

struct RestorePlan {
    Scope scope;
    QString path, receiptId;
    QByteArray receipt;
    QJsonArray entries;
    QMap<QString,QByteArray> snapshot;
    QList<ModrinthContent::Asset> assets;
    qint64 bytes = 0;
    mutable std::atomic_bool current{true}, used{false};
};

namespace {
constexpr auto flags = QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot;
struct Sources {
    QFile receipt;
    std::vector<std::unique_ptr<QFile>> files;
};

QVariantMap failure(const QString &code,const QString &detail = {}) {
    return {{"verified",false},{"error",code},{"detail",detail}};
}

QString jarKey(const QString &name) {
    auto key = WorldZip::portableKey(name);
    if (key.endsWith(".jar.disabled")) key.chop(9);
    return key;
}

bool exactDirectory(const QString &path,QSet<QString> expected,const QString &directory = {}) {
    if (!PackFiles::plainDirectoryTree(path)) return false;
    QDirIterator iterator(path,flags);
    while (iterator.hasNext()) {
        const auto info = iterator.nextFileInfo();
        if (PackFiles::redirected(info) || !expected.remove(info.fileName()) ||
            (info.fileName() == directory ? !info.isDir() : !info.isFile())) return false;
    }
    return expected.isEmpty();
}

bool intact(const RestorePlan &plan) {
    QSet<QString> originals;
    for (const auto &value : plan.entries) originals.insert(value.toObject().value("file").toString());
    return exactDirectory(plan.path,{"removed.json","originals"},"originals") &&
           exactDirectory(plan.path+"/originals",originals) &&
           Journal::removalRecord(plan.path,plan.scope.pack,plan.entries) == plan.receipt;
}

bool readReceipt(const QString &instance,RestorePlan &plan,QFile &file) {
    static const QRegularExpression folder(R"(\A\.withercc-mod-removal-[a-zA-Z0-9]{6}\z)");
    const auto name = QFileInfo(plan.path).fileName();
    constexpr qint64 limit = 128*1024;
    if (instance.isEmpty() || !folder.match(name).hasMatch() || plan.path != instance+"/"+name ||
        !Journal::openRegular(file,plan.path+"/removed.json",false) || file.size() <= 0 || file.size() > limit)
        return false;
    plan.receiptId = Journal::identity(file);
    plan.receipt = file.read(limit+1);
    if (plan.receiptId.isEmpty() || plan.receipt.size() != file.size()) return false;
    plan.entries = QJsonDocument::fromJson(plan.receipt).object().value("entries").toArray();
    return !plan.entries.isEmpty() && intact(plan);
}

QVariantMap inspect(Scope scope,const QString &path,const Metadata &metadata,ContentTransfer &task,
                    RestoreTicket &out,Sources &sources) {
    if (task.cancelled()) return failure("cancelled");
    scope.loader = ModrinthContent::clientLoader(scope.loader);
    const auto dir = PackModUpdate::Backup::backupInstance(scope);
    if (dir.isEmpty() || !PackFiles::plainDirectoryTree(dir+"/game/mods")) return failure("path");
    if (Journal::interrupted(dir)) return failure("interrupted");
    auto plan = std::make_shared<RestorePlan>();
    plan->scope = scope;
    plan->path = QDir::fromNativeSeparators(path);
    if (!readReceipt(dir,*plan,sources.receipt)) return failure("receipt");

    PackModUpdate::Scan scan;
    auto listing = PackModUpdate::installedVersions(scope,metadata,task,scan);
    if (task.cancelled()) return failure("cancelled");
    if (!scan) return listing;
    plan->snapshot = scan->files;
    QSet<QString> names;
    QSet<QByteArray> hashes;
    QMap<QString,QString> owners;
    for (auto it = scan->files.cbegin(); it != scan->files.cend(); ++it) {
        names.insert(jarKey(it.key()));
        hashes.insert(it.value());
    }
    for (const auto &mod : scan->known) owners.insert(mod.current.version,mod.current.project);
    QStringList lookup;
    qint64 expanded = 0;
    for (const auto &value : std::as_const(plan->entries)) {
        const auto entry = value.toObject();
        const auto name = entry.value("file").toString(), project = entry.value("project").toString();
        const auto version = entry.value("version").toString(), hex = entry.value("sha512").toString();
        const auto hash = QByteArray::fromHex(hex.toLatin1());
        if (names.contains(jarKey(name))) return failure("collision",name);
        if (hashes.contains(hash)) return failure("duplicate",name);
        if (scan->known.contains(project) || owners.contains(version)) return failure("project-conflict",project);
        names.insert(jarKey(name));
        hashes.insert(hash);
        owners.insert(version,project);
        ModrinthContent::Asset asset{name,{},entry.value("bytes").toInteger(),hash};
        auto &file = *sources.files.emplace_back(std::make_unique<QFile>());
        if (!Journal::openRegular(file,plan->path+"/originals/"+name,false) ||
            Journal::identity(file,false) != entry.value("id").toString()) return failure("backup-changed",name);
        if (!Staging::digestMatches(file,asset,task)) return failure(task.cancelled() ? "cancelled" : "sha512",name);
        WorldZip::Layout layout;
        if (!file.seek(0) || !WorldZip::inspect(file,layout,task,false) || !Staging::hasJarContent(layout) ||
            layout.payloadBytes > WorldZip::ByteLimit-expanded || !WorldZip::verifyWorldPayload(file,layout,task))
            return failure(task.cancelled() ? "cancelled" : "jar",name);
        expanded += layout.payloadBytes;
        plan->assets.append(asset);
        plan->bytes += asset.size;
        lookup.append(hex);
    }

    QMap<QString,PackModUpdate::Release> versions, active;
    if (!PackModUpdate::lookupVersions(scope,lookup,metadata,task,versions))
        return failure(task.cancelled() ? "cancelled" : "lookup");
    QVariantList rows;
    for (const auto &value : std::as_const(plan->entries)) {
        const auto entry = value.toObject();
        const auto name = entry.value("file").toString(), hex = entry.value("sha512").toString();
        const auto release = versions.constFind(hex);
        if (release == versions.cend() || release->project != entry.value("project").toString() ||
            release->version != entry.value("version").toString() || release->jar.size != entry.value("bytes").toInteger())
            return failure("backup-metadata",name);
        const bool enabled = !name.endsWith(".disabled",Qt::CaseInsensitive);
        if (enabled) active.insert(release->project,*release);
        rows.append(QVariantMap{{"file",name},{"project",release->project},{"version",release->version},
            {"label",release->label},{"enabled",enabled},{"bytes",release->jar.size},{"sha512",hex}});
    }
    if (!active.isEmpty() && !scan->unknownActive.isEmpty()) return failure("unidentified",scan->unknownActive.first());
    auto consistent = [&](const PackModUpdate::Release &release) {
        for (const auto &need : release.needs)
            if (!need.project.isEmpty() && owners.contains(need.version) && owners.value(need.version) != need.project)
                return false;
        return true;
    };
    for (const auto &mod : scan->known)
        if (mod.enabled && !consistent(mod.current)) return failure("dependency-metadata",mod.file);
    for (const auto &release : std::as_const(active))
        if (!consistent(release)) return failure("dependency-metadata",release.project);
    const auto problems = PackModUpdate::dependencyProblems(scan->known,active);
    if (task.cancelled()) return failure("cancelled");
    if (!intact(*plan)) return failure("receipt");
    if (Journal::interrupted(dir)) return failure("interrupted");
    if (problems.isEmpty()) out = plan;
    return {{"verified",bool(out)},{"rows",rows},{"bytes",plan->bytes},{"backupPath",plan->path},{"problems",problems}};
}

class RestoreTransaction {
    const RestorePlan &plan;
    const QString dir, mods;
    Sources &sources;
    ContentTransfer &task;
    const Editable &editable;
    QString stage, stageId;
    QFile marker;
    bool marked = false;
    std::vector<std::unique_ptr<Staging::Staged>> files;

    QString check() const {
        if (task.cancelled()) return "cancelled";
        if (!editable()) return "not-editable";
        if (!plan.current.load()) return "stale";
        if (stageId.isEmpty() || Journal::removalDirectoryId(stage) != stageId ||
            !PackFiles::plainDirectoryTree(mods) || Journal::interrupted(dir,stage)) return "interrupted";
        return task.cancelled() ? "cancelled" : QString{};
    }
    bool unchanged(const QSet<QString> &published = {}) const {
        QDeadlineTimer deadline(30000);
        const auto local = PackModReview::inventory(plan.scope.root,plan.scope.pack,{},deadline,task,
                                                    PackModReview::HashMode::All,published);
        return !local.limited && local.rows.size() == plan.snapshot.size() &&
               PackModGraph::snapshot(local) == plan.snapshot && intact(plan);
    }
    QString execute(const PackModInstall::Published &notify,RestoreResult &r) {
        if (auto reason = check(); !reason.isEmpty()) return reason;
        task.expected = plan.bytes;
        task.copied = 0;
        qint64 copied = 0, expanded = 0;
        QJsonArray entries;
        for (const auto &asset : plan.assets) {
            if (task.cancelled()) return "cancelled";
            r.file = asset.name;
            const auto index = files.size();
            auto &item = *files.emplace_back(std::make_unique<Staging::Staged>(asset,
                stage+"/"+QString::number(index)+".part",mods));
            const auto error = Staging::prepare(item,{},task,plan.bytes,copied,expanded,sources.files[index].get());
            if (!error.isEmpty()) return error;
            entries.append(QJsonObject{{"file",asset.name},{"bytes",asset.size},{"id",Journal::identity(item.file,false)},
                {"sha512",QString::fromLatin1(asset.hash.toHex())}});
        }
        if (auto reason = check(); !reason.isEmpty()) return reason;
        if (!unchanged()) return "changed";
        const auto record = Journal::restoreRecord(stage,plan.scope.pack,entries);
        if (record.isEmpty() || !Journal::writeMarker(stage,record) ||
            !Journal::openRegular(marker,stage+"/commit.json",true) || marker.read(record.size()+1) != record)
            return "journal";
        marked = true;
        QSet<QString> published;
        for (auto &item : files) {
            r.file = item->asset.name;
            if (auto reason = check(); !reason.isEmpty()) return reason;
            if (!Journal::moveRemovalFile(item->file,item->temp,item->target,&item->published)) return "collision";
            published.insert(item->asset.name);
            if (notify) notify(r.file,int(published.size()));
        }
        if (auto reason = check(); !reason.isEmpty()) return reason;
        if (!unchanged(published)) return "changed";
#ifndef Q_OS_WIN
        for (const auto &item:files)
            if (!item->owns(item->target) || !Staging::digestMatches(item->file,item->asset,task)) return "changed";
#endif
        if (!task.beginCommit()) return "cancelled";
        if (!Journal::moveRemovalFile(marker,stage+"/commit.json",stage+"/restored.json")) return "journal";
        r.file.clear();
        r.restored = int(files.size());
        return "restored";
    }

public:
    RestoreTransaction(const RestorePlan &plan,const QString &dir,Sources &sources,
                       ContentTransfer &task,const Editable &editable)
        : plan(plan),dir(dir),mods(dir+"/game/mods"),sources(sources),task(task),editable(editable) {}
    RestoreResult run(const PackModInstall::Published &notify) {
        QTemporaryDir directory(dir+"/.withercc-mod-install-XXXXXX");
        if (!directory.isValid()) return {"stage"};
        directory.setAutoRemove(false);
        stage = directory.path();
        stageId = Journal::removalDirectoryId(stage);
        RestoreResult r;
        try { r.code = execute(notify,r); }
        catch (...) { r.code = "callback"; }
        if (task.cancelled()) r.code = "cancelled";
        const auto ownsStage=[&]{return !stageId.isEmpty() && Journal::removalDirectoryId(stage)==stageId;};
        bool clean = ownsStage();
        for (auto it = files.rbegin(); it != files.rend(); ++it) {
            auto &item = **it;
            if (r.ok()) {
                item.file.close();
                continue;
            }
            const bool wasPublished=item.published;
            bool reverted=ownsStage() && PackFiles::plainDirectoryTree(mods);
#ifndef Q_OS_WIN
            if (reverted && wasPublished) {
                reverted=Journal::moveRemovalFile(item.file,item.target,item.temp);
                if (reverted) item.published=false;
            }
#endif
            if (!reverted || !item.discard()) {
                clean = false;
                if (wasPublished) r.rollbackFailed.append(item.asset.name);
            }
        }
        if (clean && marked && ownsStage())
            clean=Journal::discardRemovalMarker(marker,stage+(r.ok()?"/restored.json":"/commit.json"));
        if (!clean || !ownsStage() || !QDir().rmdir(stage))
            r.recoveryPath = stage;
        return r;
    }
};
}

QVariantMap backups(const Scope &scope) {
    const auto instance = PackModUpdate::Backup::backupInstance(scope);
    if (instance.isEmpty()) return failure("path");
    QDirIterator it(instance,{".withercc-mod-removal-*"},QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
    QVariantList history;
    int seen = 0;
    while (it.hasNext()) {
        if (++seen > 512) return {{"rows",history},{"limited",true}};
        RestorePlan item;
        item.path = it.next();
        item.scope = scope;
        QFile receipt;
        if (!readReceipt(instance,item,receipt)) continue;
        QStringList files;
        for (const auto &entry : std::as_const(item.entries)) files.append(entry.toObject().value("file").toString());
        history.append(QVariantMap{{"backupPath",item.path},{"files",files},
            {"saved",QFileInfo(item.path+"/removed.json").lastModified().toUTC()}});
    }
    return {{"rows",history},{"limited",false}};
}

QVariantMap reviewRestore(Scope scope,const QString &backupPath,const Metadata &metadata,
                          ContentTransfer &task,RestoreTicket &out) {
    if (out) out->current.store(false);
    out.reset();
    Sources sources;
    return inspect(scope,backupPath,metadata,task,out,sources);
}

RestoreResult restore(RestoreTicket ticket, Scope scope, const Metadata &metadata, ContentTransfer &task,
                      const Editable &editable, const PackModInstall::Published &published) {
#if !defined(Q_OS_WIN) && !defined(Q_OS_LINUX) && !defined(Q_OS_MACOS)
    return {"unsupported"};
#else
    scope.loader = ModrinthContent::clientLoader(scope.loader);
    if (!ticket || ticket->scope != scope || !metadata || !editable ||
        task.phase.load() == ContentTransfer::Committing) return {"invalid-plan"};
    if (task.cancelled()) return {"cancelled"};
    if (!ticket->current.load()) return {"stale"};
    if (ticket->used.exchange(true)) return {"used-plan"};
    const auto instance = PackModUpdate::Backup::backupInstance(scope);
    if (instance.isEmpty() || !PackFiles::plainDirectoryTree(instance+"/game/mods")) return {"path"};
    const auto restorePath = instance+"/.withercc-restore.lock", contentPath = instance+"/.withercc-content.lock";
    const auto importPath = instance+"/game/mods/.withercc-import.lock";
    QLockFile restoring(restorePath), content(contentPath), importing(importPath);
    if (!Journal::lockNow(restoring,restorePath) || !Journal::lockNow(content,contentPath) ||
        !Journal::lockNow(importing,importPath)) return {"busy"};
    if (Journal::interrupted(instance)) return {"interrupted"};
    try { if (!editable()) return {"not-editable"}; }
    catch (...) { return {"callback"}; }
    Sources sources;
    RestoreTicket fresh;
    const auto check = inspect(scope,ticket->path,metadata,task,fresh,sources);
    if (task.cancelled()) return {"cancelled"};
    if (!fresh) {
        const auto problems = check.value("problems").toList();
        if (!problems.isEmpty()) {
            const auto problem = problems.first().toMap();
            return {problem.value("code").toString(),problem.value("project").toString()};
        }
        return {check.value("error").toString(),check.value("detail").toString()};
    }
    if (fresh->receipt != ticket->receipt || fresh->receiptId != ticket->receiptId ||
        fresh->snapshot != ticket->snapshot) return {"changed"};
    return RestoreTransaction(*ticket,instance,sources,task,editable).run(published);
#endif
}
}
