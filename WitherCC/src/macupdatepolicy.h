#pragma once
#include <QRegularExpression>
#include <QString>
#include <QUrl>
#include <QVersionNumber>
namespace MacUpdatePolicy {
inline bool canonicalVersion(const QString &version) {
    static const QRegularExpression re(QStringLiteral("\\A(0|[1-9][0-9]{0,3})([.](0|[1-9][0-9]{0,3})){2}\\z"));
    return re.match(version).hasMatch();
}
inline bool newer(const QString &running,const QString &offer) {
    return canonicalVersion(running) && canonicalVersion(offer) &&
           QVersionNumber::compare(QVersionNumber::fromString(offer),QVersionNumber::fromString(running))>0;
}
inline QString prefix(const QString &arch) {
    if (arch!=QStringLiteral("arm64") && arch!=QStringLiteral("x64")) return {};
    return QStringLiteral("https://witherlauncher.top/updates/macos/")+arch+u'/';
}
inline bool feedAllowed(const QString &feed,const QString &arch) {
    return !prefix(arch).isEmpty() && feed==prefix(arch)+QStringLiteral("appcast.xml");
}
inline bool packageAllowed(bool feedVerified,const QString &arch,const QString &running,const QString &offer,
                           const QString &display,const QString &url,const QString &kind,quint64 size,bool stable,bool delta) {
    return feedVerified && stable && !delta && !prefix(arch).isEmpty() && newer(running,offer) && display==offer &&
           kind==QStringLiteral("application") && size>0 && size<=1024ULL*1024*1024 &&
           url==prefix(arch)+QStringLiteral("Wither-macos-")+arch+u'-'+offer+QStringLiteral(".zip");
}
}
