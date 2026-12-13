#include "witherrecovery.h"
#include "packfiles.h"
#include <QCoreApplication>
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    const QFileInfo exe(QCoreApplication::applicationFilePath());
    if(exe.fileName()!="WitherRecoveryProvision.exe" || PackFiles::redirected(exe) || (args.size()!=2 && args.size()!=4 && args.size()!=6)) return 20;
    const auto text=args[1].toLatin1(),key=QByteArray::fromHex(text);
    if(key.size()!=91 || key.toHex()!=text) return 21;
    const QDir root(exe.absolutePath());
    if(!QFileInfo(root.filePath(WitherRecovery::entryName)).isFile() ||
       !QFileInfo(root.filePath(WitherRecovery::workerName)).isFile() ||
       !QFileInfo(root.filePath("active/bin/Wither.exe")).isFile()) return 22;
    if(args.size()>=4 && args[2]!="--existing-disposable-profile") return 24;
    if(args.size()==6 && (args[4]!="--expected-native-baseline" || args[5].isEmpty())) return 24;
    return WitherRecovery::provision(root.path(),key,args.size()>=4?args[3]:QString{},args.size()==6?args[5]:QString{})?0:23;
}
