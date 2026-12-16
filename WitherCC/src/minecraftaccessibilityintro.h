#pragma once
#include "packfiles.h"
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTemporaryFile>

namespace MinecraftAccessibilityIntro {
inline bool applyToNewProfile(const QString &gameRoot,const QString &release,bool explicitlyEnabled) {
    if(!explicitlyEnabled) return false;
    static const QRegularExpression versions(R"(\A1\.(19|20|21)(?:\.([0-9]{1,2}))?\z)");
    const auto parsed=versions.match(release);
    if(!parsed.hasMatch() || (parsed.captured(1)=="19" && parsed.captured(2).toInt()<4)) return false;
    const QDir game(gameRoot);
    if(!QDir::isAbsolutePath(gameRoot) || game.canonicalPath().isEmpty() ||
       !PackFiles::plainDirectoryTree(game.absolutePath())) return false;
    const auto target=game.filePath("options.txt");
    for(const auto &relative:QStringList{"options.txt","config/yosbr/options.txt","config/defaultoptions/options.txt",
                                       "defaultoptions/options.txt","defaultconfigs/options.txt"}) {
        const QFileInfo original(game.filePath(relative));
        if(original.exists() || PackFiles::redirected(original)) return false;
    }
    // Never rewrite options supplied by an author or modified by a player.
    // Rename does not replace an existing target, including concurrent creation.
    QTemporaryFile temp(game.filePath(".wither-accessibility-XXXXXX"));
    const QByteArray value("onboardAccessibility:false\n");
    if(!temp.open() || temp.write(value)!=value.size() || !temp.flush()) return false;
    temp.close();
    if(!temp.rename(target)) return false;
    temp.setAutoRemove(false);
    return true;
}
}