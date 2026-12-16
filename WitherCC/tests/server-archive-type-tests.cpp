#include "../src/serverarchivetype.h"
#include <QCoreApplication>

static WorldZip::Layout layout(const QStringList &names) {
    WorldZip::Layout l;
    for(const auto &name:names){WorldZip::Entry e;e.path=name;e.size=1;l.entries.append(e);}
    return l;
}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    ContentTransfer t;
    QFile noArchive;
    using ServerArchiveType::inspect;
    if(inspect(noArchive,layout({"S_HORIZON/mods/fabric-api.jar","S_HORIZON/config/test.json",
                                "S_HORIZON/kubejs/server_scripts/test.js","S_HORIZON/patchouli_books/example.json"}),
               t,"S_HORIZON/").server) return 1;
    if(!inspect(noArchive,layout({"example/server.properties","example/eula.txt","example/run.sh","example/mods/test.jar"}),
                t,"example/").server)return 2;
    if(inspect(noArchive,layout({"example/server.properties","other/eula.txt","other/run.sh","example/mods/test.jar"}),
               t,"example/").server) return 3;
    if(inspect(noArchive,layout({"example/config/server.properties","example/config/eula.txt","example/config/start.bat"}),
               t,"example/").server)return 4;
    if(inspect(noArchive,layout({"example/run.sh","example/variables.txt","example/mods/test.jar"}),
               t,"example/").server)return 5;
    const auto creator=ServerArchiveType::creatorManifest(R"({"serverPackCreatorVersion":"7","files":[],"minecraftVersion":"1.20.1","modloader":"fabric","modloaderVersion":"0.16.14"})");
    if(!creator.server || creator.game!="1.20.1" || creator.loader!="Fabric" || creator.build!="0.16.14")return 6;
    if(ServerArchiveType::creatorManifest(R"({"minecraftVersion":"1.20.1","files":[],"modloader":"fabric","modloaderVersion":"0.16.14"})").server)return 7;
    ContentTransfer stopped;stopped.cancel();
    if(inspect(noArchive,layout({"server.properties","server.jar","eula.txt"}),stopped,{}).server)return 8;
    if(inspect(noArchive,layout({"example/server.jar","example/options.txt","example/mods/test.jar"}),t,"example/").server)return 9;
    const QString forge="pack/libraries/net/minecraftforge/forge/1.20.1-47.4.13/win_args.txt";
    const QString neo="pack/libraries/net/neoforged/neoforge/21.1.168/unix_args.txt";
    if(!inspect(noArchive,layout({"pack/run.bat","pack/user_jvm_args.txt",forge}),t,"pack/").server)return 10;
    if(!inspect(noArchive,layout({"pack/run.sh","pack/user_jvm_args.txt",neo}),t,"pack/").server)return 11;
    if(inspect(noArchive,layout({"pack/run.sh","other/user_jvm_args.txt",neo}),t,"pack/").server)return 12;
    if(inspect(noArchive,layout({"pack/run.sh","pack/user_jvm_args.txt","pack/config/win_args.txt"}),t,"pack/").server)return 13;
    if(inspect(noArchive,layout({"pack/user_jvm_args.txt",forge,"pack/mods/client.jar"}),t,"pack/").server)return 14;
    if(inspect(noArchive,layout({"pack/run.bat","pack/user_jvm_args.txt",forge}),t,{}).server)return 15;
    return 0;
}