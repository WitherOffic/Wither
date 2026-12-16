#include "../src/importstage.h"
#include "../src/forgeinstallerjob.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QProcess>
#include <QThread>
#include <cstdio>

static bool writeNew(const QString &path,const QByteArray &bytes) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly|QIODevice::NewOnly) && f.write(bytes)==bytes.size() && f.flush();
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    if(args.size()==4 && args[1]=="--child") {
        const QDir root(args[2]);
        const auto prefix=args[3];
        if(!ImportStage::plainParent(root.absolutePath()) || !root.dirName().startsWith("wither-import-test-") ||
           !QFileInfo(root.filePath("owned-fixture.txt")).isFile() ||
           !ImportStage::knownLeaf(prefix+"ABC123",{prefix})) return 91;
        ImportStage::Directory stage(root.filePath(prefix+"XXXXXX"));
        if(!stage.isValid() || !writeNew(stage.filePath("partial.bin"),QByteArray(24576,'q'))) return 92;
        std::puts(qPrintable(stage.path()));
        std::fflush(stdout);
        QThread::sleep(30);
        return 93; // The parent must kill this exact owned child.
    }
#ifdef Q_OS_WIN
    if(args.size()==3 && args[1]=="--forge-worker") {
        const QDir root(args[2]);
        if(!ImportStage::plainParent(root.absolutePath()) || !root.dirName().startsWith(".forge-installer-") ||
           !writeNew(root.filePath("worker.pid"),QByteArray::number(QCoreApplication::applicationPid()))) return 94;
        QThread::sleep(24); return 95;
    }
    if(args.size()==3 && args[1]=="--forge-parent") {
        const QDir root(args[2]);
        if(!ImportStage::plainParent(root.absolutePath()) || !root.dirName().startsWith("wither-import-test-") ||
           !QFileInfo(root.filePath("owned-fixture.txt")).isFile()) return 96;
        ImportStage::Directory stage(root.filePath(".forge-XXXXXX"));
        ImportStage::Directory installer(root.filePath(".forge-installer-XXXXXX"));
        if(!stage.isValid() || !installer.isValid() || !writeNew(stage.filePath("partial"),"worker target")) return 97;
        ForgeInstallerJob::Scope scope;
        if(!scope.ready()) return 98;
        QProcess worker;
        worker.setProcessChannelMode(QProcess::SeparateChannels);
        worker.setCreateProcessArgumentsModifier([&](QProcess::CreateProcessArguments *call){
            if(!scope.configure(call)){ call->applicationName=nullptr; call->arguments=nullptr; }
        });
        worker.start(QCoreApplication::applicationFilePath(),{"--forge-worker",installer.path()});
        if(!worker.waitForStarted(5000)) {std::fprintf(stderr,"%s\n",qPrintable(worker.errorString()));return 99;}
        QElapsedTimer timer;
        timer.start();
        while(!QFileInfo::exists(installer.filePath("worker.pid")) && timer.elapsed()<4000 && worker.state()!=QProcess::NotRunning)
            worker.waitForFinished(25);
        if(!QFileInfo::exists(installer.filePath("worker.pid"))) return 100;
        std::printf("%lld\n",static_cast<long long>(worker.processId()));
        std::fflush(stdout);
        worker.waitForFinished(25000);
        return 101;
    }
