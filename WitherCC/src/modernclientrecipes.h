#pragma once

#include <QString>
#include <array>

namespace ModernClientRecipes {
struct Output { const char *role,*path,*sha256; qint64 size; };
struct Recipe {
    const char *loader,*game,*build;
    qint64 installerSize;
    const char *installerSha256;
    std::array<Output,4> outputs;
};

// Immutable exact modern-client records. Each entry is reviewed against two
// independent official installs using tools/Verify-ModernLoaderRecipe.py.
inline constexpr Recipe registry[]{
#include "modernclientrecipes.inc"
};

inline const Recipe *find(const QString &loader,const QString &game,const QString &build) {
    for(const auto &recipe:registry)
        if(loader==QLatin1String(recipe.loader) && game==QLatin1String(recipe.game) && build==QLatin1String(recipe.build))
            return &recipe;
    return nullptr;
}
}
