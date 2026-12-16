#include "../src/durableclientwin.h"
#include "../src/playtimereceipt.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>

namespace {
const QString run="a75c114d-d5a7-4af1-beea-18611352f72f",pack="37fe181a-af52-47cc-a18e-f0b89bd81997";
const QString key="local:37fe181aaf5247cca18ef0b89bd81997",owner="51b2d42ea8f846b9a1f701920af0a29b";
const QByteArray bearer="fake-local-token";
bool touch(const QString &name) {
    QFile f(name);
    return f.open(QIODevice::WriteOnly|QIODevice::NewOnly);
}
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    const auto self=app.applicationFilePath();
    if(args.value(1)=="--private-client-worker") return DurableClient::worker();
    if(args.value(1)=="--game-fixture") {
        if(args.value(2)!=QString::fromLatin1(bearer) || args.value(3)!="a b\" c\\") return 10;
        const auto actual=QProcessEnvironment::systemEnvironment();
        if(actual.value("WITHER_QA_VISIBLE")!="normal=value" || actual.contains("=C:") ||
           actual.contains("=ExitCode") || actual.contains("=::") || actual.contains("FOO=BAR") ||
           actual.contains("WITHER_QA_NUL")) return 24;
        std::fputs("marker before\n",stdout);std::fflush(stdout);
        for(int i=0;i<500 && !QFile::exists("release-fixture");++i) QThread::msleep(20);
        if(!QFile::exists("release-fixture")) return 11;
        std::fputs("marker after: fake-",stdout);std::fflush(stdout);
        QThread::msleep(30);
        std::fputs("stderr tail with fake-",stderr);std::fflush(stderr);
        QThread::msleep(30);
        std::fputs("local-token\n",stdout);std::fflush(stdout);
        std::fputs("local-token",stderr);std::fflush(stderr);
        return 0;
    }
    const auto game=[&](const QString &scope){return QDir(scope).filePath("instances/"+pack+"/game");};
    if(args.value(1)=="--window-fixture") {
        const auto scope=args.value(2);
        DurableClient::Plan p{scope,game(scope),self,run,pack,key,owner,
            {"--game-fixture",QString::fromLatin1(bearer),"a b\" c\\"},QProcessEnvironment::systemEnvironment(),bearer};
        // Exercise the real launcher-to-worker path with shell metadata and normal variables.
        p.environment.insert("=C:","C:\\Windows");
        p.environment.insert("=ExitCode","00000001");
        p.environment.insert("=::","::\\");
        p.environment.insert("FOO=BAR","invalid-name");
        p.environment.insert("WITHER_QA_NUL",QString("invalid")+QChar(0)+QString("value"));
        p.environment.insert("WITHER_QA_VISIBLE","normal=value");
        if(args.value(3)=="--invalid-scope") p.gameDirectory=scope;
        const auto workerExe=args.value(4,self);
        const auto receipt=DurableClient::launch(workerExe,p);
        if(args.value(3)=="--invalid-scope") return receipt ? 23 : 0;
        if(args.value(3)=="--must-refuse") return receipt ? 22 : 0;
        if(!receipt) return 20;
        QFile ack(QDir(scope).filePath("fixture-ack"));
        const auto encoded=receipt->toUtf8();
        if(!ack.open(QIODevice::WriteOnly|QIODevice::NewOnly) || ack.write(encoded)!=encoded.size()) return 21;
        ack.close();
        if(args.value(3)=="--wait-for-kill") QThread::msleep(9000);
        return 0;
    }
    const auto packageWorker=args.value(1,self);
    const auto trial=[&](bool kill)->int {
        QTemporaryDir root;
        const auto scope=QDir::fromNativeSeparators(root.path());
        const auto g=game(scope);
        if(!root.isValid() || !QDir().mkpath(g) ||
           DurableClient::occupancy(scope)!=DurableClient::Occupancy::Idle) return 1;
        const auto cleanup=qScopeGuard([&]{touch(QDir(g).filePath("release-fixture"));});
        QProcess window;
        window.start(self,{"--window-fixture",scope,kill?"--wait-for-kill":"--graceful",packageWorker});
        if(!window.waitForStarted(4000)) return 2;
        const auto ackPath=root.filePath("fixture-ack");
        QElapsedTimer timer;
        timer.start();
        while(!QFile::exists(ackPath) && timer.elapsed()<8000 && !window.waitForFinished(25)) {}
        QFile ack(ackPath);
        if(!ack.open(QIODevice::ReadOnly)) return 3;
        const auto data=ack.read(8193);
        if(data.isEmpty() || data.size()>8192) return 4;
        const auto log=QString::fromUtf8(data);
        if(!log.startsWith(QDir(scope).filePath("instances/"+pack+"/wither-journals/client-"))) return 5;
        if(kill) {
            if(window.state()==QProcess::NotRunning) return 6;
            window.kill();
        }
        if(window.state()!=QProcess::NotRunning && !window.waitForFinished(4000)) return 7;
        if(!kill && window.exitCode()!=0) return 8;
        if(DurableClient::occupancy(scope)!=DurableClient::Occupancy::Busy) return 16;
        const auto reattach=PlaytimeProof::recoverReceipt(scope,pack,key,owner);
        if(!reattach || !reattach->process->alive() || reattach->process->fingerprint().pid==QCoreApplication::applicationPid() ||
           PlaytimeProof::recoverReceipt(scope,pack,key,QString(32,'1'))) return 9;
        QProcess duplicate;
        duplicate.start(self,{"--window-fixture",scope,"--must-refuse",packageWorker});
        if(!duplicate.waitForFinished(4000) || duplicate.exitCode()!=0 || !reattach->process->alive()) return 15;
        if(!touch(QDir(g).filePath("release-fixture"))) return 12;
        timer.restart();
        while(timer.elapsed()<5000) {
            QFile f(log);
            if(f.open(QIODevice::ReadOnly)) {
                auto text=f.readAll();
                text.replace("\r\n","\n");
                if(text.contains("Minecraft exit: 0")) {
                    if(text.contains(bearer) || !text.contains("marker before\n") ||
                       !text.contains("marker after: [REDACTED]\n") || !text.contains("stderr tail with [REDACTED]\n") ||
                       reattach->process->alive() || PlaytimeProof::recoverReceipt(scope,pack,key,owner)) return 13;
                    if(DurableClient::occupancy(scope)==DurableClient::Occupancy::Idle) return 0;
                }
            }
            QThread::msleep(25);
        }
        return 14;
    };
    {
        QTemporaryDir root;
        if(!root.isValid()) return 50;
        QProcess invalid;
        invalid.start(self,{"--window-fixture",root.path(),"--invalid-scope"});
        if(!invalid.waitForFinished(4000) || invalid.exitCode()!=0 ||
           QFile::exists(root.filePath("active-java-run.v1.bin"))) return 51;
        QProcess malformed;
        malformed.start(self,{"--private-client-worker"});
        if(!malformed.waitForStarted(4000) || malformed.write(QByteArray(4,char(0xff)))!=4) return 52;
        malformed.closeWriteChannel();
        if(!malformed.waitForFinished(4000) || malformed.exitCode()!=2 ||
           !malformed.readAllStandardOutput().isEmpty()) return 53;
    }
    if(const auto failure=trial(false)) return failure;
    if(const auto failure=trial(true)) return 30+failure;
    return 0;
}
