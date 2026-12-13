#pragma once
#include "packmodgraph.h"
#include "packmodrecovery.h"
#include <QIODevice>
#include <functional>

namespace PackModInstall {
struct Scope {
    QString root, pack, game, loader, project, version;
    bool operator==(const Scope &) const = default;
};

// Synchronous callbacks. The source must honor cancellation and enforce its
// transport timeout. Write only to the supplied bounded device.
using Download = std::function<bool(const QUrl &, qint64, QIODevice &, ContentTransfer &)>;
using Published = std::function<void(const QString &, int)>;

struct Result {
    QString code, file;
    int installed = 0;
    QStringList rollbackFailed;
    QString recoveryPath;
    bool ok() const { return code == "installed"; }
};

Result install(PackModGraph::Ticket ticket, Scope current, const Download &download,
               ContentTransfer &task, const Published &published = {}, bool useCache = false);
}
