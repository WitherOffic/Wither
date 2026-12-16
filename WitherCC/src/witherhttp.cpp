#include <QScopeGuard>
#include <QDir>
#include <QTemporaryDir>
#include <QSet>
#include "withershop.h"
#include "witherhttp.h"
#include "launcherupdateconfig.h"
#include "relaycode.h"
#include <QBuffer>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QProcess>
#include <QFileInfo>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif
#include <QTimeZone>
#include <QRegularExpression>
#include <memory>

namespace {
struct WireResult {
    int status = 0;
    bool good = false;
    QUrl redirect;
    qint64 written = 0;
    bool interruptedExactBody = false;
    bool transientArtifact = false;
    bool transientApiRead = false;
};
WireResult get(QNetworkAccessManager &net, const QUrl &url, const QByteArray &bearer, QIODevice &out,
               qint64 limit, ContentTransfer &task, bool file, const QByteArray &json = {},
               const QByteArray &mime = "application/json", bool xbox = false, bool sessionEvent = false, bool emptySuccess = false, int deadline = 0, bool emptyPost = false, bool exactFile = true, bool officialServer = false, bool trackApiRead = false, bool boundedRuntime = false) {
    WireResult result;
    if(task.cancelled()) return result;
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    const bool ownIdle=officialServer || boundedRuntime;
    req.setTransferTimeout(ownIdle ? 0 : deadline>0 ? deadline : sessionEvent?7000:15000);
    // Keep HTTPS and normal certificate validation. Bound the server JAR flow
    // independently of Qt's multiplexed HTTP/2 stream and session state.
    if(officialServer) req.setAttribute(QNetworkRequest::Http2AllowedAttribute,false);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    req.setRawHeader("Accept-Encoding","identity");
    req.setRawHeader("User-Agent",(url.host()=="fill.papermc.io" || url.host()=="fill-data.papermc.io")
        ? "Wither/" WITHER_CC_VERSION " (https://witherlauncher.top/)" : "Wither/" WITHER_CC_VERSION);
    if(!file) req.setRawHeader("Accept","application/json");
    if(!bearer.isEmpty()) req.setRawHeader("Authorization","Bearer "+bearer);
    if(!json.isEmpty()) req.setHeader(QNetworkRequest::ContentTypeHeader,mime);
    if(xbox) req.setRawHeader("x-xbl-contract-version","1");
    auto *reply = json.isEmpty() && !emptyPost ? net.get(req) : net.post(req,json);
    reply->setReadBufferSize(128*1024);
    QEventLoop loop;
    QTimer watchdog, cancel, idle;
    bool refused = false, timedOut = false;
    watchdog.setSingleShot(true);
    const auto abort = [&]{ refused=true; if(!reply->isFinished()) reply->abort(); };
    const auto expire=[&]{ timedOut=true; if(!reply->isFinished()) reply->abort(); };
    if(ownIdle || trackApiRead) QObject::connect(&watchdog,&QTimer::timeout,&loop,expire);
    else QObject::connect(&watchdog,&QTimer::timeout,&loop,abort);
    idle.setSingleShot(true);
    QObject::connect(&idle,&QTimer::timeout,&loop,expire);
    QObject::connect(&cancel,&QTimer::timeout,&loop,[&]{if(task.cancelled()) abort();});
    QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
    const auto consume = [&]{
        result.status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto location=reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
        if(result.status>=300 && result.status<400 && !location.isEmpty()) {
            result.redirect=url.resolved(location);
            if(!reply->isFinished()) reply->abort(); // Do not wait for or write redirect bodies.
            return;
        }
        if(refused || result.status<200) return;
        if(result.status!=200 && !(sessionEvent && (result.status==201 || result.status==409 || result.status==410)) &&
           !((sessionEvent || emptySuccess) && result.status==204)) {
            // A rejected body cannot be consumed as a response. Do not let it block
            // the bounded read buffer until the watchdog expires.
            abort(); return;
        }
        const auto encoding=reply->rawHeader("Content-Encoding").trimmed().toLower();
        if(!encoding.isEmpty() && encoding!="identity") {abort();return;}
        const auto length=reply->header(QNetworkRequest::ContentLengthHeader);
        if(length.isValid() && (length.toLongLong()<0 || length.toLongLong()>limit || (file && exactFile && length.toLongLong()!=limit))) {
            abort(); return;
        }
        while(reply->bytesAvailable()>0) {
            const auto part=reply->read(64*1024);
            if(part.isEmpty()) break;
            if(task.cancelled() || part.size()>limit-result.written || out.write(part)!=part.size()) {
                abort(); return;
            }
            result.written+=part.size();
            if(ownIdle) idle.start(20000);
        }
    };
    QObject::connect(reply,&QNetworkReply::metaDataChanged,&loop,consume);
    QObject::connect(reply,&QIODevice::readyRead,&loop,consume);
    watchdog.start(deadline>0 ? deadline : sessionEvent?7000:file?90000:20000);
    cancel.start(50);
    if(ownIdle) idle.start(20000);
    if(!reply->isFinished()) loop.exec();
    consume();
    const auto length=reply->header(QNetworkRequest::ContentLengthHeader);
    bool knownLength=false;
    const auto declared=length.toLongLong(&knownLength);
    const bool success=(result.status==200 || ((sessionEvent || emptySuccess) && result.status==204) || (sessionEvent && result.status==201)) &&
        reply->error()==QNetworkReply::NoError;
    const bool endedStatus=sessionEvent && (result.status==409 || result.status==410);
    result.good=!refused && !timedOut && !task.cancelled() && (success || endedStatus) &&
        (!knownLength || result.written==declared) && (result.status!=204 || result.written==0) &&
        (!file || (exactFile ? result.written==limit : result.written>0));
    // Distinguish a valid header followed by a dropped transport from a malformed length.
    // Only the relay chunk path opts into retrying the former.
    result.interruptedExactBody=file && exactFile && result.status==200 && !refused && !task.cancelled() &&
        knownLength && declared==limit && result.written<limit &&
        (reply->error()==QNetworkReply::RemoteHostClosedError || reply->error()==QNetworkReply::TimeoutError ||
         reply->error()==QNetworkReply::TemporaryNetworkFailureError);
    const auto code=reply->error();
    const bool transport=timedOut || code==QNetworkReply::RemoteHostClosedError ||
        code==QNetworkReply::TimeoutError || code==QNetworkReply::TemporaryNetworkFailureError ||
        code==QNetworkReply::ConnectionRefusedError;
    const bool overload=result.status==408 ||
        result.status==502 || result.status==503 || result.status==504;
    result.transientArtifact=officialServer && !task.cancelled() &&
        (overload || (!refused && transport && (result.status==0 || result.status==200)));
    // Deliberately exclude TLS validation errors, redirects, authorization
    // errors and rejected or malformed responses; never use for mutations.
    result.transientApiRead=!task.cancelled() &&
        (result.status==502 || result.status==503 || result.status==504 ||
         (result.status==0 && !refused && (transport || code==QNetworkReply::HostNotFoundError)));
    delete reply;
    return result;
}
bool validBearer(const QByteArray &bearer) {
    if(bearer.isEmpty() || bearer.size()>8192) return false;
    for(const auto ch:bearer) if(ch<=32 || ch>=127) return false;
    return true;
}
const QUrl primaryApiOrigin("https://witherlauncher.top");
const QUrl reserveApiOrigin("https://api.witherlauncher.top:9443");
bool validOrigin(const QUrl &origin) {
    return (origin==primaryApiOrigin || WitherHttp::loopback(origin)) &&
        !origin.hasQuery() && !origin.hasFragment() && (origin.path().isEmpty() || origin.path()=="/");
}
}

