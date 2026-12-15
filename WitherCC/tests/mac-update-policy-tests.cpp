#include "macupdatepolicy.h"
#include <cstdio>
int main() {
    using namespace MacUpdatePolicy;
    int bad=0,total=0;
    auto check=[&](bool ok,const char *label) { ++total; if(!ok){++bad; std::fprintf(stderr,"%s\n",label);} };
    const auto arm=QStringLiteral("arm64"), x64=QStringLiteral("x64"), current=QStringLiteral("0.40.2");
    const auto next=QStringLiteral("0.40.3"), app=QStringLiteral("application");
    const auto zip=prefix(arm)+QStringLiteral("Wither-macos-arm64-0.40.3.zip");
    check(feedAllowed(prefix(arm)+QStringLiteral("appcast.xml"),arm),"expected ARM feed");
    check(!feedAllowed({},arm),"unconfigured is disabled");
    check(!feedAllowed(prefix(x64)+QStringLiteral("appcast.xml"),arm),"wrong architecture appcast");
    check(!feedAllowed(QStringLiteral("http://witherlauncher.top/updates/macos/arm64/appcast.xml"),arm),"no HTTP");
    check(!feedAllowed(QStringLiteral("https://witherlauncher.top.evil/updates/macos/arm64/appcast.xml"),arm),"no host suffix tricks");
    check(packageAllowed(true,arm,current,next,next,zip,app,123,true,false),"new signed stable native update");
    check(!packageAllowed(false,arm,current,next,next,zip,app,123,true,false),"reject unsigned appcast including Sparkle fallback");
    check(!packageAllowed(true,x64,current,next,next,zip,app,123,true,false),"wrong package architecture");
    check(!packageAllowed(true,arm,next,next,next,zip,app,123,true,false),"deny same version");
    check(!packageAllowed(true,arm,QStringLiteral("0.40.4"),next,next,zip,app,123,true,false),"deny downgrade");
    check(!packageAllowed(true,arm,current,next,current,zip,app,123,true,false),"require short/build version agreement");
    check(!packageAllowed(true,arm,current,next,next,zip+QStringLiteral("?download"),app,123,true,false),"exact package URL");
    check(!packageAllowed(true,arm,current,next,next,zip,QStringLiteral("package"),123,true,false),"no package installer");
    check(!packageAllowed(true,arm,current,next,next,zip,app,123,false,false),"no beta or non-macOS item");
    check(!packageAllowed(true,arm,current,next,next,zip,app,123,true,true),"no delta in this channel");
    check(!packageAllowed(true,arm,current,next,next,zip,app,0,true,false),"no empty download");
    check(!packageAllowed(true,arm,current,next,next,zip,app,1024ULL*1024*1024+1,true,false),"bounded download");
    check(newer(QStringLiteral("0.40.9"),QStringLiteral("0.40.10")),"numeric not lexical");
    check(!canonicalVersion(QStringLiteral("0.040.3")) && !canonicalVersion(QStringLiteral("0.40.3-beta")),"canonical versions only");
    std::printf("Mac updater offer policy: %d/%d checks passed\n",total-bad,total);
    return bad!=0;
}
