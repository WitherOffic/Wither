#pragma once
#include "packmodupdate.h"
#include "packmodreview.h"

namespace PackModUpdate {
struct Requirement {
    QString project, version;
    bool incompatible;
};
struct Release {
    QString project, version, label;
    QDateTime published;
    ModrinthContent::Asset jar;
    QList<Requirement> needs;
};
struct Local {
    QString file;
    bool enabled;
    Release current;
    std::optional<Release> next;
    QString originalName;
    QString target() const {
        return originalName.isEmpty() ? next->jar.name + (enabled ? "" : ".disabled") : originalName;
    }
};
struct Inventory {
    Scope scope;
    mutable std::atomic_bool current{true};
    QMap<QString,QByteArray> files;
    QMap<QString,Local> known;
    QStringList unknownActive;
};

// Read the installed versions without requesting update offers or replaying
// pending operations. The caller must handle pending journals separately.
QVariantMap installedVersions(Scope scope, const Metadata &metadata, ContentTransfer &task, Scan &out);
bool lookupVersions(const Scope &scope, const QStringList &hashes, const Metadata &metadata,
                    ContentTransfer &task, QMap<QString,Release> &out);
QVariantList dependencyProblems(const QMap<QString,Local> &installed, const QMap<QString,Release> &activeChanges);
}
