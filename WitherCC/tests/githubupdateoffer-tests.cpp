#include "../src/githubupdateoffer.h"
#include <QCoreApplication>
#include <QDebug>

namespace {
int fail=0;
void expect(bool success,const char *label) { if(!success) { qCritical()<<label; ++fail; } }
const QString linuxAsset=QStringLiteral("Wither-linux-x64-update.zip");
const QString winAsset=QStringLiteral("WitherInstaller.exe");
const QString repo=QStringLiteral("https://github.com/WitherOffic/Wither/releases/");
const QString tag=QStringLiteral("v0.40.31");
const QString byteHash=QString(64,u'c');
QJsonObject asset(const QString &name) {
    return {{"name",name},{"state","uploaded"},{"size",500'000},{"digest",QStringLiteral("sha256:")+byteHash},
            {"browser_download_url",repo+QStringLiteral("download/")+tag+u'/'+name}};
}
QJsonObject release(const QJsonArray &assets) {
    return {{"assets",assets},{"tag_name",tag},{"html_url",repo+QStringLiteral("tag/")+tag},
            {"draft",false},{"prerelease",false}};
}
GitHubUpdate::Offer parse(const QJsonObject &o,const QString &current=QStringLiteral("0.40.4"),
                          const QString &platform=QStringLiteral("linux-x64"),const QString &name=linuxAsset) {
    return GitHubUpdate::selectLatest(QJsonDocument(o).toJson(QJsonDocument::Compact),current,platform,name);
}
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    using GitHubUpdate::State;
    const auto good=release({asset(winAsset),asset(linuxAsset)});
    const auto offer=parse(good);
    expect(offer.state==State::Available && offer.version==tag.mid(1) && offer.bytes==500'000 &&
           offer.sha256==QByteArray::fromHex(byteHash.toLatin1()) && offer.download.host()==u"github.com","Linux exact, version numeric");
    expect(parse(good,QStringLiteral("0.1.0"),QStringLiteral("windows-x64"),winAsset).state==State::Available,"Windows direct jump");
    expect(parse(good,QStringLiteral("0.40.32")).state==State::Current,"refuse downgrade");
    expect(parse(good,QStringLiteral("0.40.31")).state==State::Current,"same release");
    expect(parse(good,QStringLiteral("0.40.04")).state==State::Rejected,"reject ambiguous current");
    expect(parse(good,QStringLiteral("0.40.4"),QStringLiteral("linux-x64"),winAsset).state==State::Rejected,"reject wrong platform");
    expect(parse(release({asset(winAsset)})).state==State::Rejected,"do not fall back");
    expect(parse(release({asset(linuxAsset),asset(linuxAsset)})).state==State::Rejected,"reject duplicate");
    for(const auto field:{"prerelease","draft"}) {
        auto wrong=good; wrong[field]=true;
        expect(parse(wrong).state==State::Rejected,field);
    }
    for(const auto field:{"digest","browser_download_url","size","state"}) {
        auto wrong=asset(linuxAsset); wrong.remove(field);
        expect(parse(release({wrong})).state==State::Rejected,field);
    }
    auto wrong=asset(linuxAsset); wrong["size"]=512LL*1024*1024+1;
    expect(parse(release({wrong})).state==State::Rejected,"large asset");
    wrong=asset(linuxAsset); wrong["size"]=1.5;
    expect(parse(release({wrong})).state==State::Rejected,"fractional asset");
    wrong=asset(linuxAsset); wrong["browser_download_url"]=repo+QStringLiteral("download/v0.40.4/")+linuxAsset;
    expect(parse(release({wrong})).state==State::Rejected,"mismatched download tag");
    wrong=asset(linuxAsset); wrong["digest"]=QStringLiteral("sha256:")+QString(64,u'z');
    expect(parse(release({wrong})).state==State::Rejected,"non-hex digest");
    expect(GitHubUpdate::allowedDownloadRedirect(QUrl("https://release-assets.githubusercontent.com/github-production-release-asset/42/path?token=x")),"official CDN");
    for(const auto url:{"http://release-assets.githubusercontent.com/github-production-release-asset/42/path",
                        "https://release-assets.githubusercontent.com.evil.example/github-production-release-asset/42/path",
                        "https://user@release-assets.githubusercontent.com/github-production-release-asset/42/path",
                        "https://release-assets.githubusercontent.com:443/github-production-release-asset/42/path",
                        "https://release-assets.githubusercontent.com/usercontent/path",
                        "https://release-assets.githubusercontent.com/github-production-release-asset/42/path#x"})
        expect(!GitHubUpdate::allowedDownloadRedirect(QUrl(url)),url);
    expect(GitHubUpdate::selectLatest(QByteArray(GitHubUpdate::maxResponse+1,' '),QStringLiteral("0.40.4"),
           QStringLiteral("linux-x64"),linuxAsset).state==State::Rejected,"response bound");
    if(!fail) qInfo()<<"PASS: 25 GitHub Latest, package, and redirect checks";
    return fail?1:0;
}