#endif
    const auto temp=QFileInfo(QDir::tempPath()).canonicalFilePath();
    if(temp.isEmpty()) return 1;
    QTemporaryDir owned(QDir(temp).filePath("wither-import-test-XXXXXX"));
    if(!owned.isValid() || !writeNew(owned.filePath("owned-fixture.txt"),"test-only")) return 2;
    QDir dir(owned.path());
    const QStringList prefixes{".withercc-import-", ".vanilla-", ".wither-server-archive-", ".wither-invite-", ".wither-receive-"};
    const auto unmarked=owned.filePath(".withercc-import-legacy");
    if(!dir.mkdir(".withercc-import-legacy") || !writeNew(unmarked+"/leave-me","uncatalogued") ||
       !dir.mkdir("local-vanilla-server") || !writeNew(owned.filePath("local-vanilla-server/keep"),"published")) return 3;
    for(const auto &prefix:prefixes) {
        QProcess child;
        child.start(QCoreApplication::applicationFilePath(),{"--child",dir.absolutePath(),prefix});
        if(!child.waitForStarted(5000)) return 4;
        QElapsedTimer timer;
        timer.start();
        QByteArray output;
        while(!output.contains('\n') && timer.elapsed()<6000 && child.state()!=QProcess::NotRunning) {
            child.waitForReadyRead(100);
            output+=child.readAllStandardOutput();
        }
        const auto stage=QString::fromLocal8Bit(output.trimmed());
        if(!stage.startsWith(dir.absolutePath()+"/"+prefix) || QFileInfo(stage+"/partial.bin").size()!=24576 ||
           ImportStage::recover(dir.absolutePath(),prefixes)!=0 || !QFileInfo::exists(stage+"/partial.bin")) {
            child.kill();child.waitForFinished(5000);
            std::fprintf(stderr,"Active stage was unavailable or modified: %s (%s)\n",
                         qPrintable(stage),child.readAllStandardError().constData());
            return 5;
        }
        child.kill();
        if(!child.waitForFinished(5000) || child.exitStatus()!=QProcess::CrashExit ||
           QFileInfo(stage+"/partial.bin").size()!=24576) return 6;
        if(ImportStage::recover(dir.absolutePath(),prefixes)!=1 || QFileInfo::exists(stage) ||
           QFileInfo::exists(stage+ImportStage::receiptSuffix) || QFileInfo::exists(stage+ImportStage::lockSuffix) ||
           QFileInfo::exists(stage+ImportStage::parkedSuffix)) return 7;
        if(!QFileInfo::exists(unmarked+"/leave-me") || !QFileInfo::exists(owned.filePath("local-vanilla-server/keep"))) return 8;
    }
#ifdef Q_OS_WIN
    {
        QProcess launcher;
        launcher.start(QCoreApplication::applicationFilePath(),{"--forge-parent",dir.absolutePath()});
        if(!launcher.waitForStarted(5000)) return 12;
        QElapsedTimer timer;
        timer.start();
        QByteArray output;
        while(!output.contains('\n') && timer.elapsed()<7500 && launcher.state()!=QProcess::NotRunning) {
            launcher.waitForReadyRead(100);
            output+=launcher.readAllStandardOutput();
        }
        bool ok=false;
        const auto pid=output.trimmed().toULong(&ok);
        const HANDLE worker=ok && pid>0 ? OpenProcess(SYNCHRONIZE,FALSE,DWORD(pid)):nullptr;
        const auto wait=worker?WaitForSingleObject(worker,0):DWORD(WAIT_FAILED);
        const auto recovered=ImportStage::recover(dir.absolutePath(),{".forge-", ".forge-installer-"});
        if(!worker || wait!=WAIT_TIMEOUT || recovered!=0) {
            std::fprintf(stderr,"Forge containment missing: output='%s' pid=%lu worker=%d wait=%lu recovered=%d parent=%d exit=%d, stderr='%s'\n",
                         output.trimmed().constData(),pid,int(worker!=nullptr),static_cast<unsigned long>(wait),recovered,
                         int(launcher.state()),launcher.exitCode(),launcher.readAllStandardError().constData());
            if(worker) CloseHandle(worker);
            launcher.kill();launcher.waitForFinished(5000);
            return 13;
        }
        launcher.kill();
        const bool launcherDead=launcher.waitForFinished(5000) && launcher.exitStatus()==QProcess::CrashExit;
        const bool workerDead=WaitForSingleObject(worker,5000)==WAIT_OBJECT_0;
        CloseHandle(worker);
        if(!launcherDead || !workerDead || ImportStage::recover(dir.absolutePath(),{".forge-", ".forge-installer-"})!=2) return 14;
    }
#endif
    const auto committed=owned.filePath("newly-published");
    QString temporary;
    {
        ImportStage::Directory stage(owned.filePath(".vanilla-XXXXXX"));
        if(!stage.isValid() || !writeNew(stage.filePath("keep"),"committed")) return 9;
        temporary=stage.path();
        if(!dir.rename(QFileInfo(temporary).fileName(),"newly-published")) return 10;
    }
    if(!QFileInfo::exists(committed+"/keep") || QFileInfo::exists(temporary+ImportStage::receiptSuffix) ||
       ImportStage::recover(dir.absolutePath(),prefixes)!=0) return 11;
    std::puts("Three live workers preserved; hard kill followed by tracked recovery; unmarked and published files untouched.");
    return 0;
}