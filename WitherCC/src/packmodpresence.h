#pragma once
#include "packpending.h"
namespace PackModPresence {
inline QString missing(const QString &instance,const QString &pack) {
    const auto plan=PackPending::plan(instance);
    // Released packs may lack a local Modrinth manifest. Keep their old behavior.
    if(!plan.valid || plan.rows.isEmpty()) return {};
    const auto good=[](const QFileInfo &f) {
        return f.isFile() && !PackFiles::redirected(f) && PackFiles::plainDirectoryTree(f.absolutePath());
    };
    // Resolve reviewed updates before checking paths. An outdated mod copied
    // back to the original filename must never mask a missing current version.
    const PackModProvenance::Coverage history(instance,pack);
    for(const auto &row:plan.rows) {
        const auto expected=history.payload({row.path,row.hash,row.size});
        if(!good(PackModProvenance::locate(instance,expected.relative,true))) return expected.relative;
    }
    return {};
}
}
