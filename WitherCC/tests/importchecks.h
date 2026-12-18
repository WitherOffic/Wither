#pragma once
#include "jarfixture.h"
#include "../src/mrpackclientdependencies.h"
#include "../src/packpending.h"
#include "../src/modjarcache.h"
#include "../src/modpackcatalog.h"
#include "../src/packfiles.h"
#include "../src/packshareimport.h"
#include <QEventLoop>
#include <QCoreApplication>
#include <QEvent>
#include <QTimer>
#include <QThread>
#include <QDebug>
#include <atomic>

namespace ImportChecks {
using namespace JarFixture;

inline int dependencyPlan() {
    using namespace MrpackClientDependencies;
    const auto mod=[](const char *id,const char *version,QHash<QString,QString> needs={},QHash<QString,QString> deny={}) {
        return Mod{{{QString::fromLatin1(id),QString::fromLatin1(version)}},needs,deny,QString::fromLatin1(version)};
    };
    const auto root=mod("test_root","1.0",{{"alpha_mod",">=2.0"}});
    const auto alpha=mod("alpha_mod","2.1",{{"beta_mod","[bogus]"}});
    const auto valid=mod("alpha_mod","2.1",{{"beta_mod",">=1.2"}});
    const auto beta=mod("beta_mod","1.2");
    const auto oldBeta=mod("beta_mod","1.1");
    const auto loop=mod("beta_mod","1.2",{{"alpha_mod","*"}});
    const auto denied=mod("beta_mod","1.2",{},{{"test_root","*"}});
    const auto unrelated=mod("unrelated_mod","1.2");
    const auto alternative=mod("alpha_mod","2.2",{{"beta_mod",">=1.2"}});
    if(selectCatalog({root},{valid,beta,unrelated},{})!=QList<int>{1,0}) return 1;
    if(!selectCatalog({root},{valid,oldBeta},{}).isEmpty()) return 2;
    if(!selectCatalog({root},{valid,loop},{}).isEmpty()) return 3;
    if(!selectCatalog({root},{valid,denied},{}).isEmpty()) return 4;
    if(!selectCatalog({root},{valid,alternative,beta},{}).isEmpty()) return 5;
    if(!selectCatalog({root},{alpha,beta},{}).isEmpty()) return 6;
    if(!selectCatalog({root,oldBeta},{valid,beta},{}).isEmpty()) return 7;

    const auto constraint=QStringLiteral(">=1.2 <2.0");
    const auto check=mod("needs_versions","1.0",{{"versioned_mod",constraint}});
    const auto compatible=mod("versioned_mod","1.3.7+build.4");
    const auto differentCompatible=mod("versioned_mod","1.2.0");
    const auto incompatible=mod("versioned_mod","1.1.9");
    const auto bindings=[](const Mod &one){ return installed({one},{}); };
    using State=DependencyState;
    if(dependencyState("versioned_mod",constraint,bindings(compatible))!=State::InstalledCompatible ||
       dependencyState("versioned_mod",constraint,bindings(differentCompatible))!=State::InstalledCompatible ||
       !missingIds({check},bindings(compatible)).isEmpty() ||
       !missingIds({check},bindings(differentCompatible)).isEmpty()) return 8;
    if(dependencyState("versioned_mod",constraint,bindings(incompatible))!=State::InstalledConflict ||
       !missingIds({check},bindings(incompatible)).isEmpty() ||
       conflictingIds({check},bindings(incompatible)).size()!=1 ||
       !selectCatalog({check,incompatible},{compatible},{}).isEmpty()) return 9;
    if(dependencyState("versioned_mod",constraint,{})!=State::Missing ||
       missingIds({check},{})!=QStringList{"versioned_mod"} ||
       dependencyState("versioned_mod",constraint,{{"versioned_mod","1.3.0-rc.1"}})!=State::Uncertain ||
       !conflictingIds({check},bindings(compatible)).isEmpty()) return 10;

    const auto mixed=mod("root_mixin","1.0",{{"mixinextras",">=0.3.2"}});
    if(missingIds({mixed},runtime("1.16.5","0.14.17"))!=QStringList{"mixinextras"} ||
       !missingIds({mixed},runtime("1.16.5","0.19.2")).isEmpty() ||
       !missingIds({mixed},runtime("1.16.5","0.18.4")).isEmpty() ||
       dependencyState("mixinextras",">=0.3.2",runtime("1.16.5","0.19.2"))!=State::InstalledCompatible ||
       dependencyState("mixinextras",">=0.3.2",runtime("1.16.5","0.18.4"))!=State::Uncertain) return 14;
    QTemporaryDir rootJar;
    auto differentEncoding=jar(R"({"schemaVersion":1,"id":"midnightlib","version":"1.0.0","environment":"*"})");
    differentEncoding[7]=char(differentEncoding.at(7)^0x08); // UTF-8 flag only, local header
    const auto accepted=rootJar.filePath("compatible.jar");
    if(!rootJar.isValid() || !put(accepted,differentEncoding)) return 11;
    const auto parsed=MrpackClientDependencies::read(accepted);
    if(!parsed || parsed->provides.value("midnightlib")!="1.0.0") return 12;
    differentEncoding[6]=char(differentEncoding.at(6)^0x01); // encryption flag mismatch must still fail
    const auto rejected=rootJar.filePath("rejected.jar");
    if(!put(rejected,differentEncoding) || MrpackClientDependencies::read(rejected)) return 13;
    return 0;
}

inline QByteArray archive(const QByteArray &jar,const QByteArray &url="https://cdn.modrinth.com/main",bool conflict=false) {
    using namespace PackShareZip;
    QJsonArray rows;
    auto add=[&](QString path,QByteArray bytes,QString policy,QJsonArray urls) {
        rows.append(QJsonObject{{"path",path},{"fileSize",bytes.size()},{"downloads",urls},
            {"env",QJsonObject{{"client",policy}}},{"hashes",QJsonObject{{"sha512",QString::fromLatin1(sha(bytes).toHex())}}}});
    };
    add("config/base.txt","manifest","required",{"https://github.com/missing","https://github.com/base"});
    add("mods/a.jar",jar,"required",{QString::fromLatin1(url)});
    add("mods/optional.jar",jar,"optional",{"https://github.com/unwanted"});
    add("mods/server.jar",jar,"unsupported",{"https://github.com/unwanted"});
    if(conflict) add("MODS/A.JAR",jar,"required",{"https://github.com/repeat"});
    QJsonObject manifest{{"formatVersion",1},{"game","minecraft"},{"versionId","r1"},{"name","Example"},
        {"dependencies",QJsonObject{{"minecraft","1.20.1"},{"forge","47.2.0"}}},{"files",rows}};
    QByteArray data,dir;
    int count=0;
    auto entry=[&](QByteArray name,QByteArray value) {
        Item item{name,quint32(data.size()),quint32(value.size()),quint32(crc32(0,
            reinterpret_cast<const Bytef *>(value.constData()),value.size()))};
        data+=local(item)+value;
        dir+=central(item);
        ++count;
    };
    entry("modrinth.index.json",QJsonDocument(manifest).toJson());
    entry("overrides/config/base.txt","common");
    entry("client-overrides/config/base.txt","client");
    entry("overrides/config/extra.txt","extra");
    entry("client-overrides/options.txt","music:0");
    entry("server-overrides/mods/server.jar",jar);
    auto pos=data.size();
    data+=dir;
    put32(data,0x06054b50); put16(data,0); put16(data,0); put16(data,count); put16(data,count);
    put32(data,dir.size()); put32(data,pos); put16(data,0);
    return data;
}

inline int parallel() {
    QTemporaryDir root;
    Library library;
    const auto mod=jar("{}", "META-INF/mods.toml");
    const auto a=root.filePath("alpha.mrpack"), b=root.filePath("bravo.mrpack"), c=root.filePath("charlie.mrpack");
    const auto make=[&](const QString &path,const QByteArray &uri) {
        return put(path,archive(mod,uri));
    };
    if(!root.isValid() || !make(a,"https://cdn.modrinth.com/alpha") || !make(b,"https://cdn.modrinth.com/bravo")
       || !make(c,"https://cdn.modrinth.com/charlie") || !library.setOwnedPath(root.filePath("owned/library.json"))) return 1;
    const auto existing=library.createPackWithMemory("Existing","1.21.1","Vanilla",{},4096,false);
    if(existing.isEmpty()) return 9;
    QPersistentModelIndex existingIndex(library.index(0));
    const auto start=[&](const QString &path,const QString &name) {
        const auto digest=QCryptographicHash::hash(readFile(path),QCryptographicHash::Sha256).toHex();
        return library.importInspectedArchive(QUrl::fromLocalFile(path),name,false,QString::fromLatin1(digest));
    };
    std::atomic_int entered{0};
    std::atomic_bool release{false};
    library.setModrinthImportSource([&](const QUrl &u,qint64 size,QIODevice &out,ContentTransfer &task) {
        if(u.path()=="/base") return out.write("manifest")==size;
        if(u.path()!="/alpha" && u.path()!="/bravo") return false;
        ++entered;
        for(int i=0;i<1000 && !release && !task.cancelled();++i) QThread::msleep(5);
        return release && !task.cancelled() && out.write(mod)==size;
    });
    QEventLoop loop;
    QTimer tick; tick.setInterval(10);
    int completed=0, succeeded=0, result=0;
    QString successful;
    QObject::connect(&library,&Library::sharedImportFinished,&loop,[&](const QString &id,const QString &){
        if(!id.isEmpty()) { ++succeeded; successful=id; }
        if(++completed==2) loop.quit();
    });
    if(!start(a,"Alpha")) return 2;
    if(start(a,"Duplicate")) result=3;
    if(!start(b,"Bravo")) result=4;
    if(library.canQueueArchiveImport() || start(c,"Charlie")) result=5;
    const auto rows=library.archiveImportRows();
    if(rows.size()!=2 || library.count()!=1 || library.rowCount()!=3 ||
       library.data(library.index(0),Library::PackId).toString()!=existing ||
       !library.data(library.index(1),Library::PackId).toString().isEmpty() ||
       library.data(library.index(1),Library::ImportKey).toString()!=rows[0].toMap().value("key").toString() ||
       library.data(library.index(2),Library::ImportKey).toString()!=rows[1].toMap().value("key").toString() ||
       existingIndex.data(Library::PackId).toString()!=existing) result=6;
    QObject::connect(&tick,&QTimer::timeout,&loop,[&]{
        if(entered.load()<2) return;
        tick.stop();
        const auto downloading=library.archiveImportRows(true);
        const auto russian=library.archiveImportRows(false);
        const auto panel=library.installationOperations(true);
        const auto first=downloading.value(0).toMap(), second=downloading.value(1).toMap();
        if(downloading.size()!=2 || russian.size()!=2 || panel.size()!=2 ||
           first.value("step")!=QStringLiteral("Downloading modpack files") ||
           second.value("step")!=first.value("step") ||
           russian.value(0).toMap().value("step")!=QStringLiteral("Скачиваем файлы сборки") ||
           panel.value(0).toMap().value("key")!=first.value("key") ||
           panel.value(0).toMap().value("phase").toString()!=first.value("step").toString()+
                QStringLiteral(" · ")+first.value("progressText").toString()) result=10;
        if(rows.size()==2 && !library.cancelArchiveImport(rows[0].toMap().value("key").toString())) result=7;
        if(library.archiveImportRows(true).value(0).toMap().value("step")!=QStringLiteral("Cancelling import") ||
           library.installationOperations(true).value(0).toMap().value("phase")!=QStringLiteral("Cancelling import")) result=11;
        release=true;
    });
    tick.start();
    QTimer::singleShot(10000,&loop,&QEventLoop::quit);
    loop.exec();
    release=true;
    if(result) return result;
    if(entered!=2 || completed!=2 || succeeded!=1 || !library.canQueueArchiveImport() || library.sharedImportBusy()
       || library.total()!=2 || library.rowCount()!=2 || library.previewPack(successful).value("name").toString()!="Bravo"
       || library.previewPack(existing).value("name").toString()!="Existing") return 8;
    return 0;
}

inline bool friendReservations() {
    QTemporaryDir root;
    Library library;
    const auto catalog=root.filePath("local/library.json");
    if(!root.isValid() || !library.setOwnedPath(catalog)) return false;
    const auto profile=root.filePath("local"), dirs=QDir(profile).filePath("instances");
    const QDir records(QDir(profile).filePath(".withercc-instance-paths"));
    if(!QDir().mkpath(dirs)) return false;
    const auto stage=[&] {
        PackShareImport::Prepared value;
        value.game="1.20.1"; value.loader="Vanilla";
        value.stage=std::make_shared<ImportStage::Directory>(QDir(dirs).filePath(".withercc-import-XXXXXX"));
        const auto game=value.stage->filePath("instance/game");
        if(!value.stage->isValid() || !QDir().mkpath(game) || !put(game+"/options.txt","owned file"))
            value.error="fixture creation failed";
        return value;
    };
    QLockFile locked(catalog+".lock");
    auto prior=stage();
    if(!prior.error.isEmpty() || !locked.tryLock(0) ||
       !library.commitFriendPack(profile,prior,"Friend import",4096).isEmpty()) return false;
    if(!records.entryList(QDir::Files|QDir::Hidden|QDir::System).isEmpty() ||
       readFile(prior.stage->filePath("instance/game/options.txt"))!="owned file") return false;

    // Force the rollback move itself to fail. Do not lose the path record or
    // touch the verified payload now held in the final, owner-marked folder.
    auto stranded=stage();
    if(!stranded.error.isEmpty()) return false;
    bool blocked=false;
    const auto barrier=QObject::connect(&library,&Library::jobsChanged,&library,[&]{
        if(!blocked)
            blocked=QDir().mkdir(stranded.stage->filePath("instance"));
    });
    const auto failed=library.commitFriendPack(profile,stranded,"Preserve this pack",4096);
    QObject::disconnect(barrier);
    locked.unlock();
    const auto ids=records.entryList(QDir::Files|QDir::Hidden|QDir::System);
    if(!failed.isEmpty() || !blocked || ids.size()!=1 || library.total()!=0) return false;
    const auto recovered=PackFiles::instancePath(profile,ids.front());
    if(recovered.isEmpty() || readFile(QDir(recovered).filePath("game/options.txt"))!="owned file") return false;
    const auto clean=stage();
    const auto id=library.commitFriendPack(profile,clean,"Friend import",4096);
    return !id.isEmpty() && QFileInfo(PackFiles::instancePath(profile,id)).fileName()==
        PackFiles::namedInstanceComponent("Friend import");
}

inline int run() {
    QTemporaryDir root;
    const auto catalog=root.filePath("local/library.json"), path=root.filePath("example.mrpack");
    const auto url=QUrl::fromLocalFile(path);
    const auto mod=jar("{}", "META-INF/mods.toml");
    Library library;
    if(!root.isValid() || !put(path,archive(mod)) || !library.setOwnedPath(catalog)) return 1;
    QEventLoop loop;
    QTimer watchdog;
    watchdog.setSingleShot(true);
    QObject::connect(&watchdog,&QTimer::timeout,[]{qFatal("Import timed out");});
    watchdog.start(20000);
    QString id,message;
    QVariantMap preview;
    QObject::connect(&library,&Library::archiveInspected,&loop,[&](QUrl,QVariantMap data,QString error){
        preview=data; message=error; loop.quit();
    });
    QObject::connect(&library,&Library::sharedImportFinished,&loop,[&](QString key,QString notice){
        id=key; message=notice; loop.quit();
    });
    enum Mode {Good,BadHash,Overrun,Offline,Cancel} mode=Good;
    int calls=0;
    library.setModrinthImportSource([&](const QUrl &u,qint64 size,QIODevice &out,ContentTransfer &task) {
        ++calls;
        if(u.path()=="/base") return out.write("manifest")==size;
        if(u.path()!="/main" || mode==Offline) return false;
        if(mode==Overrun) return out.write(mod+"x")>0;
        if(mode==BadHash) return out.write(QByteArray(size,'!'))==size;
        if(mode==Cancel) {
            for(int i=0;i<500 && !task.cancelled();++i) QThread::msleep(5);
            return false;
        }
        return out.write(mod)==size;
    });
    if(!library.inspectLocalArchive(url,false)) return 2;
    loop.exec();
    if(calls || preview["pending"].toInt()!=2 || preview["embedded"].toInt()!=3) {qWarning()<<preview<<message;return 3;}
    auto fingerprint=preview["fingerprint"].toString();
    const auto instances=root.filePath("local/instances");
    auto attempt=[&](QString expected) {
        id.clear(); message.clear(); calls=0;
        if(!library.importInspectedArchive(url,"New",false,fingerprint)) return false;
        loop.exec();
        QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        qInfo()<<message;
        return id.isEmpty() && !library.count() && message.contains(expected) &&
            QDir(instances).entryList(QDir::AllEntries|QDir::Hidden|QDir::NoDotAndDotDot).isEmpty();
    };
    mode=BadHash;
    if(!attempt("SHA-512") || calls!=3) return 4;
    mode=Overrun;
    if(!attempt("Размер")) return 5;
    mode=Offline;
    if(!attempt("скачать")) return 6;
    mode=Cancel;
    QTimer progress;
    QObject::connect(&progress,&QTimer::timeout,&loop,[&]{
        const auto status=library.sharedImportStatus();
        if(status["downloading"].toBool() && status["fraction"].toDouble()>0 && status["fraction"].toDouble()<1)
            library.cancelSharedImport();
    });
    progress.start(5);
    if(!attempt("отменён")) return 7;
    progress.stop();
    mode=Good;
    if(!QFile::remove(path) || !put(path,archive(mod,"https://cdn.modrinth.com.invalid/main")) ||
       !attempt("изменился") || calls) return 8;
    auto refresh=[&] {fingerprint=QString::fromLatin1(QCryptographicHash::hash(readFile(path),QCryptographicHash::Sha256).toHex());};
    refresh();
    if(!attempt("разрешённого") || calls) return 9;
    if(!QFile::remove(path) || !put(path,archive(mod,"https://github.com/main",true))) return 10;
    refresh();
    if(!attempt("Манифест") || calls) return 11;
    if(!QFile::remove(path) || !put(path,archive(mod))) return 12;
    refresh();
    QLockFile busy(catalog+".lock");
    if(!busy.tryLock(0) || !attempt("другим экземпляром") || calls!=3) return 20;
    busy.unlock();
    // The verified payload moved back to staging, so the failed catalogue save
    // must not reserve the unsuffixed instance name for a UUID that never existed.
    const QDir reservations(root.filePath("local/.withercc-instance-paths"));
    if(!reservations.entryList(QDir::Files|QDir::Hidden|QDir::System).isEmpty()) return 43;
    calls=0;
    if(!library.importInspectedArchive(url,"New",false,fingerprint)) return 13;
    loop.exec();
    qInfo()<<message;
    Library fresh;
    if(id.isEmpty() || calls!=2 || !fresh.setOwnedPath(catalog) || fresh.count()!=1) return 14;
    const auto p=fresh.previewPack(id);
    const auto instance=PackFiles::ensureFolder(root.filePath("local"),id,false);
    if(instance.isEmpty() || QFileInfo(instance).fileName()!=PackFiles::namedInstanceComponent("New")) return 16;
    const auto game=instance+"/game/";
    if(p["game"]!="1.20.1" || p["loader"]!="Forge" || p["build"]!="1.20.1-47.2.0" ||
       p["pendingFiles"].toInt()!=0 || p["name"]!="New" || p["prepared"].toBool()) return 15;
    if(readFile(game+"mods/a.jar")!=mod || readFile(game+"options.txt")!="music:0" ||
       readFile(game+"config/base.txt")!="client" || readFile(game+"config/extra.txt")!="extra" ||
       QDir(game+"mods").entryList(QDir::Files)!=QStringList{"a.jar"}) return 16;
    const auto plan=PackPending::plan(instance);
    if(!plan.valid || plan.rows.size()!=1 || !PackPending::registered(game,plan.rows.at(0),plan.receipts)) return 17;
    bool ok=false;
    QObject::connect(&fresh,&Library::pendingFileFinished,&loop,[&](QString,bool result,QString){ok=result;loop.quit();});
    if(!fresh.verifyInstalledPendingFiles(id)) return 18;
    loop.exec();
    if(!ok) return 19;
    const auto cache=ModJarCache::entry(root.filePath("local"),"a.jar",mod.size(),sha(mod));
    const auto overwrite=[](const QString &path,const QByteArray &bytes){
        QFile out(path);
        return out.open(QIODevice::WriteOnly|QIODevice::Truncate) && out.write(bytes)==bytes.size() && out.flush();
    };
    if(readFile(cache)!=mod || !overwrite(game+"mods/a.jar","changed in original")) return 21;
    auto importAgain=[&](const QString &name){
        calls=0; id.clear();
        if(!library.importInspectedArchive(url,name,false,fingerprint)) return false;
        loop.exec();
        const auto cachedInstance=PackFiles::ensureFolder(root.filePath("local"),id,false);
        return !cachedInstance.isEmpty() && QFileInfo(cachedInstance).fileName()!=id &&
               readFile(cachedInstance+"/game/mods/a.jar")==mod;
    };
    mode=Offline; // config still uses its two routes; the JAR route must not be used.
    if(!importAgain("Cached") || calls!=2 || readFile(game+"mods/a.jar")!="changed in original") return 22;
    if(!overwrite(cache,QByteArray(mod.size(),'!'))) return 23;
    mode=Good;
    if(!importAgain("Repaired") || calls!=3 || readFile(cache)!=mod) return 24;
    mode=Offline;
    if(!importAgain("Recovered") || calls!=2) return 25;
    const auto mod2=jar("different same name","META-INF/mods.toml");
    if(!QFile::remove(path) || !put(path,archive(mod2))) return 26;
    refresh();
    id.clear(); calls=0;
    if(!library.importInspectedArchive(url,"New version",false,fingerprint)) return 27;
    loop.exec();
    if(!id.isEmpty() || calls!=3 || !message.contains("скачать")) return 28;
    using namespace ModpackCatalog;
    if(!link("https://modrinth.com/modpack/adrenaline/version/z0yA5wkL") ||
       link("https://modrinth.com.other.test/modpack/adrenaline") ||
       link("https://modrinth.com/modpack/adrenaline?override=true") ||
       link("https://user@modrinth.com/modpack/adrenaline") || link("https://modrinth.com/modpack/../adrenaline")) return 29;
    const auto trusted=QJsonObject{{"url","https://cdn.modrinth.com/data/BYN9yKrV/versions/z0yA5wkL/example.mrpack"},
        {"filename","example.mrpack"},{"size",123},{"hashes",QJsonObject{{"sha512",QString(128,'a')}}}};
    QJsonObject candidate{{"id","z0yA5wkL"},{"project_id","BYN9yKrV"},{"status","listed"},
        {"loaders",QJsonArray{"fabric"}},{"game_versions",QJsonArray{"1.20.1"}},{"files",QJsonArray{trusted}}};
    if(release(candidate,"BYN9yKrV").isEmpty() || !release(candidate,"Bad00001").isEmpty()) return 30;
    auto foreign=trusted; foreign["url"]="https://cdn.modrinth.com.other.test/example.mrpack";
    candidate["files"]=QJsonArray{foreign};
    if(!release(candidate,"BYN9yKrV").isEmpty()) return 31;
    candidate["files"]=QJsonArray{trusted,trusted};
    if(!release(candidate,"BYN9yKrV").isEmpty()) return 32;
    candidate["files"]=QJsonArray{trusted};
    candidate["date_published"]="2026-01-01T10:00:00Z";
    QJsonObject later=candidate,beta=candidate,other=candidate;
    const auto set=[&](QJsonObject &r,const QString &id,const QString &date,const QString &kind,QChar digest){
        auto file=trusted;
        file["url"]="https://cdn.modrinth.com/data/BYN9yKrV/versions/"+id+"/example.mrpack";
        file["hashes"]=QJsonObject{{"sha512",QString(128,digest)}};
        r["files"]=QJsonArray{file};r["id"]=id;r["date_published"]=date;r["version_type"]=kind;
    };
    set(later,"next0001","2026-01-02T10:00:00Z","release",'b');
    set(beta,"beta0001","2026-01-03T10:00:00Z","beta",'c');
    set(other,"next0002","2026-01-04T10:00:00Z","release",'d');other["loaders"]=QJsonArray{"forge"};
    const QJsonObject saved{{"Project","BYN9yKrV"},{"Version","z0yA5wkL"},{"Sha512",QString(128,'a')}};
    const auto mock=[&](const QUrl &u,qint64,ContentTransfer &) {
        return u.path()=="/v2/version/z0yA5wkL"?QJsonDocument(candidate).toJson():
            u.hasQuery()?QJsonDocument(QJsonArray{other,beta,candidate,later}).toJson():QByteArray{};
    };
    ContentTransfer releaseTask;
    const auto next=newer(mock,saved,"1.20.1","Fabric",releaseTask);
    if(next.value("next").toMap().value("id")!="next0001") return 33;
    auto wrong=saved;wrong["Sha512"]=QString(128,'f');
    if(!newer(mock,wrong,"1.20.1","Fabric",releaseTask).contains("error")) return 34;
    return 0;
}
}
