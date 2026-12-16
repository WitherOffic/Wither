#include "packmodstaging_p.h"
#include <QTemporaryDir>
#include <vector>

namespace PackModInstall {
namespace {
using Staging::Staged;
using Staging::digestMatches;
using Journal::lockNow;
using Journal::interrupted;

bool occupied(const QString &path) {
    const QFileInfo f(path);
    return f.exists() || PackFiles::redirected(f);
}

bool unchanged(const PackModGraph::Plan &plan, ContentTransfer &task, const QSet<QString> &published = {}) {
    QDeadlineTimer deadline(10000);
    const auto local = PackModReview::inventory(plan.scope.root,plan.scope.pack,{},deadline,task,
                                                PackModReview::HashMode::All,published);
    if (local.limited || task.cancelled() || PackModGraph::snapshot(local) != plan.inventory) return false;
    for (const auto &asset : plan.pending) {
        for (const auto &row : local.rows)
            if (WorldZip::portableKey(asset.name) == WorldZip::portableKey(row.name)) return false;
    }
    return true;
}

class Transaction {
    const PackModGraph::Plan &plan;
    const QString instance, mods, cacheProfile;
    ContentTransfer &task;
    std::vector<std::unique_ptr<Staged>> files;
    QString stage, marker;
    bool marked = false;

    qint64 downloaded = 0;

    bool mark() {
        QJsonArray rows;
        for (const auto &item : files) {
            const auto id = Journal::identity(item->file);
            if (id.isEmpty()) return false;
            rows.append(QJsonObject{{"file",item->asset.name},{"bytes",item->asset.size},{"id",id},
                                    {"sha512",QString::fromLatin1(item->asset.hash.toHex())}});
        }
        marker = stage+"/commit.json";
        marked = Journal::write(stage,plan.scope.pack,rows,plan.required);
        return marked;
    }

    QString execute(const Download &download, const Published &notify, Result &result) {
        task.expected = plan.bytes;
        task.copied = 0;
        qint64 expanded = 0;
        for (const auto &asset : plan.pending) {
            if (task.cancelled()) return "cancelled";
            result.file = asset.name;
            auto &item = files.emplace_back(std::make_unique<Staged>(asset,
                stage+"/"+QString::number(files.size())+".part",mods));
            const auto error = Staging::prepare(*item,download,task,plan.bytes,downloaded,expanded,nullptr,cacheProfile);
            if (!error.isEmpty()) return error;
        }
        result.file.clear();
        if (!PackFiles::plainDirectoryTree(stage) || !PackFiles::plainDirectoryTree(mods) ||
            interrupted(instance,stage) || !unchanged(plan,task)) return "changed";
        if (!mark()) return "journal";
        QSet<QString> published;
        for (auto &item : files) {
            result.file = item->asset.name;
            if (task.cancelled()) return "cancelled";
            if (!PackFiles::plainDirectoryTree(mods) || !PackFiles::plainDirectoryTree(stage) ||
                interrupted(instance,stage) || occupied(item->target)) return "collision";
#ifndef Q_OS_WIN
            if (!digestMatches(item->file,item->asset,task)) return "changed";
#endif
            if (!item->publish()) return "publish";
            published.insert(item->asset.name);
            if (notify) notify(item->asset.name,int(published.size()));
        }
        result.file.clear();
        if (task.cancelled()) return "cancelled";
        if (!PackFiles::plainDirectoryTree(mods) || !PackFiles::plainDirectoryTree(stage) ||
            !QFileInfo(marker).isFile() || PackFiles::redirected(QFileInfo(marker)) || interrupted(instance,stage) ||
            !unchanged(plan,task,published)) return "changed";
#ifndef Q_OS_WIN
        for (const auto &item : files)
            if (!item->owns(item->target) || !digestMatches(item->file,item->asset,task)) return "changed";
#endif
        // Cancellation wins until the final compare/exchange, even after the
        // last rename. No further fallible installation step follows it.
        if (!task.beginCommit()) return "cancelled";
        result.installed = int(files.size());
        return "installed";
    }

public:
    Transaction(const PackModGraph::Plan &plan, const QString &instance, const QString &mods, ContentTransfer &task,
                const QString &cacheProfile)
        : plan(plan), instance(instance), mods(mods), cacheProfile(cacheProfile), task(task) {}