QByteArray WitherHttp::publicDocument(const QUrl &url,qint64 max,ContentTransfer &task) {
    if(url.scheme()!="https" || url.port(443)!=443 || url.authority().contains('@') ||
       url.hasFragment() || max<=0 || max>16*1024*1024) return {};
    QNetworkAccessManager net;
    QBuffer bytes;
    bytes.open(QIODevice::WriteOnly);
    return get(net,url,{},bytes,max,task,false).good?bytes.data():QByteArray{};
}

QJsonDocument WitherHttp::lookupPublicModrinthHashes(const QStringList &hashes,ContentTransfer &task,
                                                      const QString &game,const QString &loader) {
    static const QRegularExpression version(R"(\A[A-Za-z0-9._+-]{1,48}\z)");
    const bool update=!game.isEmpty() || !loader.isEmpty();
    if(update && (!version.match(game).hasMatch() || !QStringList{"fabric","forge","neoforge","quilt"}.contains(loader))) return {};
    if(hashes.isEmpty()) return QJsonDocument(QJsonObject{});
    if(hashes.size()>64) return {};
    static const QRegularExpression hex(R"(\A[0-9a-f]{128}\z)");
    QJsonArray rows;
    for(const auto &h:hashes) {
        if(!hex.match(h).hasMatch()) return {};
        rows.append(h);
    }
    QJsonObject data{{"algorithm","sha512"},{"hashes",rows}};
    if(update) {
        data.insert("game_versions",QJsonArray{game}); data.insert("loaders",QJsonArray{loader});
        data.insert("version_types",QJsonArray{"release"});
    }
    const auto body=QJsonDocument(data).toJson(QJsonDocument::Compact);
    QNetworkAccessManager net;
    QBuffer bytes;
    bytes.open(QIODevice::WriteOnly);
    const QUrl endpoint(update ? QStringLiteral("https://api.modrinth.com/v2/version_files/update"):
                                 QStringLiteral("https://api.modrinth.com/v2/version_files"));
    const auto result=get(net,endpoint,{},bytes,4*1024*1024,task,false,body);
    if(!result.good) return {};
    const auto doc=QJsonDocument::fromJson(bytes.data());
    return doc.isObject()?doc:QJsonDocument{};
}

int WitherHttp::Api::relayChunk(const QUrl &relay,const QByteArray &ticket,const QByteArray &id,int index,
                                qint64 bytes,QByteArray &sink,ContentTransfer &task) const {
    // Loopback is permitted only for an Api explicitly constructed with that very fixture origin.
    const auto host=relay.host();
    static const QRegularExpression dns(R"(\A(?=.{1,253}\z)(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\.)+[a-z][a-z0-9-]{1,63}\z)");
    static const QRegularExpression hex(R"(\A[0-9a-f]{32}\z)");
    const bool originOk=WitherHttp::loopback(origin_) && relay==origin_ ||
        relay.scheme()=="https" && relay.authority()==host && dns.match(host).hasMatch() && !host.endsWith(".local");
    if(!originOk || !relay.isValid() || relay.hasQuery() || relay.hasFragment() ||
       (!relay.path().isEmpty() && relay.path()!="/") || !validBearer(ticket) ||
       !hex.match(QString::fromLatin1(id)).hasMatch() || !ticket.startsWith(id+".") ||
       index<0 || index>238 || bytes<17 || bytes>8*1024*1024+16) return 400;
    auto url=relay;
    url.setPath("/v1/chunk/"+QString::fromLatin1(id)+"/"+QString::number(index));
    QNetworkAccessManager net;
    QBuffer buffer(&sink);buffer.open(QIODevice::WriteOnly|QIODevice::Truncate);
    auto result=get(net,url,ticket,buffer,bytes,task,true);
    if(result.good) return 200;
    sink.clear(); // Discard the partial bytes; every retry starts with an empty buffer.
    if(result.interruptedExactBody) return 0;
    return result.status==200?422:result.status;
}

bool WitherHttp::Api::relayComplete(const QUrl &relay,const QByteArray &ticket,const QByteArray &id,
                                        ContentTransfer &task) const {
    const auto host=relay.host();
    static const QRegularExpression dns(R"(\A(?=.{1,253}\z)(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\.)+[a-z][a-z0-9-]{1,63}\z)");
    static const QRegularExpression hex(R"(\A[0-9a-f]{32}\z)");
    const bool originOk=(WitherHttp::loopback(origin_) && relay==origin_) ||
        (relay.scheme()=="https" && relay.authority()==host && dns.match(host).hasMatch() && !host.endsWith(".local"));
    const auto parts=ticket.split('.');
    if(!originOk || !relay.isValid() || relay.hasQuery() || relay.hasFragment() ||
       (!relay.path().isEmpty() && relay.path()!="/") || !validBearer(ticket) ||
       !hex.match(QString::fromLatin1(id)).hasMatch() || parts.size()!=5 || parts[0]!=id || parts[3]!="r")
        return false;
    auto url=relay;
    url.setPath("/v1/complete/"+QString::fromLatin1(id));
    QNetworkAccessManager net;
    QBuffer response;
    response.open(QIODevice::WriteOnly);
    const auto result=get(net,url,ticket,response,0,task,false,{},"application/octet-stream",false,false,true,6000,true);
    return result.good && result.status==204;
}

