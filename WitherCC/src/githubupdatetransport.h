#pragma once
#include "githubupdateoffer.h"
#include "launcherupdatetrust.h"
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>
#include <memory>
#include <functional>

namespace GitHubUpdate {
inline bool identityResponse(const QNetworkReply *reply, qint64 expected) {
    const auto encoding = reply->rawHeader("Content-Encoding").trimmed().toLower();
    if (!encoding.isEmpty() && encoding != "identity") return false;
    if (!reply->hasRawHeader("Content-Length")) return true;
    const auto length = reply->rawHeader("Content-Length").trimmed();
    if (length.isEmpty()) return false;
    for (const auto c : length) if (c < '0' || c > '9') return false;
    bool ok = false;
    return length.toLongLong(&ok) == expected && ok;
}
inline QNetworkRequest latestRequest() {
    QNetworkRequest request(latestEndpoint());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute,QNetworkRequest::AlwaysNetwork);
    request.setRawHeader("Accept","application/vnd.github+json");
    request.setRawHeader("User-Agent","Wither-Release-Check");
    request.setRawHeader("Accept-Encoding","identity");
    request.setTransferTimeout(8000);
    return request;
}
inline LauncherUpdateTrust::Result asUpdateResult(const Offer &offer) {
    using Status=LauncherUpdateTrust::Status;
    if (offer.state==State::Current) return {Status::Current,{}};
    if (offer.state!=State::Available) return {};
    return {Status::Available,{offer.version,offer.download,offer.bytes,offer.sha256}};
}
inline QNetworkReply *fetchLatest(QNetworkAccessManager &network, QObject *context,
                                 const QString &current, const QString &platform,
                                 const QString &asset, std::function<void(LauncherUpdateTrust::Result)> callback) {
    auto *reply = network.get(latestRequest());
    reply->setReadBufferSize(maxResponse+1);
    auto body=std::make_shared<QByteArray>();
    const auto collect=[reply,body]{
        const auto limit=maxResponse+1-body->size();
        if (limit>0 && reply->isOpen()) body->append(reply->read(limit));
        if (body->size()>maxResponse && !reply->isFinished()) reply->abort();
    };
    QObject::connect(reply,&QNetworkReply::readyRead,context,collect);
    QObject::connect(reply,&QNetworkReply::finished,context,[reply,body,collect,current,platform,asset,callback=std::move(callback)] {
        collect();
        LauncherUpdateTrust::Result result;
        if (reply->url()==latestEndpoint() && reply->error()==QNetworkReply::NoError &&
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==200 && identityResponse(reply,body->size()))
            result=asUpdateResult(selectLatest(*body,current,platform,asset));
        reply->deleteLater();
        callback(std::move(result));
    });
    QTimer::singleShot(10000,reply,[reply]{ if (!reply->isFinished()) reply->abort(); });
    return reply;
}

// Call only in the separately started worker. It confirms the latest release
// independently of the files or arguments received from its previous process.
inline LauncherUpdateTrust::Result fetchLatestForWorker(const QString &current,
                                                         const QString &platform, const QString &asset) {
    QNetworkAccessManager network;
    QEventLoop wait;
    LauncherUpdateTrust::Result result;
    bool complete=false;
    fetchLatest(network,&wait,current,platform,asset,[&](LauncherUpdateTrust::Result offer){
        result=std::move(offer);
        complete=true;
        wait.quit();
    });
    if(!complete) wait.exec(QEventLoop::ExcludeUserInputEvents);
    return result;
}
}
