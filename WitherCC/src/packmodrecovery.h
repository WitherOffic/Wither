#pragma once
#include "contenttransfer.h"

namespace PackModInstall {
struct Recovery {
    QString code, path, file;
    int moved = 0;
    int removed = 0;
    bool ok() const { return code == "clean" || code == "completed" || code == "rolled-back" || code == "cleaned"; }
};

// Local, synchronous, and idempotent. No catalogue or network access.
Recovery recover(const QString &root, const QString &pack, const ContentTransfer *task = nullptr);
}