bool WitherHttp::loopback(const QUrl &url) {
    return url.scheme()=="http" && (url.host()=="127.0.0.1" || url.host()=="::1") && !url.authority().contains('@');
}
namespace {
#ifdef Q_OS_WIN
QString systemCurl(const QUrl &u,bool runtime=false);
bool officialCurl(const QString &exe,const QUrl &u,qint64 expected,QIODevice &sink,ContentTransfer &task,int deadline,bool &retryable,bool runtime=false);
#endif
ContentDownload::Source downloader(WitherHttp::UrlPolicy allowed,std::shared_ptr<QNetworkAccessManager> session,bool exact=true,bool runtime=false) {
    return [allowed=std::move(allowed),session=std::move(session),exact,runtime](const QUrl &start,qint64 expected,QIODevice &sink,ContentTransfer &task) {
        if(!allowed || expected<0) return false;
        auto local=session ? nullptr : std::make_unique<QNetworkAccessManager>();
        auto &net=session ? *session : *local;
        QUrl url=start;
        for(int hops=0;hops<=4;++hops) {
            if(!allowed(url) || task.cancelled()) return false;
            const auto deadline=runtime ? int(qBound(qint64(90000),60000+1000*(expected/32768),qint64(1800000))) : 0;
#ifdef Q_OS_WIN
            // GitHub release assets use an independently validated redirect. On
            // Windows the system HTTPS transport avoids stalled Qt CDN streams.
            if(runtime) {
                const auto curl=systemCurl(url,true);
                auto *limited=dynamic_cast<ContentDownload::Sink*>(&sink);
                if(!curl.isEmpty() && limited) {
                    bool retryable=false;
                    if(officialCurl(curl,url,expected,sink,task,deadline,retryable,true) && !limited->failed) return true;
                    if(!retryable || !limited->rewindUnpublishedAttempt()) return false;
                }
            }
#endif
            // Large archived JDKs retain an HTTP/1.1 + idle bounded Qt
            // fallback when the native transport cannot complete the CDN response.
            const bool largeRuntime=runtime && expected>128LL*1024*1024;
            const auto result=get(net,url,{},sink,expected,task,true,{},"application/octet-stream",false,false,false,deadline,false,exact,largeRuntime,false,runtime);
            if(result.good) return true;
            if(result.redirect.isEmpty() || result.written!=0 ||
               (result.status!=301 && result.status!=302 && result.status!=303 && result.status!=307 && result.status!=308)) return false;
            url=result.redirect;
        }
        return false;
    };
}

}
ContentDownload::Source WitherHttp::download(UrlPolicy allowed) {
    return downloader(std::move(allowed),{});
}
ContentDownload::Source WitherHttp::downloadRuntime(UrlPolicy allowed) {
    return downloader(std::move(allowed),{},true,true);
}
ContentDownload::Source WitherHttp::downloadAtMost(UrlPolicy allowed) {
    return downloader(std::move(allowed),{},false);
}
ContentDownload::Source WitherHttp::downloadSession(UrlPolicy allowed) {
    return downloader(std::move(allowed),std::make_shared<QNetworkAccessManager>());
}
namespace {
bool officialClientAsset(const QUrl &u) {
    static const QRegularExpression object(QStringLiteral(R"(\A/([a-f0-9]{2})/([a-f0-9]{40})\z)"));
    const auto hit=object.match(u.path(QUrl::FullyEncoded));
    return u.isValid() && u.scheme()=="https" && u.host()=="resources.download.minecraft.net" && u.port(443)==443 &&
           !u.authority().contains('@') && !u.hasQuery() && !u.hasFragment() && hit.hasMatch() &&
           hit.captured(2).startsWith(hit.captured(1));
}
// A healthy large download should not expire on the small-file 90 s budget.
constexpr int modrinthArtifactDeadline(qint64 bytes) {
    constexpr qint64 kibPerSecond=256*1024;
    constexpr qint64 maxSeconds=30*60;
    const auto seconds=bytes/kibPerSecond;
    return int(seconds<=90 ? 90000 : seconds>=maxSeconds ? maxSeconds*1000 : seconds*1000);
}
static_assert(modrinthArtifactDeadline(1024)==90000);
static_assert(modrinthArtifactDeadline(64LL*1024*1024)==256000);
static_assert(modrinthArtifactDeadline(8LL*1024*1024*1024)==1800000);

bool officialModrinthPackFile(const QUrl &u) {
    static const QRegularExpression path(QStringLiteral(R"(\A/data/[A-Za-z0-9]{8}/versions/[A-Za-z0-9]{8}/[A-Za-z0-9._%+()~-]{1,512}\z)"));
    const auto encoded=u.path(QUrl::FullyEncoded);
    const auto leaf=encoded.section('/',-1);
    // Keep literal directory delimiters and query-free direct HTTPS only.
    return u.isValid() && u.scheme()=="https" && u.host()=="cdn.modrinth.com" && u.port(443)==443 &&
           !u.authority().contains('@') && !u.hasQuery() && !u.hasFragment() &&
           path.match(encoded).hasMatch() && leaf!="." && leaf!=".." &&
           !leaf.contains("%2f",Qt::CaseInsensitive) && !leaf.contains("%5c",Qt::CaseInsensitive) &&
           !leaf.contains("%2e",Qt::CaseInsensitive) && !leaf.contains("%00",Qt::CaseInsensitive);
}
#ifdef Q_OS_WIN
// Optional fixed Windows HTTPS client, not a PATH lookup, browser or general
// downloader. Accept only the narrowly identified public CDN objects below.
QString systemCurl(const QUrl &u,bool runtime) {
    static const QRegularExpression object(QStringLiteral(R"(\A/v1/objects/[a-f0-9]{40}/server\.jar\z)"));
    const bool runtimeAsset=runtime &&
        (u.host()=="release-assets.githubusercontent.com" || u.host()=="objects.githubusercontent.com") &&
        u.path(QUrl::FullyEncoded).startsWith("/github-production-release-asset/");
    if(u.scheme()!="https" || u.port(443)!=443 || u.authority().contains('@') || u.hasFragment() ||
       (runtime ? !runtimeAsset : u.hasQuery() ||
       (!officialClientAsset(u) && !officialModrinthPackFile(u) &&
        ((u.host()!="piston-data.mojang.com" && u.host()!="launcher.mojang.com") ||
         !object.match(u.path(QUrl::FullyEncoded)).hasMatch())))) return {};
    wchar_t system[MAX_PATH+1]={};
    const auto length=GetSystemDirectoryW(system,DWORD(std::size(system)));
    if(!length || length>=std::size(system)) return {};
    const auto exe=QString::fromWCharArray(system,int(length))+"/curl.exe";
    return QFileInfo(exe).isFile()?exe:QString{};
}
bool officialCurl(const QString &exe,const QUrl &u,qint64 expected,QIODevice &sink,ContentTransfer &task,int deadline,bool &retryable,bool runtime) {
    if(deadline<1000 || task.cancelled()) return false;
    if(runtime && expected>128LL*1024*1024) {
        auto *staging=dynamic_cast<ContentDownload::Sink*>(&sink);
        if(!staging) return false;
        QTemporaryDir files(QDir(staging->spoolDirectory()).filePath(".native-https-XXXXXX"));
        const auto reclaim=qScopeGuard([&]{staging->releaseStagingCredit();});
        if(!files.isValid()) { retryable=true; return false; }
        const auto blob=files.filePath("runtime.download");
        const auto status=files.filePath("runtime.status");
        QProcess child;
        child.setProcessEnvironment(QProcessEnvironment{});
        child.setStandardInputFile(QProcess::nullDevice());
        child.setStandardOutputFile(blob);
        child.setStandardErrorFile(status);
        child.start(exe,{"-q","--silent","--show-error","--fail","--no-location","--no-netrc",
            "--proto","=https","--http1.1","--connect-timeout","8","--max-time",QString::number(deadline/1000),
            "--max-filesize",QString::number(expected),"--header","Accept-Encoding: identity",
            "--user-agent","Wither/" WITHER_CC_VERSION,"--speed-time","20","--speed-limit","1024",
            "--output","-","--write-out","%{stderr}\nWITHER_HTTP:%{http_code}\n","--url",u.toString(QUrl::FullyEncoded)});
        QElapsedTimer clock; clock.start();
        qint64 last=0, seen=0;
        while(child.state()!=QProcess::NotRunning && clock.elapsed()<deadline && clock.elapsed()-last<20000 && !task.cancelled()) {
            child.waitForFinished(80);
            const auto bytes=QFileInfo(blob).size();
            if(bytes>expected) break;
            if(bytes>seen) { staging->creditStagedBytes(bytes-seen); seen=bytes; last=clock.elapsed(); }
        }
        if(child.state()!=QProcess::NotRunning) {
            child.kill(); child.waitForFinished(2000);
            retryable=!task.cancelled() && QFileInfo(blob).size()<=expected;
            return false;
        }
        if(task.cancelled() || child.exitStatus()!=QProcess::NormalExit || child.exitCode()!=0) {
            const auto rc=child.exitCode();
            retryable=!task.cancelled() && (rc==6 || rc==7 || rc==18 || rc==28 || rc==52 || rc==55 || rc==56);
            return false;
        }
        QFile proof(status);
        if(!proof.open(QIODevice::ReadOnly) || proof.size()>4096 || !proof.readAll().replace("\r\n","\n").endsWith("\nWITHER_HTTP:200\n"))
            return false;
        QFile download(blob);
        if(download.size()!=expected || !download.open(QIODevice::ReadOnly)) return false;
        if(seen<expected) staging->creditStagedBytes(expected-seen);
        while(!download.atEnd()) {
            if(task.cancelled()) return false;
            const auto chunk=download.read(256*1024);
            if(chunk.isEmpty() || sink.write(chunk)!=chunk.size()) return false;
        }
        return true;
    }
    QProcess proc;
    // Allow ordinary Windows certificate validation. Do not inherit auth,
    // proxy, TLS trust overrides or user-controlled curl initialization.
    proc.setProcessEnvironment(QProcessEnvironment{});
    proc.setProcessChannelMode(QProcess::SeparateChannels);
    QStringList args{"-q","--silent","--show-error","--fail","--no-location","--no-netrc",
                    "--proto","=https","--http1.1","--connect-timeout","8",
                    "--max-time",QString::number(deadline/1000),
                    "--max-filesize",QString::number(expected),"--header","Accept-Encoding: identity",
                    "--user-agent","Wither/" WITHER_CC_VERSION,"--output","-",
                    "--write-out",QStringLiteral("%{stderr}\nWITHER_HTTP:%{http_code}\n"),
                    "--url",u.toString(QUrl::FullyEncoded)};
    if(runtime) args<<QStringLiteral("--speed-time")<<QStringLiteral("20")<<QStringLiteral("--speed-limit")<<QStringLiteral("1024");
    proc.start(exe,args);
    QElapsedTimer clock;
    clock.start();
    qint64 count=0;
    QByteArray tail;
    auto read=[&] {
        tail=(tail+proc.readAllStandardError()).right(1024);
        const auto body=proc.readAllStandardOutput();
        if(task.cancelled() || body.size()>expected-count ||
           (!body.isEmpty() && sink.write(body)!=body.size())) return false;
        count+=body.size();
        return true;
    };
    bool valid=true;
    while(proc.state()!=QProcess::NotRunning && clock.elapsed()<deadline && !task.cancelled()) {
        proc.waitForReadyRead(50);
        if(!read()) {valid=false;break;}
    }
    if(proc.state()!=QProcess::NotRunning) {
        retryable=valid && !task.cancelled();
        proc.kill();
        proc.waitForFinished(2000);
        return false;
    }
    if(!valid || !read() || proc.exitStatus()!=QProcess::NormalExit) return false;
    const auto code=proc.exitCode();
    retryable=code==6 || code==7 || code==18 || code==28 || code==52 || code==55 || code==56;
    tail.replace("\r\n","\n");
    return code==0 && tail.endsWith("\nWITHER_HTTP:200\n") && count==expected;
}
#endif
}
ContentDownload::Source WitherHttp::downloadPackFiles(UrlPolicy allowed) {
    const auto standard=download(allowed);
    return [standard,allowed=std::move(allowed)](const QUrl &url,qint64 size,QIODevice &out,ContentTransfer &task) {
        auto *sink=dynamic_cast<ContentDownload::Sink*>(&out);
        if(!sink || size<=0 || !allowed || !allowed(url) || !officialModrinthPackFile(url))
            return standard(url,size,out,task);
        const auto deadline=modrinthArtifactDeadline(size);
        QNetworkAccessManager fresh;
        // Exact size, strict HTTPS and bounded idle/overall time; deliberately
        // no reuse of a connection already interrupted by the CDN.
        const auto first=get(fresh,url,{},out,size,task,true,{},"application/octet-stream",
                             false,false,false,deadline,false,true,true);
        if(first.good && !sink->failed) return true;
        if(!first.redirect.isEmpty() && first.written==0 && !task.cancelled()) {
            switch(first.status) {
            case 301: case 302: case 303: case 307: case 308:
                return standard(first.redirect,size,out,task);
            default: break;
            }
        }
        if(!first.transientArtifact || !sink->rewindUnpublishedAttempt()) return false;
#ifdef Q_OS_WIN
        // Avoid a short external retry that cannot complete a large valid transfer.
        const auto curl=size<=16LL*1024*1024 ? systemCurl(url) : QString{};
        if(!curl.isEmpty()) {
            bool repeat=false;
            if(officialCurl(curl,url,size,out,task,45000,repeat) && !sink->failed) return true;
            if(!repeat || !sink->rewindUnpublishedAttempt()) return false;
        }
#endif
        QNetworkAccessManager retry;
        const auto result=get(retry,url,{},out,size,task,true,{},"application/octet-stream",
                              false,false,false,deadline,false,true,true);
        return result.good && !sink->failed;
    };
}
bool WitherHttp::downloadOfficialServerArtifact(UrlPolicy allowed,const QUrl &start,qint64 expected,
                                               QFile &out,ContentTransfer &task) {
    if(!allowed || !allowed(start) || expected<=0 || !out.isWritable() ||
       out.isSequential() || out.size()!=0 || out.pos()!=0) return false;
    QElapsedTimer clock;
    clock.start();
    constexpr qint64 budget=115000;
#ifdef Q_OS_WIN
    const auto alternative=systemCurl(start);
#endif
    for(int attempt=0;attempt<3 && !task.cancelled();++attempt) {
        QNetworkAccessManager net; // A dropped request may have poisoned its connection.
        ContentDownload::Sink sink(out,task,expected);
        QUrl url=start;
        bool retry=false;
#ifdef Q_OS_WIN
        if(attempt==1 && !alternative.isEmpty()) {
            const auto timeLeft=qMin<qint64>(45000,budget-clock.elapsed());
            if(timeLeft>0 && officialCurl(alternative,start,expected,sink,task,int(timeLeft),retry) &&
               !sink.failed && out.flush()) {
                qInfo("Recovered official Minecraft server JAR via the Windows system HTTPS client.");
                return true;
            }
            // Last attempt can still use the Qt stack if the OS client failed.
            retry=retry && !sink.failed && !task.cancelled();
        } else
#endif
        for(int hops=0;hops<=4;++hops) {
            const auto timeLeft=budget-clock.elapsed();
            if(timeLeft<=0 || !allowed(url) || task.cancelled()) break;
            const auto result=get(net,url,{},sink,expected,task,true,{},"application/octet-stream",
                                  false,false,false,int(timeLeft),false,true,true);
            if(result.good && !sink.failed && out.flush()) return true;
            if(result.transientArtifact && !sink.failed) { retry=true; break; }
            if(result.redirect.isEmpty() || result.written!=0 ||
               (result.status!=301 && result.status!=302 && result.status!=303 &&
                result.status!=307 && result.status!=308)) break;
            url=result.redirect;
        }
        // Never append to an interrupted response or credit its bytes twice.
        const auto written=out.pos();
        if(written<0 || written>expected || !out.resize(0) || !out.seek(0)) return false;
        task.copied.fetch_sub(written);
        if(!retry || attempt==2 || task.cancelled() || clock.elapsed()>=budget) return false;
        QEventLoop pause;
        QTimer stop;
        QObject::connect(&stop,&QTimer::timeout,&pause,[&]{if(task.cancelled()) pause.quit();});
        stop.start(50);
        QTimer::singleShot(int(qBound(0LL,budget-clock.elapsed(),qint64(350*(attempt+1)))),&pause,&QEventLoop::quit);
        pause.exec();
    }
    return false;
}
bool WitherHttp::recoverOfficialClientAsset(const QUrl &url,qint64 expected,QFile &out,ContentTransfer &task) {
    if(!officialClientAsset(url) || expected<=0 || expected>64LL*1024*1024 || !out.isWritable() ||
       out.isSequential() || out.size()!=0 || out.pos()!=0 || task.cancelled()) return false;
    const auto rewind=[&] {
        const auto written=out.pos();
        if(written<0 || written>expected || !out.resize(0) || !out.seek(0)) return false;
        task.copied.fetch_sub(written);
        return true;
    };
#ifdef Q_OS_WIN
    // Once a pooled Qt connection has failed, use the fixed Windows HTTPS client;
    // no proxy, credential, redirect or TLS trust overrides are inherited.
    const auto exe=systemCurl(url);
    if(!exe.isEmpty()) {
        ContentDownload::Sink sink(out,task,expected,true);
        bool retryable=false;
        if(officialCurl(exe,url,expected,sink,task,35000,retryable) && !sink.failed && out.flush()) return true;
        if(sink.failed || !rewind() || task.cancelled()) return false;
    }
#endif
    // A fresh connection with HTTP/1.1 is independent of the old session.
    QNetworkAccessManager net;
    ContentDownload::Sink sink(out,task,expected,true);
    const auto result=get(net,url,{},sink,expected,task,true,{},"application/octet-stream",
                          false,false,false,45000,false,true,true);
    if(result.good && !sink.failed && out.flush()) return true;
    rewind();
    return false;
}
WitherHttp::Result WitherHttp::minecraftJson(MinecraftRoute route,const QByteArray &body,
                                               const QByteArray &bearer,ContentTransfer &task) {
    const bool read=route==MinecraftRoute::Entitlements || route==MinecraftRoute::Profile;
    const bool skinUpload=route==MinecraftRoute::SkinClassic || route==MinecraftRoute::SkinSlim;
    if(read ? !body.isEmpty() || !validBearer(bearer) :
        skinUpload ? !validBearer(bearer) || body.isEmpty() || body.size()>64*1024 || !body.startsWith("\x89PNG\r\n\x1a\n") :
        body.isEmpty() || body.size()>32768 || !bearer.isEmpty()) return {};
    const QUrl target([&]() -> QString {
        switch(route) {
        case MinecraftRoute::MicrosoftToken:return "https://login.microsoftonline.com/consumers/oauth2/v2.0/token";
        case MinecraftRoute::Xbox:return "https://user.auth.xboxlive.com/user/authenticate";
        case MinecraftRoute::Xsts:return "https://xsts.auth.xboxlive.com/xsts/authorize";
        case MinecraftRoute::MinecraftLogin:return "https://api.minecraftservices.com/authentication/login_with_xbox";
        case MinecraftRoute::Entitlements:return "https://api.minecraftservices.com/entitlements/mcstore";
        case MinecraftRoute::Profile:return "https://api.minecraftservices.com/minecraft/profile";
        case MinecraftRoute::SkinClassic:
        case MinecraftRoute::SkinSlim:return "https://api.minecraftservices.com/minecraft/profile/skins";
        }
        return {};
    }());
    if(target.isEmpty()) return {};
    QNetworkAccessManager net;
    QBuffer bytes;
    bytes.open(QIODevice::WriteOnly);
    QByteArray multipart;
    QByteArray mime=route==MinecraftRoute::MicrosoftToken?"application/x-www-form-urlencoded":"application/json";
    if(skinUpload) {
        const auto boundary="Wither-"+QUuid::createUuid().toString(QUuid::WithoutBraces).toLatin1();
        if(body.contains(boundary)) return {};
        mime="multipart/form-data; boundary="+boundary;
        multipart="--"+boundary+"\r\nContent-Disposition: form-data; name=\"variant\"\r\n\r\n"+
            (route==MinecraftRoute::SkinSlim?"slim":"classic")+"\r\n--"+boundary+
            "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"skin.png\"\r\nContent-Type: image/png\r\n\r\n"+
            body+"\r\n--"+boundary+"--\r\n";
    }
    const auto result=get(net,target,bearer,bytes,skinUpload?64*1024:256*1024,task,false,skinUpload?multipart:body,mime,
        route==MinecraftRoute::Xbox || route==MinecraftRoute::Xsts);
    if(!result.good) return {result.status,{},false};
    const auto doc=QJsonDocument::fromJson(bytes.data());
    return {result.status,doc.object(),doc.isObject()};
}
int WitherHttp::healthLatency(bool reserve, ContentTransfer &task) {
    auto endpoint=reserve ? reserveApiOrigin : primaryApiOrigin;
    endpoint.setPath("/healthz");
    QElapsedTimer elapsed;
    QNetworkAccessManager net;
    QBuffer bytes;
    bytes.open(QIODevice::WriteOnly);
    elapsed.start();
    const auto result=get(net,endpoint,{},bytes,4096,task,false,{},"application/json",false,false,false,4000);
    if(!result.good || !QJsonDocument::fromJson(bytes.data()).object().value("ok").toBool(false)) return -1;
    return int(qMax<qint64>(1,elapsed.elapsed()));
}
WitherHttp::Result WitherHttp::Api::read(Read request,const QByteArray &witherBearer,ContentTransfer &task) const {
    if(!validOrigin(origin_) || (request!=Read::Health && !validBearer(witherBearer))) return {};
    const auto path=[&]() -> QString {
        switch(request) {
        case Read::Health:return "/healthz";
        case Read::Playtime:return "/v1/playtime/me";
        case Read::Friends:return "/v1/friends";
        case Read::TransferConfig:return "/v1/friends/transfer-config";
        }
        return {};
    }();
    if(path.isEmpty()) return {};
    return readJson(path,request==Read::Health ? QByteArray{} : witherBearer,task);
}

