#include "../src/rawclientmetadata.h"
#include <QCoreApplication>
#include <cstdio>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    using namespace RawClientMetadata;
    const auto api=fabricMetadata(R"({"schemaVersion":1,"id":"fabric-api","version":"0.92.7+1.20.1","depends":{"minecraft":">=1.20 <1.20.2-","fabricloader":">=0.16.10"}})");
    const auto mod=fabricMetadata(R"({"schemaVersion":1,"id":"testmod","version":"2.0","depends":{"minecraft":["1.19.x","~1.20.1"],"fabricloader":">=0.16.12"}})");
    const auto hint=infer(QList<Evidence>{api,mod,{}});
    if(!hint || hint->game!="1.20.1" || hint->loader!="Fabric" || candidateBuild(*hint)!="0.16.12" ||
       !acceptsBuild(*hint,"0.16.13") || acceptsBuild(*hint,"0.16.11") || acceptsBuild(*hint,"0.17.0-beta.1")) return 1;
    const auto mismatch=fabricMetadata(R"({"schemaVersion":1,"id":"testmod","depends":{"minecraft":"1.20.2","fabricloader":"*"}})");
    if(infer(QList<Evidence>{api,mismatch}) || infer(QList<Evidence>{mod}) ||
       infer(QList<Evidence>{api,{Evidence::Conflict}})) return 2;
    const auto ambiguous=fabricMetadata(R"({"schemaVersion":1,"id":"testmod","depends":{"minecraft":"1.20.x","fabricloader":"*"}})");
    if(infer(QList<Evidence>{ambiguous}) || expression("1.20.2",">=1.20 <1.20.2-") ||
       !expression("1.20.1",">=1.20 <1.20.2-")) return 3;
    const auto invalid=fabricMetadata(R"({"schemaVersion":1,"id":"testmod","depends":{"minecraft":"=1.20.1; evil"}})");
    if(invalid.status!=Evidence::Conflict || !candidateBuild(Hint{"1.20.1","Fabric",{">0.16.0","<0.17.0"}}).isEmpty()) return 4;
    const auto calendar=fabricMetadata(R"({"schemaVersion":1,"id":"fabric-api","version":"0.100.0+26.2","depends":{"minecraft":">=26.2 <26.3","fabricloader":">=0.17.2"}})");
    const auto calendarHint=infer(QList<Evidence>{calendar});
    if(!calendarHint || calendarHint->game!="26.2" || candidateBuild(*calendarHint)!="0.17.2" ||
       !gameRelease("26.1.2") || !gameRelease("26.1") || gameRelease("12.1.2")) return 7;
    const auto prerelease=fabricMetadata(R"({"schemaVersion":1,"id":"prerelease","depends":{"minecraft":">=1.20-rc.1 <1.20.2-","fabricloader":">=0.15"}})");
    if(!infer(QList<Evidence>{api,prerelease}) || !expression("26.1","~26.1- >1.26- <27") ||
       !expression("1.20.1","~1.20-") || expression("1.20.2",">=1.20-beta.4 <1.20.2-")) return 8;
    const auto apiPatch=fabricMetadata(R"({"schemaVersion":1,"id":"fabric-api","version":"0.155.2+26.1.2","depends":{"minecraft":"~26.1-","fabricloader":">=0.18.4"}})");
    const auto exactOld=fabricMetadata(R"({"schemaVersion":1,"id":"exactmod","depends":{"minecraft":"26.1","fabricloader":">=0.18.5"}})");
    const auto exactHint=infer(QList<Evidence>{apiPatch,exactOld});
    if(!exactHint || exactHint->game!="26.1" || candidateBuild(*exactHint)!="0.18.5") return 9;
    const Evidence forge{Evidence::Forge,{},{},{},{},{"[1.20.1,1.21)"},{"[47.4.0,48)"}};
    const Evidence nextForge{Evidence::Forge,{},{},{},{},{"[1.20.1]"},{"[47.4.13,)"}};
    const auto forgeHint=infer(QList<Evidence>{forge,nextForge},"1.20.1");
    if(!forgeHint || forgeHint->loader!="Forge" || forgeHint->game!="1.20.1" ||
       candidateBuild(*forgeHint)!="47.4.13" || acceptsBuild(*forgeHint,"48.0.0") ||
       infer(QList<Evidence>{forge},"1.21") || infer(QList<Evidence>{forge,api},"1.20.1") ||
       infer(QList<Evidence>{forge})) return 10;
    // Legacy Fabric versions retain SemVer build labels in dependency constraints.
    const auto historical=fabricMetadata(R"({"schemaVersion":1,"id":"legacy-fog","depends":{"minecraft":"~1.16.4","fabricloader":">=0.10.6+build.214"}})");
    const auto exactHistorical=fabricMetadata(R"({"schemaVersion":1,"id":"legacy-render","depends":{"minecraft":"=1.16.5+release.1","fabricloader":">=0.7.8+build.189"}})");
    const auto historicalHint=infer(QList<Evidence>{historical,exactHistorical});
    bool badBuildAccepted=false;
    expression("0.10.6",">=0.10.6+build..214",&badBuildAccepted);
    if(!historicalHint || historicalHint->game!="1.16.5" || historicalHint->loader!="Fabric" ||
       candidateBuild(*historicalHint)!="0.10.6" || !acceptsBuild(*historicalHint,"0.10.6") ||
       acceptsBuild(*historicalHint,"0.10.5") || badBuildAccepted ||
       !expression("0.10.6","=0.10.6+build-214") || expression("0.10.7","=0.10.6+build-214")) return 11;
    const auto withLegacyByte=[](QByteArray text){
        return text.replace('@',char(0xe9));
    };
    const auto legacyContact=fabricMetadata(withLegacyByte(R"({"schemaVersion":1,"id":"legacy-a","version":"1.0","contact":{"homepage":"https://example.invalid/@old"},"depends":{"minecraft":"1.16.5","fabricloader":">=0.15.0"}})"));
    const auto badDependency=fabricMetadata(withLegacyByte(R"({"schemaVersion":1,"id":"legacy-b","depends":{"minecr@ft":"1.16.5","fabricloader":">=0.15.0"}})"));
    const auto badEnv=fabricMetadata(withLegacyByte(R"({"schemaVersion":1,"id":"legacy-c","environment":"s@rver","depends":{"minecraft":"1.16.5"}})"));
    const auto badKey=fabricMetadata(withLegacyByte(R"({"schemaVersion":1,"id":"legacy-d","d@pends":{"minecraft":"1.16.5"}})"));
    if(legacyContact.status!=Evidence::Fabric || legacyContact.gameAnchor!="1.16.5" ||
       badDependency.status!=Evidence::Conflict || badEnv.status!=Evidence::Conflict ||
       badKey.status!=Evidence::Conflict) return 13;
    const auto a=app.arguments();
    if(a.size()==4) {
        QFile f(a[1]);WorldZip::Layout layout;ContentTransfer task;
        if(!f.open(QIODevice::ReadOnly) || !WorldZip::inspect(f,layout,task,false)) return 5;
        const auto real=infer(f,layout,a[2],a[3]=="bare",task);
        if(!real) return 6;
        std::printf("Fabric metadata: Minecraft %s loader %s lower bound %s\n",qPrintable(real->game),
                    qPrintable(real->loader),qPrintable(candidateBuild(*real)));
    }
    return 0;
}