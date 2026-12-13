#pragma once
#include "vanillaprepare.h"

namespace PaperServer {
enum class Family { Paper,Folia,Purpur };
inline QString project(Family family){return family==Family::Purpur?QStringLiteral("purpur"):family==Family::Folia?QStringLiteral("folia"):QStringLiteral("paper");}
inline QString title(Family family){return family==Family::Purpur?QStringLiteral("Purpur"):family==Family::Folia?QStringLiteral("Folia"):QStringLiteral("Paper");}
inline QString jar(Family family){return project(family)+".jar";}
inline QString marker(Family family){return "wither-"+project(family)+"-server.json";}
struct Release {
    QString version;
    int build=0;
    QByteArray sha256;
    qint64 size=0;
    QUrl url;
    Family family=Family::Paper;
    QByteArray publisherMd5;
};
bool safeVersion(const QString &version);
bool safeBuild(const QString &build);
std::optional<Release> resolve(const QString &version,const QString &build,const FabricProfile::Document &doc,
                               ContentTransfer &task,QString &error,Family family=Family::Paper);
FabricProfile::Document catalogue(Family family=Family::Paper);
ContentDownload::Source downloader(Family family=Family::Paper);
VanillaPrepare::Result install(const QString &version,const QString &build,const QString &destination,
                               const VanillaPrepare::Source &mojang,const FabricProfile::Document &doc,
                               const ContentDownload::Source &download,ContentTransfer &task,Family family=Family::Paper);
bool verify(const QString &root,const Release &release,ContentTransfer &task,QString &error);
}
