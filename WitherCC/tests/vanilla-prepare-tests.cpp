#include "../src/vanillaprepare.h"
#include "../src/gamepreparationnotice.h"
#include "../src/archivetransfernotice.h"
#include <utility>
#include <tuple>
#include "../src/offlinelaunch.h"
#include "jarfixture.h"
#include <cstdio>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    {
        ContentTransfer progress;
        const QLocale numbers(QLocale::Russian,QLocale::Russia);
        const auto message=[&](qint64 rate=0){return GamePreparationNotice::text(progress,true,rate,numbers);};
        progress.activity=ContentTransfer::GameAssets;
        progress.expected=2048; progress.copied=1024;
        if(message(512)!=QStringLiteral("Подготавливаем ресурсы Minecraft")) return 93;
        progress.downloading=true;
        const auto assets=message(512);
        if(!assets.startsWith(QStringLiteral("Скачиваем ресурсы Minecraft · Обработано ")) ||
           !assets.contains(numbers.formattedDataSize(1024)) ||
           !assets.contains(numbers.formattedDataSize(2048)) ||
           !assets.contains(QStringLiteral(" · скачивание: ")) ||
           assets.contains(QStringLiteral("Готовим файлы"))) return 94;
        for(const auto &[activity,caption]:std::initializer_list<std::pair<ContentTransfer::Activity,const char*>>{
                {ContentTransfer::GameMetadata,"Скачиваем данные версии Minecraft"},
                {ContentTransfer::GameJava,"Скачиваем Java"},
                {ContentTransfer::GameLibraries,"Скачиваем библиотеки Minecraft"},
                {ContentTransfer::GameClient,"Скачиваем файлы игры Minecraft"},
                {ContentTransfer::GameLoader,"Скачиваем файлы загрузчика модов"}}) {
            progress.activity=activity;
            const auto label=message();
            if(!label.startsWith(QString::fromUtf8(caption)) || label.contains(QStringLiteral(" · скачивание: "))) return 95;
        }
        progress.expected=0;
        if(message()!=QStringLiteral("Скачиваем файлы загрузчика модов")) return 96;
        progress.verifying=true;
        if(message(512)!=QStringLiteral("Проверяем файлы Minecraft")) return 97;
        progress.phase=ContentTransfer::Committing;
        if(message(512)!=QStringLiteral("Сохраняем файлы для запуска")) return 98;
        progress.phase=ContentTransfer::Cancelled;
        if(message(512)!=QStringLiteral("Отменяем подготовку…")) return 99;
    }
    {
        ContentTransfer archive;
        const QLocale en(QLocale::English);
        const auto text=[&]{return ArchiveTransferNotice::step(archive,true);};
        archive.activity=ContentTransfer::PackArchive;
        if(text()!="Reading the archive") return 100;
        archive.expected=1024;
        if(text()!="Extracting modpack files") return 101;
        archive.activity=ContentTransfer::PackFolder;
        if(text()!="Copying modpack files") return 102;
        archive.activity=ContentTransfer::PackCatalogue;
        if(text()!="Reading modpack data from the catalogue") return 103;
        archive.downloading=true;
        if(text()!="Downloading modpack files" ||
           !ArchiveTransferNotice::progress(1500,1024,en,true).startsWith("Processed "+en.formattedDataSize(1024))) return 104;
        archive.verifying=true;
        if(text()!="Checking modpack files") return 105;
        archive.phase=ContentTransfer::Committing;
        if(text()!="Saving the modpack to your library") return 106;
        archive.phase=ContentTransfer::Cancelled;
        if(text()!="Cancelling import") return 107;

        ContentTransfer game;
        const auto gameText=[&]{return GamePreparationNotice::text(game,true,1024,en,true);};
        game.activity=ContentTransfer::GameAssets;
        if(gameText()!="Preparing Minecraft assets") return 108;
        game.expected=2048; game.copied=1024; game.downloading=true;
        if(!gameText().startsWith("Downloading Minecraft assets · Processed ") || !gameText().contains("download: ")) return 109;
        game.activity=ContentTransfer::GameLoader;
        if(gameText()!="Downloading mod loader files" || GamePreparationNotice::measured(game)) return 111;
        game.activity=ContentTransfer::GameAssets;
        game.downloading=false;
        if(gameText()!="Preparing Minecraft assets") return 110;
        using A=ContentTransfer;
        for(const auto &[activity,ru,enText]:std::initializer_list<std::tuple<A::Activity,const char *,const char *>>{
            {A::GameModCheck,"Проверяем обязательные файлы сборки","Checking required modpack files"},
            {A::GameLoaderCheck,"Проверяем загрузчик модов","Checking the mod loader"},
            {A::GameInstalledCheck,"Проверяем установленные файлы Minecraft","Checking installed Minecraft files"},
            {A::GameNativeExtract,"Распаковываем библиотеки для этой системы","Extracting platform libraries"},
            {A::GameLaunchConfig,"Настраиваем запуск Minecraft","Configuring Minecraft launch"},
            {A::GameJavaVerify,"Проверяем архив Java","Checking the Java archive"},
            {A::GameJavaExtract,"Распаковываем Java","Extracting Java"}}) {
            game.activity=activity;
            game.copied=game.expected.load();
            if(GamePreparationNotice::measured(game) || gameText()!=QString::fromUtf8(enText) ||
               GamePreparationNotice::text(game,false,1024)!=QString::fromUtf8(ru)) return 112;
        }
        game.activity=A::GameLoaderCheck;
        const auto wire=GamePreparationNotice::networkRead(game,[&]{
            if(!game.downloading.load() || gameText()!="Downloading mod loader data" || GamePreparationNotice::measured(game))
                return false;
            return GamePreparationNotice::networkRead(game,[&]{return game.downloading.load();}) && game.downloading.load();
        });
        if(!wire || game.downloading.load() || gameText()!="Checking the mod loader") return 113;
    }
    QTemporaryDir root;
    if(!root.isValid()) return 1;
    const QByteArray jar="vanilla-test-jar", resource="sound-data";
    const auto sha=[](const QByteArray &b){return QString::fromLatin1(QCryptographicHash::hash(b,QCryptographicHash::Sha1).toHex());};
    const auto object=QJsonObject{{"hash",sha(resource)},{"size",resource.size()}};
    const auto assets=QJsonDocument(QJsonObject{{"objects",QJsonObject{{"audio/a.ogg",object},{"audio/b.ogg",object}}}}).toJson();
    const QString clientUrl="https://piston-data.mojang.com/client.jar",serverUrl="https://piston-data.mojang.com/server.jar";
    const QString assetUrl="https://piston-meta.mojang.com/asset.json", libUrl="https://libraries.minecraft.net/test.jar";
    const QString metaUrl="https://piston-meta.mojang.com/v1/packages/test/1.20.1.json";
    const auto spec=[&](const QString &url,const QByteArray &b){return QJsonObject{{"url",url},{"sha1",sha(b)},{"size",b.size()}};};
    auto index=spec(assetUrl,assets);index["id"]="5";
    auto library=spec(libUrl,jar);library["path"]="test/fixture/1/fixture-1.jar";
    const QJsonObject meta{{"id","1.20.1"},{"javaVersion",QJsonObject{{"majorVersion",17}}},
        {"assetIndex",index},{"downloads",QJsonObject{{"client",spec(clientUrl,jar)},{"server",spec(serverUrl,jar)}}},
        {"libraries",QJsonArray{QJsonObject{{"downloads",QJsonObject{{"artifact",library}}}}}}};
    const auto json=QJsonDocument(meta).toJson(QJsonDocument::Compact);
    const auto manifest=QJsonDocument(QJsonObject{{"versions",QJsonArray{
        QJsonObject{{"id","1.20.1"},{"type","release"},{"url",metaUrl},{"sha1",sha(json)}}}}}).toJson(QJsonDocument::Compact);
    int reads=0;
    bool broken=false,tamper=false,cancelMid=false,metadataPhase=true,actualDownloadPhase=true;
    QList<ContentTransfer::Activity> activities;
    const VanillaPrepare::Source source{[&](const QUrl &u,qint64,ContentTransfer &task){
        metadataPhase=metadataPhase && task.activity.load()==ContentTransfer::GameMetadata && task.downloading.load();
        if(u.toString()==metaUrl) {
            if(tamper) return json+" ";
            return json;
        }
        return manifest;
    },[&](const QUrl &u,qint64,QIODevice &sink,ContentTransfer &task){
        ++reads;
        activities.append(task.activity.load());
        actualDownloadPhase=actualDownloadPhase && task.downloading.load();
        if(cancelMid) {task.cancel();return false;}
        auto data=u.toString()==assetUrl?assets:u.host()=="resources.download.minecraft.net"?resource:jar;
        if(broken) data[0]='?';
        return sink.write(data)==data.size();
    }};
    const auto run=[&](VanillaPrepare::Mode mode,const QString &leaf){
        ContentTransfer task;
        const auto result=VanillaPrepare::install(mode,"1.20.1",root.filePath(leaf),source,task);
        actualDownloadPhase=actualDownloadPhase && !task.downloading.load();
        return result;
    };
    using Mode=VanillaPrepare::Mode;
    auto server=run(Mode::Server,"server");
    if(!server.error.isEmpty() || server.java!=17 || server.files!=1 || reads!=1 ||
       !QFileInfo::exists(root.filePath("server/server.jar")) ||
       !QFileInfo::exists(root.filePath("server/server.properties")) ||
       QFileInfo::exists(root.filePath("server/eula.txt"))) return 2;
    activities.clear();
    const auto client=run(Mode::Client,"client");
    if(!metadataPhase || !actualDownloadPhase || activities!=QList<ContentTransfer::Activity>{ContentTransfer::GameAssets,
            ContentTransfer::GameAssets,ContentTransfer::GameLibraries,ContentTransfer::GameClient}) return 91;
    if(!client.error.isEmpty() || client.files!=4 || reads!=5 ||
       !QFileInfo::exists(root.filePath("client/versions/1.20.1/1.20.1.json")) ||
       !QFileInfo::exists(root.filePath("client/libraries/test/fixture/1/fixture-1.jar")) ||
       !QFileInfo::exists(root.filePath("client/assets/objects/"+sha(resource).left(2)+"/"+sha(resource)))) return 3;
    if(run(Mode::Server,"server").error.isEmpty() || reads!=5) return 4;
    tamper=true;
    if(run(Mode::Server,"tamper").error.isEmpty() || reads!=5 || QFileInfo::exists(root.filePath("tamper"))) return 5;
    tamper=false;broken=true;
    if(run(Mode::Server,"corrupt").error.isEmpty() || reads!=6 || QFileInfo::exists(root.filePath("corrupt"))) return 6;
    broken=false;cancelMid=true;
    if(run(Mode::Server,"cancel").error.isEmpty() || !actualDownloadPhase || reads!=7 || QFileInfo::exists(root.filePath("cancel"))) return 7;
    cancelMid=false;
    std::atomic_int objectAttempts{0};
    auto retry=source;
    retry.worker=[&]{
        return [&](const QUrl &u,qint64,QIODevice &sink,ContentTransfer &) {
            if(u.host()=="resources.download.minecraft.net") {
                if(objectAttempts.fetch_add(1)==0) {
                    sink.write(resource.left(3));
                    return false;
                }
                return sink.write(resource)==resource.size();
            }
            return sink.write(jar)==jar.size();
        };
    };
    ContentTransfer retried;
    const auto parallel=VanillaPrepare::install(Mode::Client,"1.20.1",root.filePath("parallel"),retry,retried);
    if(!parallel.error.isEmpty() || parallel.files!=4 || objectAttempts!=2 || retried.copied!=retried.expected) return 8;
    const auto extensionRun=[&](const QString &name,const VanillaPrepare::ClientExtension &extension) {
        ContentTransfer task;
        return VanillaPrepare::install(Mode::Client,"1.20.1",root.filePath(name),source,task,{},extension);
    };
    const auto ok=extensionRun("loader",[](const QString &base,int java,ContentTransfer &task) {
        if(task.activity.load()!=ContentTransfer::GameLoader) return VanillaPrepare::Result{"wrong loader stage"};
        QFile extra(QDir(base).filePath("wither-loader.json"));
        if(java!=17 || !QFileInfo::exists(QDir(base).filePath("versions/1.20.1/1.20.1.jar")) ||
           !extra.open(QIODevice::WriteOnly|QIODevice::NewOnly) || extra.write("{}")!=2) return VanillaPrepare::Result{"bad fixture"};
        return VanillaPrepare::Result{{},java,1};
    });
    if(!ok.error.isEmpty() || ok.files!=5 || !QFileInfo::exists(root.filePath("loader/wither-loader.json"))) return 9;
    if(extensionRun("loader-error",[](const QString &,int,ContentTransfer &) {
        return VanillaPrepare::Result{"installer error"};
    }).error!="installer error" || QFileInfo::exists(root.filePath("loader-error"))) return 10;
    if(extensionRun("loader-cancel",[](const QString &,int,ContentTransfer &task) {
        task.cancel();
        return VanillaPrepare::Result{};
    }).error.isEmpty() || QFileInfo::exists(root.filePath("loader-cancel"))) return 11;
    bool modified=false;
    const auto result=extensionRun("loader-modified",[&](const QString &base,int,ContentTransfer &) {
        QFile vanilla(QDir(base).filePath("versions/1.20.1/1.20.1.jar"));
        modified=vanilla.open(QIODevice::WriteOnly|QIODevice::Truncate) && vanilla.write("replaced")==8;
        return VanillaPrepare::Result{};
    });
    if(!modified || result.error.isEmpty() || QFileInfo::exists(root.filePath("loader-modified"))) return 12;
    if(QDir(root.path()).entryList(QDir::Dirs|QDir::NoDotAndDotDot|QDir::Hidden).size()!=4) return 13;
    auto cached=source;
    cached.cacheRoot=root.filePath("cache-a");
    const auto cacheRun=[&](const QString &name,const QString &key=QString{}) {
        ContentTransfer task;
        auto scoped=cached;
        if(!key.isEmpty()) scoped.cacheRoot=root.filePath(key);
        const auto result=VanillaPrepare::install(Mode::Client,"1.20.1",root.filePath(name),scoped,task);
        if(result.error.isEmpty() && task.copied!=task.expected) return VanillaPrepare::Result{"wrong byte count"};
        return result;
    };
    reads=0;
    const auto cold=cacheRun("cold");
    if(!cold.error.isEmpty() || cold.files!=4 || cold.cacheFiles!=1 || reads!=3) return 14;
    const auto write=[](const QString &path,const QByteArray &data) {
        QFile f(path);
        return f.open(QIODevice::WriteOnly|QIODevice::Truncate) && f.write(data)==data.size() && f.flush();
    };
    const auto assetRel="assets/objects/"+sha(resource).left(2)+"/"+sha(resource);
    if(!write(root.filePath("cold/"+assetRel),"modded")) return 15;
    const auto warm=cacheRun("warm");
    if(!warm.error.isEmpty() || warm.cacheFiles!=4 || reads!=3) return 16;
    {
        QFile f(root.filePath("warm/"+assetRel));
        if(!f.open(QIODevice::ReadOnly) || f.readAll()!=resource) return 17;
    }
    const auto resourceEntry=QDir(cached.cacheRoot).filePath(sha(resource).left(2)+"/"+sha(resource)+"-"+QString::number(resource.size())+".blob");
    if(!write(resourceEntry,QByteArray(resource.size(),'?'))) return 18;
    const auto repaired=cacheRun("repaired");
    if(!repaired.error.isEmpty() || repaired.cacheFiles!=3 || reads!=4) return 19;
    const auto reuse=cacheRun("after-repair");
    if(!reuse.error.isEmpty() || reuse.cacheFiles!=4 || reads!=4) return 20;
    broken=true;
    if(cacheRun("other-profile","cache-b").error.isEmpty() || reads!=5 ||
       QFileInfo::exists(root.filePath("other-profile"))) return 21;
    tamper=true;
    if(cacheRun("untrusted-metadata").error.isEmpty() || reads!=5 ||
       QFileInfo::exists(root.filePath("untrusted-metadata"))) return 22;
    tamper=false;
    broken=false;
    cancelMid=true;
    if(cacheRun("cancelled-cache","cache-c").error.isEmpty() || reads!=6 ||
       QFileInfo::exists(root.filePath("cancelled-cache"))) return 23;
    cancelMid=false;
    if(!write(root.filePath("unavailable-cache"),"not a directory")) return 24;
    const auto unavailable=cacheRun("without-cache","unavailable-cache");
    if(!unavailable.error.isEmpty() || unavailable.cacheFiles!=0 || reads!=10) return 25;
    auto serverPath=source;
    int serverReads=0;
    bool badServerBytes=false;
    serverPath.serverArtifact=[&](const QUrl &u,qint64 expected,QFile &file,ContentTransfer &meter) {
        ++serverReads;
        if(u.toString()!=serverUrl || expected!=jar.size() || file.pos()!=0) return false;
        const auto bytes=badServerBytes?QByteArray(jar.size(),'?'):jar;
        const auto written=file.write(bytes);
        if(written!=expected) return false;
        meter.copied.fetch_add(written);
        return true;
    };
    ContentTransfer freshServer;
    const auto officialServer=VanillaPrepare::install(Mode::Server,"1.20.1",root.filePath("server-exact"),serverPath,freshServer);
    if(!officialServer.error.isEmpty() || serverReads!=1 || reads!=10 ||
       freshServer.copied!=jar.size() || QFileInfo::exists(root.filePath("server-exact/eula.txt"))) return 26;
    badServerBytes=true;
    ContentTransfer wrongDigest;
    if(VanillaPrepare::install(Mode::Server,"1.20.1",root.filePath("wrong-server-digest"),serverPath,wrongDigest).error.isEmpty() ||
       serverReads!=2 || QFileInfo::exists(root.filePath("wrong-server-digest"))) return 27;
    // Repair the same Minecraft ID from a newer, signed-by-manifest asset index.
    // As in the launcher transaction, stage separately and reuse only checked old bytes.
    const QByteArray newResource="revised audio asset";
    const auto newAssets=QJsonDocument(QJsonObject{{"objects",QJsonObject{
        {"audio/a.ogg",object},
        {"audio/b.ogg",QJsonObject{{"hash",sha(newResource)},{"size",newResource.size()}}}}}}).toJson();
    auto newIndex=spec(assetUrl,newAssets);newIndex["id"]="5";
    auto refreshed=meta;refreshed["assetIndex"]=newIndex;
    const auto newMeta=QJsonDocument(refreshed).toJson(QJsonDocument::Compact);
    const auto newManifest=QJsonDocument(QJsonObject{{"versions",QJsonArray{
        QJsonObject{{"id","1.20.1"},{"type","release"},{"url",metaUrl},{"sha1",sha(newMeta)}}}}}).toJson(QJsonDocument::Compact);
    auto staged=source;
    staged.reuseRuntime=root.filePath("client");
    staged.document=[&](const QUrl &u,qint64,ContentTransfer &) {
        return u.toString()==metaUrl?newMeta:newManifest;
    };
    int assetReads=0,indexReads=0,unneededReads=0;
    bool badAsset=false;
    staged.artifact=[&](const QUrl &u,qint64,QIODevice &sink,ContentTransfer &) {
        if(u.toString()==assetUrl) {++indexReads;return sink.write(newAssets)==newAssets.size();}
        if(u.host()=="resources.download.minecraft.net" && u.path().endsWith("/"+sha(newResource))) {
            ++assetReads;
            const auto content=badAsset?QByteArray(newResource.size(),'?'):newResource;
            return sink.write(content)==content.size();
        }
        ++unneededReads;
        return false;
    };
    const auto read=[](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly)?file.readAll():QByteArray{};
    };
    const QString metadataRel="/versions/1.20.1/1.20.1.json";
    const auto newAssetRel="/assets/objects/"+sha(newResource).left(2)+"/"+sha(newResource);
    ContentTransfer refreshTask;
    const auto prepared=VanillaPrepare::install(Mode::Client,"1.20.1",root.filePath("staged-refresh"),staged,refreshTask);
    if(!prepared.error.isEmpty() || prepared.files!=5 || prepared.cacheFiles!=3 || assetReads!=1 ||
       indexReads!=1 || unneededReads || read(root.filePath("staged-refresh"+metadataRel))!=newMeta ||
       read(root.filePath("staged-refresh"+newAssetRel))!=newResource ||
       read(root.filePath("client"+metadataRel))!=json || read(root.filePath("client/assets/indexes/5.json"))!=assets)
        return 28;
    badAsset=true;
    ContentTransfer badRefresh;
    if(VanillaPrepare::install(Mode::Client,"1.20.1",root.filePath("staged-corrupt"),staged,badRefresh).error.isEmpty() ||
       QFileInfo::exists(root.filePath("staged-corrupt")) || read(root.filePath("client"+metadataRel))!=json ||
       read(root.filePath("client/assets/indexes/5.json"))!=assets) return 29;
    auto local=source;
    local.preflightOfflineClient=true;
    const auto before=reads;
    ContentTransfer noFlags;
    const auto blocked=VanillaPrepare::install(Mode::Client,"1.20.1",root.filePath("no-flags"),local,noFlags);
    if(blocked.error!=OfflineLaunch::unsupportedMessage() || reads!=before+1 ||
       QFileInfo::exists(root.filePath("no-flags"))) return 30;
    broken=true;
    ContentTransfer badJar;
    const auto invalid=VanillaPrepare::install(Mode::Client,"1.20.1",root.filePath("bad-jar"),local,badJar);
    if(invalid.error.isEmpty() || invalid.error==OfflineLaunch::unsupportedMessage() || reads!=before+2 ||
       QFileInfo::exists(root.filePath("bad-jar"))) return 31;
    broken=false;
    const auto offlineJar=JarFixture::jar(QByteArray::fromHex("cafebabe010012")+"disableMultiplayer"+
        QByteArray::fromHex("01000b")+"disableChat","net/minecraft/client/main/Main.class");
    auto capable=meta;
    capable["downloads"]=QJsonObject{{"client",spec(clientUrl,offlineJar)}};
    const auto capableJson=QJsonDocument(capable).toJson(QJsonDocument::Compact);
    const auto capableManifest=QJsonDocument(QJsonObject{{"versions",QJsonArray{
        QJsonObject{{"id","1.20.1"},{"type","release"},{"url",metaUrl},{"sha1",sha(capableJson)}}}}}).toJson();
    local.document=[&](const QUrl &u,qint64,ContentTransfer &){return u.toString()==metaUrl?capableJson:capableManifest;};
    int clientReads=0;
    local.artifact=[&](const QUrl &u,qint64 bytes,QIODevice &sink,ContentTransfer &meter){
        if(u.toString()!=clientUrl) return source.artifact(u,bytes,sink,meter);
        ++clientReads;
        return sink.write(offlineJar)==offlineJar.size();
    };
    ContentTransfer good;
    const auto allowed=VanillaPrepare::install(Mode::Client,"1.20.1",root.filePath("capable"),local,good);
    if(!allowed.error.isEmpty() || allowed.files!=4 || clientReads!=1 || good.copied!=good.expected ||
       read(root.filePath("capable/versions/1.20.1/1.20.1.jar"))!=offlineJar) {
        std::fprintf(stderr,"Offline preflight: %s files=%d reads=%d copied=%lld expected=%lld\n",
                     qUtf8Printable(allowed.error),allowed.files,clientReads,
                     static_cast<long long>(good.copied.load()),static_cast<long long>(good.expected.load()));
        return 32;
    }
    return 0;
}