WitherHttp::Result WitherHttp::Api::readJson(const QString &path,const QByteArray &token,ContentTransfer &task,
                                           const QByteArray &post,qint64 limit,const QByteArray &legacyPost) const {
    // POST opts in only for documented query payloads, never generic nickPost.
    if(!validOrigin(origin_) || (path!="/healthz" && !validBearer(token))) return {};
    const auto reserve=origin_==primaryApiOrigin ? reserveApiOrigin :
        (WitherHttp::loopback(origin_) && WitherHttp::loopback(loopbackReadReserve_) &&
         validOrigin(loopbackReadReserve_) && origin_!=loopbackReadReserve_) ? loopbackReadReserve_ : QUrl{};
    constexpr int failoverDeadlineMs=4000;
    const auto requestAt=[&](QUrl url,int deadline,bool &retry,const QByteArray &body) -> Result {
        QNetworkAccessManager net;
        QBuffer bytes;
        bytes.open(QIODevice::WriteOnly);
        url.setPath(path);
        const auto result=get(net,url,token,bytes,limit,task,false,body,"application/json",
                              false,false,false,deadline,false,true,false,!reserve.isEmpty());
        retry=result.transientApiRead;
        if(!result.good) return {result.status,{},false};
        const auto json=QJsonDocument::fromJson(bytes.data());
        return {result.status,json.object(),json.isObject()};
    };
    const auto readAt=[&](const QUrl &url,int deadline,bool &retry) {
        auto result=requestAt(url,deadline,retry,post);
        if(!legacyPost.isEmpty() && !task.cancelled() &&
           (result.status==400 || result.status==404 || result.status==501))
            result=requestAt(url,deadline,retry,legacyPost);
        return result;
    };
    bool retry=false;
    const auto primary=readAt(origin_,reserve.isEmpty() ? 0 : failoverDeadlineMs,retry);
    if(!retry || reserve.isEmpty() || task.cancelled()) return primary;
    // One fixed-origin query retry. In particular no redirection, session token
    // exchange, server state changes, or insecure fallback is involved.
    return readAt(reserve,failoverDeadlineMs,retry);
}

