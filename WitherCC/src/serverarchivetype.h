#pragma once
#include "worldzip.h"
#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace ServerArchiveType {
struct Hint {
    bool server=false;
    QString game,loader,build;
};
inline Hint creatorManifest(const QByteArray &bytes) {
    const auto j=QJsonDocument::fromJson(bytes).object();
    const auto tag=j["serverPackCreatorVersion"].toString();
    const auto game=j["minecraftVersion"].toString();
    const auto build=j["modloaderVersion"].toString();
    const auto declared=j["modloader"].toString();
    static const QRegularExpression version(R"(\A[0-9A-Za-z][0-9A-Za-z._+-]{0,80}\z)");
    if(tag.isEmpty() || tag.size()>80 || !j["files"].isArray() ||
       !version.match(game).hasMatch() || !version.match(build).hasMatch()) return {};
    for(const auto &loader:QStringList{"Fabric","Quilt","Forge","NeoForge"})
        if(loader.compare(declared,Qt::CaseInsensitive)==0)return {true,game,loader,build};
    return {};
}
inline Hint inspect(QFile &archive,const WorldZip::Layout &layout,ContentTransfer &meter,const QString &prefix) {
    if(!prefix.isEmpty() && !prefix.endsWith('/'))return {};
    bool properties=false,eula=false,serverJar=false,shim=false,runner=false,variables=false;
    bool jvmArgs=false, forgeArgs=false;
    const WorldZip::Entry *manifest=nullptr;
    // Forge and NeoForge installers generate these launch files before first
    // server startup, when eula.txt and server.properties may not exist yet.
    static const QRegularExpression argFile(
        R"(\Alibraries/net/(?:minecraftforge/forge|neoforged/neoforge)/[0-9][a-z0-9._+-]{0,79}/(?:win|unix)_args\.txt\z)");
    static const QRegularExpression jar(R"(\A(?:server|minecraft_server(?:\.[0-9a-z._-]+)?|fabric-server-launch|quilt-server-launch)\.jar\z)");
    for(const auto &row:layout.entries){
        if(meter.cancelled())return {};
        if(row.directory || !row.path.startsWith(prefix,Qt::CaseSensitive) || !row.size)continue;
        const auto leaf=row.path.sliced(prefix.size()).toCaseFolded();
        if(leaf.contains('/')){
            if(leaf.startsWith("libraries/net/") && argFile.match(leaf).hasMatch())forgeArgs=true;
            continue;
        }
        if(leaf=="user_jvm_args.txt")jvmArgs=true;
        if(leaf=="server.properties")properties=true;
        else if(leaf=="eula.txt")eula=true;
        else if(leaf=="fabric-server-launcher.properties" || leaf=="quilt-server-launcher.properties")shim=true;
        else if(leaf=="variables.txt")variables=true;
        else if(QStringList{"start.sh","start.bat","start.ps1","start.fish","run.sh","run.bat"}.contains(leaf))runner=true;
        else if(leaf=="manifest.json" && row.size<=1024*1024)manifest=&row;
        else if(jar.match(leaf).hasMatch())serverJar=true;
    }
    // A named ZIP or a mods/config tree is not a server. Scope marker combinations
    // to the same candidate root; never inspect scripts, properties, or user worlds.
    if(manifest){
        QBuffer out;
        qint64 count=0;
        const auto copied=meter.copied.load();
        if(out.open(QIODevice::WriteOnly) && WorldZip::extract(archive,out,*manifest,meter,count)){
            meter.copied=copied;
            const auto guessed=creatorManifest(out.data());
            if(guessed.server)return guessed;
        }else meter.copied=copied;
    }
    if(meter.cancelled())return {};
    if(forgeArgs && jvmArgs && runner)return {true,{},{}};
    // Conventional server properties need another pair of mutually reinforcing markers.
    if((properties && ((eula && (runner || serverJar)) || (serverJar && (runner || shim)))) ||
       (serverJar && shim))return {true,{},{},{}};
    // A variables.txt+start.sh pair alone is not authoritative. A manifest above can identify it.
    Q_UNUSED(variables);
    return {};
}
}