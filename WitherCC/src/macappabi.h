#pragma once
#include <QString>
namespace MacAppAbi {
inline bool translatedIntel(const QString &appArch,bool mac,bool translated) {
    return mac && translated && appArch=="x86_64";
}
inline bool useArm(const QString &appArch,bool mac,bool hardwareArm,bool translated) {
    return mac && (hardwareArm || translated) && !translatedIntel(appArch,mac,translated);
}
inline QString javaArchFlag(bool mac,const QString &gameArch,bool translated) {
    if(!mac) return {};
    if(gameArch=="arm64") return QStringLiteral("-arm64");
    if(translatedIntel(gameArch,mac,translated)) return QStringLiteral("-x86_64");
    return {};
}
inline QString splitRuntimeKey(const QString &version,const QString &build,const QString &format,
                               const QString &os,const QString &arch,bool translated) {
    const auto base=version+"|"+build;
    if(format=="Modrinth" && !translatedIntel(arch,os=="osx",translated)) return base;
    return base+"|"+os+"|"+arch;
}
}