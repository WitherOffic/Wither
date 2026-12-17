#include "githubreleasecheck.h"
#include <QDesktopServices>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QVersionNumber>
#include <memory>

namespace {
constexpr qsizetype maxResponse=256*1024;
const QUrl endpoint(QStringLiteral("https://api.github.com/repos/WitherOffic/Wither/releases/latest"));
const QString releases=QStringLiteral("https://github.com/WitherOffic/Wither/releases/");
bool canonical(const QString &version) {
    static const QRegularExpression rule(QStringLiteral("\\A(0|[1-9][0-9]{0,3})([.](0|[1-9][0-9]{0,3})){2}\\z"));
    return rule.match(version).hasMatch();
}
bool validArch(const QString &arch) {return arch==u"arm64" || arch==u"x64";}
}

GitHubRelease::Offer GitHubRelease::inspect(const QByteArray &body,const QString &running,const QString &architecture) {
    if(!canonical(running) || !validArch(architecture) || body.isEmpty() || body.size()>maxResponse) return {};
    const auto doc=QJsonDocument::fromJson(body);
    if(!doc.isObject()) return {};
    const auto obj=doc.object();
    const auto draft=obj.value("draft"), prerelease=obj.value("prerelease");
    if(!draft.isBool() || !prerelease.isBool() || draft.toBool() || prerelease.toBool()) return {};
    const auto tag=obj.value("tag_name").toString();
    if(!tag.startsWith(u'v') || !canonical(tag.mid(1))) return {};
    const auto version=tag.mid(1);
    const auto page=releases+QStringLiteral("tag/")+tag;
    if(obj.value("html_url").toString()!=page) return {};
    if(QVersionNumber::compare(QVersionNumber::fromString(version),QVersionNumber::fromString(running))<=0)
        return {3,{},{}};
    const auto assets=obj.value("assets").toArray();
    const auto prefix=QStringLiteral("Wither-macos-")+architecture;
    for(const auto &value:assets) {
        const auto asset=value.toObject();
        const auto name=asset.value("name").toString();
        if(name!=prefix+QStringLiteral(".zip") && name!=prefix+QStringLiteral(".dmg")) continue;
        if(asset.value("state").toString()==u"uploaded" && asset.value("size").toInteger()>0 &&
           asset.value("browser_download_url").toString()==releases+QStringLiteral("download/")+tag+u'/'+name)
            return {4,version,QUrl(page)};
    }
    return {};
}

GitHubReleaseCheck::GitHubReleaseCheck(QString running,QString architecture,QObject *parent)
    :QObject(parent),running_(std::move(running)),architecture_(std::move(architecture)){}
bool GitHubReleaseCheck::configured() const {return canonical(running_) && validArch(architecture_);}
void GitHubReleaseCheck::check() {
    if(active_) return;
    if(!configured()) {state_=1;emit changed();return;}
    state_=2;page_=QUrl{};version_.clear();++revision_;
    QNetworkRequest request(endpoint);
    request.setRawHeader("Accept","application/vnd.github+json");
    request.setRawHeader("User-Agent","Wither-Release-Check");
    request.setRawHeader("Accept-Encoding","identity");
    request.setTransferTimeout(8000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    auto *reply=network_.get(request);
    active_=reply;
    reply->setReadBufferSize(maxResponse+1);
    auto bytes=std::make_shared<QByteArray>();
    const auto drain=[reply,bytes]{
        const auto want=maxResponse+1-bytes->size();
        if(want>0) bytes->append(reply->read(want));
        if(bytes->size()>maxResponse && !reply->isFinished()) reply->abort();
    };
    QObject::connect(reply,&QNetworkReply::readyRead,this,drain);
    QObject::connect(reply,&QNetworkReply::finished,this,[this,reply,bytes,drain]{
        if(reply->isOpen()) drain();
        GitHubRelease::Offer offer;
        if(reply->error()==QNetworkReply::NoError && reply->url()==endpoint &&
           reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==200)
            offer=GitHubRelease::inspect(*bytes,running_,architecture_);
        state_=offer.state;version_=offer.version;page_=offer.page;
        active_.clear();
        reply->deleteLater();
        emit changed();
    });
    emit changed();
}
bool GitHubReleaseCheck::beginOnlineUpdate(quint32 revision) {
    return hasVerifiedOffer() && revision==revision_ && QDesktopServices::openUrl(page_);
}
