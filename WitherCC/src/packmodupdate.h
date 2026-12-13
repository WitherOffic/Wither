#pragma once
#include "packmodinstall.h"
#include <QJsonObject>

namespace PackModUpdate {
struct Scope {
    QString root, pack, game, loader;
    bool operator==(const Scope &) const = default;
};

// Injected Modrinth v2 batch replies. No transport is enabled by default.
using Metadata = std::function<QJsonDocument(const QString &route,const QJsonObject &body,ContentTransfer &)>;
using Editable = std::function<bool()>;
struct Inventory;
struct Plan;
struct RollbackPlan;
using Scan = std::shared_ptr<const Inventory>;
using Ticket = std::shared_ptr<const Plan>;
using RollbackTicket = std::shared_ptr<const RollbackPlan>;

// Reuse the same output slot when refreshing. A new scan invalidates its
// previous inventory and all tickets derived from it, even on failure.
QVariantMap scan(Scope scope, const Metadata &metadata, ContentTransfer &task, Scan &out);
QVariantMap review(const Scan &scan, const QStringList &projects, Ticket &out);

// Receipts are history only. Revalidate the whole batch against the current
// inventory and version_files metadata before offering confirmation.
QVariantMap backups(const Scope &scope);
QVariantMap reviewRollback(Scope scope, const QString &backupPath, const Metadata &metadata,
                           ContentTransfer &task, RollbackTicket &out);

struct Result {
    QString code, file, backupPath;
    QStringList rollbackFailed;
    int updated = 0;
    bool ok() const { return code == "updated" || code == "restored"; }
};

// A fresh task per attempt. Editable must be safe to call on the worker thread.
Result apply(Ticket ticket, Scope current, const PackModInstall::Download &download,
             ContentTransfer &task, const Editable &editable,
             const PackModInstall::Published &published = {},bool useCache=false);

// Local bytes only. On success backupPath points to the displaced versions.
Result rollback(RollbackTicket ticket, Scope current, ContentTransfer &task, const Editable &editable,
                const PackModInstall::Published &published = {});

// Explicit retention in full days. Preview never deletes or recovers files.
// The one-use ticket binds the scope, cutoff and exact verified history.
struct CleanupPlan;
using CleanupTicket = std::shared_ptr<const CleanupPlan>;
QVariantMap reviewCleanup(Scope scope, int keepDays, const Metadata &metadata,
                          ContentTransfer &task, CleanupTicket &out);
struct CleanupResult {
    QString code, path;
    QStringList removed;
    qint64 bytes = 0;
    bool ok() const { return code == "cleaned"; }
};
CleanupResult cleanup(CleanupTicket ticket, Scope current, const Metadata &metadata,
                      ContentTransfer &task, const Editable &editable,
                      const PackModInstall::Published &progress = {});
}
