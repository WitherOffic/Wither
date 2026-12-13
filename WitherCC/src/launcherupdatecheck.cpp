#include "launcherupdatecheck.h"
#include "launcherupdateconfig.h"
#include "contenttransfer.h"
#include "installmeter.h"
#include "packfiles.h"
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QNetworkReply>
#include <QtConcurrentRun>
#include <QNetworkRequest>
#include <QSysInfo>
#include <QTimer>
#include <QTemporaryDir>
#include <QDir>
#include <memory>

namespace {
// The manifest and the ZIP are requested as identity bytes. A framed response
// must agree with the exact bytes that are about to be verified.
bool identityResponse(const QNetworkReply *reply,qint64 actual) {
    const auto encoding=reply->rawHeader("Content-Encoding").trimmed().toLower();
    if(!encoding.isEmpty() && encoding!="identity") return false;
    if(!reply->hasRawHeader("Content-Length")) return true;
    const auto length=reply->rawHeader("Content-Length").trimmed();
    for(auto c:length) if(c<'0' || c>'9') return false;
    bool ok=false;
    return length.toLongLong(&ok)==actual && ok;
}
LauncherUpdateTrust::Policy policy(bool networkAllowed) {
    if(!networkAllowed) return {};
#if defined(Q_OS_WIN)
    const QString os=QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
    const QString os=QStringLiteral("macos");
#elif defined(Q_OS_LINUX)
    const QString os=QStringLiteral("linux");
#else
    return {};
#endif
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
    const auto cpu=QSysInfo::buildCpuArchitecture();
    const QString arch=cpu==QStringLiteral("x86_64")?QStringLiteral("x64"):
                       (cpu==QStringLiteral("arm64") || cpu==QStringLiteral("aarch64"))?QStringLiteral("arm64"):QString{};
    if(arch.isEmpty()) return {};
    return {QByteArray::fromHex(WITHER_CC_UPDATE_KEY_HEX),QUrl(QString::fromLatin1(WITHER_CC_UPDATE_FEED),QUrl::StrictMode),
            os+u'-'+arch,QStringLiteral("portable-zip"),QString::fromLatin1(WITHER_CC_VERSION)};
#endif
}
}

LauncherUpdateCheck::LauncherUpdateCheck(bool networkAllowed,QObject *parent)
  :QObject(parent),policy_(policy(networkAllowed)),net_(this) {}

#ifdef WITHER_UPDATE_SERVICE_TEST
LauncherUpdateCheck::LauncherUpdateCheck(LauncherUpdateTrust::Policy policy,QNetworkAccessManager &transport,QObject *parent)
  :QObject(parent),policy_(std::move(policy)),net_(this),testTransport_(&transport) {}
#endif

LauncherUpdateCheck::~LauncherUpdateCheck() {cancelPreparation();}

bool LauncherUpdateCheck::configured() const {return LauncherUpdateTrust::configured(policy_);}
bool LauncherUpdateCheck::stagingSupported() const {return LauncherUpdateStage::supported(policy_.platform);}

QVariantMap LauncherUpdateCheck::installationOperation() const {
    if(state_!=6 && state_!=9 && state_!=13) return {};
    const auto phase=state_==13?tr("Скачивание обновления…"):state_==6?tr("Проверка подписи и файла…"):
        tr("Подготовка обновления…");
    const auto progress=state_==13 && verifiedRelease_.bytes>0?qBound(0.,double(onlineBytes_)/double(verifiedRelease_.bytes),1.):
        stageTransfer_?InstallMeter::fraction(*stageTransfer_):-1.;
    return InstallMeter::row("launcher",tr("Обновление Wither %1").arg(availableVersion_),phase,progress);
}

void LauncherUpdateCheck::check() {
    if(active_ || state_==6 || state_==9 || state_==13 || state_==15) return;
    if(++offerRevision_==0) ++offerRevision_;
    staged_.reset();
    confirmedOnline_=false;
    verifiedFile_.clear();
    downloadFolder_.reset();
    availableVersion_.clear();
    verifiedRelease_={};
    verifiedManifest_.clear();
    if(!configured()) {state_=1;emit changed();return;}
    QNetworkRequest request(policy_.feed);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute,QNetworkRequest::AlwaysNetwork);
    request.setRawHeader("Accept","application/json");
    request.setRawHeader("Accept-Encoding","identity");
    request.setTransferTimeout(15000);
    auto *network=&net_;
#ifdef WITHER_UPDATE_SERVICE_TEST
    if(testTransport_) network=testTransport_;
