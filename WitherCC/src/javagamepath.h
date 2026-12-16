#pragma once
#include "packfiles.h"
#include <QUrl>

#include <QProcessEnvironment>

namespace JavaGamePath {
inline void selectRuntime(QProcessEnvironment &env,const QString &executable) {
    // As in WPF, child Java tools resolve against the same runtime we selected.
    const QDir bin(QFileInfo(executable).absolutePath());
    const auto inheritedPath=env.value("PATH");
    env.insert("JAVA_HOME",QDir::toNativeSeparators(QDir::cleanPath(bin.absoluteFilePath(".."))));
    env.insert("PATH",QDir::toNativeSeparators(bin.absolutePath())+
        (inheritedPath.isEmpty()?QString{}:QString(QDir::listSeparator())+inheritedPath));
}

inline QString loggingFileUri(const QString &absolutePath) {
    // Log4j interprets "D:/..." as a URI with scheme "d" on Windows.
    // Encode an absolute local file URI, which stays ASCII even for paths
    // containing Unicode, spaces or URI delimiters.
    const auto path=QDir::fromNativeSeparators(absolutePath);
    if(!QDir::isAbsolutePath(path) || path.startsWith("//") || !PackFiles::plain(path))
        return {};
    const auto url=QUrl::fromLocalFile(QDir::cleanPath(path));
    if(!url.isLocalFile() || !url.host().isEmpty() || url.hasFragment() || url.hasQuery())
        return {};
    return QString::fromLatin1(url.toEncoded(QUrl::FullyEncoded));
}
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
