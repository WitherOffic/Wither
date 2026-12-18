#include "packmodupdate.h"
#include "packmodbackup_p.h"
#include "packmodinventory_p.h"
#include "packmodstaging_p.h"
#include "plainfabricupdate_p.h"
#include <QDirIterator>
#include <QTemporaryDir>
#include <vector>

namespace PackModUpdate {
namespace Journal = PackModInstall::Journal;
namespace Staging = PackModInstall::Staging;

struct Plan {
    Scan scan;
    QStringList projects;
    qint64 bytes = 0;
    mutable std::atomic_bool used{false};
};
struct RollbackPlan : Backup::Receipt {
    Ticket plan;
    QMap<QString,QString> originalIds, installedIds;
};

namespace {
constexpr qint64 MaxFile = 512LL << 20;
constexpr qint64 MaxBatch = 1LL << 30;
QString key(const QString &name) { return WorldZip::portableKey(name); }
QString jarKey(const QString &name) {
    auto value = key(name);
    if (value.endsWith(".jar.disabled")) value.chop(9);
    return value;
}

std::optional<Release> parseRelease(QJsonObject obj, const Scope &scope) {
    const auto project = obj.value("project_id").toString();
    const auto version = obj.value("id").toString();
    const auto date = QDateTime::fromString(obj.value("date_published").toString(),Qt::ISODate);
    const auto deps = obj.value("dependencies");
    const auto files = obj.value("files").toArray();
    if (!ModrinthContent::id(project) || !ModrinthContent::id(version) || !date.isValid() ||
        !deps.isArray() || deps.toArray().size() > 64 || files.size() > 40) return {};
    QJsonArray allowed;
    for (const auto &f : files) {
        const auto type = f.toObject().value("file_type").toString();
        if (type != "sources" && type != "dev" && type != "javadoc") allowed.append(f);
    }
    obj["files"] = allowed;
    const auto asset = ModrinthContent::resolve(QJsonDocument(obj),{"mod",project,version,{}},project,scope.game,scope.loader);
    if (!asset || asset->size > MaxFile || asset->name.size() < 5) return {};
    auto label = obj.value("version_number").toString().simplified().left(120);
    if (label.isEmpty() || !PackFiles::plain(label)) label = version;
    Release release{project,version,label,date,*asset,{}};
    for (const auto &value : deps.toArray()) {
        const auto dep = value.toObject();
        const auto type = dep.value("dependency_type").toString();
        if (type == "optional" || type == "embedded") continue;
        const auto p = dep.value("project_id"), v = dep.value("version_id");
        auto invalid = [](const QJsonValue &id) {
            return !id.isNull() && !id.isUndefined() && !ModrinthContent::id(id.toString());
        };
        if ((type != "required" && type != "incompatible") || invalid(p) || invalid(v) ||
            (p.toString().isEmpty() && v.toString().isEmpty())) return {};
        release.needs.append({p.toString(),v.toString(),type == "incompatible"});
    }
    return release;
}

QVariantMap display(const Local &local) {
    const auto &next = *local.next;
    return {{"project",local.current.project},{"file",local.file},{"enabled",local.enabled},
            {"currentId",local.current.version},{"current",local.current.label},{"targetId",next.version},
            {"target",next.label},{"filename",local.target()},{"bytes",next.jar.size},
            {"sha512",QString::fromLatin1(next.jar.hash.toHex())}};
}

QVariantMap failure(const QString &code, const QString &detail = {}) {
    return {{"error",code},{"detail",detail},{"verified",false}};
}

QJsonDocument request(const Metadata &provider, const QString &route, const QStringList &hashes,
                      const Scope &scope, ContentTransfer &task) {
    QJsonObject body{{"hashes",QJsonArray::fromStringList(hashes)},{"algorithm","sha512"}};
    if (route == "version_files/update") {
        body["loaders"] = QJsonArray{scope.loader};
        body["game_versions"] = QJsonArray{scope.game};
        body["version_types"] = QJsonArray{"release"};
    }
    if (task.cancelled()) return {};
    try { return provider(route,body,task); }
    catch (...) { return {}; }
}

bool satisfied(const Requirement &need, const QMap<QString,QString> &projects,
               const QSet<QString> &versions) {
    const bool present = need.project.isEmpty() ? versions.contains(need.version) :
        projects.contains(need.project) && (need.version.isEmpty() || projects.value(need.project) == need.version);
    return present != need.incompatible;
}

QVariantMap readInventory(Scope scope, const Metadata &metadata, ContentTransfer &task,
                          std::shared_ptr<Inventory> &out, bool findUpdates, bool recover = true) {
    scope.loader = ModrinthContent::clientLoader(scope.loader);
    if (task.cancelled()) return {};
    if (!metadata || !PackFiles::isCanonicalId(scope.pack) || scope.loader.isEmpty() ||
        !ModrinthContent::token(scope.game) || !QDir::isAbsolutePath(scope.root) ||
        !PackFiles::plainDirectoryTree(scope.root)) return failure("input");
    const auto recovery = recover ? PackModInstall::recover(scope.root,scope.pack,&task)
                                  : PackModInstall::Recovery{"clean"};
    if (task.cancelled()) return {};
    if (!recovery.ok()) return failure("recovery",recovery.code);
    const auto instance = PackFiles::ensureFolder(scope.root,scope.pack,false);
    if (instance.isEmpty() || Journal::interrupted(instance)) return failure("interrupted");
    QDeadlineTimer deadline(30000);
    const auto local = PackModReview::inventory(scope.root,scope.pack,{},deadline,task,PackModReview::HashMode::All);
    if (task.cancelled()) return {};
    if (local.limited || local.rows.size() > 2500) return failure("inventory");
    auto inventory = std::make_shared<Inventory>();
    inventory->scope = scope;
    inventory->files = PackModGraph::snapshot(local);
    QMap<QString,PackModReview::Local> byHash;
    QSet<QString> names;
    for (const auto &file : local.rows) {
        const QString hash = QString::fromLatin1(file.hash.toHex());
        if (!WorldZip::safeName(file.name) || file.hash.size() != 64 || names.contains(key(file.name)))
            return failure("inventory",file.name);
        if (byHash.contains(hash)) return failure("duplicate",file.name);
        byHash.insert(hash,file);
        names.insert(key(file.name));
    }
    const auto hashes = byHash.keys();
    QStringList unknown, rejected;
    QMap<QString,QString> owner;
    for (int i = 0; i < hashes.size(); i += 64) {
        const auto batch = hashes.mid(i,64);
        const auto current = request(metadata,"version_files",batch,scope,task);
        if (task.cancelled()) return {};
        if (deadline.hasExpired() || !current.isObject()) return failure("lookup");
        QMap<QString,QString> matched;
        for (const auto &hash : batch) {
            const auto &file = byHash.constFind(hash).value();
            const auto release = parseRelease(current.object().value(hash).toObject(),scope);
            if (!release || release->jar.hash != file.hash ||
                QFileInfo(instance+"/game/mods/"+file.name).size() != release->jar.size) {
                unknown.append(file.name);
                if (file.enabled) inventory->unknownActive.append(file.name);
                continue;
            }
            if (inventory->known.contains(release->project) || owner.contains(release->version))
                return failure("duplicate",file.name);
            owner.insert(release->version,release->project);
            matched.insert(hash,release->project);
            inventory->known.insert(release->project,Local{file.name,file.enabled,*release,{}});
        }
        if (!findUpdates || matched.isEmpty()) continue;
        const auto updates = request(metadata,"version_files/update",matched.keys(),scope,task);
        if (task.cancelled()) return {};
        if (deadline.hasExpired() || !updates.isObject()) return failure("metadata");
        for (auto it = matched.cbegin(); it != matched.cend(); ++it) {
            auto &mod = inventory->known[it.value()];
            const auto value = updates.object().value(it.key());
            if (value.isUndefined()) continue;
            const auto row = value.toObject();
            const auto next = parseRelease(row,scope);
            if (!next || next->project != mod.current.project || row.value("version_type").toString() != "release") {
                rejected.append(mod.file);
                continue;
            }
            if (next->version == mod.current.version && next->jar.hash == mod.current.jar.hash) continue;
            if (next->published <= mod.current.published || next->version == mod.current.version ||
                next->jar.hash == mod.current.jar.hash || owner.contains(next->version) ||
                byHash.contains(QString::fromLatin1(next->jar.hash.toHex()))) {
                rejected.append(mod.file);
                continue;
            }
            owner.insert(next->version,next->project);
            mod.next = next;
        }
    }
    QVariantList rows;
    for (const auto &mod : std::as_const(inventory->known)) if (mod.next) rows.append(display(mod));
    if (task.cancelled()) return {};
    out = inventory;
    return {{"rows",rows},{"unknown",unknown},{"rejected",rejected},{"installed",local.rows.size()},
            {"matched",inventory->known.size()},{"recovery",recovery.code}};
}
}

QVariantMap installedVersions(Scope scope, const Metadata &metadata, ContentTransfer &task, Scan &out) {
    std::shared_ptr<Inventory> inventory;
    auto result = readInventory(scope,metadata,task,inventory,false,false);
    out = inventory;
    return result;
}

QVariantMap scan(Scope scope, const Metadata &metadata, ContentTransfer &task, Scan &out) {
    if (out) out->current.store(false);
    out.reset();
    std::shared_ptr<Inventory> inventory;
    auto result = readInventory(scope,metadata,task,inventory,true);
    out = inventory;
    return result;
}

bool lookupVersions(const Scope &scope, const QStringList &hashes, const Metadata &metadata,
                    ContentTransfer &task, QMap<QString,Release> &out) {
    out.clear();
    if (hashes.isEmpty() || hashes.size() > 64) return false;
    const auto doc = request(metadata,"version_files",hashes,scope,task);
    if (task.cancelled() || !doc.isObject()) return false;
    const auto replies = doc.object();
    for (const auto &hash : hashes) {
        const auto version = parseRelease(replies.value(hash).toObject(),scope);
        if (version && version->jar.hash.toHex() == hash.toLatin1()) out.insert(hash,*version);
    }
    return true;
}

QVariantList dependencyProblems(const QMap<QString,Local> &installed, const QMap<QString,Release> &activeChanges) {
    QMap<QString,QString> before, after;
    QSet<QString> oldVersions, newVersions;
    QMap<QString,Release> enabled = activeChanges;
    for (const auto &mod : installed) {
        if (!mod.enabled) continue;
        const auto &old = mod.current;
        before.insert(old.project,old.version);
        oldVersions.insert(old.version);
        if (!enabled.contains(old.project)) enabled.insert(old.project,old);
    }
    for (const auto &final : std::as_const(enabled)) {
        after.insert(final.project,final.version);
        newVersions.insert(final.version);
    }
    QVariantList problems;
    for (const auto &final : std::as_const(enabled)) {
        const bool changed = activeChanges.contains(final.project);
        for (const auto &need : final.needs) {
            if (satisfied(need,after,newVersions) || (!changed && !satisfied(need,before,oldVersions))) continue;
            problems.append(QVariantMap{{"code",need.incompatible ? "incompatible" : "required"},
                {"project",final.project},{"related",need.project},{"version",need.version},{"updated",changed}});
            if (problems.size() >= 60) return problems;
        }
    }
    return problems;
}

QVariantMap review(const Scan &scan, const QStringList &projects, Ticket &out) {
    out.reset();
    if (!scan || projects.isEmpty() || projects.size() > 64) return failure("selection");
    if (!scan->current.load()) return failure("stale");
    auto plan = std::make_shared<Plan>();
    plan->scan = scan;
    QSet<QString> selected, names;
    QSet<QByteArray> hashes;
    QMap<QString,Release> changes;
    QVariantList rows;
    for (const auto &project : projects) {
        const auto found = scan->known.constFind(project);
        if (found == scan->known.cend() || !found->next || selected.contains(project)) return failure("selection",project);
        const auto &next = *found->next;
        const auto target = found->target();
        if (!WorldZip::safeName(target) || !PackContentFiles::validLeaf(target) ||
            names.contains(jarKey(target)) || hashes.contains(next.jar.hash) ||
            (target != found->file && key(target) == key(found->file)))
            return failure("collision",target);
        for (auto it = scan->files.cbegin(); it != scan->files.cend(); ++it)
            if (it.key() != found->file && jarKey(it.key()) == jarKey(target)) return failure("collision",target);
        if ((plan->bytes += next.jar.size) > MaxBatch) return failure("limit");
        names.insert(jarKey(target));
        hashes.insert(next.jar.hash);
        selected.insert(project);
        if (found->enabled) changes.insert(project,next);
        rows.append(display(*found));
    }
    if (!changes.isEmpty() && !scan->unknownActive.isEmpty()) {
        if(scan->scope.loader!="fabric") return failure("unidentified",scan->unknownActive.first());
        const auto instance=PackFiles::ensureFolder(scan->scope.root,scan->scope.pack,false);
        if(instance.isEmpty()) return failure("inventory");
        for(const auto &name:scan->unknownActive) {
            QFile f;
            if(!Journal::openRegular(f,QDir(instance+"/game/mods").filePath(name),false) ||
               !PlainFabricUpdate::read(f)) return failure("unidentified",name);
        }
    }
    const auto problems = dependencyProblems(scan->known,changes);
    if (problems.isEmpty()) {
        plan->projects = projects;
        out = plan;
    }
    return {{"rows",rows},{"verified",problems.isEmpty()},{"problems",problems},{"bytes",plan->bytes}};
}

namespace Backup {
QString backupInstance(const Scope &scope) {
    const auto root = QDir::fromNativeSeparators(scope.root);
    if (root.startsWith("//") || root != QDir::cleanPath(root) || !QDir::isAbsolutePath(root)) return {};
    return PackFiles::ensureFolder(root,scope.pack,false);
}

bool closedBackup(const QString &path) {
    if (!PackFiles::plainDirectoryTree(path+"/originals")) return false;
    for (const auto &name : {"/commit.json","/rolled-back.json","/cleanup.json"}) {
        const QFileInfo f(path+name);
        if (f.exists() || PackFiles::redirected(f)) return false;
    }
    return true;
}

QJsonArray readReceipt(const QString &instance, const QString &pack, Receipt &input) {
    static const QRegularExpression folder(R"(\A\.withercc-mod-backup-[a-zA-Z0-9]{6}\z)");
    const auto name = QFileInfo(input.path).fileName();
    if (instance.isEmpty() || !folder.match(name).hasMatch() || input.path != instance+"/"+name ||
        !closedBackup(input.path)) return {};
    QFile receipt;
    constexpr int limit = 128*1024;
    if (!Journal::openRegular(receipt,input.path+"/backup.json",false) ||
        receipt.size() <= 0 || receipt.size() > limit) return {};
    input.receiptId = Journal::identity(receipt);
    input.receipt = receipt.read(limit+1);
    if (input.receiptId.isEmpty() || input.receipt.size() != receipt.size()) return {};
    const auto rows = QJsonDocument::fromJson(input.receipt).object().value("entries").toArray();
    if (input.receipt != Journal::updateRecord(input.path,pack,rows)) return {};
    return rows;
}

bool sameReceipt(const RollbackPlan &input, QFile &file) {
    return closedBackup(input.path) && Journal::openRegular(file,input.path+"/backup.json",false) &&
           Journal::identity(file) == input.receiptId && file.size() == input.receipt.size() &&
           file.read(input.receipt.size()+1) == input.receipt;
}
}

using Backup::backupInstance;
using Backup::readReceipt;
using Backup::closedBackup;
using Backup::sameReceipt;

QVariantMap backups(const Scope &scope) {
    const auto instance = backupInstance(scope);
    if (instance.isEmpty()) return failure("path");
    QDirIterator it(instance,{".withercc-mod-backup-*"},QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
    QVariantList history;
    int seen = 0;
    while (it.hasNext()) {
        if (++seen > 512) return {{"rows",history},{"limited",true}};
        RollbackPlan item;
        item.path = it.next();
        const auto entries = readReceipt(instance,scope.pack,item);
        if (entries.isEmpty()) continue;
        QStringList projects;
        for (const auto &entry : entries) projects.append(entry.toObject().value("project").toString());
        history.append(QVariantMap{{"backupPath",item.path},{"projects",projects},
            {"saved",QFileInfo(item.path+"/backup.json").lastModified().toUTC()}});
    }
    return {{"rows",history},{"limited",false}};
}

static QVariantMap reviewRestore(Scope scope, const QString &backupPath, const Metadata &metadata,
                                 ContentTransfer &task, RollbackTicket &out, bool recover) {
    if (out) out->plan->scan->current.store(false);
    out.reset();
    if (task.cancelled()) return {};
    const auto instance = backupInstance(scope);
    auto input = std::make_shared<RollbackPlan>();
    input->path = QDir::fromNativeSeparators(backupPath);
    const auto entries = readReceipt(instance,scope.pack,*input);
    if (entries.isEmpty()) return failure("receipt");

    std::shared_ptr<Inventory> inventory;
    const auto listing = readInventory(scope,metadata,task,inventory,false,recover);
    if (!inventory) return listing;
    QStringList hashes, projects;
    QSet<QString> versions;
    for (const auto &mod : std::as_const(inventory->known)) versions.insert(mod.current.version);
    qint64 bytes = 0;
    for (const auto &entry : entries) {
        const auto row = entry.toObject();
        const auto project = row.value("project").toString();
        const auto name = row.value("new").toString();
        const auto mod = inventory->known.constFind(project);
        if (mod == inventory->known.cend() || mod->file != name ||
            mod->current.version != row.value("to").toString() ||
            mod->current.jar.size != row.value("newBytes").toInteger() ||
            mod->current.jar.hash.toHex() != row.value("newSha512").toString().toLatin1())
            return failure("changed",name);
        QFile current;
        if (!Journal::openRegular(current,instance+"/game/mods/"+name,false) ||
            Journal::identity(current,false) != row.value("newId").toString()) return failure("changed",name);
        const auto oldHash = row.value("oldSha512").toString();
        const auto from = row.value("from").toString();
        if (versions.contains(from) || hashes.contains(oldHash) ||
            inventory->files.values().contains(QByteArray::fromHex(oldHash.toLatin1()))) return failure("duplicate",project);
        if ((bytes += row.value("oldBytes").toInteger()) > MaxBatch) return failure("limit");
        versions.insert(from);
        hashes.append(oldHash);
        projects.append(project);
        input->originalIds.insert(project,row.value("oldId").toString());
        input->installedIds.insert(project,row.value("newId").toString());
    }
    // A receipt records file identities, not dependency metadata. Resolve both
    // sides by hash. Never use an update offer to infer an older version.
    const auto replies = request(metadata,"version_files",hashes,inventory->scope,task);
    if (task.cancelled()) return {};
    if (!replies.isObject()) return failure("lookup");
    for (int i = 0; i < entries.size(); ++i) {
        const auto row = entries.at(i).toObject();
        const auto &project = projects.at(i);
        const auto name = row.value("old").toString();
        auto old = parseRelease(replies.object().value(hashes.at(i)).toObject(),inventory->scope);
        if (!old || old->project != project || old->version != row.value("from").toString() ||
            old->jar.size != row.value("oldBytes").toInteger() || old->jar.hash.toHex() != hashes.at(i).toLatin1())
            return failure("backup-metadata",name);
        QFile file;
        if (!Journal::openRegular(file,input->path+"/originals/"+name,false) ||
            Journal::identity(file,false) != input->originalIds.value(project)) return failure("backup-changed",name);
        if (!Staging::digestMatches(file,old->jar,task))
            return task.cancelled() ? QVariantMap{} : failure("sha512",name);
        auto &mod = inventory->known[project];
        mod.originalName = name;
        mod.next = std::move(old);
    }
    QFile receipt;
    if (!sameReceipt(*input,receipt)) return failure("receipt");
    auto result = review(inventory,projects,input->plan);
    if (task.cancelled()) return {};
    result.insert("backupPath",input->path);
    if (input->plan) out = input;
    return result;
}

QVariantMap reviewRollback(Scope scope, const QString &backupPath, const Metadata &metadata,
                           ContentTransfer &task, RollbackTicket &out) {
    return reviewRestore(scope,backupPath,metadata,task,out,true);
}

bool Backup::canRestore(const Scope &scope, const QString &path, const Metadata &metadata,
                        ContentTransfer &task, const QMap<QString,QByteArray> &snapshot) {
    RollbackTicket ticket;
    reviewRestore(scope,path,metadata,task,ticket,false);
    return ticket && ticket->plan->scan->files == snapshot;
}

namespace {
struct Change {
    const Local &mod;
    QString original, backup;
    QFile source, localCopy;
    Staging::Staged replacement;
    bool saved = false;
    Change(const Local &mod, const QString &mods, const QString &stage, int index)
        : mod(mod), original(mods+"/"+mod.file), backup(stage+"/originals/"+mod.file),
          replacement(mod.next->jar,stage+"/"+QString::number(index)+".part",mods) {
        replacement.target = mods+"/"+mod.target();
    }
};

class Transaction {
    const Plan &plan;
    const RollbackPlan *restore;
    const QString instance, mods, cacheProfile;
    ContentTransfer &task;
    const Editable &editable;
    QString stage;
    std::vector<std::unique_ptr<Change>> changes;
    QFile marker, receipt;
    bool marked = false;

    bool safe() const {
        return PackFiles::plainDirectoryTree(mods) && PackFiles::plainDirectoryTree(stage+"/originals");
    }
    QString check() const {
        if (task.cancelled()) return "cancelled";
        if (!editable()) return "not-editable";
        if (!plan.scan->current.load()) return "stale";
        if (restore && !closedBackup(restore->path)) return "receipt";
        if (!safe() || Journal::interrupted(instance,stage)) return "interrupted";
        return task.cancelled() ? "cancelled" : QString{};
    }
    bool unchanged(bool published) const {
        auto expected = plan.scan->files;
        QSet<QString> skip;
        if (published) for (const auto &move : changes) {
            expected.remove(move->mod.file);
            skip.insert(move->mod.target());
        }
        const auto &scope = plan.scan->scope;
        QDeadlineTimer deadline(10000);
        const auto inventory = PackModReview::inventory(scope.root,scope.pack,{},deadline,task,
                                                        PackModReview::HashMode::All,skip);
        return !inventory.limited && PackModGraph::snapshot(inventory) == expected;
    }
    bool record() {
        QJsonArray rows;
        for (const auto &move : changes) {
            const auto &mod = move->mod;
            const auto oldId = Journal::identity(move->source,false), newId = Journal::identity(move->replacement.file,false);
            if (oldId.isEmpty() || newId.isEmpty()) return false;
            rows.append(QJsonObject{{"project",mod.current.project},{"from",mod.current.version},
                {"to",mod.next->version},{"old",mod.file},{"new",mod.target()},
                {"oldId",oldId},{"newId",newId},{"oldBytes",mod.current.jar.size},{"newBytes",mod.next->jar.size},
                {"oldSha512",QString::fromLatin1(mod.current.jar.hash.toHex())},
                {"newSha512",QString::fromLatin1(mod.next->jar.hash.toHex())}});
        }
        const auto bytes = Journal::updateRecord(stage,plan.scan->scope.pack,rows);
        if (bytes.isEmpty() || !Journal::writeMarker(stage,bytes)) return false;
        marked = true;
        return Journal::openRegular(marker,stage+"/commit.json",true) && marker.read(bytes.size()+1) == bytes;
    }

    QString execute(const PackModInstall::Download &download, const PackModInstall::Published &notify, Result &result) {
        task.expected = plan.bytes;
        task.copied = 0;
        qint64 downloaded = 0, expanded = 0;
        if (auto error = check(); !error.isEmpty()) return error;
        if (restore && !sameReceipt(*restore,receipt)) return "receipt";
        if (!unchanged(false)) return "changed";
        QMap<QString,PlainFabricUpdate::Mod> localBefore, localAfter;
        QSet<QString> updatedFiles;
        bool localCheck=false;
        if(plan.scan->scope.loader=="fabric" && !plan.scan->unknownActive.isEmpty()) {
            for(const auto &project:plan.projects)
                localCheck |= plan.scan->known.value(project).enabled;
        }
        // Verify local descriptors against the already witnessed inventory.
        // On Windows a staged file uses a non-shareable handle; parse that handle directly.
        if(localCheck) {
            for(auto it=plan.scan->files.cbegin();it!=plan.scan->files.cend();++it) {
                if(it.key().endsWith(".disabled",Qt::CaseInsensitive)) continue;
                if(task.cancelled()) return "cancelled";
                result.file=it.key();
                QFile f;
                if(!Journal::openRegular(f,QDir(mods).filePath(it.key()),false) ||
                   !Staging::digestMatches(f,ModrinthContent::Asset{it.key(),{},f.size(),it.value()},task))
                    return task.cancelled()?"cancelled":"changed";
                const auto mod=PlainFabricUpdate::read(f);
                if(!mod) return "unidentified";
                localBefore.insert(it.key(),*mod);
            }
            localAfter=localBefore;
        }
        for (const auto &project : plan.projects) {
            const auto &mod = plan.scan->known.constFind(project).value();
            result.file = mod.file;
            if (auto error = check(); !error.isEmpty()) return error;
            auto &move = changes.emplace_back(std::make_unique<Change>(mod,mods,stage,int(changes.size())));
            if (restore && (!Journal::openRegular(move->localCopy,restore->path+"/originals/"+mod.target(),false) ||
                    Journal::identity(move->localCopy,false) != restore->originalIds.value(project))) return "backup-changed";
            const auto failure = Staging::prepare(move->replacement,download,task,plan.bytes,downloaded,expanded,
                                                  restore ? &move->localCopy : nullptr,cacheProfile);
            if (!failure.isEmpty()) return failure;
            if(localCheck && mod.enabled) {
                const auto verified=PlainFabricUpdate::read(move->replacement.file);
                if(!verified) { result.file=mod.target(); return "unidentified"; }
                localAfter.insert(mod.file,*verified);
                updatedFiles.insert(mod.file);
            }
        }
        if (auto error = check(); !error.isEmpty()) return error;
        if (!unchanged(false)) return "changed";
        if(localCheck) {
            const auto blocker=PlainFabricUpdate::validate(localBefore,localAfter,updatedFiles);
            if(!blocker.isEmpty()) { result.file=blocker; return "unidentified"; }
        }
        // Acquire and verify every original before touching the first one.
        for (const auto &move : changes) {
            result.file = move->mod.file;
            if (!Journal::openRegular(move->source,move->original,true) ||
                (restore && Journal::identity(move->source,false) != restore->installedIds.value(move->mod.current.project)) ||
                !Staging::digestMatches(move->source,move->mod.current.jar,task)) return "original";
        }
        if (auto error = check(); !error.isEmpty()) return error;
        if (!record()) return "journal";
        int count = 0;
        for (const auto &move : changes) {
            result.file = move->mod.file;
            if (auto error = check(); !error.isEmpty()) return error;
            if (!Journal::renameNew(move->source,move->backup)) return "backup";
            move->saved = true;
            if (!Staging::digestMatches(move->source,move->mod.current.jar,task)) return "original";
            if (auto error = check(); !error.isEmpty()) return error;
            auto &fresh = move->replacement;
            if (!Staging::digestMatches(fresh.file,fresh.asset,task)) return "sha512";
            if (task.cancelled()) return "cancelled";
            if (!fresh.publish()) return "publish";
            ++count;
            if (notify) notify(move->mod.target(),count);
        }
        if (auto error = check(); !error.isEmpty()) return error;
        if (!unchanged(true)) return "changed";
#ifndef Q_OS_WIN
        for (const auto &move : changes)
            if (!move->replacement.owns(move->replacement.target) ||
                !Staging::digestMatches(move->replacement.file,move->replacement.asset,task)) return "changed";
#endif
        if (auto error = check(); !error.isEmpty()) return error;
        if (!task.beginCommit()) return "cancelled";
        if (!Journal::renameNew(marker,stage+"/backup.json")) return "journal";
        result.file.clear();
        result.updated = count;
        return restore ? "restored" : "updated";
    }

    void rollback(Result &result) {
        const ContentTransfer uncancelled;
        for (auto it = changes.rbegin(); it != changes.rend(); ++it) {
            auto &move = **it;
            auto &fresh = move.replacement;
            bool removed = true;
#ifndef Q_OS_WIN
            if (fresh.published && !Staging::digestMatches(fresh.file,fresh.asset,uncancelled)) removed = false;
#endif
            if (removed) removed = fresh.discard();
            const bool restored = !move.saved || (safe() &&
                Staging::digestMatches(move.source,move.mod.current.jar,uncancelled) &&
                Journal::renameNew(move.source,move.original,move.backup));
            if (!removed || !restored) result.rollbackFailed.append(move.mod.file);
        }
        if (!result.rollbackFailed.isEmpty() || !safe()) return;
        marker.close();
        if (marked && !QFile::remove(stage+"/commit.json")) return;
        if (QDir().rmdir(stage+"/originals") && QDir().rmdir(stage)) result.backupPath.clear();
    }

public:
    Transaction(const Plan &plan, const QString &instance, ContentTransfer &task, const Editable &editable,
                const RollbackPlan *restore,const QString &cacheProfile)
        : plan(plan),restore(restore),instance(instance),mods(instance+"/game/mods"),cacheProfile(cacheProfile),task(task),editable(editable) {}
    Result run(const PackModInstall::Download &download, const PackModInstall::Published &notify) {
        QTemporaryDir directory(instance+"/.withercc-mod-backup-XXXXXX");
        if (!directory.isValid()) return {"stage"};
        directory.setAutoRemove(false);
        stage = directory.path();
        if (!QDir().mkdir(stage+"/originals")) { QDir().rmdir(stage); return {"stage"}; }
        Result result;
        result.backupPath = stage;
        try { result.code = execute(download,notify,result); }
        catch (...) { result.code = "callback"; }
        task.downloading = false;
        task.verifying = false;
        if (task.cancelled()) result.code = "cancelled";
        if (!result.ok()) rollback(result);
        else for (auto &move : changes) move->replacement.finish();
        return result;
    }
};

Result executePlan(Ticket ticket, Scope current, const PackModInstall::Download &download,
                   ContentTransfer &task, const Editable &editable, const PackModInstall::Published &published,
                   const RollbackPlan *restorePlan,bool useCache=false) {
    current.loader = ModrinthContent::clientLoader(current.loader);
    if (!ticket || current != ticket->scan->scope || (!restorePlan && !download) || !editable ||
        task.phase.load() == ContentTransfer::Committing) return {"invalid-plan"};
    if (task.cancelled()) return {"cancelled"};
    if (!ticket->scan->current.load()) return {"stale"};
    if (ticket->used.exchange(true)) return {"used-plan"};
    try { if (!editable()) return {"not-editable"}; }
    catch (...) { return {"callback"}; }
    const auto instance = PackFiles::ensureFolder(current.root,current.pack,false);
    if (instance.isEmpty() || !PackFiles::plainDirectoryTree(instance+"/game/mods")) return {"path"};
    const auto restorePath = instance+"/.withercc-restore.lock";
    const auto contentPath = instance+"/.withercc-content.lock";
    const auto importPath = instance+"/game/mods/.withercc-import.lock";
    QLockFile restore(restorePath), content(contentPath), importing(importPath);
    if (!Journal::lockNow(restore,restorePath) || !Journal::lockNow(content,contentPath) ||
        !Journal::lockNow(importing,importPath)) return {"busy"};
    if (Journal::interrupted(instance)) return {"interrupted"};
    return Transaction(*ticket,instance,task,editable,restorePlan,useCache?current.root:QString{}).run(download,published);
}
}

Result apply(Ticket ticket, Scope current, const PackModInstall::Download &download,
             ContentTransfer &task, const Editable &editable, const PackModInstall::Published &published,bool useCache) {
    return executePlan(ticket,current,download,task,editable,published,nullptr,useCache);
}

Result rollback(RollbackTicket ticket, Scope current, ContentTransfer &task, const Editable &editable,
                const PackModInstall::Published &published) {
    if (!ticket) return {"invalid-plan"};
    return executePlan(ticket->plan,current,{},task,editable,published,ticket.get());
}
}
