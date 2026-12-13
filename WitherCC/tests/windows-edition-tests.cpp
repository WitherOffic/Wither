#include "../src/windowseditions.h"
#include "../src/bedrockcrediteligibility.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTimer>
#include <QThread>
#include <array>
#include <cstdio>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    using namespace WindowsEditions;
    if (app.arguments().contains("--read-current-bedrock")) {
        const auto x=probe(1,{});
        std::printf("%s %s\n",qUtf8Printable(x.state),qUtf8Printable(x.version)); return 0;
    }
    int checks=0, failures=0;
    auto expect=[&](bool ok, const char *description){++checks;if(!ok){++failures;std::fprintf(stderr,"FAIL %s\n",description);}};
    expect(parseBedrock("MISSING\r\n",true).state=="missing","missing");
    expect(parseBedrock("INCOMPLETE\r\n",true).state=="incomplete","registered without app entry");
    const auto retail=QStringLiteral("Microsoft.MinecraftUWP_8wekyb3d8bbwe!App");
    const auto installed=parseBedrock("INSTALLED 1.21.123.0 Microsoft.MinecraftUWP_8wekyb3d8bbwe!App\r\n",true);
    expect(installed.version=="1.21.123.0" && installed.application==retail,"Windows package version and retail AUMID");
    expect(parseBedrock("RUNNING 1.21.123.0 Microsoft.MinecraftUWP_8wekyb3d8bbwe!App",true).state=="running","exact running state");
    expect(parseBedrock("MISSING",false).state=="unavailable","PowerShell failed");
    expect(parseBedrock("UNRELATED 1.21.123.0",true).state=="unavailable","unknown response");
    expect(parseBedrock("INSTALLED 1.2.3.4\nRUNNING 1.2.3.4",true).state=="unavailable","multiple statuses");
    expect(parseBedrock("INSTALLED 1.2.3.invalid",true).state=="unavailable","invalid version");
    expect(parseBedrock(QByteArray(129,'x'),true).state=="unavailable","bounded response");
    for(const auto *other:{"Microsoft.4297127D64EC6_8wekyb3d8bbwe!App",
        "Microsoft.MinecraftUWPPreview_8wekyb3d8bbwe!App","Microsoft.MinecraftUWP_other!App",
        "Microsoft.MinecraftUWP_8wekyb3d8bbwe!App&" ,"Microsoft.MinecraftUWP_8wekyb3d8bbwe!App --key"})
        expect(!retailBedrockId(QString::fromLatin1(other)),"reject non-retail or malformed AUMID");
    expect(parseBedrock("INSTALLED 1.2.3.4",true).state=="unavailable","no AUMID cannot launch");
    int called=0,probes=0,watched=0;
    std::atomic_bool stop{false};
    const auto fresh=[&]{++probes;return installed;};
    const auto activate=[&](const QString &id){++called;return Activation{id==retail?quint32(123):0,{}};};
    const auto observe=[&](quint32 pid,const std::atomic_bool &c){++watched;return pid==123 && !c;};
    expect(playBedrock(fresh,activate,observe,stop).state=="running" && probes==1 && called==1 && watched==1,
           "fresh identity -> activate -> exact process observed");
    expect(playBedrock([]{return Result{"running","1.2.3.4"};},activate,observe,stop).state=="running" && called==1,
           "already running does not activate");
    expect(playBedrock([]{return Result{"missing",{}};},activate,observe,stop).state=="missing" && called==1,
           "uninstalled after previous check does not activate");
    expect(playBedrock([]{return Result{"installed","1.0.0.0","Other!App"};},activate,observe,stop).state=="unavailable" && called==1,
           "fresh registration pointing elsewhere does not activate");
    const auto denied=playBedrock(fresh,[](const auto&){return Activation{0,"access denied"};},observe,stop);
    expect(denied.state=="installed" && denied.detail=="access denied" && watched==1,"failed activation cannot report running");
    const auto timeout=playBedrock(fresh,activate,[](quint32,const auto&){return false;},stop);
    expect(timeout.state=="installed" && !timeout.detail.isEmpty(),"activation without process does not report running");
    const auto late=playBedrock([&]{stop=true;return installed;},activate,observe,stop);
    expect(late.state=="installed" && called==2 && !late.detail.isEmpty(),"tab/exit cancellation during recheck");
    bool live=true;
    stop=false;
    const auto claimed=playBedrock(fresh,[&](const QString &id){++called;return Activation{id==retail?123u:0u,{},93};},observe,stop,
       [&](quint32 pid,quint64 stamp)->Lifetime {
           if(pid!=123 || stamp!=93) return {};
           return [&]{return live;};
       });
    expect(claimed.fromThisLaunch && claimed.lifetime && claimed.lifetime(),"exact new PID produced a held lifetime");
    auto external=claimed; external.fromThisLaunch=false;
    BedrockCreditEligibility same("owner-A",false,true),offline("owner-A",true,true),disabled("owner-A",false,false),guest({},false,true);
    expect(!same.claim(external),"external existing game is visible but not attributable");
    expect(!offline.claim(claimed) && !disabled.claim(claimed) && !guest.claim(claimed),"offline, disabled and guest cannot claim time");
    expect(same.claim(claimed) && same.active() && !same.claim(claimed),"only one claim per bound process");
    same.identity("owner-B",false,true);
    expect(!same.active(),"switching account ends eligibility");
    same.identity("owner-A",false,true);
    expect(!same.active(),"switching back cannot claim the same run again");
    BedrockCreditEligibility beforeProcess("owner-A",false,true);
    beforeProcess.identity("owner-A",true,true);
    beforeProcess.identity("owner-A",false,true);
    expect(!beforeProcess.claim(claimed),"offline during startup permanently disqualifies this launch");
    BedrockCreditEligibility closing("owner-A",false,true);
    expect(closing.claim(claimed) && closing.active(),"real held lifetime qualifies in fixture");
    live=false;
    expect(!closing.active() && !beforeProcess.claim(claimed),"process exit ends any eligible time");
    const auto unproven=playBedrock(fresh,[](const auto&){return Activation{123,{},50};},observe,stop,
        [](auto,auto)->Lifetime{return {};});
    expect(unproven.state=="running" && !unproven.fromThisLaunch,"detected process without ownership remains uncredited");
    QTemporaryDir tmp;
    if (!tmp.isValid()) return 2;
    const QString folder=tmp.filePath("horizon");
    const auto digest=[](const QByteArray &v){return QCryptographicHash::hash(v,QCryptographicHash::Sha256).toHex();};
    const HorizonHashes hashes{digest("launcher"),digest("client"),digest("prepare")};
    const auto write=[&](const QString &relative,const QByteArray &data) {
        const auto path=QDir(folder).filePath(relative);
        QFile f(path);
        return QDir().mkpath(QFileInfo(path).absolutePath()) && f.open(QIODevice::WriteOnly) && f.write(data)==data.size();
    };
    expect(inspectHorizon(folder,false,hashes,{}).state=="unsupported","not Windows x64");
    expect(inspectHorizon("",true,hashes,{}).state=="unavailable","empty root");
    expect(inspectHorizon(folder,true,hashes,{}).state=="missing","missing Horizon");
    expect(write("tools/0.2.108/horizon-launcher.exe","launcher") &&
           write("launcher/versions/v0.2.97/horizon-client.exe","client"),"local synthetic inputs");
    expect(inspectHorizon(folder,true,hashes,{}).state=="incomplete","unfinished Horizon");
    expect(write("launcher/versions/v0.2.97/horizon-prepare.exe","prepare") &&
           write("launcher/versions/v0.2.97/.installed",""),"complete fake install");
    expect(inspectHorizon(folder,true,hashes,{}).state=="installed","correct hashes");
    const auto running=inspectHorizon(folder,true,hashes,[&](const QString &path){
        return path==QFileInfo(QDir(folder).filePath("launcher/versions/v0.2.97/horizon-client.exe")).canonicalFilePath();
    });
    expect(running.state=="running" && running.version=="v0.2.97","running check bound to exact client path");
    expect(write("launcher/versions/v0.2.97/horizon-client.exe","cliemt"),"fixture byte change");
    expect(inspectHorizon(folder,true,hashes,[](const auto&){return true;}).state=="damaged","same size but wrong hash cannot be running");
    QFile other(tmp.filePath("other-root")); if(other.open(QIODevice::WriteOnly)) other.close();
    expect(inspectHorizon(tmp.filePath("other-root"),true,hashes,{}).state=="unavailable","root not a directory");
    const auto allowed=parseHorizonChallenge("To sign in, open https://www.microsoft.com/devicelogin in a browser and enter the code ABCD-EFGH");
    expect(allowed.code=="ABCD-EFGH" && allowed.url.host()=="www.microsoft.com","allow exact Microsoft device challenge");
    for(const auto *url:{"https://example.org/devicelogin","http://microsoft.com/devicelogin","https://microsoft.com:444/devicelogin",
        "https://microsoft.com@evil.example/devicelogin","https://microsoft.com/devicelogin?code=x","https://microsoft.com/%2Fdevicelogin",
        "https://microsoft.com/devicelogin#x","https://microsoft.com/other"})
        expect(parseHorizonChallenge("To sign in, open "+QString::fromLatin1(url)+" in a browser and enter the code ABCDE").code.isEmpty(),
               "untrusted challenge rejected");
    expect(horizonOwnsJava(R"({"owner":true})") && !horizonOwnsJava(R"({"owner":"true"})") &&
           !horizonOwnsJava(R"({"owner":false})") && !horizonOwnsJava("not json"),"only genuine ownership boolean qualifies");
    const auto account=QByteArray(R"({"owner":true,"accounts":[{"selected":true,"uuid":"09901850-b261-4f20-ae63-62631266e36c"}]})");
    QStringList history;
    bool started=false;
    const auto execute=[&](const QStringList &args,int timeout,QByteArray &out) {
        history.append(args.join(" "));
        if(timeout<=0) return false;
        if(args.first()=="--json") out=account;
        if(args.first()=="play") started=true;
        return true;
    };
    const auto observeHorizon=[&]{return started;};
    std::atomic_bool horizonCancel{false};
    expect(runHorizonFlow(false,execute,observeHorizon,horizonCancel).state=="running" &&
           history==QStringList{"--json account list","prepare --download --version v0.2.97","--json account list",
               "play --version v0.2.97 --account 09901850b2614f20ae6362631266e36c"},
           "two verified ownership responses, pinned prepare and play, exact verified process");
    history.clear();started=false;
    const auto stripped=[&](const QStringList &args,int timeout,QByteArray &out) {
        const auto result=execute(args,timeout,out);
        if(history.size()==3) out=R"({"owner":false})";
        return result;
    };
    expect(runHorizonFlow(false,stripped,observeHorizon,horizonCancel).state=="horizonSignInRequired" &&
           history.size()==3 && !started,"ownership lost during preparation blocks play");
    history.clear();
    expect(runHorizonFlow(true,execute,observeHorizon,horizonCancel).state=="installed" &&
           history==QStringList{"account sign-in","--json account list"} && !started,
           "sign-in only calls vendor flow then checks ownership; it does not play");
    history.clear();
    expect(runHorizonFlow(false,[](const auto&,int,auto &out){out=R"({"owner":false})";return true;},observeHorizon,horizonCancel).state=="horizonSignInRequired",
           "unlicensed account fails before prepare");
    expect(runHorizonFlow(false,execute,[]{return true;},horizonCancel).state=="running" && history.isEmpty(),
           "existing process avoids launching a second time");
    horizonCancel=true;
    expect(runHorizonFlow(false,execute,observeHorizon,horizonCancel).state=="installed" && history.isEmpty(),
           "cancellation does not invoke publisher tooling");
    WindowsEditionStatus controller([](int edition){
        if (edition==1) QThread::msleep(170);
        return Result{edition==1?"installed":"missing",edition==1?"1.0.0.0":QString{}};
    });
    controller.refresh(1);
    expect(controller.state()=="checking","non-blocking state");
    controller.refresh(2);
    QTimer::singleShot(380,&app,&QCoreApplication::quit);app.exec();
    expect(controller.state()=="missing" && controller.version().isEmpty(),"old reply cannot bleed into new tab");
    controller.refresh(0);
    expect(controller.state().isEmpty(),"Java clears edition state");
    const auto horizonAlive=std::make_shared<std::atomic_bool>(true);
    WindowsEditionStatus horizonController([horizonAlive](int edition) {
        if(edition!=2) return Result{};
        return *horizonAlive ? Result{"running","v0.2.97",{}, {}, [horizonAlive]{return horizonAlive->load();}}
                             : Result{"installed","v0.2.97"};
    });
    const auto pump=[&](int ms){ QTimer::singleShot(ms,&app,&QCoreApplication::quit);app.exec(); };
    horizonController.refresh(2);
    pump(100);
    expect(horizonController.state()=="running" && horizonController.isHorizonBusy(),"Horizon running lifetime blocks restart");
    horizonController.refresh(0);
    expect(horizonController.state().isEmpty() && horizonController.isHorizonBusy(),"Horizon remains protected after navigation");
    horizonController.refresh(2);
    expect(horizonController.state()=="running","Horizon state retained on returning to its page");
    *horizonAlive=false;
    expect(!horizonController.isHorizonBusy(),"Horizon released for restart once exact process exits");
    pump(1000);
    expect(horizonController.state()=="installed","Horizon view refreshes automatically after exit");
    QTemporaryDir horizonTool;
    const auto touch=[&](const QString &name,const QByteArray &contents={}) {
        QFile f(horizonTool.filePath(name));
        return f.open(QIODevice::WriteOnly) && f.write(contents)==contents.size();
    };
    expect(horizonTool.isValid() && touch("horizon-launcher.exe") && horizonToolDirectorySafe(horizonTool.path()),
           "Horizon tool directory without vendor lock");
    const auto vendorLock=QStringLiteral("horizon-launcher.exe.lock");
    expect(touch(vendorLock) && horizonToolDirectorySafe(horizonTool.path()),"allow exact zero-length Horizon vendor lock");
    expect(touch(vendorLock,"data") && !horizonToolDirectorySafe(horizonTool.path()),"reject nonempty vendor lock");
    expect(QFile::remove(horizonTool.filePath(vendorLock)) && QDir(horizonTool.path()).mkdir(vendorLock) &&
           !horizonToolDirectorySafe(horizonTool.path()),"reject directory masquerading as vendor lock");
    expect(QDir(horizonTool.path()).rmdir(vendorLock) && touch(vendorLock) && touch("side-load.dll") &&
           !horizonToolDirectorySafe(horizonTool.path()),"reject unrelated neighbour even with valid vendor lock");
    std::printf("Windows edition status: %d/%d\n",checks-failures,checks);
    return failures?1:0;
}
