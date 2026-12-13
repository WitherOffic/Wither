#pragma once
#include "contenttransfer.h"
#include <QJsonDocument>
#include <QUrl>
#include <QVariantMap>
#include <memory>

namespace PackModGraph {
// Only the resolver issues an immutable installation plan. Never deserialize
// the display rows or treat "verified" from a caller as authorization.
struct Plan;
using Ticket = std::shared_ptr<const Plan>;
// Synchronous, read-only. The caller supplies bounded, cancellable metadata reads.
// A null document means failure. No transport or JAR download is implicit.
struct Source {
    virtual ~Source() = default;
    virtual bool liveMedia() const { return false; }
    virtual QJsonDocument read(const QUrl &url, ContentTransfer &task) = 0;
    virtual QJsonDocument lookup(const QStringList &sha512, ContentTransfer &task) = 0;
};

// Without a ticket this is read-only. Requesting a ticket runs local journal
// recovery before reading the inventory, under the installation locks.
QVariantMap review(Source &source, const QVariantMap &selected, const QString &project,
                   const QString &game, const QString &loader, const QString &root,
                   const QString &pack, ContentTransfer &task, Ticket *ticket = nullptr);
}
