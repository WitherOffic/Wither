#pragma once
#include "../src/launcherupdatecheck.h"
#include "../src/witherrecovery.h"
#include "../src/ownedupdateactivation.h"
#include "../src/packfiles.h"
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QThread>
#include <QTimer>
#include <cstdio>

namespace OwnedUpdateUi {
class LocalReply final : public QNetworkReply {
public:
    LocalReply(const QNetworkRequest &request,const QString &path,QObject *parent):QNetworkReply(parent),file_(path) {
        setRequest(request);setUrl(request.url());
        const QFileInfo look(path);
        ok_=look.isFile() && !PackFiles::redirected(look) && file_.open(QIODevice::ReadOnly);
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute,ok_?200:404);
        setHeader(QNetworkRequest::ContentLengthHeader,ok_?file_.size():0);
        open(QIODevice::ReadOnly);
        QTimer::singleShot(0,this,[this]{
            if(!ok_) {abort();return;}
            emit metaDataChanged();
            if(!isFinished()) emit readyRead();
            if(!isFinished()){setFinished(true);emit finished();}
        });
    }
    void abort() override {
        if(isFinished()) return;
        setError(QNetworkReply::OperationCanceledError,QStringLiteral("Disposable transport refused"));
        setFinished(true);emit finished();
    }
    qint64 bytesAvailable() const override {
        return (ok_?file_.bytesAvailable():0)+QNetworkReply::bytesAvailable();
    }
protected:
    qint64 readData(char *to,qint64 count) override {return ok_?file_.read(to,count):-1;}
private:
    QFile file_;
    bool ok_=false;
};
class Transport final : public QNetworkAccessManager {
public:
    explicit Transport(const QString &dir):feed(dir) {}
    int manifests=0,packages=0,rejected=0;
protected:
    QNetworkReply *createRequest(Operation op,const QNetworkRequest &request,QIODevice*) override {
        const auto url=request.url();
        QString file;
        if(op==GetOperation && request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt()==QNetworkRequest::ManualRedirectPolicy &&
           request.attribute(QNetworkRequest::CookieLoadControlAttribute).toInt()==QNetworkRequest::Manual &&
           request.attribute(QNetworkRequest::AuthenticationReuseAttribute).toInt()==QNetworkRequest::Manual) {
            if(url==QUrl("https://wither-update.test/release.json")) {++manifests;file=feed.filePath("manifest.json");}
            if(url==QUrl("https://wither-update.test/Wither.zip")) {++packages;file=feed.filePath("Wither.zip");}
        }
        if(file.isEmpty()) ++rejected;
        return new LocalReply(request,file,this); // There is no network fallback.
    }
private:
    QDir feed;
};
inline bool rejectedBeforeInstall(const WitherRecovery::Ownership &owner) {
    const QDir root(owner.root);
    return !QFileInfo::exists(root.filePath("candidate")) && !QFileInfo::exists(root.filePath("intent.json")) &&
           !QFileInfo::exists(root.filePath("backup")) && LauncherRollbackLab::treeDigest(root.filePath("active"))==owner.baseline;
}
}
inline int runOwnedUpdateUi(QGuiApplication &app,QObject *root,LauncherUpdateCheck &native,
                            const WitherRecovery::Ownership &owner,const QString &scenario) {
    using Service=LauncherUpdateCheck;
    using Result=Service::HandoffResult;
    const auto feed=QDir(owner.root).filePath("feed");
    if(!WitherRecovery::recheck(owner,owner.root,owner.owner) || !PackFiles::plainDirectoryTree(feed)) return 180;
    OwnedUpdateUi::Transport transport(feed);
    const LauncherUpdateTrust::Policy policy{owner.publicSpki,QUrl("https://wither-update.test/release.json"),
        "windows-x64","portable-zip","0.1.97"};
    Service service(policy,transport);
    service.bindRestartGate([&]{return native.restartBlock();});
    const auto unbind=qScopeGuard([&]{root->setProperty("launcherUpdateOfferSource",QVariant{});});
    if(!root->setProperty("launcherUpdateOfferSource",QVariant::fromValue(&service))) return 181;
    const auto wait=[&](auto condition,int ms=25000){
        QElapsedTimer clock;clock.start();
        while(!condition() && clock.elapsed()<ms){app.processEvents();QThread::msleep(8);}
        return condition();
    };
    auto *arrow=root->findChild<QObject *>("launcherHeaderUpdateArrow");
    const auto shown=[&]{return arrow && arrow->property("visible").toBool() && arrow->property("enabled").toBool();};
    service.check();
    if(scenario=="older" || scenario=="same" || scenario=="bad-signature") {
        const auto expected=scenario=="bad-signature"?5:3;
        if(!wait([&]{return service.state()==3 || service.state()==4 || service.state()==5;}) ||
           service.state()!=expected || shown() || transport.manifests!=1 || transport.packages ||
           transport.rejected || !OwnedUpdateUi::rejectedBeforeInstall(owner)) return 193;
        std::puts("PASS stale, equal or wrongly signed offer did not expose a click or download.");
        return 0;
    }
    if(!wait(shown) || service.state()!=4 || transport.manifests!=1 || transport.packages) return 182;
    auto *chat=root->findChild<QObject *>("friendsState");
    const auto draft=[&](const QString &text){
        return chat && QMetaObject::invokeMethod(chat,"setDraft",Q_ARG(QString,QStringLiteral("atlas")),Q_ARG(QString,text));
    };
    if((scenario=="draft" || scenario=="blocked") && (!draft("unsent fixture") || native.restartBlock()!=Service::RestartBlock::Draft)) return 183;
    const auto revision=service.offerRevision();
    if(scenario=="bad-asset") {
        if(!QMetaObject::invokeMethod(arrow,"clicked") ||
           !wait([&]{return service.state()==10 || service.state()==11 || service.state()==14 || service.state()==8;}) ||
           service.state()==10 || transport.packages!=1 || transport.rejected ||
           !OwnedUpdateUi::rejectedBeforeInstall(owner)) return 194;
        std::puts("PASS correctly signed envelope with tampered ZIP bytes was refused.");
        return 0;
    }
    // QQuickWindow synthetic pointer events are not delivered reliably by the offscreen platform.
    // Activate the real QML button signal, not the C++ download method.
    if(!QMetaObject::invokeMethod(arrow,"clicked") ||
       !wait([&]{return service.state()==10 || service.state()==11 || service.state()==14 || service.state()==8;}) ||
       service.state()!=10 || transport.packages!=1 || transport.rejected || root->findChild<QObject *>("launcherUpdateZip") ||
       root->property("currentPage").toString()!="library") {
        std::printf("Arrow diagnostics: state=%d packages=%d rejected=%d page=%s revision=%u\n",service.state(),
                    transport.packages,transport.rejected,qPrintable(root->property("currentPage").toString()),revision);
        return 184;
    }
    if(scenario=="draft" || scenario=="blocked") {
        const auto held=service.takeOnlineHandoff(revision);
        if(held.result!=Result::Blocked || held.block!=Service::RestartBlock::Draft ||
           !chat->property("hasUnsentDraft").toBool() || !OwnedUpdateUi::rejectedBeforeInstall(owner)) return 185;
        if(scenario=="blocked") {
            std::puts("PASS unsent draft kept old Qt window open and no worker was requested.");
            return 0;
        }
        if(!draft(QString{}) || native.restartBlock()!=Service::RestartBlock::None) return 185;
        std::puts("PASS real chat draft deferred activation; kept the same click and staged ZIP until explicitly cleared.");
    }
    if(scenario=="tamper") {
        const auto checked=service.verifiedStageForTest();
        if(checked.isEmpty()) return 186;
        QFile file(QDir(checked).filePath("bin/Wither.exe"));
        if(!file.open(QIODevice::ReadWrite) || !file.seek(1024)) return 186;
        const auto original=file.read(1);
        if(original.size()!=1 || !file.seek(1024)) return 186;
        const char changed=char(original.at(0)^1);
        if(file.write(&changed,1)!=1 || !file.flush()) return 186;
        file.close();
        if(service.takeOnlineHandoff(revision).result!=Result::Changed ||
           !OwnedUpdateUi::rejectedBeforeInstall(owner)) return 187;
        std::puts("PASS arrow download with same-size staged EXE tampering refused before installer ownership changes.");
        return 0;
    }
    auto *window=qobject_cast<QQuickWindow *>(root);
    if(!window || !window->isVisible() || !WitherRecovery::acceptsActivation(owner,
         owner.dataRoot,service.trustedPolicy())) return 188;
    OwnedUpdateActivation running(app,window,service,owner,[&]{
        if(!OwnedUpdateUi::rejectedBeforeInstall(owner) || !window->isVisible()) return false;
        return window->close();
    },[&](bool ok){
        if(!ok){app.exit(191);return;}
        std::puts("PASS actual Qt arrow -> native event-loop activation -> verified lease -> old Qt accepted normal close.");
        std::fflush(stdout);
        if(scenario=="crash") ExitProcess(74);
        app.exit(0);
    });
    QTimer::singleShot(75000,&app,[&]{app.exit(192);});
    return app.exec();
}