namespace {
WitherHttp::Result nickPost(QUrl origin,const QString &path,const QJsonObject &body,
                           const QByteArray &bearer,ContentTransfer &task,qint64 limit=32*1024) {
    if(!validOrigin(origin) || !validBearer(bearer)) return {};
    origin.setPath(path);
    QNetworkAccessManager net;
    QBuffer bytes;
    bytes.open(QIODevice::WriteOnly);
    const auto result=get(net,origin,bearer,bytes,limit,task,false,QJsonDocument(body).toJson(QJsonDocument::Compact));
    if(!result.good) return {result.status,{},false};
    const auto json=QJsonDocument::fromJson(bytes.data());
    return {result.status,json.object(),json.isObject()};
}
}

WitherHttp::Result WitherHttp::Api::sendGameInvite(const QUuid &id,const QUuid &peer,QJsonObject pack,const QByteArray &bearer,ContentTransfer &task) const {
    if(id.isNull() || peer.isNull() || pack.size()!=8) return {};
    pack["id"]=id.toString(QUuid::WithoutBraces);
    pack["player_id"]=peer.toString(QUuid::WithoutBraces);
    return nickPost(origin_,"/v1/friends/game-invites/send",pack,bearer,task);
}

WitherHttp::Result WitherHttp::Api::listGameInvites(const QByteArray &bearer,ContentTransfer &task) const {
    return nickPost(origin_,"/v1/friends/game-invites/list",{},bearer,task);
}

