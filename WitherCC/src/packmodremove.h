#pragma once
#include "packmodupdate.h"

namespace PackModRemove {
using PackModUpdate::Scope;
using PackModUpdate::Metadata;
using PackModUpdate::Editable;
struct Plan;
using Ticket = std::shared_ptr<const Plan>;

// Exact leaf names from game/mods. Only explicitly selected files may move.
// Reusing the same output slot invalidates the previous selection.
QVariantMap review(Scope scope, const QStringList &files, const Metadata &metadata,
                   ContentTransfer &task, Ticket &out);

struct Result {
    QString code, file, backupPath;
    QStringList rollbackFailed;
    int removed = 0;
    bool ok() const { return code == "removed"; }
};

// Each attempt uses a new task. A move notification is provisional until
// the whole batch is committed. Backup files retain their original names.
Result apply(Ticket ticket, Scope current, const Metadata &metadata, ContentTransfer &task,
             const Editable &editable, const PackModInstall::Published &moved = {});

// Only completed removals from the selected instance. The list is history,
// never authority to write. A restore always covers the entire receipt.
struct RestorePlan;
using RestoreTicket = std::shared_ptr<const RestorePlan>;
QVariantMap backups(const Scope &scope);
QVariantMap reviewRestore(Scope scope, const QString &backupPath, const Metadata &metadata,
                          ContentTransfer &task, RestoreTicket &out);
struct RestoreResult {
    QString code, file, recoveryPath;
    QStringList rollbackFailed;
    int restored = 0;
    bool ok() const { return code == "restored"; }
};
RestoreResult restore(RestoreTicket ticket, Scope current, const Metadata &metadata,
                      ContentTransfer &task, const Editable &editable,
                      const PackModInstall::Published &published = {});
}
