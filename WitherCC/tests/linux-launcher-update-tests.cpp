#define main testOnlyUnusedWindowsUpdateMain
#include "launcherupdate-service-tests.cpp" // Shared, no-network response fixture.
#undef main
#include "../src/linuxlauncherupdate.h"
#include <QElapsedTimer>
#include <QFileInfo>
#include <QThread>
namespace {
QByteArray readFile(const QString &path) {
    QFile f(path);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
}
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    const auto self=app.applicationFilePath(),root=self.chopped(sizeof("/bin/Wither")-1);
    const auto version=QString::fromUtf8(readFile(root+"/WitherPortableLinux.version").split('\n').value(1));
    if(args.value(1)=="--version") {
        std::printf("Wither %s\n",qPrintable(version)); return !version.isEmpty()?0:1;
    }
    const QUrl feed("https://witherlauncher.top/updates/linux-x64/stable.json");
    const auto pub=readFile(qEnvironmentVariable("WITHER_FIXTURE_PUBLIC"));
    const LauncherUpdateTrust::Policy policy{pub,feed,"linux-x64","portable-zip",version,true};
    if(args.value(1)=="--linux-update-worker" && args.size()==3)
        return LinuxLauncherUpdate::worker(args[2],policy);
    const auto boot=args.indexOf("--linux-update-boot-ticket");
    if(boot>0) {
        if(readFile(root+"/demo/library-reference.json")=="forced startup failure") return 173;
        return LinuxLauncherUpdate::bootReady(args.value(boot+1),root,version)?0:174;
    }
    if(args.size()==3 && args[1]=="--portable-data") return 0; // Rollback reopened old runtime fixture.
    if(args.size()!=5) return 2;
    const auto appData=args[4];
    const auto owned=LinuxLauncherUpdate::ownedRuntime(self,version,appData);
    if(args[1]=="--must-be-manual") return owned.isEmpty()?0:3;
    if(owned!=root) return 4;
    Transport transport;
    transport.expected=feed;
    const auto envelope=readFile(args[2]),package=readFile(args[3]);
    transport.next={200,envelope,{}};
    LauncherUpdateCheck service(policy,transport);
    auto wait=[&](auto condition,int ms) {
        QElapsedTimer clock;clock.start();
        while(!condition() && clock.elapsed()<ms) {
            app.processEvents();QThread::msleep(10);
        }
        return condition();
    };
    service.check();
    if(!wait([&]{return service.state()!=2;},4000)) return 5;
    if(args[1]=="--must-not-downgrade") return service.state()==3 && transport.requests==1?0:6;
    if(args[1]=="--must-reject-url") return !service.hasVerifiedOffer() && transport.requests==1?0:16;
    if(!service.hasVerifiedOffer()) return 7;
    transport.expected=LauncherUpdateTrust::check(envelope,policy).release.url;
    transport.next={200,package,{}};
    if(!service.beginOnlineUpdate(service.offerRevision()) ||
       !wait([&]{return !QList<int>{6,9,13}.contains(service.state());},10000) || !transport.valid ||
       transport.requests!=2) return 8;
    if(args[1]=="--must-reject-tamper") return service.state()==8?0:9;
    if(args[1]=="--must-reject-stage") return service.state()==11?0:10;
    if(service.state()!=10) return 11;
    using Block=LauncherUpdateCheck::RestartBlock; using Result=LauncherUpdateCheck::HandoffResult;
    const auto rev=service.offerRevision();
    if(service.takeOnlineHandoff(rev,[]{return Block::Game;}).result!=Result::Blocked) return 12;
    auto offer=service.takeOnlineHandoff(rev,[]{return Block::None;});
    if(offer.result!=Result::Ready) return 13;
    const auto ticket=LinuxLauncherUpdate::handoff(self,root,{"--portable-data",appData},offer);
    if(ticket.isEmpty() || !wait([&]{return LinuxLauncherUpdate::armed(ticket,root);},15000)) return 14;
    if(!LinuxLauncherUpdate::confirmClosed(ticket,root)) return 15;
    return 0; // The detached worker must wait for this PID to exit, then replace and restart.
}
