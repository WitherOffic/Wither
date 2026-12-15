#pragma once
#include "packexternalimport.h"
#include "jarfixture.h"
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