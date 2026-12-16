#include "../src/localpackfolder.h"
#include <QCoreApplication>
#include <QTemporaryDir>
static bool put(const QString &path,const QByteArray &v) {
    QFile f(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && f.open(QIODevice::WriteOnly|QIODevice::NewOnly) && f.write(v)==v.size();
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QTemporaryDir owned,source,prism,server;
    if(!owned.isValid()||!source.isValid()||!prism.isValid()||!server.isValid()) return 1;
    const auto url=[](const QTemporaryDir &d){return QUrl::fromLocalFile(d.path());};
    if(!put(source.filePath("mods/test.jar"),"test bytes") ||
       !put(source.filePath("saves/Test/level.dat"),"save fixture") ||
       !put(source.filePath("config/safe.txt"),"setting") ||
       !put(source.filePath("config/unsafe.cmd"),"not included") ||
       !put(source.filePath("launcher_profiles.json"),"not included")) return 2;
    const auto p=LocalPackFolder::preview(url(source));
    if(!p.valid || !p.pinned.loader.isEmpty() || p.token.size()!=64) return 3;
    ContentTransfer task;
    const auto result=LocalPackFolder::read(owned.path(),url(source),{"1.20.1","Fabric","0.16.0"},task,p.token);
    if(!result.error.isEmpty() || !result.stage || result.embedded!=3 || result.format!="LocalFolder" ||
       !QFileInfo::exists(result.stage->filePath("instance/game/saves/Test/level.dat")) ||
       QFileInfo::exists(result.stage->filePath("instance/game/config/unsafe.cmd")) ||
       QFileInfo::exists(result.stage->filePath("instance/game/launcher_profiles.json"))) return 4;
    QFile original(source.filePath("mods/test.jar"));
    if(!original.open(QIODevice::ReadOnly) || original.readAll()!="test bytes") return 5;
    if(!put(prism.filePath(".minecraft/config/from-prism.txt"),"prism rules") ||
       !put(prism.filePath("mmc-pack.json"),R"({"formatVersion":1,"components":[{"uid":"net.minecraft","version":"1.20.1"},{"uid":"net.fabricmc.fabric-loader","version":"0.16.0"}]})")) return 6;
    const auto q=LocalPackFolder::preview(url(prism));
    if(!q.valid || q.pinned.loader!="Fabric" || q.pinned.build!="0.16.0") return 7;
    ContentTransfer same,wrong;
    if(LocalPackFolder::read(owned.path(),url(prism),{"1.20.1","Fabric","0.16.1"},wrong,q.token).error.isEmpty()) return 8;
    if(!LocalPackFolder::read(owned.path(),url(prism),q.pinned,same,q.token).error.isEmpty()) return 9;
    if(!put(server.filePath("server.properties"),"server-ip=127.0.0.1") ||
       !put(server.filePath("mods/test.jar"),"test bytes")) return 10;
    ContentTransfer serverTask,cancelled;
    const auto r=LocalPackFolder::preview(url(server));
    if(!r.valid || LocalPackFolder::read(owned.path(),url(server),q.pinned,serverTask,r.token).error.isEmpty()) return 11;
    cancelled.cancel();
    if(LocalPackFolder::read(owned.path(),url(source),q.pinned,cancelled,p.token).error.isEmpty()) return 12;
    return 0;
}