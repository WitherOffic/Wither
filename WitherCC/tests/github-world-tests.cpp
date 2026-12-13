#include "../src/packmodgraph.h"
#include "../src/packmodinstall.h"
#include "../src/modrinthcontent.h"
#include "../src/packmodreview.h"
#include <cstring>
#include "../src/packcontentfiles.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cstdio>

namespace {
class FixtureReply final : public QNetworkReply {
    QByteArray bytes_;
    qsizetype start_=0;
public:
    FixtureReply(const QNetworkRequest &req,int status,QByteArray bytes,const QUrl &next,QObject *parent)
        :QNetworkReply(parent),bytes_(std::move(bytes)) {
        setRequest(req); setUrl(req.url());
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute,status);
        if(!next.isEmpty()) setAttribute(QNetworkRequest::RedirectionTargetAttribute,next);
        open(QIODevice::ReadOnly|QIODevice::Unbuffered);
        QTimer::singleShot(5,this,[this]{
            if(isFinished()) return;
            emit readyRead();
            if(isFinished()) return;
            setFinished(true);
            emit finished();
        });
    }
    void abort() override {
        if(isFinished()) return;
        setError(QNetworkReply::OperationCanceledError,QStringLiteral("Cancelled"));
        setFinished(true); emit finished();
    }
    qint64 bytesAvailable() const override { return bytes_.size()-start_+QNetworkReply::bytesAvailable(); }
protected:
    qint64 readData(char *to,qint64 max) override {
        const auto n=qMin<qint64>(max,bytes_.size()-start_);
        if(n<=0) return -1;
        std::memcpy(to,bytes_.constData()+start_,n); start_+=n;
        return n;
    }
};
class FixtureNetwork final : public QNetworkAccessManager {
public:
    QByteArray project,metadata,body,searchBody;
    QUrl redirect{QStringLiteral("https://release-assets.githubusercontent.com/fixture")};
    int metadataStatus=200;
    int mediaStatus=200;
    QList<QUrl> requested;
    bool correctOptions=true;
protected:
    QNetworkReply *createRequest(Operation op,const QNetworkRequest &req,QIODevice *) override {
        requested.append(req.url());
        correctOptions=correctOptions && op==GetOperation &&
            req.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt()==QNetworkRequest::ManualRedirectPolicy &&
            req.attribute(QNetworkRequest::CookieSaveControlAttribute).toInt()==QNetworkRequest::Manual;
        if(req.url().host()==QStringLiteral("api.modrinth.com")) {
            correctOptions=correctOptions && req.rawHeader("Accept")=="application/json";
            return new FixtureReply(req,metadataStatus,req.url().path()=="/v2/search"?searchBody:req.url().path().contains("/version")?metadata:project,{},this);
        }
        if(req.url().host()==QStringLiteral("api.github.com")) return new FixtureReply(req,metadataStatus,metadata,{},this);
        if(req.url().host()==QStringLiteral("github.com")) return new FixtureReply(req,302,{},redirect,this);
        if(req.rawHeader("Accept").startsWith("image/")) return new FixtureReply(req,mediaStatus,body,mediaStatus==302?redirect:QUrl{},this);
        return new FixtureReply(req,200,body,{},this);
    }
};
}

