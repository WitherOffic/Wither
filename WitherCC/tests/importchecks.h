#pragma once
#include "jarfixture.h"
#include "../src/packpending.h"
#include "../src/modjarcache.h"
#include "../src/modpackcatalog.h"
#include "../src/packfiles.h"
#include <QEventLoop>
#include <QCoreApplication>
#include <QEvent>
#include <QTimer>
#include <QThread>
#include <QDebug>

namespace ImportChecks {
using namespace JarFixture;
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
    calls=0;
    if(!library.importInspectedArchive(url,"New",false,fingerprint)) return 13;
    loop.exec();
    qInfo()<<message;
    Library fresh;
    if(id.isEmpty() || calls!=2 || !fresh.setOwnedPath(catalog) || fresh.count()!=1) return 14;
    const auto p=fresh.previewPack(id);
    const auto instance=PackFiles::ensureFolder(root.filePath("local"),id,false);
    if(instance.isEmpty() || QFileInfo(instance).fileName()==id) return 16;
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
