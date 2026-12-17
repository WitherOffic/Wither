#include "githubreleasecheck.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdio>

int main(int argc,char **argv){
 QCoreApplication app(argc,argv);
 const QString url(QStringLiteral("https://github.com/WitherOffic/Wither/releases/"));
 const QString tag(QStringLiteral("v0.40.7"));
 const auto asset=[&](const QString &arch) {
   const auto name=QStringLiteral("Wither-macos-")+arch+QStringLiteral(".zip");
   return QJsonObject{{"name",name},{"state","uploaded"},{"size",1000},{"browser_download_url",url+QStringLiteral("download/")+tag+u'/'+name}};
 };
 const QJsonObject base{{"draft",false},{"prerelease",false},{"tag_name",tag},
   {"html_url",url+QStringLiteral("tag/")+tag},{"assets",QJsonArray{asset("arm64"),asset("x64")}}};
 const auto inspect=[](const QJsonObject &o,const QString &arch,const QString &running="0.40.3"){
   return GitHubRelease::inspect(QJsonDocument(o).toJson(QJsonDocument::Compact),running,arch);};
 const auto a=inspect(base,"arm64"),b=inspect(base,"x64");
 if(a.state!=4 || b.state!=4 || a.version!="0.40.7" || a.page!=QUrl(url+QStringLiteral("tag/")+tag) || a.page!=b.page)return 1;
 if(inspect(base,"arm64","0.40.7").state!=3 || inspect(base,"arm64","0.40.31").state!=3 || inspect(base,"arm64","0.40.03").state!=5)return 2;
 auto o=base;o["assets"]=QJsonArray{asset("x64")};
 if(inspect(o,"arm64").state!=5 || inspect(o,"x64").state!=4)return 3;
 o=base;o["prerelease"]=true; if(inspect(o,"arm64").state!=5)return 4;
 o=base;o["draft"]=true;if(inspect(o,"arm64").state!=5)return 5;
 o=base;o["html_url"]="https://example.org/";if(inspect(o,"arm64").state!=5)return 6;
 auto wrong=asset("arm64");wrong["browser_download_url"]="https://example.org/wither.zip";
 o=base;o["assets"]=QJsonArray{wrong};if(inspect(o,"arm64").state!=5)return 7;
 o=base;o["tag_name"]="v0.40.7-rc.1";if(inspect(o,"arm64").state!=5)return 8;
 if(GitHubRelease::inspect(QByteArray(262145,'x'),"0.40.3","x64").state!=5)return 9;
 GitHubReleaseCheck service("0.40.3","arm64");if(!service.configured() || !service.opensReleasePage() || service.stagingSupported() || service.beginOnlineUpdate(0))return 10;
 std::puts("PASS: cross-architecture latest-release policy, 10 check groups");
}
