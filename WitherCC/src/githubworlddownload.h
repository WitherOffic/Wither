#pragma once
#include "githubworldsource.h"
#include "packcontentfiles.h"
#include <QBuffer>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTemporaryDir>
#include <QTimer>

namespace GitHubWorld {
struct Response { int status=0; QUrl next; bool ok=false; };

// Runs on a worker thread. Reply bytes remain bounded even if the server gives no length.
inline Response request(QNetworkAccessManager &net,const QUrl &url,bool metadata,QIODevice &output,qint64 limit,
                        QDeadlineTimer &deadline,ContentTransfer &meter,const QByteArray &jsonMedia="application/vnd.github+json") {
    if(deadline.hasExpired() || meter.cancelled()) return {};
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    req.setTransferTimeout(30000);
    req.setRawHeader("User-Agent","Wither");
    req.setRawHeader("Accept-Encoding","identity");
    req.setRawHeader("Accept",metadata?jsonMedia:QByteArray("application/octet-stream"));
    auto *reply=net.get(req);
    if(!reply) return {};
    reply->setReadBufferSize(256*1024);
    QEventLoop loop;
    QTimer tick; tick.setInterval(50);
    qint64 read=0;
    bool valid=true;
    const auto stop=[&] {
        valid=false;
        if(!reply->isFinished()) reply->abort();
        loop.quit();
    };
    const auto drain=[&] {
        if(!valid || meter.cancelled() || deadline.hasExpired()) {stop(); return;}
        const auto status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if(status!=200) return;
        const auto enc=reply->rawHeader("Content-Encoding").trimmed().toLower();
        const auto type=reply->rawHeader("Content-Type").split(';').first().trimmed().toLower();
        bool lengthOk=false;
        const auto length=reply->rawHeader("Content-Length").toLongLong(&lengthOk);
        if((!enc.isEmpty() && enc!="identity") || type=="text/html" || type=="application/xhtml+xml" ||
           (lengthOk && (length<0 || length>limit || (!metadata && length!=limit)))) {stop(); return;}
        while(reply->bytesAvailable()>0) {
            if(meter.cancelled() || deadline.hasExpired()) {stop(); return;}
            const auto part=reply->read(128*1024);
            if(part.isEmpty() || part.size()>limit-read || output.write(part)!=part.size()) {stop(); return;}
            read+=part.size();
            if(!metadata) meter.copied.store(read);
        }
    };
    QObject::connect(&tick,&QTimer::timeout,&loop,[&]{
        if(deadline.hasExpired() || meter.cancelled()) stop();
    });
    QObject::connect(reply,&QNetworkReply::readyRead,&loop,drain);
    QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
    tick.start();
    if(!reply->isFinished()) loop.exec();
    tick.stop();
    drain();
    const auto status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto target=reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
    const auto result=Response{status,target.isEmpty()?QUrl{}:url.resolved(target),
        valid && !meter.cancelled() && !deadline.hasExpired() && reply->error()==QNetworkReply::NoError &&
        status==200 && (metadata?read>0:read==limit)};
    delete reply;
    return result;
}

inline QString downloadAndImport(QNetworkAccessManager &net,const Link &link,
                                  const QString &root,const QString &id,ContentTransfer &meter) {
    const auto failure=QStringLiteral("GitHub не удалось скачать. Проверь ссылку, доступ к сети или импортируй локальный ZIP.");
    QDeadlineTimer deadline(15*60*1000);
    QByteArray json;
    QBuffer meta(&json);
    if(!meta.open(QIODevice::WriteOnly)) return failure;
    const auto release=request(net,link.metadataUrl,true,meta,MetadataLimit,deadline,meter);
    if(!release.ok) {
        if(meter.cancelled()) return ContentTransfer::cancelMessage();
        if(release.status==404) return QStringLiteral("GitHub не нашёл публичный релиз по этой ссылке.");
        if(release.status==429 || release.status==403)
            return QStringLiteral("GitHub ограничил доступ к релизу. Повтори позже или выбери локальный ZIP.");
        return failure;
    }
    const auto asset=readRelease(link,json);
    if(!asset) return QStringLiteral("GitHub не подтвердил файл релиза: нужен ZIP до 2 ГиБ с SHA‑256.");
    QTemporaryDir stage;
    if(!stage.isValid()) return QStringLiteral("Не удалось создать временную папку для ZIP.");
    const auto path=stage.filePath(link.file);
    QFile file(path);
    if(!file.open(QIODevice::ReadWrite|QIODevice::NewOnly)) return failure;
    auto url=link.publicUrl;
    for(int hop=0;hop<6;++hop) {
        if(meter.cancelled()) return ContentTransfer::cancelMessage();
        if(!allowedDownloadHop(url,hop)) return QStringLiteral("GitHub вернул неподдерживаемое перенаправление.");
        meter.expected.store(asset->size);
        const auto response=request(net,url,false,file,asset->size,deadline,meter);
        if(response.status>=300 && response.status<400 && !response.next.isEmpty()) {url=response.next; continue;}
        if(!response.ok || !file.flush()) return meter.cancelled()?ContentTransfer::cancelMessage():failure;
        meter.downloading.store(false);
        meter.verifying.store(true);
        const auto verified=checkStagedArchive(file,*asset,meter);
        if(verified==ArchiveState::Cancelled) return ContentTransfer::cancelMessage();
        if(verified==ArchiveState::Unmatched)
            return QStringLiteral("Скачанный ZIP не совпадает с размером или SHA‑256 релиза. Сборка не изменена.");
        if(verified==ArchiveState::InvalidWorld)
            return QStringLiteral("В ZIP нет одного читаемого мира Java Edition с level.dat. Сборка не изменена.");
        file.close();
        meter.copied.store(0); meter.expected.store(0); meter.verifying.store(false);
        return PackContentFiles::importWorldZip(root,id,path,meter,asset->sha256);
    }
    return QStringLiteral("Слишком много перенаправлений от GitHub.");
}
}
