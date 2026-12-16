#include "../src/rawforgemetadata.h"
#include <QCoreApplication>

int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    using namespace RawForgeMetadata;
    auto source=QByteArray(R"toml(
modLoader="javafml"
loaderVersion="[4,)"
[[mods]]
modId="ftblibrary"
[[dependencies.ftblibrary]]
modId="minecraft"
type="required"
versionRange="[1.21.1,)"
[[dependencies.ftblibrary]]
modId="neoforge"
type="required"
versionRange="[21.1.0,)"
[[dependencies.ftblibrary]]
modId="minecraft"
type="optional"
versionRange="[9.0.0,)"
)toml");
    const auto neo=parse(source,true);
    if(neo.status!=Evidence::NeoForge || neo.minecraft!=QStringList{"[1.21.1,)"} ||
       neo.loader!=QStringList{"[21.1.0,)"})return 1;
    if(filter({"1.21","1.21.1","1.21.2"},neo.minecraft)!=QStringList{"1.21.1","1.21.2"})return 2;
    if(filter({"21.0.99","21.1.133","21.1.168"},neo.loader)!=QStringList{"21.1.133","21.1.168"})return 3;
    if(!matches({"[21.0.110-beta,)","[21.1.0,21.1.200)"},"21.1.168") ||
       matches({"[21.0.110-beta,)","[21.1.0,21.1.200)"},"21.1.200"))return 4;
    if(matches({"[1.20.1],[1.21.1]"},"1.21.1") || matches({"1.21.1"},"1.21.1"))return 5;
    if(!matches({"[1.21.1]"},"1.21.1") || matches({"[1.21.1]"},"1.21.2"))return 6;
    if(parse(source,false).status!=Evidence::Conflict)return 7;
    const auto forge=parse(QByteArray(R"toml(
modLoader="javafml"
loaderVersion="[47,)"
[[mods]]
modId="modname"
[[dependencies.modname]]
modId="minecraft"
mandatory=true
versionRange="[1.20.1,1.20.2)"
[[dependencies.modname]]
modId="forge"
mandatory=true
versionRange="[47.1.0,)"
)toml"),false);
    if(forge.status!=Evidence::Forge || !matches(forge.minecraft,"1.20.1") || matches(forge.minecraft,"1.20.2") ||
       !matches(forge.loader,"47.4.0") || matches(forge.loader,"47.0.0"))return 8;
    if(parse(source.replace("[21.1.0,)","unresolved"),true).status!=Evidence::Conflict)return 9;
    return 0;
}