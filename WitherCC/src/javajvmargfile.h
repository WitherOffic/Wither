#pragma once
#include "packfiles.h"
#include <QStringList>

namespace JavaJvmArgFile {
// Conservative allowance for native quoting as well as the terminating NUL.
inline bool tooLongForWindows(const QString &exe,const QStringList &args) {
    qsizetype size=exe.size()+5;
    for(const auto &arg:args) {
        size+=arg.size()+3+arg.count(QChar('\\'))+arg.count(QChar('"'));
        if(size>=30000) return true;
    }
    return false;
}
inline QByteArray options(const QStringList &jvm,const QByteArray &secret={}) {
    QByteArray result;
    for(auto arg:jvm) {
        if(!PackFiles::plain(arg) || arg.startsWith('@')) return {};
        arg.replace(QStringLiteral("\\"),QStringLiteral("\\\\"));
        arg.replace(QStringLiteral("\""),QStringLiteral("\\\""));
        result.append('"');
        result.append(arg.toUtf8());
        result.append("\"\n");
        if(result.size()>512*1024) return {};
    }
    if(!secret.isEmpty() && result.contains(secret)) return {};
    return result;
}
}