#pragma once
#include "vanillaprepare.h"
#include <optional>

namespace ForgeServerPrep {
bool supported(const QString &game,const QString &build,const QString &family=QStringLiteral("Forge"));
VanillaPrepare::Result install(const QString &game,const QString &build,const QString &target,const QStringList &javaHomes,
                               ContentTransfer &task,const QString &family=QStringLiteral("Forge"),
                               const VanillaPrepare::ClientExtension &serverContent={});
bool verify(const QString &root,const QJsonObject &metadata,const QString &build,ContentTransfer &task,QString &error,const QString &family=QStringLiteral("Forge"));
}

namespace ForgeClientPrep {
struct Profile { QString id,mainClass; QStringList libraries; QJsonObject arguments; bool neo=false; QStringList classicArguments; };
std::optional<Profile> resolve(const QString &root,const QString &game,const QString &build,ContentTransfer &task,QString &error,const QString &family=QStringLiteral("Forge"),bool allowNetwork=true,bool *damagedLibrary=nullptr);
bool cachedInstallerPresent(const QString &root,const QString &game,const QString &build,const QString &family);
bool launchSupported(const QString &game,const QString &build,const QString &family=QStringLiteral("Forge"));
bool supported(const QString &game,const QString &build,const QString &family=QStringLiteral("Forge"));
VanillaPrepare::Result install(const QString &game,const QString &build,const QString &destination,
                               const VanillaPrepare::Source &source,const QStringList &javaHomes,ContentTransfer &task,const QString &family=QStringLiteral("Forge"));
}