WitherHttp::Result WitherHttp::Api::replyGameInvite(const QUuid &id,bool accept,const QByteArray &bearer,ContentTransfer &task) const {
    if(id.isNull()) return {};
    return nickPost(origin_,"/v1/friends/game-invites/reply",
                   {{"id",id.toString(QUuid::WithoutBraces)},{"answer",accept?"accepted":"declined"}},bearer,task);
}

WitherHttp::Result WitherHttp::Api::ownProgress(const QByteArray &bearer,ContentTransfer &task) const {
    return verifiedProgress({},bearer,task);
}
WitherHttp::Result WitherHttp::Api::verifiedProgress(const QList<QUuid> &peers,const QByteArray &bearer,ContentTransfer &task) const {
    if(peers.size()>50 || QSet<QUuid>(peers.begin(),peers.end()).size()!=peers.size()) return {};
    QJsonArray ids;
    for(const auto &peer:peers) {
        if(peer.isNull()) return {};
        ids.append(peer.toString(QUuid::WithoutBraces));
    }
    return readJson("/v1/friends/progress",bearer,task,
                    QJsonDocument(QJsonObject{{"player_ids",ids}}).toJson(QJsonDocument::Compact),32*1024);
}

WitherHttp::Result WitherHttp::Api::publicAchievementStats(const QByteArray &bearer,ContentTransfer &task) const {
    return readJson("/v1/profile/public/view",bearer,task,R"({"achievement_stats":true})",32*1024);
}