#endif
    auto *reply=network->get(request);
    active_=reply;
    reply->setReadBufferSize(LauncherUpdateTrust::maxManifest+1);
    auto bytes=std::make_shared<QByteArray>();
    const auto collect=[reply,bytes]{
        const auto left=LauncherUpdateTrust::maxManifest-bytes->size();
        if(left<0) return;
        bytes->append(reply->read(left+1));
        if(bytes->size()>LauncherUpdateTrust::maxManifest && !reply->isFinished()) reply->abort();
    };
    connect(reply,&QNetworkReply::readyRead,this,collect);
    connect(reply,&QNetworkReply::metaDataChanged,this,[reply]{
        if(reply->header(QNetworkRequest::ContentLengthHeader).toLongLong()>LauncherUpdateTrust::maxManifest)
            reply->abort();
    });
    connect(reply,&QNetworkReply::finished,this,[this,reply,bytes,collect]{
        collect();
        auto result=LauncherUpdateTrust::Result{};
        if(reply->error()==QNetworkReply::NoError && reply->url()==policy_.feed && identityResponse(reply,bytes->size()) &&
           reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==200)
            result=LauncherUpdateTrust::check(*bytes,policy_);
        state_=result.status==LauncherUpdateTrust::Status::Available?4:
               result.status==LauncherUpdateTrust::Status::Current?3:5;
        verifiedRelease_=result.release;
        if(state_==4) verifiedManifest_=*bytes;
        availableVersion_=verifiedRelease_.version;
        active_.clear();
        reply->deleteLater();
        emit changed();
    });
    QTimer::singleShot(15000,reply,[reply]{if(!reply->isFinished())reply->abort();});
    state_=2;
    emit changed();
}

bool LauncherUpdateCheck::beginOnlineUpdate(quint32 revision) {
    if(!revision || revision!=offerRevision_ || !hasVerifiedOffer() || !stagingSupported() ||
       active_ || state_==6 || state_==9 || state_==10 || state_==13) return false;
    const auto release=verifiedRelease_;
    auto home=std::make_shared<QTemporaryDir>(QDir::temp().filePath(QStringLiteral("Wither-download-XXXXXX")));
    if(!home->isValid()) {state_=14; emit changed(); return false;}
    auto file=std::make_shared<QFile>(home->filePath("update.zip"));
    if(!file->open(QIODevice::WriteOnly|QIODevice::NewOnly)) {state_=14; emit changed(); return false;}
    verifiedFile_.clear();
    downloadFolder_.reset();
    QNetworkRequest request(release.url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute,QNetworkRequest::AlwaysNetwork);
    request.setRawHeader("Accept-Encoding","identity");
    request.setTransferTimeout(15000);
    auto *network=&net_;
#ifdef WITHER_UPDATE_SERVICE_TEST
    if(testTransport_) network=testTransport_;
#endif
    auto *reply=network->get(request);
    active_=reply;
    reply->setReadBufferSize(256*1024);
    auto valid=std::make_shared<bool>(true);
    auto received=std::make_shared<qint64>(0);
    onlineBytes_=0;
    const auto headersOk=[reply,release]{
        const auto status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        return reply->url()==release.url && status==200 && identityResponse(reply,release.bytes);
    };
    const auto drain=[this,reply,file,valid,received,headersOk,release]{
        if(!*valid) return;
        if(!headersOk()) *valid=false;
        while(*valid && reply->bytesAvailable()>0) {
            const auto part=reply->read(qMin(128*1024LL,release.bytes-*received+1));
            if(part.isEmpty() || part.size()>release.bytes-*received || file->write(part)!=part.size()) {
                *valid=false; break;
            }
            *received+=part.size();
            onlineBytes_=*received;
        }
        if(!*valid && !reply->isFinished()) reply->abort();
    };
    connect(reply,&QNetworkReply::metaDataChanged,this,[reply,valid,headersOk]{
        if(!headersOk()) { *valid=false; if(!reply->isFinished()) reply->abort(); }
    });
    connect(reply,&QNetworkReply::readyRead,this,drain);
    connect(reply,&QNetworkReply::finished,this,[this,reply,drain,home,file,valid,received,release,revision]{
        drain();
        const bool ok=*valid && reply->error()==QNetworkReply::NoError && *received==release.bytes &&
            revision==offerRevision_ && file->flush();
        file->close();
        active_.clear();
        reply->deleteLater();
        state_=ok?4:14;
        if(ok) {
            downloadFolder_=home;
            if(verifySelection(QUrl::fromLocalFile(file->fileName()),true,true)) return;
            downloadFolder_.reset();
            state_=14;
        }
        emit changed();
    });
    QTimer::singleShot(240000,reply,[reply]{if(!reply->isFinished()) reply->abort();});
    state_=13;
    emit changed();
    return true;
}

void LauncherUpdateCheck::verifyLocalPackage(const QUrl &selectedFile) {
    verifySelection(selectedFile,false);
}

bool LauncherUpdateCheck::prepareFromConfirmedOffer(const QUrl &selectedFile,quint32 revision) {
    if(!revision || revision!=offerRevision_ || !hasVerifiedOffer() || !stagingSupported() || state_==10) return false;
    return verifySelection(selectedFile,true);
}

