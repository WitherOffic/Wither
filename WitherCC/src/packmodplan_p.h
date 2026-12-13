#pragma once
#include "packmodinstall.h"
#include "packmodreview.h"

namespace PackModGraph {
struct Plan {
    PackModInstall::Scope scope;
    QMap<QString,QByteArray> inventory;
    QMap<QString,QByteArray> required;
    QList<ModrinthContent::Asset> pending;
    qint64 bytes = 0;
    bool instancePresent = false;
    mutable std::atomic_bool used{false};
};

inline QMap<QString,QByteArray> snapshot(const PackModReview::Inventory &local) {
    QMap<QString,QByteArray> files;
    for (const auto &file : local.rows) files.insert(file.name,file.hash);
    return files;
}
}
