#pragma once
#include "packexternalimport.h"
#include "jarfixture.h"
#include "officialclientmetadata.h"
#include <cstdio>

namespace ImportMatrix {
struct Loader {
    QString name,prism,modrinth,curse;
    QList<QPair<QString,QString>> versions;
};
inline QByteArray zip(const QList<QPair<QByteArray,QByteArray>> &entries,bool badCrc) {
    using namespace PackShareZip;
    QByteArray body,dir;
    for(qsizetype i=0;i<entries.size();++i) {
        const auto &[name,data]=entries.at(i);
        const quint32 crc=crc32(0,reinterpret_cast<const Bytef *>(data.constData()),data.size());
        Item x{name,quint32(body.size()),quint32(data.size()),quint32(crc^(badCrc && i==entries.size()-1 ? 1u : 0u))};
        body+=local(x)+data;
        dir+=central(x);
    }
    const auto offset=body.size();
    body+=dir;
    put32(body,0x06054b50);put16(body,0);put16(body,0);put16(body,entries.size());put16(body,entries.size());
    put32(body,dir.size());put32(body,offset);put16(body,0);
    return body;
}
inline int versionProfileFixtures(const QString &root) {
    const auto test=[&](const QString &title,const QList<QPair<QByteArray,QByteArray>> &entries,
                        const QString &format,const LocalPackArchive::Selection &expected,
                        const QString &payload,const LocalPackArchive::Selection &manual={}) {
        const auto path=QDir(root).filePath(title+".zip");
        if(!JarFixture::put(path,zip(entries,false))) return false;
        ContentTransfer meter;
        const auto preview=PackExternalImport::read(root,path,{}, {},meter,0,true);
        if(!preview.error.isEmpty() || preview.format!=format || preview.fingerprint.isEmpty() || preview.embedded!=1)
            return false;
        if(format=="VersionProfile" && (preview.game!=expected.game || preview.loader!=expected.loader ||
                                        preview.build!=expected.build)) return false;
        ContentTransfer extract;
        const auto result=PackExternalImport::read(root,path,{}, {},extract,0,false,preview.fingerprint,{},manual);
        return result.error.isEmpty() && result.stage && result.game==expected.game && result.loader==expected.loader &&
            result.build==expected.build &&
            JarFixture::readFile(result.stage->filePath("instance/game/"+payload))=="jar" &&
            !QFileInfo::exists(result.stage->filePath("instance/game/versions"));
    };
    const QList<QStringList> pinned{{"1.18.2","Fabric","net.fabricmc:fabric-loader","0.13.3","0.13.3"},
        {"1.20.1","Quilt","org.quiltmc:quilt-loader","0.28.1","0.28.1"},
        {"1.20.1","Forge","net.minecraftforge:forge","1.20.1-47.4.13","1.20.1-47.4.13"},
        {"1.21.1","NeoForge","net.neoforged:neoforge","21.1.168","21.1.168"}};
    for(const auto &row:pinned) {
        const auto &game=row[0];
        const auto name=row[1].toLower()+"-pinned";
        const QByteArray versionPath="wrapper/.minecraft/versions/"+name.toUtf8()+"/"+name.toUtf8()+".json";
        const auto json=QJsonDocument(QJsonObject{{"id",name},{"inheritsFrom",game},{"mainClass","must.not.be.used"},
            {"libraries",QJsonArray{QJsonObject{{"name",row[2]+":"+row[3]},{"url","https://invalid.invalid/"}}}}}).toJson();
        if(!test(name,{{versionPath,json},{"wrapper/.minecraft/mods/mod.jar","jar"}},
                 "VersionProfile",{game,row[1],row[4]},"mods/mod.jar")) return 44;
    }
    const LocalPackArchive::Selection mods{"26.1","Fabric","0.19.3"};
    if(!test("bare-mods",{{"mod.jar","jar"},{"README.txt","notes"}},"ModsZip",mods,"mods/mod.jar",mods)) return 45;
    const auto path=QDir(root).filePath("bare-mods.zip");
    ContentTransfer inspect,rejected;
    const auto preview=PackExternalImport::read(root,path,{}, {},inspect,0,true);
    if(PackExternalImport::read(root,path,{}, {},rejected,0,false,preview.fingerprint,{},{"26.1","Vanilla",{}}).error.isEmpty())
        return 46;
    if(!test("wrapped-forge",{{"wrapper/Client/mods/mod.jar","jar"},
                 {"wrapper/Installer/forge-1.12.2-14.23.5.2860-installer.jar","never-execute-this"}},
            "VersionProfile",{"1.12.2","Forge","1.12.2-14.23.5.2860"},"mods/mod.jar")) return 47;
    const auto server=QDir(root).filePath("wrapped-server.zip");
    if(!JarFixture::put(server,zip({{"wrapper/mods/a.jar","fixture"},
        {"wrapper/run.bat","ignored"},{"wrapper/user_jvm_args.txt","ignored"},
        {"wrapper/libraries/net/minecraftforge/forge/1.20.1-47.4.13/win_args.txt","ignored"}},false))) return 56;
    ContentTransfer serverPreview;
    const auto serverResult=PackExternalImport::read(root,server,{}, {},serverPreview,0,true);
    if(!serverResult.error.contains(QStringLiteral("серверный архив")) || serverResult.stage) return 57;
    const auto deep=QDir(root).filePath("ambiguous-deep.zip");
    if(!JarFixture::put(deep,zip({{"wrapper/One/mods/one.jar","a"},{"wrapper/Two/mods/two.jar","b"}},false))) return 48;
    ContentTransfer ambiguous;
    if(PackExternalImport::read(root,deep,{}, {},ambiguous,0,true).error.isEmpty()) return 49;
    const auto runtime=QDir(root).filePath("metadata-runtime");
    const auto file=QDir(runtime).filePath("versions/26.2/26.2.json");
    const QByteArray stale=R"({"id":"26.2","type":"release","changed":true})",
        official=R"({"id":"26.2","type":"release","changed":false})";
    if(!QDir().mkpath(QFileInfo(file).absolutePath()) || !JarFixture::put(file,stale)) return 50;
    ContentTransfer metadata;
    if(OfficialClientMetadata::restore(runtime,"26.2",official,metadata)!=OfficialClientMetadata::Repair::Restored ||
       JarFixture::readFile(file)!=official ||
       OfficialClientMetadata::restore(runtime,"26.2",official,metadata)!=OfficialClientMetadata::Repair::NoChange ||
       OfficialClientMetadata::restore(runtime,"26.2",R"({"id":"1.0","type":"release"})",metadata)
           !=OfficialClientMetadata::Repair::Unavailable || JarFixture::readFile(file)!=official) return 51;
    metadata.cancel();
    if(OfficialClientMetadata::restore(runtime,"26.2",stale,metadata)!=OfficialClientMetadata::Repair::Unavailable ||
       JarFixture::readFile(file)!=official) return 52;
    // Removing the extra checkbox for a local drop must not extend trust
    // to other mirrors, signed-in URLs, or external invitations.
    const std::array<QStringList,5> linkLists{
        QStringList{"https://cdn.modrinth.com/data/Pack0001/versions/Ver00001/mod.jar"},
        QStringList{"https://cdn.modrinth.com/data/Pack0001/versions/1.1.1%2B1.17/mod.jar",
                    "https://github.com/example/releases/download/one/mod.jar"},
        QStringList{"https://cdn.modrinth.com/data/Pack0001/versions/Ver00001/mod.jar?token=redacted"},
        QStringList{"https://cdn.modrinth.com/data/Pack0001/versions/mc1.19.1-1.1.1/mod.jar"},
        QStringList{"https://cdn.modrinth.com/data/Pack0001/versions/Ver00001/mixed%2Fmod.jar"}
    };
    for(int i=0;i<int(linkLists.size());++i) {
        const auto pkg=QDir(root).filePath("mirror-policy-"+QString::number(i)+".mrpack");
        QJsonArray urls;
        for(const auto &url:linkLists[i]) urls.append(url);
        const QByteArray requiredData(64,char('a'+i));
        const auto item=QJsonObject{{"path","mods/remote.jar"},{"fileSize",64},
            {"hashes",QJsonObject{{"sha512",QString::fromLatin1(QCryptographicHash::hash(requiredData,QCryptographicHash::Sha512).toHex())}}},{"downloads",urls}};
        const auto index=QJsonDocument(QJsonObject{{"formatVersion",1},{"game","minecraft"},{"versionId","1"},
            {"name","CDN fixture"},{"dependencies",QJsonObject{{"minecraft","1.20.1"},{"fabric-loader","0.17.0"}}},
            {"files",QJsonArray{item}}}).toJson();
        if(!JarFixture::put(pkg,zip({{"modrinth.index.json",index}},false))) return 53;
        ContentTransfer probe;
        const auto result=PackExternalImport::read(root,pkg,{}, {},probe,1,true);
        const bool authorized=i==0 || i==1 || i==3;
        if(!result.error.isEmpty() || result.pending!=1 || result.officialModrinthDownloads!=authorized) return 54;
        int seen=0;
        const ContentDownload::Source stub=[&](const QUrl &url,qint64 bytes,QIODevice &sink,ContentTransfer &) {
            ++seen;
            return MrpackFiles::officialArtifact(url) && bytes==requiredData.size() &&
                sink.write(requiredData)==requiredData.size();
        };
        ContentTransfer stage;
        const auto downloaded=PackExternalImport::read(root,pkg,{}, {},stage,1,false,result.fingerprint,stub,{},{},true);
        if(!authorized ? (downloaded.error.isEmpty() || seen!=0) : (!downloaded.error.isEmpty() || seen!=1 || !downloaded.stage)) {
            std::fprintf(stderr,"mirror case %d: calls=%d allowed=%d stage=%d error=%s\n",i,seen,int(result.officialModrinthDownloads),int(bool(downloaded.stage)),qUtf8Printable(downloaded.error));
            return 55;
        }
    }
    return 0;
}
inline int run(const QString &reportPath={}) {
    const QList<Loader> loaders={
        {"Vanilla",{},{},{},{{"1.8.9",{}},{"1.12.2",{}},{"1.16.5",{}},{"1.18.2",{}},{"1.20.1",{}},{"1.21.1",{}},{"1.21.11",{}},{"26.2",{}}}},
        {"Fabric","net.fabricmc.fabric-loader","fabric-loader","fabric-",{{"1.14.4","0.14.25"},{"1.16.5","0.15.11"},{"1.18.2","0.16.10"},{"1.19.2","0.16.14"},{"1.20.1","0.16.10"},{"1.21.1","0.16.14"},{"1.21.11","0.18.4"},{"26.2","0.20.1"}}},
        {"Quilt","org.quiltmc.quilt-loader","quilt-loader","quilt-",{{"1.18.2","0.20.2"},{"1.19.2","0.23.1"},{"1.19.4","0.24.0"},{"1.20.1","0.26.4"},{"1.20.1","0.28.1"},{"1.20.4","0.26.4"},{"1.21.1","0.27.1"},{"1.21.1","0.28.1"}}},
        {"Forge","net.minecraftforge","forge","forge-",{{"1.7.10","10.13.4.1614"},{"1.12.2","14.23.5.2860"},{"1.16.5","36.2.39"},{"1.18.2","40.2.0"},{"1.20.1","47.3.0"},{"1.20.1","47.4.0"},{"1.20.1","47.4.6"},{"1.20.1","47.4.13"}}},
        {"NeoForge","net.neoforged","neoforge","neoforge-",{{"1.20.1","47.1.106"},{"1.20.4","20.4.237"},{"1.20.6","20.6.138"},{"1.21.1","21.1.65"},{"1.21.1","21.1.133"},{"1.21.1","21.1.168"},{"1.21.1","21.1.209"},{"1.21.4","21.4.147"}}}
    };
    const QStringList formats{"Prism-flat","Prism-backup","LocalZip","Modrinth","CurseForge"};
    const QStringList scenarios{"clean-import","mixed-content","duplicate-name","bad-crc","changed-archive"};
    QTemporaryDir tmp;
    if(!tmp.isValid()) return 40;
    const auto root=QFileInfo(tmp.path()).canonicalFilePath();
    if(root.isEmpty()) return 41;
    if(const int outcome=versionProfileFixtures(root)) return outcome;
    QByteArray report="id\tloader\tminecraft\tloader_version\tformat\tscenario\tresult\n";
    int total=0,passed=0,stageAccepted=0,stageRejected=0;
    for(const auto &loader:loaders) {
        for(const auto &[game,version]:loader.versions) for(int format=0;format<formats.size();++format) for(int mode=0;mode<scenarios.size();++mode) {
            const auto code=QString::number(++total), title="QA-Pack-"+code;
            const auto path=QDir(root).filePath(title+(format==3?".mrpack":".zip"));
            const QByteArray unique="pack-"+code.toUtf8();
            using Pair=QPair<QByteArray,QByteArray>;
            QList<Pair> entries;
            QByteArray prefix;
            QString expectedFormat;
            LocalPackArchive::Selection manual;
            if(format<=1) {
                expectedFormat="Prism";
                const QByteArray parent=format==0?QByteArray{}:"OfflineBackup/instances/"+unique+"/";
                QJsonArray rows{QJsonObject{{"uid","net.minecraft"},{"version",game}}};
                if(!loader.prism.isEmpty()) rows.append(QJsonObject{{"uid",loader.prism},{"version",version}});
                entries.append({parent+"mmc-pack.json",QJsonDocument(QJsonObject{{"formatVersion",1},{"components",rows}}).toJson()});
                entries.append({parent+"instance.cfg","name="+title.toUtf8()+"\n"});
                prefix=parent+(format==0?"minecraft/":".Minecraft/");
            } else if(format==2) {
                expectedFormat="LocalZip";
                manual={game,loader.name,version};
                prefix=unique+"/.minecraft/";
            } else if(format==3) {
                expectedFormat="Modrinth"; prefix="overrides/";
                QJsonObject dep{{"minecraft",game}};
                if(!loader.modrinth.isEmpty()) dep.insert(loader.modrinth,version);
                entries.append({"modrinth.index.json",QJsonDocument(QJsonObject{{"formatVersion",1},{"game","minecraft"},
                    {"versionId","QA-"+code},{"name",title},{"dependencies",dep},{"files",QJsonArray{}}}).toJson()});
            } else {
                expectedFormat="CurseForge"; prefix="overrides/";
                QJsonArray mods;
                if(!loader.curse.isEmpty()) mods.append(QJsonObject{{"id",loader.curse+version},{"primary",true}});
                entries.append({"manifest.json",QJsonDocument(QJsonObject{{"manifestVersion",1},{"manifestType","minecraftModpack"},
                    {"name",title},{"version","QA-"+code},{"files",QJsonArray{}},
                    {"minecraft",QJsonObject{{"version",game},{"modLoaders",mods}}}}).toJson()});
            }
            const auto config="config/"+unique+".cfg";
            const auto assets="resourcepacks/"+unique+".zip";
            const auto resource=JarFixture::jar(unique,"pack.mcmeta",true);
            if(mode==1) entries.append({prefix+assets,resource});
            entries.append({prefix+config,unique});
            ContentTransfer inspect;
            QString reason;
            if(!JarFixture::put(path,zip(entries,mode==3))) reason="write";
            const auto preview=PackExternalImport::read(root,path,{}, {},inspect,0,true);
            if(reason.isEmpty() && (!preview.error.isEmpty() || preview.format!=expectedFormat || preview.name!=title ||
                preview.fingerprint.isEmpty() || (format!=2 && (preview.game!=game || preview.loader!=loader.name))))
                reason="preview: "+preview.error;
            if(reason.isEmpty() && mode==4) {
                QFile altered(path);
                if(!altered.open(QIODevice::WriteOnly|QIODevice::Append) || altered.write("x",1)!=1 || !altered.flush()) reason="change";
            }
            ContentTransfer extract;
            const QSet<QString> existing=mode==2?QSet<QString>{WorldZip::portableKey(title)}:QSet<QString>{};
            if(reason.isEmpty()) {
                const auto stage=PackExternalImport::read(root,path,{},existing,extract,0,false,preview.fingerprint,{},manual);
                if(mode<2) {
                    // All archive readers store the same canonical coordinate for legacy Forge-style builds.
                    const auto build=(loader.name=="Forge" || (loader.name=="NeoForge" && game=="1.20.1"))?
                                     game+"-"+version:version;
                    if(!stage.error.isEmpty() || !stage.stage || stage.game!=game || stage.loader!=loader.name || stage.build!=build ||
                       JarFixture::readFile(stage.stage->filePath("instance/game/"+QString::fromLatin1(config)))!=unique ||
                       (mode==1 && JarFixture::readFile(stage.stage->filePath("instance/game/"+QString::fromLatin1(assets)))!=resource))
                        reason="extract: "+stage.error;
                    else ++stageAccepted;
                } else if(stage.error.isEmpty() || stage.stage) reason="unexpectedly staged";
                else ++stageRejected;
            }
            if(reason.isEmpty()) ++passed;
            else std::fprintf(stderr,"FAIL %d %s %s %s %s: %s\n",total,qUtf8Printable(loader.name),qUtf8Printable(game),qUtf8Printable(formats[format]),qUtf8Printable(scenarios[mode]),qUtf8Printable(reason));
            report+=(QStringList{code,loader.name,game,version,formats[format],scenarios[mode],reason.isEmpty()?"PASS":reason.simplified()}.join('\t')+'\n').toUtf8();
        }
        std::printf("%s: %d/%d import checks so far\n",qUtf8Printable(loader.name),passed,total);
        std::fflush(stdout);
    }
    if(!reportPath.isEmpty() && !JarFixture::put(reportPath,report)) return 42;
    std::printf("Archive matrix: %d/%d; staged %d; blocked %d; actual game launches 0\n",passed,total,stageAccepted,stageRejected);
    return total==1000 && passed==total && stageAccepted==400 && stageRejected==600?0:43;
}
}