bool WitherHttp::Api::validFriendCode(const QString &code) {
    static const QRegularExpression allowed(QStringLiteral("\\A[A-Za-z0-9_-]{22}\\z"));
    return allowed.match(code).hasMatch();
}
WitherHttp::Result WitherHttp::Api::friendAction(const QString &action,const QJsonObject &body,const QByteArray &bearer,ContentTransfer &task) const {
    if(!validOrigin(origin_) || !validBearer(bearer)) return {};
    if(action=="invite") { if(!body.isEmpty()) return {}; }
    else if(action=="share") { if(body.size()!=1 || !body["enabled"].isBool()) return {}; }
    else if(action=="accept") { if(body.size()!=1 || !validFriendCode(body["code"].toString())) return {}; }
    else if(action=="remove") {
        const auto id=body["player_id"].toString();
        if(body.size()!=1 || QUuid(id).isNull() || QUuid(id).toString(QUuid::WithoutBraces)!=id) return {};
    } else if(action=="pulse") {
        if(!body.isEmpty() && (body.size()!=1 || body["include_friends"]!=QJsonValue(true))) return {};
    } else return {};
    auto u=origin_;
    u.setPath("/v1/friends/"+action);
    QNetworkAccessManager net;
    QBuffer bytes; bytes.open(QIODevice::WriteOnly);
    const auto response=get(net,u,bearer,bytes,1024*1024,task,false,QJsonDocument(body).toJson(QJsonDocument::Compact),
                            "application/json",false,false,true);
    if(!response.good) return {response.status,{},false};
    if(response.status==204 || bytes.data().trimmed().isEmpty()) return {response.status,{},action!="invite" && action!="pulse"};
    const auto doc=QJsonDocument::fromJson(bytes.data());
    return {response.status,doc.object(),doc.isObject()};
}
WitherHttp::Result WitherHttp::Api::profileShop(const QByteArray &bearer,ContentTransfer &task) const {
    return readJson("/v1/profile/public/shop",bearer,task,
                    R"({"nickname_styles":true,"rank_rewards":true})",128*1024,"{}");
}
WitherHttp::Result WitherHttp::Api::buyCosmetic(const QString &id,int price,const QUuid &nonce,const QByteArray &bearer,ContentTransfer &task) const {
    if(!WitherShop::validId(id) || price<1 || price>100000 || nonce.isNull()) return {};
    return nickPost(origin_,"/v1/profile/public/buy",{{"item_id",id},{"expected_price",price},
        {"request_id",nonce.toString(QUuid::WithoutBraces)},{"rank_rewards",true},{"nickname_styles",true}},bearer,task,128*1024);
}
WitherHttp::Result WitherHttp::Api::equipCosmetic(int slot,const QString &id,const QUuid &nonce,const QByteArray &bearer,ContentTransfer &task) const {
    if(slot<1 || slot>WitherShop::slotNames.size() || (!id.isEmpty() && !WitherShop::validId(id)) || nonce.isNull()) return {};
    return nickPost(origin_,"/v1/profile/public/equip",{{"slot",WitherShop::slotNames[slot-1]},
        {"item_id",id.isEmpty()?QJsonValue(QJsonValue::Null):QJsonValue(id)},
        {"request_id",nonce.toString(QUuid::WithoutBraces)},{"rank_rewards",true},{"nickname_styles",true}},bearer,task,128*1024);
}
WitherHttp::Result WitherHttp::Api::ownPublicPreview(const QByteArray &bearer,ContentTransfer &task) const {
    return readJson("/v1/profile/public/view",bearer,task,"{}",32*1024);
}

WitherHttp::Result WitherHttp::Api::publicVisibility(std::optional<bool> enabled,const QByteArray &bearer,ContentTransfer &task) const {
    return nickPost(origin_,"/v1/profile/public/settings",enabled?QJsonObject{{"enabled",*enabled}}:QJsonObject{},bearer,task);
}

WitherHttp::Result WitherHttp::Api::viewPublicFriend(const QUuid &peer,const QByteArray &bearer,ContentTransfer &task) const {
    if(peer.isNull()) return {};
    return readJson("/v1/profile/public/view",bearer,task,
                    QJsonDocument(QJsonObject{{"player_id",peer.toString(QUuid::WithoutBraces)}}).toJson(QJsonDocument::Compact),32*1024);
}

WitherHttp::Result WitherHttp::Api::findPublicProfile(const QString &nickname,const QByteArray &bearer,ContentTransfer &task) const {
    static const QRegularExpression nick(QStringLiteral(R"(\A[A-Za-z0-9_]{3,16}\z)"));
    if(!nick.match(nickname).hasMatch()) return {};
    return nickPost(origin_,"/v1/profile/public/find",{{"nickname",nickname}},bearer,task);
}

WitherHttp::Result WitherHttp::Api::listFriendRequests(const QByteArray &bearer,ContentTransfer &task) const {
    return nickPost(origin_,"/v1/friends/nick/list",{},bearer,task);
}

WitherHttp::Result WitherHttp::Api::replyFriendRequest(const QUuid &id,bool accept,const QByteArray &bearer,ContentTransfer &task) const {
    if(id.isNull()) return {};
    return nickPost(origin_,"/v1/friends/nick/reply",
        {{"id",id.toString(QUuid::WithoutBraces)},{"answer",accept?"accepted":"declined"}},bearer,task);
}

WitherHttp::Result WitherHttp::Api::findFriend(const QString &nickname,const QByteArray &bearer,ContentTransfer &task) const {
    static const QRegularExpression nick(QStringLiteral(R"(\A[A-Za-z0-9_]{3,16}\z)"));
    if(!nick.match(nickname).hasMatch()) return {};
    return nickPost(origin_,"/v1/friends/nick/find",{{"nickname",nickname}},bearer,task);
}

WitherHttp::Result WitherHttp::Api::requestFriend(const QUuid &peer,const QUuid &nonce,const QByteArray &bearer,ContentTransfer &task) const {
    if(peer.isNull() || nonce.isNull()) return {};
    return nickPost(origin_,"/v1/friends/nick/send",
        {{"player_id",peer.toString(QUuid::WithoutBraces)},{"request_id",nonce.toString(QUuid::WithoutBraces)}},bearer,task);
}

WitherHttp::Result WitherHttp::Api::unreadChats(const QString &cursor,const QByteArray &bearer,ContentTransfer &task,const QUuid &peer) const {
    static const QRegularExpression hex(QStringLiteral(R"(\A[0-9a-fA-F]{64}\z)"));
    if(!validOrigin(origin_) || !validBearer(bearer) || (!cursor.isEmpty() && !hex.match(cursor).hasMatch())) return {};
    const QJsonObject body{{"live",true},{"cursor",cursor.isEmpty()?QJsonValue(QJsonValue::Null):QJsonValue(cursor)},
        {"player_id",peer.isNull()?QJsonValue(QJsonValue::Null):QJsonValue(peer.toString(QUuid::WithoutBraces))}};
    auto url=origin_;
    url.setPath("/v1/friends/chat/unread");
    QNetworkAccessManager net;
    QBuffer bytes;
    bytes.open(QIODevice::WriteOnly);
    const auto result=get(net,url,bearer,bytes,256*1024,task,false,QJsonDocument(body).toJson(QJsonDocument::Compact),
                          "application/json",false,false,false,12000);
    if(!result.good) return {result.status,{},false};
    const auto json=QJsonDocument::fromJson(bytes.data());
    return {result.status,json.object(),json.isObject()};
}

