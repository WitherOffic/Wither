#pragma once
#include "packreadiness.h"

namespace PackShareRuntime {
inline bool splitArchive(const QString &format) {
    return format==QStringLiteral("Wither") || format==QStringLiteral("WpfContent") ||
           format==QStringLiteral("Prism") || format==QStringLiteral("LocalZip") || format==QStringLiteral("LocalFolder") ||
           format==QStringLiteral("VersionProfile") || format==QStringLiteral("ModsZip") ||
           format==QStringLiteral("DetectedMods");
}
inline bool separateArchiveRuntime(const QString &format) {
    return splitArchive(format) || format==QStringLiteral("Modrinth");
}
inline QString path(const QString &instance,const QString &version,const QString &loader,const QString &build,
                    const QString &format={}) {
    if(instance.isEmpty() || !QDir::isAbsolutePath(instance) || !WorldZip::safeName(version)) return {};
    static const QSet<QString> loaders{"Vanilla","Fabric","Quilt","Forge","NeoForge"};
    if(!loaders.contains(loader)) return {};
    const auto os=PackReadiness::hostOs(), arch=PackReadiness::gameArchitecture();
    if(os.isEmpty() || arch.isEmpty()) return {};
    const auto key=MacAppAbi::splitRuntimeKey(version,build,format,os,arch,PackReadiness::macProcessTranslated()).toUtf8();
    return QDir(instance).filePath(loader.toLower()+"-runtime-"+
        QString::fromLatin1(QCryptographicHash::hash(key,QCryptographicHash::Sha256).toHex().left(24)));
}
}
