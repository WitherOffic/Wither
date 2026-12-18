#include "packexternalimport.h"
#include "jarfixture.h"
#include "pack-import-matrix.h"
#include <QCoreApplication>
#include <QJsonObject>
#include <QJsonDocument>
#include <cstdio>

namespace {
int optionalClosure() {
    using namespace JarFixture;
    QTemporaryDir root;
    if(!root.isValid()) return 20;
    const auto normal=jar(R"({"schemaVersion":1,"id":"gameplay","version":"1.0.0","depends":{"shared_api":">=1.2.0"}})");
    const auto conflicting=jar(R"({"schemaVersion":1,"id":"gameplay","version":"1.0.0","depends":{"shared_api":">=1.2.0"},"breaks":{"base_api":"*"}})");
    const auto satisfied=jar(R"({"schemaVersion":1,"id":"gameplay","version":"1.0.0","depends":{"minecraft":"*"}})");
    const auto good=jar(R"({"schemaVersion":1,"id":"base_api","version":"1.2.0+build.5","provides":["shared_api"],"depends":{"minecraft":">=1.19.3- <1.19.4-","fabricloader":">=0.14.10","java":">=17"}})");
    const auto old=jar(R"({"schemaVersion":1,"id":"base_api","version":"1.1.0","provides":["shared_api"]})");
    const auto extra=jar(R"({"schemaVersion":1,"id":"extra_mod","version":"2.0.0"})");
    const auto missing=jar(R"({"schemaVersion":1,"id":"base_api","version":"1.2.0","provides":["shared_api"],"depends":{"nonexistent_dep":"*"}})");
    for(int test=0;test<13;++test) {
        QJsonArray rows;
        const auto primary=test==3?conflicting:test==4?satisfied:normal;
        const auto candidate=test==1?old:test==8?missing:good;
        const QString urlRoot="https://cdn.modrinth.com/data/ABcd0123/versions/release/";
        const auto row=[&](const QString &file,const QByteArray &data,const QString &policy,const QString &url) {
            rows.append(QJsonObject{{"path","mods/"+file},{"fileSize",data.size()},{"downloads",QJsonArray{url}},
                {"env",QJsonObject{{"client",policy}}},{"hashes",QJsonObject{{"sha512",QString::fromLatin1(sha(data).toHex())}}}});
        };
        row("main.jar",primary,"required",urlRoot+"main.jar");
        row("dep.jar",candidate,test==5?"unsupported":"optional",test==6?"https://github.com/untrusted/dep.jar":urlRoot+"dep.jar");
        row("extra.jar",extra,"optional",urlRoot+"extra.jar");
        if(test==2) row("another.jar",good,"optional",urlRoot+"another.jar");
        if(test==10) row("DEP.jar",candidate,"unsupported",urlRoot+"other.jar");
        const QJsonObject manifest{{"formatVersion",1},{"name","Optional fixture"},{"game","minecraft"},{"versionId","r1"},
            {"dependencies",QJsonObject{{"minecraft","1.19.3"},{"fabric-loader","0.14.17"}}},{"files",rows}};
        const auto archivePath=root.filePath("test-"+QString::number(test)+".mrpack");
        const auto encoded=jar(QJsonDocument(manifest).toJson(),"modrinth.index.json");
        if(!put(archivePath,encoded)) return 21;
        int unexpected=0, optional=0, prompts=0;
        const auto source=[&](const QUrl &url,qint64 size,QIODevice &out,ContentTransfer &) {
            if(url.host()!="cdn.modrinth.com") {++unexpected; return false;}
            const auto leaf=url.fileName();
            if(leaf=="main.jar") return out.write(primary)==size;
            ++optional;
            if(prompts!=1) {++unexpected; return false;}
            if(leaf=="dep.jar") return out.write(test==7?QByteArray(candidate.size(),'!'):candidate)==size;
            if(leaf=="extra.jar") return out.write(extra)==size;
            if(leaf=="another.jar") return out.write(good)==size;
            ++unexpected;return false;
        };
        const auto work=root.filePath("work-"+QString::number(test));
        if(!QDir().mkpath(work)) return 22;
        ContentTransfer meter;
        const auto fingerprint=QCryptographicHash::hash(encoded,QCryptographicHash::Sha256).toHex();
        PackExternalImport::DependencyConsent consent;
        if(test!=12) consent=[&](const QString &name,const QStringList &missingIds) {
            ++prompts;
            if(optional || name!=QStringLiteral("Optional fixture") || missingIds!=QStringList{"shared_api"})
                ++unexpected;
            return test!=11;
        };
        const auto result=PackExternalImport::read(work,archivePath,{}, {},meter,1,false,fingerprint,source,{}, {},test!=9,consent);
        if(!result.error.isEmpty() || !result.stage || unexpected) return 30+test;
        const auto base=result.stage->filePath("instance/game/mods/");
        const auto receiptPath=result.stage->filePath("instance/import-verified.json");
        const auto receipts=QJsonDocument::fromJson(readFile(receiptPath)).object().value("Files").toObject();
        if(readFile(base+"main.jar")!=primary || QFileInfo::exists(base+"extra.jar") || QFileInfo::exists(base+"another.jar") ||
           QFileInfo::exists(base+"dep.jar")!=(test==0) || receipts.contains("mods/dep.jar")!=(test==0)) return 50+test;
        if(test==0 && readFile(base+"dep.jar")!=good) return 62;
        const bool promptExpected=test!=4 && test!=9 && test!=12;
        if(prompts!=int(promptExpected) || ((!promptExpected || test==11) && optional)) return 63+test;
    }
    return 0;
}


int mrpackLegacyPathFixture() {
    using MrpackFiles::canonicalClientPath;
    using MrpackFiles::officialArtifact;
    const auto valid=[](const QString &url){return officialArtifact(QUrl(url,QUrl::StrictMode));};
    if(!valid("https://cdn.modrinth.com/data/OVuFYfre/versions/example12/mod.jar") ||
       !valid("https://cdn.modrinth.com//data/OVuFYfre/versions/0.5%2B1.17/mod.jar") ||
       !valid("https://cdn.modrinth.com/data/H8CaAYZC/versions/Starlight%201.0.0%201.17.x/mod.jar") ||
       valid("https://cdn.modrinth.com/data/H8CaAYZC/versions/%20test/mod.jar") ||
       valid("https://cdn.modrinth.com/data/H8CaAYZC/versions/test%20/mod.jar") ||
       valid("https://cdn.modrinth.com/data/H8CaAYZC/versions/test%2fother/mod.jar") ||
       valid("https://cdn.modrinth.com///data/OVuFYfre/versions/example12/mod.jar") ||
       valid("https://cdn.modrinth.com/%2Fdata/OVuFYfre/versions/example12/mod.jar") ||
       valid("https://cdn.modrinth.com//data/OVuFYfre//versions/example12/mod.jar") ||
       valid("https://cdn.modrinth.com//data/OVuFYfre/versions/example12/mod.jar?token=other") ||
       valid("https://cdn.modrinth.com@invalid.example//data/OVuFYfre/versions/example12/mod.jar")) return 28;
    if(canonicalClientPath(R"(mods\\common.jar)")!="mods/common.jar" ||
       canonicalClientPath(R"(mods\common.jar)")!="mods/common.jar" ||
       canonicalClientPath("mods/common.jar")!="mods/common.jar" ||
       canonicalClientPath(R"(mods\\folder\common.jar)")!="" ||
       canonicalClientPath(R"(mods\\..\common.jar)")!="" ||
       canonicalClientPath(R"(\mods\common.jar)")!="" ||
       canonicalClientPath(R"(config\common.jar)")!="" ||
       canonicalClientPath(R"(mods\\common.txt)")!="" ||
       canonicalClientPath(R"(mods\\\common.jar)")!="") return 29;
    return 0;
}
int prismBackupFixture() {
    using namespace PackShareZip;
    QTemporaryDir lab;
    if(!lab.isValid()) return 20;
    const auto makeArchive=[](int kind) {
        QByteArray data, directory;
        int count=0;
        const auto add=[&](const QByteArray &name,const QByteArray &bytes) {
            Item entry{name,quint32(data.size()),quint32(bytes.size()),quint32(crc32(0,
                reinterpret_cast<const Bytef *>(bytes.constData()),bytes.size()))};
            data+=local(entry)+bytes; directory+=central(entry); ++count;
        };
        const auto pack=[&](const QByteArray &root) {
            add(root+"mmc-pack.json",R"({"formatVersion":1,"components":[{"uid":"net.minecraft","version":"1.20.1"},{"uid":"net.fabricmc.fabric-loader","version":"0.16.10"}]})");
            if(kind>=2) {
                add(root+"instance.cfg","name=Nested Prism\nPreLaunchCommand=test-only packwiz-installer-bootstrap.jar\n");
                add(root+".Minecraft/packwiz-installer-bootstrap.jar","not executable QA fixture");
                if(kind==3) add(root+".Minecraft/mods/already-installed.jar","local fixture mod");
            } else add(root+"instance.cfg","name=Nested Prism\n");
            add(root+".Minecraft/config/pack.json","{}");
            add(root+".Minecraft/saves/World/level.dat","world");
            add(root+".Minecraft/launcher_profiles.json","ignored");
        };
        pack("Backup/instances/Fabric/");
        if(kind==1) pack("Other/instances/Fabric/");
        const auto offset=data.size();
        data+=directory;
        put32(data,0x06054b50);put16(data,0);put16(data,0);put16(data,count);put16(data,count);
        put32(data,directory.size());put32(data,offset);put16(data,0);
        return data;
    };
    const auto archive=lab.filePath("backup.zip"), many=lab.filePath("two-packs.zip");
    if(!JarFixture::put(archive,makeArchive(0)) || !JarFixture::put(many,makeArchive(1))) return 21;
    ContentTransfer inspect;
    const auto preview=PackExternalImport::read(lab.path(),archive,{}, {},inspect,0,true);
    if(!preview.error.isEmpty() || preview.format!="Prism" || preview.name!="Nested Prism" ||
       preview.game!="1.20.1" || preview.loader!="Fabric" || preview.build!="0.16.10" ||
       preview.embedded!=2 || preview.fingerprint.isEmpty()) return 22;
    ContentTransfer extract;
    const auto imported=PackExternalImport::read(lab.path(),archive,{}, {},extract,0,false,preview.fingerprint);
    if(!imported.error.isEmpty() || !imported.stage || imported.embedded!=2 ||
       JarFixture::readFile(imported.stage->filePath("instance/game/saves/World/level.dat"))!="world" ||
       QFileInfo::exists(imported.stage->filePath("instance/game/launcher_profiles.json"))) return 23;
    ContentTransfer separate;
    if(PackExternalImport::read(lab.path(),many,{}, {},separate,0,true).error.isEmpty()) return 24;
    const auto installerOnly=lab.filePath("packwiz-only.zip"), snapshot=lab.filePath("packwiz-snapshot.zip");
    if(!JarFixture::put(installerOnly,makeArchive(2)) || !JarFixture::put(snapshot,makeArchive(3))) return 25;
    ContentTransfer hook;
    if(!PackExternalImport::read(lab.path(),installerOnly,{}, {},hook,0,true).error.contains(QStringLiteral("Packwiz"))) return 26;
    ContentTransfer importedSnapshot;
    const auto kept=PackExternalImport::read(lab.path(),snapshot,{}, {},importedSnapshot,0,false);
    if(!kept.error.isEmpty() || !kept.stage || kept.format!="Prism" || kept.embedded!=3 ||
       !QFileInfo::exists(kept.stage->filePath("instance/game/mods/already-installed.jar")) ||
       QFileInfo::exists(kept.stage->filePath("instance/game/packwiz-installer-bootstrap.jar"))) return 27;
    return 0;
}
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    if((args.size()==2 || args.size()==3) && args.at(1)=="--import-matrix-fixture")
        return ImportMatrix::run(args.value(2));
    if(args.size()==2 && args.at(1)=="--prism-backup-fixture") return prismBackupFixture();
    if(args.size()==2 && args.at(1)=="--mrpack-optional-fixture") return optionalClosure();
    if(args.size()==2 && args.at(1)=="--mrpack-legacy-path-fixture") return mrpackLegacyPathFixture();
    if(args.size()!=2 && args.size()!=3 && args.size()!=6) return 2;
    const auto path=QFileInfo(args.at(1)).absoluteFilePath();
    QTemporaryDir library;
    if(!library.isValid()) return 3;
    ContentTransfer content;
    auto first=PackExternalImport::read(library.path(),path,{}, {},content,0,true);
    auto print=[](const PackShareImport::Prepared &r) {
        const auto json=QJsonDocument(QJsonObject{{"error",r.error},{"format",r.format},{"name",r.name},
            {"game",r.game},{"loader",r.loader},{"build",r.build},{"files",r.embedded},{"pending",r.pending},{"officialDownloads",r.officialModrinthDownloads}}).toJson(QJsonDocument::Compact);
        std::puts(json.constData());
    };
    print(first);
    if(!first.error.isEmpty()) return 4;
    if(args.size()==2) return 0;
    LocalPackArchive::Selection manual;
    if(args.size()==6) manual={args.at(3),args.at(4),args.at(5)};
    ContentTransfer second;
    const auto staged=PackExternalImport::read(library.path(),path,{}, {},second,0,false,first.fingerprint,{},manual);
    print(staged);
    if(!staged.error.isEmpty() || !staged.stage || !staged.stage->isValid() || staged.embedded!=first.embedded) return 5;
    const auto game=staged.stage->filePath("instance/game");
    QDirIterator entries(game,QDir::Files|QDir::Hidden,QDirIterator::Subdirectories);
    int count=0;
    while(entries.hasNext()) {entries.next(); ++count;}
    if(count!=staged.embedded || QFileInfo::exists(QDir(game).filePath("launcher_profiles.json"))) return 6;
    std::printf("Verified CRC/extraction and isolated %d files. No game executed.\n",count);
    return 0;
}