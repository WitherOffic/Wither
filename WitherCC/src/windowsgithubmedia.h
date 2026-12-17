#pragma once
#include "githubupdatetransport.h"
#include "witherfullinstaller.h"
#include <QTemporaryDir>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <functional>
#include <memory>
#ifdef Q_OS_WIN
namespace WindowsGitHubMedia {
using namespace WitherInstalledUpdate;
struct Verified {
    std::shared_ptr<QTemporaryDir> folder;
    FullInstaller::Verified exact;
    // Keep ownership and file pin together. This conveys no installer-execution authority.
};
inline QNetworkRequest downloadRequest(const QUrl &url) {
    auto r=GitHubUpdate::latestRequest();
    r.setUrl(url);
    r.setRawHeader("Accept","application/octet-stream");
    return r;
}
inline FullInstaller::Verified hold(const QString &path,const LauncherUpdateTrust::Release &r) {
    FullInstaller::Verified exact{r,path,{}};
    if(!Detail::pinTree(QFileInfo(path).absolutePath(),exact.pins))return {};
    auto filePin=Detail::pin(path,false);
    if(!filePin)return {};
    exact.pins.push_back(std::move(filePin));
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly)||!FullInstaller::machine(f)||!LauncherUpdateTrust::verifyPackage(f,r)||
       !FullInstaller::product(path,r.version))return {};
    return exact;
}
class Transfer final: public QObject {
    QNetworkAccessManager &net;
    LauncherUpdateTrust::Release expected;
    Verified retained;
    QFile file;
    int count=0;
    qint64 readBytes=0;
    bool ended=false,failed=false;
    std::function<void(Verified)> done;
    void finish(bool ok) {
        if(ended)return;
        ended=true;
        file.close();
        if(ok)retained.exact=hold(file.fileName(),expected);
        if(!retained.exact)retained.folder.reset();
        done(std::move(retained));
        deleteLater();
    }
    void request(const QUrl &url) {
        ++count;
        auto *reply=net.get(downloadRequest(url));
        reply->setReadBufferSize(512*1024);
        const auto read=[this,reply] {
            auto status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if(status>=300&&status<400){reply->read(512*1024);return;}
            if(status!=200 || !GitHubUpdate::identityResponse(reply,expected.bytes)){failed=true;return;}
            if(!reply->isOpen())return;
            while(reply->bytesAvailable()>0){
                const auto data=reply->read(qMin<qint64>(256*1024,expected.bytes-readBytes+1));
                if(data.isEmpty())return;
                if(data.size()>expected.bytes-readBytes||file.write(data)!=data.size()){failed=true;reply->abort();return;}
                readBytes+=data.size();
            }
        };
        connect(reply,&QNetworkReply::readyRead,this,read);
        connect(reply,&QNetworkReply::finished,this,[this,reply,read,url]{
            const auto code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const auto redirect=reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
            if(count==1 && reply->url()==url && reply->error()==QNetworkReply::NoError &&
               (code==302||code==307) && readBytes==0 && GitHubUpdate::allowedDownloadRedirect(redirect)){
                reply->deleteLater();request(redirect);return;
            }
            read();
            const bool ok=code==200 && reply->url()==url && reply->error()==QNetworkReply::NoError &&
                          !failed && redirect.isEmpty() && readBytes==expected.bytes && file.flush();
            reply->deleteLater();
            finish(ok);
        });
    }
public:
    Transfer(QNetworkAccessManager &n,QObject *parent,const GitHubUpdate::Offer &offer,std::function<void(Verified)> result)
        :QObject(parent),net(n),expected{offer.version,offer.download,offer.bytes,offer.sha256},done(std::move(result)) {}
    // Call only from the confirmed operator action for a release already returned by selectLatest.
    void start() {
        auto pin=QStringLiteral("https://github.com/WitherOffic/Wither/releases/download/v")+expected.version+u'/'+QStringLiteral("WitherInstaller.exe");
        if(!GitHubUpdate::canonicalVersion(expected.version)||expected.url!=QUrl(pin,QUrl::StrictMode)||
           expected.sha256.size()!=32||expected.bytes<=0||expected.bytes>GitHubUpdate::maxPackage){finish(false);return;}
        retained.folder=std::make_shared<QTemporaryDir>();
        if(!retained.folder->isValid()){finish(false);return;}
        auto inner=QDir(retained.folder->path()).filePath("handoff");
        if(!QDir().mkdir(inner)){finish(false);return;}
        file.setFileName(QDir(inner).filePath("WitherInstaller.exe"));
        if(!file.open(QIODevice::NewOnly|QIODevice::WriteOnly)){finish(false);return;}
        request(expected.url);
    }
};
}
#endif