    Result run(const Download &download, const Published &notify) {
        QTemporaryDir directory(instance+"/.withercc-mod-install-XXXXXX");
        if (!directory.isValid()) return {"stage"};
        directory.setAutoRemove(false);
        stage = directory.path();
        Result result;
        try {
            result.code = execute(download,notify,result);
        } catch (...) {
            result.code = "callback";
        }
        task.downloading = false;
        task.verifying = false;
        if (task.cancelled()) result.code = "cancelled";
        bool clean = true;
        for (auto it = files.rbegin(); it != files.rend(); ++it) {
            auto &item = **it;
            if (result.ok()) {
                if (!item.finish()) clean = false;
            } else if (!item.discard()) {
                clean = false;
                if (item.published) result.rollbackFailed.append(item.asset.name);
            }
        }
        if (clean && PackFiles::plainDirectoryTree(stage) &&
            (!marked || QFile::remove(marker)) && QDir().rmdir(stage)) return result;
        result.recoveryPath = stage;
        return result;
    }
};
}

Result install(PackModGraph::Ticket ticket, Scope current, const Download &download,
               ContentTransfer &task, const Published &published, bool useCache) {
    current.loader = ModrinthContent::clientLoader(current.loader);
    if (!ticket || !download || current != ticket->scope || task.phase.load() == ContentTransfer::Committing)
        return {"invalid-plan"};
    if (task.cancelled()) return {"cancelled"};
    if (ticket->used.exchange(true)) return {"used-plan"};
    const auto root = QDir::fromNativeSeparators(current.root);
    if (root.startsWith("//") || root != QDir::cleanPath(root) || !PackFiles::plainDirectoryTree(root))
        return {"path"};
    const auto recovery = recover(root,current.pack,&task);
    if (!recovery.ok()) {
        Result result{task.cancelled() ? "cancelled" : recovery.code == "busy" ? "busy" : "interrupted"};
        result.recoveryPath = recovery.path;
        return result;
    }
    // Remove only empty directories that this call actually created. Never
    // recreate an instance that existed during review and has since vanished.
    QStringList created;
    const auto cleanup = qScopeGuard([&]{
        for (auto it = created.crbegin(); it != created.crend(); ++it)
            if (PackFiles::plainDirectoryTree(*it)) QDir().rmdir(*it);
    });
    const auto ensure = [&](const QString &path) {
        if (!occupied(path) && QDir().mkdir(path)) created.append(path);
        return PackFiles::plainDirectoryTree(path);
    };
    const auto instances = QDir(root).filePath("instances");
    // Use the same ownership-checked path as review and recovery. Modern instances
    // live in named folders; a UUID-only lock path silently rejects installs.
    const auto instance = PackFiles::instancePath(root,current.pack);
    if (instance.isEmpty()) return {"path"};
    if (ticket->instancePresent) {
        if (PackFiles::ensureFolder(root,current.pack,false)!=instance) return {"path"};
    } else if (instance!=QDir(instances).filePath(current.pack) || !ensure(instances) || !ensure(instance)) return {"path"};
    const auto restorePath = instance+"/.withercc-restore.lock";
    const auto contentPath = instance+"/.withercc-content.lock";
    QLockFile restore(restorePath), content(contentPath);
    if (!lockNow(restore,restorePath) || !lockNow(content,contentPath)) return {"busy"};
    const auto mods = instance+"/game/mods";
    if (!ensure(instance+"/game") || !ensure(mods)) return {"path"};
    const auto importPath = mods+"/.withercc-import.lock";
    QLockFile importing(importPath);
    if (!lockNow(importing,importPath)) return {"busy"};
    if (interrupted(instance)) return {"interrupted"};
    if (!unchanged(*ticket,task)) return {task.cancelled() ? "cancelled" : "changed"};
    return Transaction(*ticket,instance,mods,task,useCache?root:QString{}).run(download,published);
}
}
