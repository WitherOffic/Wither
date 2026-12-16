#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include "classicforgelibraries.h"
#include <QStringList>
#include <optional>

namespace ClassicForgeProfile {
inline QString releaseBuild(const QString &game,const QString &selectedBuild) {
    auto build=selectedBuild.startsWith(game+"-")?selectedBuild.mid(game.size()+1):selectedBuild;
    // CurseForge/Prism packs also declare the Forge coordinate without its Maven suffix.
    if(game=="1.7.10" && build=="10.13.4.1614") build+="-1.7.10";
    return build;
}
struct Plan {
    QString versionId, coordinate, embeddedJar, mainClass;
    QStringList gameArguments;
};

inline std::optional<Plan> parse(const QString &game,const QString &build,
                                  const QJsonObject &installer,const QJsonObject &versionDocument) {
    // Call only with documents extracted from the separately verified official installer.
    const bool embedded=game=="1.7.10" && build=="10.13.4.1614-1.7.10";
    const bool maven=game=="1.12.2" && (build=="14.23.5.2859" || build=="14.23.5.2860");
    if(!embedded && !maven) return {};
    const auto full=game+"-"+build;
    Plan plan;
    plan.coordinate="net.minecraftforge:forge:"+full;
    plan.versionId=embedded?game+"-Forge"+build:game+"-forge-"+build;
    plan.mainClass="net.minecraft.launchwrapper.Launch";
    QStringList expected{
        "--username","${auth_player_name}","--version","${version_name}",
        "--gameDir","${game_directory}","--assetsDir","${assets_root}",
        "--assetIndex","${assets_index_name}","--uuid","${auth_uuid}",
        "--accessToken","${auth_access_token}"
    };
    if(embedded) expected.append({"--userProperties","${user_properties}"});
    expected.append({"--userType","${user_type}","--tweakClass",
        embedded?"cpw.mods.fml.common.launcher.FMLTweaker":"net.minecraftforge.fml.common.launcher.FMLTweaker"});
    if(maven) expected.append({"--versionType","Forge"});

    QJsonObject profile=versionDocument;
    if(embedded) {
        const auto install=installer["install"].toObject();
        plan.embeddedJar="forge-"+full+"-universal.jar";
        if(!versionDocument.isEmpty() || install["minecraft"]!=game || install["path"]!=plan.coordinate ||
           install["version"]!="Forge "+build || install["filePath"]!=plan.embeddedJar) return {};
        profile=installer["versionInfo"].toObject();
    } else if(installer["minecraft"]!=game || installer["path"]!=plan.coordinate ||
              installer["version"]!=plan.versionId || installer["json"]!="/version.json" ||
              installer.contains("versionInfo")) return {};
    if(profile["id"]!=plan.versionId || profile["inheritsFrom"]!=game ||
       profile["mainClass"]!=plan.mainClass || profile.contains("arguments") ||
       profile["minecraftArguments"]!=expected.join(' ')) return {};
    const auto pins=librariesFor(game,build);
    const auto libraries=profile["libraries"].toArray();
    if(pins.isEmpty() || libraries.size()!=pins.size()) return {};
    for(qsizetype i=0;i<pins.size();++i)
        if(libraries.at(i).toObject()["name"]!=pins.at(i).coordinate) return {};
    plan.gameArguments=expected;
    return plan;
}
}