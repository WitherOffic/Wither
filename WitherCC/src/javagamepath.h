#pragma once
#include "packfiles.h"

namespace JavaGamePath {
inline QString argument(const QString &workingDirectory,const QString &absolutePath) {
#ifdef Q_OS_WIN
    // Older Windows Java launchers narrow their command line before the VM starts.
    // The working directory itself is set through a Unicode native API.
    const auto ascii=[](const QString &value) {
        for(auto c:value) if(c.unicode()>127) return false;
        return true;
    };
    if(absolutePath.isEmpty() || !QDir::isAbsolutePath(absolutePath) ||
       !PackFiles::plain(absolutePath) || absolutePath.contains(QDir::listSeparator())) return {};
    if(ascii(absolutePath)) return absolutePath;
    const QDir working(workingDirectory);
    const auto relative=working.relativeFilePath(absolutePath);
    if(relative.isEmpty() || QDir::isAbsolutePath(relative) || !ascii(relative) ||
       !PackFiles::plain(relative) || relative.startsWith('@') ||
       QDir::cleanPath(working.absoluteFilePath(relative)).compare(QDir::cleanPath(absolutePath),Qt::CaseInsensitive)!=0)
        return {};
    return relative;
#else
    Q_UNUSED(workingDirectory)
    return absolutePath;
#endif
}
}