WitherHttp::Result WitherHttp::Api::markChatRead(const QUuid &peer,qint64 through,const QByteArray &bearer,ContentTransfer &task) const {
    if(!validOrigin(origin_) || !validBearer(bearer) || peer.isNull() || through<=0) return {};
    const QJsonObject body{{"player_id",peer.toString(QUuid::WithoutBraces)},{"through",through}};
    auto url=origin_;
    url.setPath("/v1/friends/chat/read");
    QNetworkAccessManager net;
    QBuffer bytes;
    bytes.open(QIODevice::WriteOnly);
    const auto result=get(net,url,bearer,bytes,32*1024,task,false,QJsonDocument(body).toJson(QJsonDocument::Compact),
        "application/json",false,false,true);
    if(!result.good) return {result.status,{},false};
    if(result.status==204 && bytes.data().isEmpty()) return {204,{},true};
    const auto json=QJsonDocument::fromJson(bytes.data());
    return {result.status,json.object(),json.isObject()};
}

WitherHttp::Result WitherHttp::Api::sendChat(const QUuid &peer,const QUuid &nonce,const QString &text,const QByteArray &bearer,ContentTransfer &task,const QString &shareCode) const {
    if(!validOrigin(origin_) || !validBearer(bearer) || peer.isNull() || nonce.isNull() ||
       text.isEmpty() || text.size()>500 || text.trimmed()!=text || (!shareCode.isEmpty() && !RelayCode::parse(shareCode))) return {};
    QJsonObject body{{"player_id",peer.toString(QUuid::WithoutBraces)},
        {"request_id",nonce.toString(QUuid::WithoutBraces)},{"text",text}};
    if(!shareCode.isEmpty()) body["share_code"]=shareCode;
    auto url=origin_;
    url.setPath("/v1/friends/chat/send");
    QNetworkAccessManager net;
    QBuffer bytes;
    bytes.open(QIODevice::WriteOnly);
    const auto result=get(net,url,bearer,bytes,32*1024,task,false,QJsonDocument(body).toJson(QJsonDocument::Compact),
                          "application/json",false,false,false,12000);
    if(!result.good) return {result.status,{},false};
    const auto json=QJsonDocument::fromJson(bytes.data());
    return {result.status,json.object(),json.isObject()};
}

WitherHttp::Result WitherHttp::Api::readChat(const QUuid &peer,qint64 before,const QByteArray &bearer,ContentTransfer &task) const {
    if(!validOrigin(origin_) || !validBearer(bearer) || peer.isNull() || before<0) return {};
    QJsonObject body{{"player_id",peer.toString(QUuid::WithoutBraces)}};
    body["before"]=before ? QJsonValue(before) : QJsonValue(QJsonValue::Null);
    auto url=origin_;
    url.setPath("/v1/friends/chat/history");
    QNetworkAccessManager net;
    QBuffer bytes;
    bytes.open(QIODevice::WriteOnly);
    const auto result=get(net,url,bearer,bytes,256*1024,task,false,QJsonDocument(body).toJson(QJsonDocument::Compact));
    if(!result.good) return {result.status,{},false};
    const auto json=QJsonDocument::fromJson(bytes.data());
    return {result.status,json.object(),json.isObject()};
}

bool WitherHttp::Api::validPackKey(const QString &key) {
    static const QRegularExpression allowed(QStringLiteral(R"(\A(?:local:[0-9a-f]{32}|modrinth:[A-Za-z0-9]{1,64}|wither:bedrock)\z)"));
    return allowed.match(key).hasMatch();
}

WitherHttp::Result WitherHttp::Api::gameEvent(GameEvent event,const QUuid &id,qint64 seq,const QString &key,
    const QString &title,const QByteArray &witherBearer,ContentTransfer &task) const {
    const bool start=event==GameEvent::Start;
    if(!validOrigin(origin_) || !validBearer(witherBearer) || id.isNull() ||
       (start ? seq!=0 || !validPackKey(key) : seq<=0 || !key.isEmpty() || !title.isEmpty())) return {};
    QString path;
    switch(event) {
    case GameEvent::Start: path="/v1/sessions/start";break;
    case GameEvent::Heartbeat: path="/v1/sessions/heartbeat";break;
    case GameEvent::End: path="/v1/sessions/end";break;
    default: return {};
    }
    QJsonObject body{{"session_id",id.toString(QUuid::WithoutBraces)}};
    if(start) {
        body["pack_key"]=key;
        QList<char32_t> clean;
        for(auto point:title.toUcs4()) {
            if(QChar::category(point)==QChar::Other_Control || QChar::category(point)==QChar::Other_Surrogate) continue;
            clean.append(static_cast<char32_t>(point));
            if(clean.size()==96) break;
        }
        const auto name=QString::fromUcs4(clean.constData(),clean.size()).trimmed();
        if(!name.isEmpty()) body["pack_title"]=name;
    } else body["seq"]=seq;
    auto url=origin_;
    url.setPath(path);
    QNetworkAccessManager net;
    QBuffer bytes;
    bytes.open(QIODevice::WriteOnly);
    const auto result=get(net,url,witherBearer,bytes,32*1024,task,false,
        QJsonDocument(body).toJson(QJsonDocument::Compact),"application/json",false,true);
    if(!result.good) return {result.status,{},false};
    if(result.status==204 && bytes.data().isEmpty()) return {204,{},true};
    const auto json=QJsonDocument::fromJson(bytes.data());
    const bool conflict=result.status==409 || result.status==410;
    return {result.status,json.object(),json.isObject() && (!conflict || json.object()["ended"].toBool())};
}

std::optional<WitherHttp::Session> WitherHttp::Api::exchange(const QByteArray &minecraftBearer,
    bool interactiveReentry,ContentTransfer &task) const {
    if(!validOrigin(origin_) || !validBearer(minecraftBearer)) return {};
    auto url=origin_;
    url.setPath("/v1/auth/minecraft");
    QNetworkAccessManager net;
    QBuffer bytes;
    bytes.open(QIODevice::WriteOnly);
    if(!get(net,url,minecraftBearer,bytes,32*1024,task,false,
            interactiveReentry ? "{\"interactive_reentry\":true}" : "{}").good) return {};
    const auto json=QJsonDocument::fromJson(bytes.data()).object();
    const auto token=json["token"].toString().toUtf8();
    if(!validBearer(token)) return {};
    const auto expire=json["expires_at"];
    QDateTime deadline;
    if(expire.isString()) deadline=QDateTime::fromString(expire.toString(),Qt::ISODate);
    else {
        const auto epoch=expire.toInteger(-1);
        if(epoch>0 && epoch<=253402300799) deadline=QDateTime::fromSecsSinceEpoch(epoch,QTimeZone::UTC);
    }
    if(!deadline.isValid() || deadline.timeSpec()==Qt::LocalTime || deadline<=QDateTime::currentDateTimeUtc()) return {};
    return Session{token,deadline.toUTC()};
}