bool LauncherUpdateCheck::verifySelection(const QUrl &selectedFile,bool stageAfterVerification,bool confirmedOnline) {
    if(active_ || state_==6 || state_==9 || state_==13 || state_==15 || verifiedRelease_.sha256.size()!=32) return false;
    const auto path=PackFiles::localSelection(selectedFile);
    if(path.isEmpty() || !PackFiles::portableName(QFileInfo(path).fileName())) return false;
    if(downloadFolder_ && path!=downloadFolder_->filePath("update.zip")) downloadFolder_.reset();
    staged_.reset();
    confirmedOnline_=confirmedOnline;
    verifiedFile_.clear();
    auto *watcher=new QFutureWatcher<bool>(this);
    connect(watcher,&QFutureWatcher<bool>::finished,this,[this,watcher,selectedFile,stageAfterVerification]{
        const bool ok=watcher->result();
        if(ok) verifiedFile_=selectedFile;
        else downloadFolder_.reset();
        state_=ok?7:8;
        watcher->deleteLater();
        if(ok && stageAfterVerification) {
            prepareVerifiedPackage();
            if(state_==9) return;
        }
        emit changed();
    });
    state_=6;
    emit changed();
    watcher->setFuture(QtConcurrent::run([path,release=verifiedRelease_]{
        const QFileInfo info(path);
        if(!PackFiles::plainDirectoryTree(info.absolutePath()) || PackFiles::redirected(info) ||
           !info.isFile() || info.size()!=release.bytes) return false;
        QFile file(path);
        return file.open(QIODevice::ReadOnly) && LauncherUpdateTrust::verifyPackage(file,release);
    }));
    return true;
}

void LauncherUpdateCheck::prepareVerifiedPackage() {
    if((state_!=7 && state_!=11 && state_!=12) || verifiedFile_.isEmpty() || !stagingSupported()) return;
    auto transfer=std::make_shared<ContentTransfer>();
    stageTransfer_=transfer;
    using Result=std::shared_ptr<const LauncherUpdateStage::Prepared>;
    auto *watcher=new QFutureWatcher<Result>(this);
    connect(watcher,&QFutureWatcher<Result>::finished,this,[this,watcher,transfer]{
        staged_=watcher->result();
        stageTransfer_.reset();
        state_=staged_?10:transfer->cancelled()?12:11;
        watcher->deleteLater();
        emit changed();
    });
    state_=9;
    emit changed();
    watcher->setFuture(QtConcurrent::run([file=verifiedFile_,release=verifiedRelease_,platform=policy_.platform,transfer]{
        return LauncherUpdateStage::prepare(file,release,platform,*transfer);
    }));
}

void LauncherUpdateCheck::cancelPreparation() {
    if(stageTransfer_) stageTransfer_->cancel();
    if(state_==13 && active_) active_->abort();
}

LauncherUpdateCheck::OnlineHandoff LauncherUpdateCheck::takeUsingGate(
    quint32 revision,const std::function<RestartBlock()> &restartBlock) {
    if(!restartBlock || !revision || revision!=offerRevision_ || state_!=10 || !confirmedOnline_ || !staged_) return {};
    const auto candidate=staged_;
    const auto unchanged=[&]{return state_==10 && confirmedOnline_ && offerRevision_==revision && staged_==candidate;};
    auto block=restartBlock();
    if(!unchanged()) return {};
    if(block!=RestartBlock::None) return {HandoffResult::Blocked,block,{}};
    if(!LauncherUpdateStage::intact(*candidate)) {
        staged_.reset();
        confirmedOnline_=false;
        verifiedFile_.clear();
        downloadFolder_.reset();
        state_=11;
        emit changed();
        return {HandoffResult::Changed,RestartBlock::None,{}};
    }
    block=restartBlock();
    if(!unchanged()) return {};
    if(block!=RestartBlock::None) return {HandoffResult::Blocked,block,{}};
    if(!downloadFolder_ || verifiedManifest_.isEmpty() ||
       verifiedFile_!=QUrl::fromLocalFile(downloadFolder_->filePath("update.zip"))) return {};
    const auto keptDownload=std::move(downloadFolder_);
    const auto archive=verifiedFile_;
    const auto manifest=std::move(verifiedManifest_);
    staged_.reset();
    confirmedOnline_=false;
    verifiedFile_.clear();
    state_=15; // Native handoff owns the private stage, not an installed update.
    emit changed();
    return {HandoffResult::Ready,RestartBlock::None,candidate,manifest,keptDownload,archive};
}

void LauncherUpdateCheck::discardPreparedPackage() {
    if(state_!=10 || !staged_) return;
    // Release only the temporary directory created by this staging transaction.
    staged_.reset();
    state_=7;
    emit changed();
}
