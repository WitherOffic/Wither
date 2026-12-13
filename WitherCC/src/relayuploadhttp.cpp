#include "relayuploadhttp.h"
#include "launcherupdateconfig.h"
#include "relaycode.h"
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <memory>

namespace {
bool success(int status) { return status>=200 && status<300; }
bool bearer(const QByteArray &value) {
    if(value.isEmpty() || value.size()>8192) return false;
    for(const char c:value) if(c<=32 || c>=127) return false;
    return true;
}
bool requestId(const QByteArray &id) {
    static const QRegularExpression hex(R"(\A[0-9a-f]{32}\z)");
    return hex.match(QString::fromLatin1(id)).hasMatch();
}
QUrl normalize(QUrl origin) {
    origin.setPath("/");
    if(origin.scheme()=="https") origin.setPort(-1);
    return origin;
}
RelayUpload::Reply request(const QUrl &url,const QByteArray &method,const QByteArray &token,
                       const QByteArray &body,qsizetype maxResponse,int deadline,ContentTransfer &task) {
    if(task.cancelled() || !bearer(token)) return {};
    QNetworkAccessManager net;
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    request.setRawHeader("Accept-Encoding","identity");
    request.setRawHeader("Authorization","Bearer "+token);
    request.setRawHeader("Accept","application/json");
    request.setRawHeader("User-Agent","Wither/" WITHER_CC_VERSION);
    if(method!="GET") {
        request.setHeader(QNetworkRequest::ContentTypeHeader,method=="PUT"?"application/octet-stream":"application/json");
        request.setHeader(QNetworkRequest::ContentLengthHeader,body.size());
    }
    request.setTransferTimeout(deadline);
    auto *reply=method=="GET"?net.get(request):method=="PUT"?net.put(request,body):net.post(request,body);
    QByteArray response;
    reply->setReadBufferSize(16*1024);
    QEventLoop loop;
    QTimer watchdog,cancel;
    bool aborted=false;
    const auto abort=[&] {
        aborted=true;
        if(!reply->isFinished()) reply->abort();
    };
    const auto collect=[&] {
        // Ignore response bodies from rejected requests, especially redirects to another origin.
        const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if(status>=300) {
            if(!reply->isFinished()) reply->abort();
            return;
        }
        const auto encoding=reply->rawHeader("Content-Encoding").trimmed().toLower();
        if(!encoding.isEmpty() && encoding!="identity") {abort();return;}
        while(reply->bytesAvailable()>0) {
            const auto part=reply->read(4096);
            if(part.isEmpty()) break;
            if(part.size()>maxResponse-response.size()) { abort(); return; }
            response+=part;
        }
    };
    QObject::connect(reply,&QIODevice::readyRead,&loop,collect);
    QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
    QObject::connect(&watchdog,&QTimer::timeout,&loop,abort);
    QObject::connect(&cancel,&QTimer::timeout,&loop,[&]{if(task.cancelled())abort();});
    watchdog.setSingleShot(true);
    watchdog.start(deadline);
    cancel.start(50);
    if(!reply->isFinished()) loop.exec();
    collect();
    if(aborted || task.cancelled()) return {};
    const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto length=reply->header(QNetworkRequest::ContentLengthHeader);
    if(success(status) && (reply->error()!=QNetworkReply::NoError ||
       (length.isValid() && length.toLongLong()!=response.size()))) return {};
    return {status,success(status)?QJsonDocument::fromJson(response).object():QJsonObject{}};
}

struct Approval {
    QUrl configured,permitted;
    QByteArray upload,id;
    qint64 length=0;
};
RelayUpload::Transport make(const QUrl &api,const QByteArray &session,bool test) {
    if(!bearer(session) || !RelayUpload::allowedOrigin(api,test) ||
       (test ? api.scheme()!="http" : normalize(api)!=QUrl(QStringLiteral("https://witherlauncher.top/")))) return {};
    const auto endpoint=[api](const QString &path,QUrl origin={}) {
        if(origin.isEmpty()) origin=api;
        origin.setPath(path);
        return origin;
    };
    auto approval=std::make_shared<Approval>();
    return {
        [approval,endpoint,session,api,test](ContentTransfer &task) mutable {
            *approval=Approval{};
            auto result=request(endpoint("/v1/friends/transfer-config"),"GET",session,{},16*1024,20000,task);
            if(!success(result.status)) return result;
            const QUrl origin(result.body["origin"].toString(),QUrl::StrictMode);
            if(!RelayUpload::allowedOrigin(origin,test) || (test && normalize(origin)!=normalize(api))) return RelayUpload::Reply{422,{}};
            approval->configured=normalize(origin);
            return result;
        },
        [approval,endpoint,session,test](const QByteArray &id,qint64 size,ContentTransfer &task) mutable {
            approval->permitted.clear(); approval->upload.clear(); approval->id.clear(); approval->length=0;
            if(approval->configured.isEmpty() || !requestId(id) || size<22 || size>RelayCode::limit)
                return RelayUpload::Reply{400,{}};
            const QJsonObject details{{"id",QString::fromLatin1(id)},{"size",size},{"ttl_seconds",86400}};
            auto result=request(endpoint("/v1/friends/transfer-ticket"),"POST",session,
                QJsonDocument(details).toJson(QJsonDocument::Compact),16*1024,20000,task);
            if(!success(result.status)) return result;
            const QUrl origin(result.body["origin"].toString(),QUrl::StrictMode);
            if(!RelayUpload::allowedOrigin(origin,test) || normalize(origin)!=approval->configured)
                return RelayUpload::Reply{422,{}};
            const auto token=result.body["upload"].toString().toLatin1();
            if(!bearer(token) || !token.startsWith(id+'.')) return RelayUpload::Reply{422,{}};
            approval->permitted=normalize(origin);approval->upload=token;approval->id=id;approval->length=size;
            return result;
        },
        [approval,endpoint,test](const QUrl &relay,const QByteArray &ticket,const QByteArray &id,int index,
                                const QByteArray &encrypted,ContentTransfer &task) mutable {
            if(index<0 || index>238 || !requestId(id) || !RelayUpload::allowedOrigin(relay,test) ||
               approval->permitted.isEmpty() || normalize(relay)!=approval->permitted || id!=approval->id ||
               ticket!=approval->upload) return 400;
            const auto remaining=approval->length-qint64(index)*RelayCode::part;
            if(remaining<1 || encrypted.size()!=qMin<qint64>(RelayCode::part,remaining)+16) return 400;
            const auto url=endpoint("/v1/chunk/"+QString::fromLatin1(id)+"/"+QString::number(index),relay);
            return request(url,"PUT",ticket,encrypted,2048,180000,task).status;
        },
        test
    };
}
}

RelayUpload::Transport RelayUploadHttp::transport(const QByteArray &witherBearer) {
    return make(QUrl(QStringLiteral("https://witherlauncher.top/")),witherBearer,false);
}
RelayUpload::Transport RelayUploadHttp::loopbackFixture(const QUrl &api,const QByteArray &syntheticBearer) {
    return make(api,syntheticBearer,true);
}
