#include "../src/launcherupdatecheck.h"
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QProcess>
#include <cstdio>
#include <cstring>

struct Script {
    int code;
    QByteArray data;
    QUrl finalUrl;
    QByteArray declared,encoding;
};

class Reply final : public QNetworkReply {
public:
    Reply(const QNetworkRequest &request,Script script,QObject *parent)
      :QNetworkReply(parent),data_(std::move(script.data)) {
        setRequest(request);
        setUrl(script.finalUrl.isEmpty()?request.url():script.finalUrl);
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute,script.code);
        if(!script.declared.isNull()) setRawHeader("Content-Length",script.declared);
        if(!script.encoding.isNull()) setRawHeader("Content-Encoding",script.encoding);
        if(script.code==302) setAttribute(QNetworkRequest::RedirectionTargetAttribute,QUrl("https://other.invalid/release.json"));
        open(QIODevice::ReadOnly);
        QTimer::singleShot(0,this,[this]{
            emit metaDataChanged();
            if(!isFinished()) emit readyRead();
            if(!isFinished()) {setFinished(true);emit finished();}
        });
    }
    void abort() override {
        if(isFinished()) return;
        setError(QNetworkReply::OperationCanceledError,QStringLiteral("Fixture aborted"));
        setFinished(true);emit finished();
    }
    qint64 bytesAvailable() const override {return data_.size()-offset_+QNetworkReply::bytesAvailable();}
protected:
    qint64 readData(char *dest,qint64 max) override {
        const auto n=qMin(max,qint64(data_.size()-offset_));
        if(n<=0) return -1;
        std::memcpy(dest,data_.constData()+offset_,size_t(n));offset_+=n;return n;
    }
private:
    QByteArray data_;
    qsizetype offset_=0;
};

class Transport final : public QNetworkAccessManager {
public:
    bool valid=true;
    int requests=0;
    QUrl expected;
    Script next{};
protected:
    QNetworkReply *createRequest(Operation operation,const QNetworkRequest &request,QIODevice*) override {
        ++requests;
        valid &= operation==GetOperation && request.url()==expected && request.rawHeader("Accept-Encoding")=="identity" &&
            request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt()==QNetworkRequest::ManualRedirectPolicy &&
            request.attribute(QNetworkRequest::CookieLoadControlAttribute).toInt()==QNetworkRequest::Manual &&
            request.attribute(QNetworkRequest::CookieSaveControlAttribute).toInt()==QNetworkRequest::Manual &&
            request.attribute(QNetworkRequest::AuthenticationReuseAttribute).toInt()==QNetworkRequest::Manual;
        return new Reply(request,next,this);
    }
};

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
#ifdef Q_OS_WIN
    if(args.size()==5 && args[1]=="--windows-media") {
        const auto read=[](const QString &path){QFile f(path);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};};
        Transport mock;
        mock.expected=QUrl("https://wither-update.test/updates/windows-x64/stable.json");
        const auto manifest=read(args[3]), asset=read(args[2]);
        mock.next={200,manifest,{}};
        LauncherUpdateTrust::Policy policy{read(args[4]),mock.expected,"windows-x64","full-installer-exe","0.40.2"};
        LauncherUpdateCheck svc(policy,mock);
        using Block=LauncherUpdateCheck::RestartBlock;
        using Result=LauncherUpdateCheck::HandoffResult;
        auto allow=Block::Game;
        svc.bindRestartGate([&allow]{return allow;});
        const auto wait=[&](int state){
            QEventLoop loop;
            QObject::connect(&svc,&LauncherUpdateCheck::changed,&loop,[&]{
                if(svc.state()==state || svc.state()==8 || svc.state()==14 || svc.state()==5) loop.quit();
            });
            QTimer::singleShot(30000,&loop,&QEventLoop::quit);
            if(svc.state()!=state) loop.exec();
            return svc.state()==state;
        };
        svc.check();
        if(!wait(4) || !svc.hasVerifiedOffer())return 70;
        const auto rev=svc.offerRevision();
        mock.expected=LauncherUpdateTrust::checkWindowsInstaller(manifest,policy).release.url;
        mock.next={200,asset,{}};
        if(!svc.beginOnlineUpdate(rev) || !wait(10))return 71;
        if(svc.takeOnlineHandoff(rev).result!=Result::NotAuthorized ||
           svc.takeWindowsInstallerHandoff(rev-1).result!=Result::NotAuthorized)return 72;
        const auto refused=svc.takeWindowsInstallerHandoff(rev);
        if(refused.result!=Result::Blocked || refused.block!=Block::Game || refused.media)return 73;
        allow=Block::None;
        const auto grant=svc.takeWindowsInstallerHandoff(rev);
        if(grant.result!=Result::Ready || !grant.media || !grant.download || grant.signedManifest!=manifest ||
           svc.takeWindowsInstallerHandoff(rev).result!=Result::NotAuthorized || !mock.valid || mock.requests!=2)return 74;
        std::puts("PASS: verified Windows installer held after click; stale, blocked and duplicate handoff refused; nothing executed");
        return 0;
    }
