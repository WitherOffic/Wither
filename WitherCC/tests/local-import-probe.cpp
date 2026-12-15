#include "packexternalimport.h"
#include "jarfixture.h"
#include "pack-import-matrix.h"
#include <QCoreApplication>
#include <QJsonObject>
#include <QJsonDocument>
#include <cstdio>

namespace {
int prismBackupFixture() {
    using namespace PackShareZip;
    QTemporaryDir lab;
    if(!lab.isValid()) return 20;
    const auto makeArchive=[](bool duplicate) {
        QByteArray data, directory;
        int count=0;
        const auto add=[&](const QByteArray &name,const QByteArray &bytes) {
            Item entry{name,quint32(data.size()),quint32(bytes.size()),quint32(crc32(0,
                reinterpret_cast<const Bytef *>(bytes.constData()),bytes.size()))};
            data+=local(entry)+bytes; directory+=central(entry); ++count;
        };
        const auto pack=[&](const QByteArray &root) {
            add(root+"mmc-pack.json",R"({"formatVersion":1,"components":[{"uid":"net.minecraft","version":"1.20.1"},{"uid":"net.fabricmc.fabric-loader","version":"0.16.10"}]})");
            add(root+"instance.cfg","name=Nested Prism\n");
            add(root+".Minecraft/config/pack.json","{}");
            add(root+".Minecraft/saves/World/level.dat","world");
            add(root+".Minecraft/launcher_profiles.json","ignored");
        };
        pack("Backup/instances/Fabric/");
        if(duplicate) pack("Other/instances/Fabric/");
        const auto offset=data.size();
        data+=directory;
        put32(data,0x06054b50);put16(data,0);put16(data,0);put16(data,count);put16(data,count);
        put32(data,directory.size());put32(data,offset);put16(data,0);
        return data;
    };
    const auto archive=lab.filePath("backup.zip"), many=lab.filePath("two-packs.zip");
    if(!JarFixture::put(archive,makeArchive(false)) || !JarFixture::put(many,makeArchive(true))) return 21;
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
    return 0;
}
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    if((args.size()==2 || args.size()==3) && args.at(1)=="--import-matrix-fixture")
        return ImportMatrix::run(args.value(2));
    if(args.size()==2 && args.at(1)=="--prism-backup-fixture") return prismBackupFixture();
    if(args.size()!=2 && args.size()!=3 && args.size()!=6) return 2;
    const auto path=QFileInfo(args.at(1)).absoluteFilePath();
    QTemporaryDir library;
    if(!library.isValid()) return 3;
    ContentTransfer content;
    auto first=PackExternalImport::read(library.path(),path,{}, {},content,0,true);
    auto print=[](const PackShareImport::Prepared &r) {
        const auto json=QJsonDocument(QJsonObject{{"error",r.error},{"format",r.format},{"name",r.name},
            {"game",r.game},{"loader",r.loader},{"build",r.build},{"files",r.embedded}}).toJson(QJsonDocument::Compact);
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