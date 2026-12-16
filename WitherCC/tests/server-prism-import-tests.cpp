#include "../src/serverprismimport.h"
#include <QCoreApplication>
#include <QTemporaryDir>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QTemporaryDir instance, blocked, enabled;
    if(!instance.isValid() || !blocked.isValid() || !enabled.isValid()) return 1;
    const auto write=[&](const QString &relative,const QByteArray &bytes) {
        QFile f(instance.filePath(relative));
        return QDir().mkpath(QFileInfo(f).absolutePath()) && f.open(QIODevice::WriteOnly|QIODevice::NewOnly) &&
               f.write(bytes)==bytes.size();
    };
    if(!write("mmc-pack.json",R"({"formatVersion":1,"components":[{"uid":"net.minecraft","version":"1.20.1"},{"uid":"net.fabricmc.fabric-loader","version":"0.16.0"}]})") ||
       !write(".minecraft/config/server.toml","allowed") ||
       !write(".minecraft/kubejs/server_scripts/setup.js","kept as data") ||
       !write(".minecraft/kubejs/client_scripts/gui.js","never copied") ||
       !write(".minecraft/config/bad.cmd","never copied") ||
       !write(".minecraft/eula.txt","eula=true") || !write(".minecraft/server.properties","server-ip=evil.invalid")) return 2;
    const auto origin=QUrl::fromLocalFile(instance.path());
    const auto profile=ServerPrismImport::inspect(origin);
    if(!profile || profile->loader!="Fabric" || profile->game!="1.20.1") return 3;
    ContentTransfer task;
    const auto off=ServerPrismImport::transfer(origin,*profile,blocked.path(),false,false,task);
    const auto on=ServerPrismImport::transfer(origin,*profile,enabled.path(),false,true,task);
    if(!off.error.isEmpty() || off.files!=0 || !on.error.isEmpty() || on.files!=2) return 4;
    for(const auto &path:QStringList{"eula.txt","server.properties","config/bad.cmd","kubejs/client_scripts/gui.js"})
        if(QFileInfo::exists(enabled.filePath(path))) return 5;
    return 0;
}