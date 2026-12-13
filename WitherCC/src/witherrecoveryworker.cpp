#include "witherrecovery.h"
#include <QCoreApplication>
#include <QFileInfo>
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    if(app.arguments().size()!=1) return 20;
    const QFileInfo exe(QCoreApplication::applicationFilePath());
    if(exe.fileName()!=WitherRecovery::workerName) return 21;
    return WitherRecovery::runWorker(WitherRecovery::open(exe.absolutePath()));
}