#endif
    const bool handoff=args.size()==9 && args[1]=="--stage-and-upgrade";
    const bool onlineHandoff=args.size()==9 && args[1]=="--online-and-upgrade";
    const bool online=onlineHandoff || (args.size()==5 && args[1]=="--online");
    if(handoff || online || (args.size()==5 && args[1]=="--stage")) {
        const auto read=[&](const QString &path) {
            QFile f(path);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
        };
        Transport mock;
        mock.expected=QUrl("https://wither-update.test/release.json");
        mock.next={200,read(args[3]),{}};
        LauncherUpdateTrust::Policy policy{read(args[4]),mock.expected,"windows-x64","portable-zip","0.1.97"};
        LauncherUpdateCheck service(policy,mock);
        const auto wait=[&](int from){
            if(service.state()!=from) return service.state();
            QEventLoop loop;
            QObject::connect(&service,&LauncherUpdateCheck::changed,&loop,&QEventLoop::quit);
            QTimer::singleShot(20000,&loop,&QEventLoop::quit);loop.exec();
            return service.state();
        };
        service.check();
        if(wait(2)!=4 || !service.stagingSupported()) return 20;
        if(online) {
            const auto prior=service.offerRevision();
            service.check();
            if(wait(2)!=4 || prior==service.offerRevision() || service.beginOnlineUpdate(prior)) return 39;
            const auto archive=read(args[2]);
            QFile manifest(args[3]);if(!manifest.open(QIODevice::ReadOnly)) return 40;
            const auto release=LauncherUpdateTrust::check(manifest.readAll(),policy).release;
            if(release.url.isEmpty() || archive.size()!=release.bytes) return 40;
            mock.expected=release.url;
            mock.next={302,archive,{}};
            if(!service.beginOnlineUpdate(service.offerRevision()) || wait(13)!=14) return 41;
            mock.next={200,archive.left(32000),{}};
            if(!service.beginOnlineUpdate(service.offerRevision()) || wait(13)!=14) return 42;
            mock.next={200,archive+"x",{}};
            if(!service.beginOnlineUpdate(service.offerRevision()) || wait(13)!=14) return 43;
            auto modified=archive;
            modified[512]=char(modified.at(512)^1);
            mock.next={200,std::move(modified),{}};
            if(!service.beginOnlineUpdate(service.offerRevision()) || wait(13)!=6 || wait(6)!=8) return 44;
            mock.next={200,archive,QUrl("https://other.invalid/asset.zip")};
            if(!service.beginOnlineUpdate(service.offerRevision()) || wait(13)!=14) return 45;
            mock.next={200,archive,{}};
            if(!service.beginOnlineUpdate(service.offerRevision()) || service.beginOnlineUpdate(service.offerRevision())) return 46;
            service.check();
            if(wait(13)!=6 || wait(6)!=9 || wait(9)!=10 || !mock.valid || mock.requests!=8 ||
               service.verifiedStageForTest().isEmpty()) return 47;
            std::puts("PASS online: stale click, duplicate, redirect, truncation, oversize, wrong hash and host refused; correct signed ZIP staged from one explicit action.");
            using Block=LauncherUpdateCheck::RestartBlock;
            using Result=LauncherUpdateCheck::HandoffResult;
            const auto open=[] {return Block::None;};
            const auto revision=service.offerRevision();
            if(service.takeOnlineHandoff(revision-1,open).result!=Result::NotAuthorized ||
               service.takeOnlineHandoff(revision,{}).result!=Result::NotAuthorized) return 49;
            for(const auto block:{Block::Game,Block::Server,Block::Draft}) {
                const auto attempt=service.takeOnlineHandoff(revision,[block]{return block;});
                if(attempt.result!=Result::Blocked || attempt.block!=block || attempt.lease || service.state()!=10) return 50;
            }
            int gateCalls=0;
            const auto late=service.takeOnlineHandoff(revision,[&gateCalls]{
                return ++gateCalls==1?Block::None:Block::Game;
            });
            if(late.result!=Result::Blocked || late.block!=Block::Game || gateCalls!=2 || late.lease) return 51;
            std::puts("PASS online handoff denies stale/unscoped authority and defers game, server or draft, including a blocker detected after recheck.");
            const auto firstRuntime=service.verifiedStageForTest();
            const auto image=QDir(firstRuntime).filePath("bin/Wither.exe");
            QFile altered(image);
            if(!altered.open(QIODevice::ReadWrite) || !altered.seek(1024)) return 52;
            const auto payloadByte=altered.read(1);
            if(payloadByte.size()!=1 || !altered.seek(1024)) return 52;
            const char changed=char(payloadByte.at(0)^1);
            if(altered.write(&changed,1)!=1 || !altered.flush()) return 52;
            altered.close();
            const auto corrupt=service.takeOnlineHandoff(revision,open);
            QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
            if(corrupt.result!=Result::Changed || corrupt.lease || service.state()!=11 ||
               QFile::exists(image) || service.takeOnlineHandoff(revision,open).lease) return 53;
            mock.next={200,archive,{}};
            if(!service.beginOnlineUpdate(revision) || wait(13)!=6 || wait(6)!=9 || wait(9)!=10 || mock.requests!=9) return 54;
            // The ordinary native entry uses one bound state reader, not a caller override.
            if(service.restartBlock()!=Block::Other || service.takeOnlineHandoff(revision).lease) return 59;
            auto nativeBlock=Block::Game;
            service.bindRestartGate([&]{return nativeBlock;});
            service.bindRestartGate(open);
            if(service.takeOnlineHandoff(revision).result!=Result::Blocked) return 60;
            nativeBlock=Block::None;
            const auto candidate=service.takeOnlineHandoff(revision);
            if(candidate.result!=Result::Ready || !candidate.lease || service.state()!=15 ||
               service.takeOnlineHandoff(revision,open).lease || service.beginOnlineUpdate(revision)) return 55;
            service.check();
            if(service.offerRevision()!=revision || service.state()!=15) return 56;
            const auto checkedRuntime=LauncherUpdateStage::runtimePath(*candidate.lease);
            if(!LauncherUpdateStage::intact(*candidate.lease)) return 57;
            std::puts("PASS changed staged executable denied and discarded; a new explicit action may deliver one intact, lease-pinned handoff only.");
            if(!onlineHandoff) return 0;
            QProcess setup;
            setup.setProcessChannelMode(QProcess::ForwardedChannels);
            setup.start(args[5],{"--verify-ordinary-upgrade",args[6],checkedRuntime,args[7],args[8]});
            if(!setup.waitForStarted(5000) || !setup.waitForFinished(120000) ||
               setup.exitStatus()!=QProcess::NormalExit || setup.exitCode()!=0 ||
               !LauncherUpdateStage::intact(*candidate.lease)) {
                std::fprintf(stderr,"Owned setup failed: exit=%d, status=%d, error=%s\n",
                    setup.exitCode(),int(setup.exitStatus()),qPrintable(setup.errorString()));
                return 48;
            }
            std::puts("PASS online update path -> isolated installer -> new first frame, old copy restored separately on failure.");
            return 0;
        }
        service.prepareVerifiedPackage(); // The selected-file gate must not be bypassed.
        if(service.state()!=4) return 21;
        if(handoff) {
            const auto prior=service.offerRevision();
            service.check();
            if(wait(2)!=4 || prior==service.offerRevision()) return 33;
            service.prepareFromConfirmedOffer(QUrl::fromLocalFile(args[2]),prior);
            if(service.state()!=4) return 34;
            if(service.prepareFromConfirmedOffer(QUrl("https://wither-update.test/Wither.zip"),service.offerRevision())) return 35;
            if(!service.prepareFromConfirmedOffer(QUrl::fromLocalFile(args[3]),service.offerRevision()) || wait(6)!=8) return 36;
            if(!service.prepareFromConfirmedOffer(QUrl::fromLocalFile(args[2]),service.offerRevision()) ||
               wait(6)!=9) return 37;
        } else {
            service.verifyLocalPackage(QUrl::fromLocalFile(args[2]));
            if(wait(6)!=7) return 22;
            service.prepareVerifiedPackage();
        }
        service.check(); // No second manifest request is allowed during stage preparation.
        if(wait(9)!=10 || mock.requests!=(handoff?2:1) || !mock.valid) return 23;
        if(service.takeOnlineHandoff(service.offerRevision(),[]{return LauncherUpdateCheck::RestartBlock::None;}).result
             !=LauncherUpdateCheck::HandoffResult::NotAuthorized) return 58;
        if(handoff) {
            if(!service.hasVerifiedOffer() || service.availableVersion()!="0.1.98") return 26;
            const auto checkedRuntime=service.verifiedStageForTest();
            if(checkedRuntime.isEmpty()) return 27;
            std::puts("PASS verified signed offer, selected ZIP, and complete checked runtime. Handing off to WPF Setup.");
            std::fflush(stdout);
            QProcess setup;
            setup.setProcessChannelMode(QProcess::ForwardedChannels);
            setup.start(args[5],{"--verify-ordinary-upgrade",args[6],checkedRuntime,args[7],args[8]});
            if(!setup.waitForStarted(5000) || !setup.waitForFinished(120000) ||
               setup.exitStatus()!=QProcess::NormalExit || setup.exitCode()!=0) {
                std::fprintf(stderr,"WPF isolated upgrade failed: exit=%d, error=%s\n",setup.exitCode(),qPrintable(setup.errorString()));
                return 28;
            }
            if(service.verifiedStageForTest()!=checkedRuntime) return 29;
            std::puts("PASS signed runtime -> WPF confirmation -> ordinary upgrade and first frame; rollback case passed separately.");
            return 0;
        }
        service.discardPreparedPackage();
        if(service.state()!=7) return 24;
        service.prepareVerifiedPackage();
        service.cancelPreparation();
        if(wait(9)!=12 || mock.requests!=1) return 25;
        std::puts("PASS real signed runtime through Settings service: explicit zip, stage, discard, cancel, no installation.");
        return 0;
    }
    if(argc!=2) return 2;
    const QDir fixtures(args.at(1));
    const auto read=[&](const QString &name){
        QFile f(fixtures.filePath(name));
        return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
    };
    Transport transport;
    transport.expected=QUrl("https://wither-update.test/release.json");
    LauncherUpdateTrust::Policy policy{read("public-key.spki"),transport.expected,"windows-x64","portable-zip","0.1.98"};
    LauncherUpdateCheck check(policy,transport), disabled({},transport);
    int total=0,passed=0;
    const auto test=[&](const char *name,bool condition){
        ++total;passed+=condition;
        std::printf("%s %s\n",condition?"PASS":"FAIL",name);
    };
    const auto wait=[&](int from){
        if(check.state()!=from) return check.state();
        QEventLoop loop;
        QObject::connect(&check,&LauncherUpdateCheck::changed,&loop,&QEventLoop::quit);
        QTimer::singleShot(3000,&loop,&QEventLoop::quit);loop.exec();
        return check.state();
    };
    const auto request=[&](Script reply){
        transport.next=std::move(reply);
        check.check();check.check(); // Duplicate clicks must coalesce into one request.
        return wait(2);
    };
    disabled.check();
    test("Unconfigured mode makes zero requests",disabled.state()==1 && !disabled.hasVerifiedOffer() && transport.requests==0);
    test("Trusted signed release reaches ready state",request({200,read("cc-valid.json"),{}})==4 &&
         check.availableVersion()=="0.1.99" && check.hasVerifiedOffer() && transport.requests==1);
    check.verifyLocalPackage(QUrl::fromLocalFile("relative.bin"));
    test("Relative selection refused before file access",check.state()==4);
    auto query=QUrl::fromLocalFile(fixtures.filePath("payload.bin"));
    query.setQuery("fixture=1");
    check.verifyLocalPackage(query);
    test("Query selection refused before file access",check.state()==4);
    check.verifyLocalPackage(QUrl::fromLocalFile(fixtures.filePath("payload.bin")));
    test("User-selected matching local file is verified",wait(6)==7 && check.hasVerifiedOffer() && transport.requests==1);
    check.verifyLocalPackage(QUrl::fromLocalFile(fixtures.filePath("payload-corrupt.bin")));
    test("User-selected corrupt file is rejected",wait(6)==8 && transport.requests==1);
    test("No update when installed version matches",request({200,read("cc-same.json"),{}})==3 && !check.hasVerifiedOffer());
    check.verifyLocalPackage(QUrl::fromLocalFile(fixtures.filePath("payload.bin")));
    test("Old signature cannot authorize files after a new manifest check",check.state()==3);
    test("Redirect is not followed",request({302,read("cc-valid.json"),{}})==5 && transport.requests==3);
    test("Even a successful foreign URL is rejected",request({200,read("cc-valid.json"),QUrl("https://other.invalid/release.json")})==5);
    test("Oversized body fails closed",request({200,QByteArray(LauncherUpdateTrust::maxManifest+1,' '),{}})==5);
    test("Signature error never advertises an update",request({200,read("tampered.json"),{}})==5 && check.availableVersion().isEmpty() && !check.hasVerifiedOffer());
    test("Request uses pinned URL, manual redirects and no cookies or cached authentication",transport.valid && transport.requests==6);
    const auto body=read("cc-valid.json"),length=QByteArray::number(body.size());
    test("Exact identity manifest",request({200,body,{},length,"identity"})==4);
    test("Inconsistent length invalidates old offer",request({200,body,{},QByteArray::number(body.size()+1),{}})==5 &&
         !check.hasVerifiedOffer() && check.availableVersion().isEmpty());
    test("Unexpected encoding refused",request({200,body,{},length,"gzip"})==5 && !check.hasVerifiedOffer());
    std::printf("%d/%d update service checks passed.\n",passed,total);
    return passed==total?0:1;
}