static int liveWorldSmoke(const QString &url) {
    const auto link=GitHubWorld::parseLink(url);
    if(!link) return 50;
    QTemporaryDir root;
    if(!root.isValid()) return 51;
    const QString pack=QStringLiteral("04af5ff0-0d33-4bbb-bdf8-a430846b1d81");
    QNetworkAccessManager net;
    ContentTransfer transfer;
    const auto failure=GitHubWorld::downloadAndImport(net,*link,root.path(),pack,transfer);
    if(!failure.isEmpty()) {
        std::fprintf(stderr,"%s\n",failure.toUtf8().constData());
        return 52;
    }
    const auto saves=root.filePath("instances/"+pack+"/game/saves");
    const auto worlds=QDir(saves).entryList(QDir::Dirs|QDir::NoDotAndDotDot);
    if(worlds.size()!=1) return 53;
    const QFileInfo level(QDir(saves).filePath(worlds.first()+"/level.dat"));
    const auto verifiedVersion=LocalContentMetadata::dataVersion(QFileInfo(level.absolutePath()),std::atomic_bool(false));
    if(!level.isFile() || level.size()<=0 || verifiedVersion<=0) return 54;
    std::printf("Live GitHub: imported %s; level.dat=%lld bytes; DataVersion=%d\n",
        worlds.first().toUtf8().constData(),static_cast<long long>(level.size()),int(verifiedVersion));
    return 0;
}
static int modrinthChecks() {
    using namespace ModrinthContent;
    const auto link=parseLink(2,"https://modrinth.com/resourcepack/fixture-pack/versions");
    const auto shader=parseLink(3,"https://www.modrinth.com/shader/fixture-pack/version/v1.2%2Btest");
    if(!link || !shader || shader->version!="v1.2+test" ||
       !api("Abc12345",shader->version,"1.21.1").toEncoded().endsWith("/version/v1.2%2Btest") ||
       !api("Abc12345",{},"1.21.1").toEncoded().endsWith("?game_versions=%5B%221.21.1%22%5D") ||
       parseLink(3,"https://modrinth.com/resourcepack/fixture-pack") ||
       parseLink(2,"https://modrinth.com@elsewhere.invalid/resourcepack/fixture-pack") ||
       parseLink(2,"https://modrinth.com/resourcepack/fixture-pack/version/%2e%2e")) return 1;
    const auto makeZip=[](const QByteArray &name) {
        const QByteArray payload="Synthetic ZIP entry";
        const auto crc=crc32(0,reinterpret_cast<const Bytef *>(payload.constData()),payload.size());
        QByteArray zip,central;
        const auto add=[](QByteArray &b,quint32 value,int width) {
            for(int i=0;i<width;++i) b.append(char((value>>(8*i))&0xff));
        };
        add(zip,0x04034b50,4); add(zip,20,2); add(zip,0,4); add(zip,0,4);
        add(zip,crc,4); add(zip,payload.size(),4); add(zip,payload.size(),4);
        add(zip,name.size(),2); add(zip,0,2); zip+=name+payload;
        add(central,0x02014b50,4); add(central,20,2); add(central,20,2); add(central,0,4); add(central,0,4);
        add(central,crc,4); add(central,payload.size(),4); add(central,payload.size(),4);
        add(central,name.size(),2); add(central,0,4); add(central,0,4);
        add(central,0,4); add(central,0,4); central+=name;
        const auto offset=zip.size();
        zip+=central;
        add(zip,0x06054b50,4); add(zip,0,4); add(zip,1,2); add(zip,1,2);
        add(zip,central.size(),4); add(zip,offset,4); add(zip,0,2);
        return zip;
    };
    auto zip=makeZip("pack.mcmeta");
    auto shaderZip=makeZip("shaders/composite.fsh");
    const auto asset=[&](const QByteArray &body) {
        return QJsonObject{{"filename","pack.zip"},{"primary",true},
            {"url","https://cdn.modrinth.com/data/Abc12345/versions/Ver12345/pack.zip"},
            {"size",body.size()},{"hashes",QJsonObject{{"sha512",QString::fromLatin1(
                QCryptographicHash::hash(body,QCryptographicHash::Sha512).toHex())}}}};
    };
    auto version=QJsonObject{{"project_id","Abc12345"},{"id","Ver12345"},{"status","listed"},
          {"version_type","release"},{"version_number","v1.2+test"},{"date_published","2026-03-01T10:00:00Z"},
          {"game_versions",QJsonArray{"1.21.1"}},{"files",QJsonArray{asset(zip)}}};
    const auto stable=QJsonDocument(QJsonArray{version});
    if(!resolve(stable,*link,"Abc12345","1.21.1") || resolve(stable,*link,"Abc12345","1.20.1") ||
       !resolve(QJsonDocument(version),*shader,"Abc12345","1.21.1")) return 2;
    auto wrongFile=asset(zip); wrongFile["url"]="https://elsewhere.invalid/pack.zip";
    auto wrongVersion=version; wrongVersion["files"]=QJsonArray{wrongFile};
    if(resolve(QJsonDocument(QJsonArray{wrongVersion}),*link,"Abc12345","1.21.1")) return 3;
    auto newer=version; newer["date_published"]="2026-04-04T10:00:00Z"; newer["version_type"]="beta";
    newer["files"]=QJsonArray{wrongFile};
    if(!resolve(QJsonDocument(QJsonArray{newer,version}),*link,"Abc12345","1.21.1")) return 4;
    QTemporaryDir root;
    if(!root.isValid()) return 5;
    const QString pack=QStringLiteral("04af5ff0-0d33-4bbb-bdf8-a430846b1d81");
    FixtureNetwork net;
    net.project=QJsonDocument(QJsonObject{{"id","Abc12345"},{"project_types",QJsonArray{"resourcepack"}}}).toJson();
    net.metadata=stable.toJson();
    net.body=zip;
    ContentTransfer first;
    if(!import(net,*link,"1.21.1",root.path(),pack,2,first).isEmpty() ||
       !net.correctOptions || net.requested.size()!=3 || first.phase.load()!=ContentTransfer::Committing) return 6;
    const auto resources=root.filePath("instances/"+pack+"/game/resourcepacks");
    const auto name=QDir(resources).filePath("pack.zip");
    QFile contents(name);
    if(!contents.open(QIODevice::ReadOnly) || contents.readAll()!=zip) return 7;
    contents.close();
    if(!QFile::rename(name,QDir(resources).filePath("user-renamed.zip"))) return 8;
    net.requested.clear();
    ContentTransfer duplicate;
    if(!import(net,*link,"1.21.1",root.path(),pack,2,duplicate).contains(QStringLiteral("уже установлен")) ||
       net.requested.size()!=2 || QFileInfo::exists(name)) return 9;
    net.project=QJsonDocument(QJsonObject{{"id","Abc12345"},{"project_types",QJsonArray{"shader"}}}).toJson();
    version["files"]=QJsonArray{asset(shaderZip)};
    net.metadata=QJsonDocument(version).toJson();
    net.body=shaderZip;
    net.body[30+QByteArray("shaders/composite.fsh").size()]='X';
    ContentTransfer corrupt;
    if(!import(net,*shader,"1.21.1",root.path(),pack,3,corrupt).contains("SHA-512")) return 10;
    net.body=zip;
    version["files"]=QJsonArray{asset(zip)};
    net.metadata=QJsonDocument(version).toJson();
    ContentTransfer wrongZip;
    if(!import(net,*shader,"1.21.1",root.path(),pack,3,wrongZip).contains(QStringLiteral("нужного типа"))) return 11;
    net.requested.clear();
    ContentTransfer cancelled;
    QTimer::singleShot(1,[&]{cancelled.cancel();});
    if(import(net,*shader,"1.21.1",root.path(),pack,3,cancelled)!=ContentTransfer::cancelMessage()) return 12;
    net.body=shaderZip;
    version["files"]=QJsonArray{asset(shaderZip)};
    net.metadata=QJsonDocument(version).toJson();
    ContentTransfer goodShader;
    if(!import(net,*shader,"1.21.1",root.path(),pack,3,goodShader).isEmpty() ||
       !QFileInfo::exists(root.filePath("instances/"+pack+"/game/shaderpacks/pack.zip"))) return 13;
    const QString firstPhoto="https://cdn.modrinth.com/data/Abc12345/images/first.png", second="https://cdn-raw.modrinth.com/data/Abc12345/images/second.png";
    net.project=QJsonDocument(QJsonObject{{"id","Abc12345"},{"title","Fixture project"},
        {"project_types",QJsonArray{"resourcepack"}},
        {"gallery",QJsonArray{QJsonObject{{"url",second},{"name","Side view"}},QJsonObject{{"url",firstPhoto},{"featured",true},{"name","Main view"}},
            QJsonObject{{"url",firstPhoto}},QJsonObject{{"url","https://example.invalid/data/image.png"},{"featured",true}}}}}).toJson();
    auto beta=version; beta["id"]="Ver54321"; beta["version_type"]="beta";
    auto betaAsset=asset(zip); betaAsset["url"]="https://cdn.modrinth.com/data/Abc12345/versions/Ver54321/pack.zip";
    beta["files"]=QJsonArray{betaAsset};
    version["files"]=QJsonArray{asset(zip)};
    auto invalid=version; invalid["id"]="Ver99999"; invalid["game_versions"]=QJsonArray{"1.20.1"};
    net.metadata=QJsonDocument(QJsonArray{beta,invalid,version,version}).toJson();
    net.requested.clear();
    ContentTransfer cardMeter;
    const auto card=preview(net,*link,"1.21.1",cardMeter);
    const auto options=card.value("versions").toList();
    if(net.requested.size()!=2 || card.value("title").toString()!="Fixture project" || options.size()!=2 ||
       options[0].toMap().value("id").toString()!="Ver12345" || options[1].toMap().value("id").toString()!="Ver54321" ||
       options[0].toMap().value("digest").toByteArray()!=QCryptographicHash::hash(zip,QCryptographicHash::Sha512)) return 14;
    ContentTransfer wrongVersionMeter;
    const auto none=preview(net,*link,"1.20.4",wrongVersionMeter);
    if(!none.value("versions").toList().isEmpty() || !none.value("error").toString().isEmpty()) return 15;
    net.metadata=QJsonDocument(version).toJson();
    const auto pin=parseLink(2,"https://modrinth.com/resourcepack/fixture-pack/version/Ver12345");
    net.requested.clear();
    ContentTransfer changed;
    if(!pin || !import(net,*pin,"1.21.1",root.path(),pack,2,changed,QByteArray(64,'x')).contains(QStringLiteral("релиза изменился")) ||
       net.requested.size()!=2) return 16;
    const auto pictures=card.value("gallery").toList();
    if(pictures.size()!=2 || pictures.first().toMap().value("caption").toString()!="Main view" ||
       pictures.last().toMap().value("url").toUrl()!=QUrl(second) ||
       gallery(QJsonObject{{"icon_url",firstPhoto}}).size()!=1 || !gallery(QJsonObject{}).isEmpty()) return 17;
    QImage pattern(1600,800,QImage::Format_RGB32);
    pattern.fill(0xff267f90);
    net.body.clear();
    QBuffer png(&net.body);
    if(!png.open(QIODevice::WriteOnly) || !pattern.save(&png,"PNG")) return 18;
    png.close();
    net.requested.clear();
    ContentTransfer imageMeter;
    const auto photo=media(net,QUrl(firstPhoto),imageMeter);
    const auto decoded=QImage::fromData(QByteArray::fromBase64(photo.mid(22).toLatin1()),"PNG");
    if(!photo.startsWith("data:image/png;base64,") || decoded.size()!=QSize(1440,720) || net.requested.size()!=1) return 19;
    net.requested.clear();
    ContentTransfer cancelledImage;
    cancelledImage.cancel();
    if(!media(net,QUrl(firstPhoto),cancelledImage).isEmpty() ||
       !media(net,QUrl("https://example.invalid/data/first.png"),imageMeter).isEmpty() || !net.requested.isEmpty()) return 20;
    net.mediaStatus=302;
    if(!media(net,QUrl(firstPhoto),imageMeter).isEmpty() || net.requested.size()!=1) return 21;
    net.mediaStatus=200; net.body="<svg xmlns='http://www.w3.org/2000/svg'/>";
    if(!media(net,QUrl(firstPhoto),imageMeter).isEmpty()) return 22;
    net.body=QByteArray((5<<20)+1,'x');
    if(!media(net,QUrl(firstPhoto),imageMeter).isEmpty()) return 23;
    for(const auto &format:{QByteArray("jpeg"),QByteArray("webp")}) {
        if(!QImageReader::supportedImageFormats().contains(format)) continue;
        net.body.clear();
        QBuffer raster(&net.body);
        if(!raster.open(QIODevice::WriteOnly) || !pattern.save(&raster,format.constData())) return 24;
        raster.close();
        if(!media(net,QUrl(firstPhoto),imageMeter).startsWith("data:image/png;base64,")) return 25;
        std::printf("Gallery fixture decoded %s.\n",format.constData());
    }
    QImage tooWide(8193,1,QImage::Format_RGB32);
    tooWide.fill(0xff267f90);
    net.body.clear();
    QBuffer oversized(&net.body);
    if(!oversized.open(QIODevice::WriteOnly) || !tooWide.save(&oversized,"PNG")) return 26;
    oversized.close();
    if(!media(net,QUrl(firstPhoto),imageMeter).isEmpty()) return 27;
    auto row=[](QString id,QString type,QString game) {
        return QJsonObject{{"project_id",id},{"project_type",type},{"title"," Fixture catalogue "},{"author","Artist"},
            {"description","Example listing."},{"versions",QJsonArray{game}}};
    };
    auto hit=row("Abc12345","resourcepack","1.21.1");
    hit.insert("icon_url",firstPhoto);
    auto wrongImage=row("IconFail","resourcepack","1.21.1");
    wrongImage.insert("icon_url","https://example.invalid/data/fake.png");
    net.searchBody=QJsonDocument(QJsonObject{{"total_hits",85},{"hits",QJsonArray{hit,hit,wrongImage,
        row("Wrong123","shader","1.21.1"),row("Wrong234","resourcepack","1.20.1"),
        row("wrong id","resourcepack","1.21.1")}}}).toJson();
    net.requested.clear();
    ContentTransfer searchMeter;
    const auto matches=search(net,2,"1.21.1",QStringLiteral(" Снег & лёд+ "),1,searchMeter);
    const auto found=matches.value("rows").toList();
    if(found.size()!=2 || found.first().toMap().value("id")!="Abc12345" || matches.value("page").toInt()!=1 ||
       found.first().toMap().contains("icon_url") || matches.value("artwork").toMap()!=QVariantMap{{"Abc12345",QUrl(firstPhoto)}} ||
       !matches.value("hasNext").toBool() || !net.correctOptions || net.requested.size()!=1) return 28;
    const QUrlQuery args(net.requested.last());
    const auto filter=QJsonDocument::fromJson(args.queryItemValue("facets",QUrl::FullyDecoded).toUtf8()).array();
    if(args.queryItemValue("offset")!="20" || args.queryItemValue("index")!="relevance" ||
       args.queryItemValue("query",QUrl::FullyDecoded)!=QStringLiteral("Снег & лёд+") ||
       filter!=QJsonArray{QJsonArray{"project_type:resourcepack"},QJsonArray{"versions:1.21.1"}}) return 29;
    const auto popular=searchUrl(3,"1.21.1"," ",0);
    if(QUrlQuery(popular).queryItemValue("index")!="downloads" || searchUrl(4,"1.21.1","",0).isValid() ||
       !searchUrl(2,"1.21.1","",250).isEmpty()) return 30;
    if(!search(net,3,"1.21.1","",249,searchMeter).value("hasNext").isNull() &&
       search(net,3,"1.21.1","",249,searchMeter).value("hasNext").toBool()) return 31;
    net.metadataStatus=429;
    if(!search(net,2,"1.21.1","",0,searchMeter).value("error").toString().contains(QStringLiteral("ограничил"))) return 32;
    net.metadataStatus=200; net.searchBody="{\"hits\":[]}";
    if(!search(net,2,"1.21.1","",0,searchMeter).contains("error")) return 33;
    net.requested.clear();
    if(!search(net,2,"1.21.1","",0,cancelledImage).contains("error") || !net.requested.isEmpty()) return 34;
    QImage tinyFixture(320,160,QImage::Format_RGB32);
    tinyFixture.fill(0xff267f90);
    net.body.clear();
    QBuffer tinyFile(&net.body);
    if(!tinyFile.open(QIODevice::WriteOnly) || !tinyFixture.save(&tinyFile,"PNG")) return 35;
    tinyFile.close();
    net.requested.clear();
    const QVariantMap iconList{{"Abc12345",QUrl(firstPhoto)},{"Def67890",QUrl(firstPhoto)},
                              {"IconFail",QUrl("https://example.invalid/data/fake.png")}};
    const auto icons=thumbnails(net,iconList,imageMeter);
    const auto small=icons.value("Abc12345").toString();
    if(icons.size()!=2 || net.requested.size()!=1 || small!=icons.value("Def67890").toString() ||
       !small.startsWith("data:image/png;base64,") ||
       QImage::fromData(QByteArray::fromBase64(small.mid(22).toLatin1())).size()!=QSize(96,48)) return 36;
    net.requested.clear();
    if(!thumbnails(net,iconList,cancelledImage).isEmpty() || !net.requested.isEmpty()) return 37;
    auto modHit=row("Abc12345","mod","1.21.1"); modHit["client_side"]="required";
    auto serverHit=row("Serve123","mod","1.21.1"); serverHit["client_side"]="unsupported";
    net.searchBody=QJsonDocument(QJsonObject{{"total_hits",2},{"hits",QJsonArray{modHit,serverHit,hit}}}).toJson();
    net.requested.clear();
    auto mods=search(net,1,"1.21.1","mod",0,searchMeter,"Forge");
    if(mods.value("rows").toList().size()!=1 || net.requested.size()!=1 ||
       !searchUrl(1,"1.21.1","mod",0,"Vanilla").isEmpty() ||
       !searchUrl(1,"1.21.1","mod",0,"Fabric").isValid()) return 38;
    const auto modFacets=QJsonDocument::fromJson(QUrlQuery(net.requested.last()).queryItemValue("facets",QUrl::FullyDecoded).toUtf8()).array();
    if(modFacets!=QJsonArray{QJsonArray{"project_type:mod"},QJsonArray{"versions:1.21.1"},
        QJsonArray{"categories:forge"},QJsonArray{"client_side:required","client_side:optional"}}) return 39;
    const auto modLink=parseLink(1,"https://modrinth.com/mod/Abc12345");
    if(!modLink || parseLink(2,modLink->publicUrl.toString())) return 40;
    auto jar=asset(zip); jar["filename"]="fixture.jar";
    jar["url"]="https://cdn.modrinth.com/data/Abc12345/versions/Ver12345/fixture.jar";
    auto modVersion=version; modVersion["files"]=QJsonArray{jar}; modVersion["loaders"]=QJsonArray{"forge"};
    modVersion["dependencies"]=QJsonArray{QJsonObject{{"dependency_type","required"}},QJsonObject{{"dependency_type","optional"}}};
    auto wrongLoader=modVersion; wrongLoader["loaders"]=QJsonArray{"fabric"};
    auto serverVersion=modVersion; serverVersion["environment"]="server_only";
    auto wrongGame=modVersion; wrongGame["game_versions"]=QJsonArray{"1.20.1"};
    net.project=QJsonDocument(QJsonObject{{"id","Abc12345"},{"name","Fixture mod"},{"summary","Client mod summary"},
        {"project_types",QJsonArray{"mod"}},{"environment",QJsonArray{"client_only"}}}).toJson();
    net.metadata=QJsonDocument(QJsonArray{wrongLoader,serverVersion,wrongGame,modVersion}).toJson();
    net.requested.clear();
    mods=preview(net,*modLink,"1.21.1",cardMeter,"Forge");
    const auto compatible=mods.value("versions").toList();
    if(net.requested.size()!=2 || !net.requested.last().path().startsWith("/v2/") || compatible.size()!=1 ||
       QUrlQuery(net.requested.last()).queryItemValue("loaders",QUrl::FullyDecoded)!="[\"forge\"]" ||
       mods.value("title")!="Fixture mod" || mods.value("summary")!="Client mod summary" ||
       compatible.first().toMap().value("file")!="fixture.jar" ||
       compatible.first().toMap().value("required").toInt()!=1) return 41;
    net.requested.clear();
    if(!preview(net,*modLink,"1.21.1",cardMeter,"Vanilla").contains("error") ||
       import(net,*modLink,"1.21.1",root.path(),pack,1,first).isEmpty() || !net.requested.isEmpty()) return 42;
    auto exact=compatible.first().toMap();
    exact["title"]="Fixture mod";
    const auto dependencyBytes=makeZip("fabric.mod.json");
    auto dependencyJar=asset(dependencyBytes);
    dependencyJar["filename"]="dependency.jar";
    dependencyJar["url"]="https://cdn.modrinth.com/data/Dep12345/versions/Ver52345/dependency.jar";
    auto dependency=modVersion;
    dependency["id"]="Ver52345"; dependency["project_id"]="Dep12345"; dependency["name"]="Required dependency";
    dependency["files"]=QJsonArray{dependencyJar};
    net.metadata=QJsonDocument(dependency).toJson();
    exact["declarations"]=ModrinthContent::dependencies(QJsonArray{
        QJsonObject{{"project_id","Dep12345"},{"version_id","Ver52345"},{"dependency_type","required"}},
        QJsonObject{{"project_id","Dep12345"},{"version_id","Ver52345"},{"dependency_type","required"}},
        QJsonObject{{"dependency_type","optional"}}});
    const auto modsDir=root.filePath("instances/"+pack+"/game/mods");
    if(!QDir().mkpath(modsDir)) return 43;
    const auto place=[&](const QString &name,const QByteArray &body){
        QFile output(QDir(modsDir).filePath(name)); return output.open(QIODevice::WriteOnly) && output.write(body)==body.size();
    };
    if(!place("renamed.jar",zip) || !place("dependency.jar.disabled",dependencyBytes)) return 44;
    net.requested.clear();
    auto review=PackModReview::plan(net,exact,"Abc12345","1.21.1","Forge",root.path(),pack,cardMeter).value("rows").toList();
    if(review.size()!=3 || review[0].toMap().value("state")!="present" || review[0].toMap().value("file")!="renamed.jar" ||
       review[1].toMap().value("state")!="disabled" || review[2].toMap().value("state")!="unverified" ||
       net.requested.size()!=1 || net.requested[0].path()!="/v2/version/Ver52345") return 45;
    if(!place("second-copy.jar",zip)) return 46;
    review=PackModReview::plan(net,exact,"Abc12345","1.21.1","Forge",root.path(),pack,cardMeter).value("rows").toList();
    if(review[0].toMap().value("state")!="duplicate") return 47;
    const PackModReview::Row offer{"fixture","Abc12345",{},"selected",{{"fixture.jar",{},qint64(zip.size()),exact.value("digest").toByteArray()}},false};
    const PackModReview::Inventory localConflict{{{"fixture.jar",QByteArray(64,'0'),true}},false};
    if(PackModReview::display(offer,localConflict).value("state")!="conflict" ||
       PackModReview::display(offer,{}).value("state")!="not-found") return 48;
    net.requested.clear();
    if(!PackModReview::plan(net,exact,"Abc12345","1.21.1","Forge",root.path(),pack,cancelledImage).isEmpty() ||
       !net.requested.isEmpty()) return 49;
    // Pass the real preview row unchanged, including its binary SHA-512.
    struct GraphSource final : PackModGraph::Source {
        QHash<QString,QJsonDocument> replies;
        int reads=0;
        QJsonDocument read(const QUrl &url,ContentTransfer &) override {
            ++reads;
            return replies.value(url.path());
        }
        QJsonDocument lookup(const QStringList &,ContentTransfer &) override {return {};}
    } graph;
    auto cardVersion=modVersion;
    const auto rootJar=makeZip("META-INF/mods.toml");
    const auto childJar=makeZip("META-INF/MANIFEST.MF");
    auto cardFile=asset(rootJar);
    cardFile["filename"]=jar.value("filename");
    cardFile["url"]=jar.value("url");
    cardVersion["files"]=QJsonArray{cardFile};
    auto childFile=asset(childJar);
    childFile["filename"]=dependencyJar.value("filename");
    childFile["url"]=dependencyJar.value("url");
    dependency["files"]=QJsonArray{childFile};
    cardVersion["dependencies"]=QJsonArray{QJsonObject{{"dependency_type","required"},{"project_id","Dep12345"}}};
    dependency["dependencies"]=QJsonArray{QJsonObject{{"dependency_type","required"},{"version_id","Ver12345"}}};
    for(const auto &key : {"Abc12345","Dep12345"})
        graph.replies[QString("/v2/project/")+key]=QJsonDocument(QJsonObject{
            {"id",key},{"project_type","mod"},{"client_side","required"}});
    graph.replies["/v2/version/Ver12345"]=QJsonDocument(cardVersion);
    graph.replies["/v2/project/Dep12345/version"]=QJsonDocument(QJsonArray{dependency});
    net.metadata=QJsonDocument(QJsonArray{cardVersion}).toJson();
    net.requested.clear();
    const auto graphCard=preview(net,*modLink,"1.21.1",cardMeter,"Forge");
    const auto fromCard=graphCard.value("versions").toList().value(0).toMap();
    QTemporaryDir graphRoot;
    if(!graphRoot.isValid()) return 56;
    PackModGraph::Ticket ticket;
    const auto graphResult=PackModGraph::review(graph,fromCard,graphCard.value("project").toString(),
        graphCard.value("game").toString(),"Forge",graphRoot.path(),pack,cardMeter,&ticket);
    if(!graphResult.value("verified").toBool() || graphResult.value("rows").toList().size()!=2 ||
       graphResult.value("edges").toList().size()!=2 || graph.reads!=4 || net.requested.size()!=2 ||
       !net.correctOptions || !QDir(graphRoot.path()).isEmpty()) return 57;
    ContentTransfer installTask;
    const auto result=PackModInstall::install(ticket,{graphRoot.path(),pack,"1.21.1","Forge","Abc12345","Ver12345"},
        [&](const QUrl &url,qint64 expected,QIODevice &sink,ContentTransfer &task) {
            if(url==QUrl(cardFile.value("url").toString())) net.body=rootJar;
            else if(url==QUrl(childFile.value("url").toString())) net.body=childJar;
            else return false;
            QDeadlineTimer deadline(2500);
            return GitHubWorld::request(net,url,false,sink,expected,deadline,task).ok;
        },installTask);
    const auto folder=graphRoot.filePath("instances/"+pack+"/game/mods/");
    QFile mainJar(folder+"fixture.jar"),baseJar(folder+"dependency.jar");
    if(!result.ok() || result.installed!=2 || net.requested.size()!=4 || !net.correctOptions ||
       !mainJar.open(QIODevice::ReadOnly) || mainJar.readAll()!=rootJar ||
       !baseJar.open(QIODevice::ReadOnly) || baseJar.readAll()!=childJar) return 58;
    std::puts("Modrinth: preview -> cyclic dependency graph -> two synthetic JAR replies -> exact installed bytes.");
    std::puts("Modrinth: SHA-512 inventory, disabled files and direct dependencies. Fixture network only.");
    return 0;
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    if(app.arguments().size()==3 && app.arguments().at(1)==QStringLiteral("--live")) return liveWorldSmoke(app.arguments().at(2));
    if(app.arguments().size()==2 && app.arguments().last()==QStringLiteral("--modrinth")) return modrinthChecks();
    if(app.arguments().size()!=1) return 55;
    using namespace GitHubWorld;
    const auto link=parseLink(QStringLiteral("https://GitHub.com/Wither-Test/Worlds/releases/download/v1.0%2Btest/My%20World.zip"));
    if(!link || link->file!=QStringLiteral("My World.zip") ||
       link->metadataUrl.toEncoded()!="https://api.github.com/repos/Wither-Test/Worlds/releases/tags/v1.0%2Btest") return 1;
    if(parseLink("https://github.com/Test/Worlds/archive/v1.zip") ||
       parseLink("http://github.com/Test/Worlds/releases/download/v1/world.zip") ||
       parseLink("https://github.com/Test/Worlds/releases/download/v1/world.zip?download=1") ||
       parseLink("https://github.com/Test/Worlds/releases/download/v1/world.mrpack")) return 2;
    if(!allowedDownloadHop(link->publicUrl,0) ||
       allowedDownloadHop(link->publicUrl,1) ||
       !allowedDownloadHop(QUrl("https://release-assets.githubusercontent.com/asset?token=fixture"),1) ||
       allowedDownloadHop(QUrl("https://example.invalid/asset"),1) ||
       allowedDownloadHop(QUrl("https://objects.githubusercontent.com/asset"),6)) return 3;

    const auto zip=QByteArray::fromHex("504B03041400000008000000215AE1D6F9780C0000000A000000090000006C6576656C2E6461742BCACF2F5128CF2FCA490100504B03041400000008000000215A75BDF8370D0000000B00000010000000726567696F6E2F722E302E302E6D63612BCACF2F51284A4DCFCCCF0300504B010214001400000008000000215AE1D6F9780C0000000A0000000900000000000000000000000000000000006C6576656C2E646174504B010214001400000008000000215A75BDF8370D0000000B000000100000000000000000000000000033000000726567696F6E2F722E302E302E6D6361504B05060000000002000200750000006E0000000000");
    const auto sha=QCryptographicHash::hash(zip,QCryptographicHash::Sha256);
    QJsonObject entry{{"name",link->file},{"state","uploaded"},
        {"browser_download_url",link->publicUrl.toString(QUrl::FullyEncoded)},{"size",zip.size()},
        {"digest",QStringLiteral("sha256:")+QString::fromLatin1(sha.toHex())}};
    const auto release=[&](const QJsonArray &items,bool draft=false,const QString &tag=QStringLiteral("v1.0+test")) {
        return QJsonDocument(QJsonObject{{"tag_name",tag},{"draft",draft},{"assets",items}}).toJson();
    };
    const auto asset=readRelease(*link,release({entry}));
    if(!asset || asset->sha256!=sha || asset->size!=zip.size() ||
       readRelease(*link,release({entry},true)) || readRelease(*link,release({entry,entry})) ||
       readRelease(*link,release({entry},false,"v2")) ||
       readRelease(*link,QByteArray(MetadataLimit+1,' '))) return 4;
    auto wrong=entry;
    wrong.insert("browser_download_url","https://github.com/Different/Worlds/releases/download/v1.0%2Btest/My%20World.zip");
    if(readRelease(*link,release({wrong}))) return 5;
    wrong=entry; wrong.remove("digest");
    if(readRelease(*link,release({wrong}))) return 6;
    wrong=entry; wrong.insert("size",WorldZip::FileLimit+1);
    if(readRelease(*link,release({wrong}))) return 7;

    QTemporaryDir tmp;
    if(!tmp.isValid()) return 8;
    const auto path=tmp.filePath(link->file);
    QFile body(path);
    if(!body.open(QIODevice::ReadWrite|QIODevice::NewOnly) || body.write(zip)!=zip.size() || !body.flush()) return 9;
    ContentTransfer good;
    if(checkStagedArchive(body,*asset,good)!=ArchiveState::Verified) return 10;
    auto invalid=zip;
    invalid[0]='X';
    if(!body.seek(0) || body.write(invalid)!=invalid.size() || !body.flush()) return 11;
    ContentTransfer bad, broken, stopped;
    if(!stopped.cancel() || checkStagedArchive(body,*asset,stopped)!=ArchiveState::Cancelled ||
       checkStagedArchive(body,*asset,bad)!=ArchiveState::Unmatched) return 12;
    auto signedButInvalid=*asset;
    signedButInvalid.sha256=QCryptographicHash::hash(invalid,QCryptographicHash::Sha256);
    if(checkStagedArchive(body,signedButInvalid,broken)!=ArchiveState::InvalidWorld) return 13;
    if(!body.seek(0) || body.write(zip)!=zip.size() || !body.flush()) return 14;
    body.close();
    const QString pack=QStringLiteral("04af5ff0-0d33-4bbb-bdf8-a430846b1d81");
    ContentTransfer stage;
    if(!PackContentFiles::importWorldZip(tmp.path(),pack,path,stage,asset->sha256).isEmpty()) return 15;
    QFile installed(tmp.filePath("instances/"+pack+"/game/saves/My World/level.dat"));
    if(!installed.open(QIODevice::ReadOnly) || installed.readAll()!="root world") return 16;
    const QString pack2=QStringLiteral("b42712a0-4b9d-4c19-8655-023ace14fd3f");
    const auto target=tmp.filePath("instances/"+pack2+"/game/saves/My World/level.dat");
    FixtureNetwork network; network.metadata=release({entry}); network.body=zip;
    network.redirect=QUrl("https://example.invalid/fixture");
    ContentTransfer rejected;
    if(downloadAndImport(network,*link,tmp.path(),pack2,rejected).isEmpty() ||
       network.requested.size()!=2 || QFileInfo::exists(target)) return 17;
    network.redirect=QUrl("https://release-assets.githubusercontent.com/fixture");
    network.body=invalid; network.requested.clear();
    ContentTransfer corrupted;
    if(!downloadAndImport(network,*link,tmp.path(),pack2,corrupted).contains(QStringLiteral("SHA‑256")) ||
       network.requested.size()!=3 || QFileInfo::exists(target)) return 18;
    wrong=entry;
    wrong.insert("digest",QStringLiteral("sha256:")+QString::fromLatin1(signedButInvalid.sha256.toHex()));
    network.metadata=release({wrong}); network.requested.clear();
    ContentTransfer notWorld;
    if(!downloadAndImport(network,*link,tmp.path(),pack2,notWorld).contains(QStringLiteral("level.dat")) ||
       network.requested.size()!=3 || QFileInfo::exists(target)) return 22;
    network.metadata=release({entry}); network.metadataStatus=404; network.requested.clear();
    ContentTransfer missing;
    if(!downloadAndImport(network,*link,tmp.path(),pack2,missing).contains(QStringLiteral("не нашёл")) ||
       network.requested.size()!=1 || QFileInfo::exists(target)) return 23;
    network.metadataStatus=200; network.body=zip; network.requested.clear();
    ContentTransfer aborted;
    QTimer::singleShot(0,[&aborted]{aborted.cancel();});
    if(downloadAndImport(network,*link,tmp.path(),pack2,aborted)!=ContentTransfer::cancelMessage() ||
       network.requested.size()!=1 || QFileInfo::exists(target)) return 19;
    network.requested.clear();
    ContentTransfer downloaded;
    if(!downloadAndImport(network,*link,tmp.path(),pack2,downloaded).isEmpty() ||
       network.requested!=QList<QUrl>{link->metadataUrl,link->publicUrl,network.redirect} ||
       !network.correctOptions) return 20;
    QFile networkResult(target);
    if(!networkResult.open(QIODevice::ReadOnly) || networkResult.readAll()!="root world") return 21;
    std::puts("Qt reply fixture: metadata, allowed redirect, rejected redirect, cancellation, corrupted ZIP refusal, and complete checked import.");
    std::puts("GitHub release fixture: canonical direct URL, asset identity/digest/size, redirect policy, cancellation, bad ZIP, isolated real world import.");
}
