#include "paperserver.h"
#include "packfiles.h"
#include "packreadiness.h"
#include "witherhttp.h"
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>

namespace PaperServer {
namespace {
constexpr qint64 MiB=1024*1024, MaxJar=200*MiB, MaxCatalogue=4*MiB;

bool https(const QUrl &u,const QString &host) {
    return u.isValid() && u.scheme()=="https" && u.host()==host && u.port(443)==443 &&
        !u.authority().contains('@') && !u.hasQuery() && !u.hasFragment();
}
bool writeNew(const QString &path,const QByteArray &bytes) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly|QIODevice::NewOnly) && f.write(bytes)==bytes.size() && f.flush();
}
QByteArray receipt(const Release &r) {
    QJsonObject body{{"game",r.version},{"build",r.build},{"sha256",QString::fromLatin1(r.sha256)},{"size",r.size}};
    if(!r.publisherMd5.isEmpty()) body["publisher_md5"]=QString::fromLatin1(r.publisherMd5);
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}
bool validJar(const QString &root,const Release &r,ContentTransfer &task,QByteArray *newSha=nullptr) {
    if(r.size<1 || r.size>MaxJar || !PackFiles::plainDirectoryTree(root)) return false;
    QFile f(QDir(root).filePath(jar(r.family)));
    const QFileInfo target(f);
    if(!target.isFile() || PackFiles::redirected(target) || !f.open(QIODevice::ReadOnly) || f.size()!=r.size) return false;
    QCryptographicHash hash(QCryptographicHash::Sha256), md5(QCryptographicHash::Md5);
    // All inputs are server launch jars; refuse a non-ZIP response even if upstream returns 200.
    if(!r.publisherMd5.isEmpty() && f.peek(4)!=QByteArray("PK\x03\x04",4)) return false;
    qint64 total=0;
    while(total<r.size && !task.cancelled()){
        const auto block=f.read(qMin(MiB,r.size-total));
        if(block.isEmpty()) return false;
        hash.addData(block);if(!r.publisherMd5.isEmpty()) md5.addData(block);total+=block.size();
    }
    if(task.cancelled() || total!=r.size || !f.atEnd() ||
       (!r.publisherMd5.isEmpty() && md5.result().toHex()!=r.publisherMd5)) return false;
    const auto sha=hash.result().toHex();
    if(newSha) {*newSha=sha;return true;}
    return sha==r.sha256;
}
}
bool safeVersion(const QString &version) {
    static const QRegularExpression allowed(QStringLiteral(R"(\A1\.21(?:\.[0-9]{1,2})?\z)"));
    return allowed.match(version).hasMatch();
}
bool safeBuild(const QString &build) {
    static const QRegularExpression allowed(QStringLiteral(R"(\A[1-9][0-9]{0,8}\z)"));
    return allowed.match(build).hasMatch();
}
FabricProfile::Document catalogue(Family family) {
    return [family](const QUrl &url,qint64 max,ContentTransfer &task){
        if(family==Family::Purpur) {
            if(!https(url,"api.purpurmc.org") || !url.path().startsWith("/v2/purpur/")) return QByteArray{};
        } else if(!https(url,"fill.papermc.io") || !url.path().startsWith("/v3/projects/"+project(family)+"/versions/")) return QByteArray{};
        return WitherHttp::publicDocument(url,max,task);
    };
}
ContentDownload::Source downloader(Family family) {
    if(family==Family::Purpur) return WitherHttp::downloadAtMost([](const QUrl &url) {
        static const QRegularExpression path(QStringLiteral(R"(\A/v2/purpur/1\.21(?:\.[0-9]{1,2})?/[1-9][0-9]{0,8}/download\z)"));
        return https(url,"api.purpurmc.org") && path.match(url.path(QUrl::FullyEncoded)).hasMatch();
    });
    return WitherHttp::download([](const QUrl &url) {
        return https(url,"fill-data.papermc.io") && url.path().startsWith("/v1/objects/");
    });
}
std::optional<Release> resolve(const QString &version,const QString &build,const FabricProfile::Document &doc,
                               ContentTransfer &task,QString &error,Family family) {
    const auto fail=[&](QString m){error=m.replace(QStringLiteral("Paper"),title(family));return std::optional<Release>{};};
    if(!safeVersion(version) || (!build.isEmpty() && !safeBuild(build)) || !doc || task.cancelled())
        return fail(QStringLiteral("Укажи Minecraft 1.21.x и номер сборки Paper либо оставь номер пустым."));
    if(family==Family::Purpur) {
        const auto prefix="/v2/purpur/"+version+"/";
        QUrl url("https://api.purpurmc.org");url.setPath(prefix+(build.isEmpty()?"latest":build));
        const auto bytes=doc(url,MaxCatalogue,task);
        if(task.cancelled() || bytes.size()>MaxCatalogue) return fail(QStringLiteral("Официальный каталог Paper недоступен."));
        const auto row=QJsonDocument::fromJson(bytes).object();
        const auto id=row["build"].toString();
        const auto md5=row["md5"].toString().toLower();
        static const QRegularExpression hex(QStringLiteral(R"(\A[0-9a-f]{32}\z)"));
        if(row["project"]!="purpur" || row["version"]!=version || row["result"]!="SUCCESS" ||
           !safeBuild(id) || (!build.isEmpty() && id!=build) || !hex.match(md5).hasMatch())
            return fail(QStringLiteral("Официальный каталог Paper не подтвердил версию, сборку или контрольную сумму."));
        url.setPath(prefix+id+"/download");
        error.clear();
        return Release{version,id.toInt(),{},0,url,family,md5.toLatin1()};
    }
    const auto path="/v3/projects/"+project(family)+"/versions/"+version+"/builds"+(build.isEmpty()?QString{}:"/"+build);
    QUrl url("https://fill.papermc.io");url.setPath(path);
    const auto bytes=doc(url,MaxCatalogue,task);
    const auto json=QJsonDocument::fromJson(bytes);
    if(task.cancelled() || bytes.size()>MaxCatalogue || (build.isEmpty()?!json.isArray():!json.isObject()))
        return fail(QStringLiteral("Официальный каталог Paper недоступен для этой версии."));
    const auto rows=build.isEmpty()?json.array():QJsonArray{json.object()};
    if(rows.size()>3000) return fail(QStringLiteral("Некорректный список сборок Paper."));
    QJsonObject best;int newest=0;QSet<int> seen;
    for(const auto &row:rows){
        const auto object=row.toObject();
        if(object["channel"]!="STABLE") continue;
        const int id=object["id"].toInt(-1);
        if(id<=0 || !safeBuild(QString::number(id)) || seen.contains(id) || (!build.isEmpty() && id!=build.toInt()))
            return fail(QStringLiteral("Официальный каталог Paper вернул неоднозначный номер сборки."));
        seen.insert(id);
        if(id>newest){newest=id;best=object;}
    }
    if(newest==0) return fail(QStringLiteral("Стабильная сборка Paper для этой версии не найдена."));
    const auto entry=best["downloads"].toObject()["server:default"].toObject();
    const auto name=project(family)+"-"+version+"-"+QString::number(newest)+".jar";
    const auto sha=entry["checksums"].toObject()["sha256"].toString();
    const auto size=entry["size"].toInteger(-1);
    const QUrl artifact(entry["url"].toString(),QUrl::StrictMode);
    static const QRegularExpression digest(QStringLiteral(R"(\A[0-9a-f]{64}\z)"));
    if(entry["name"]!=name || !digest.match(sha).hasMatch() || size<=0 || size>MaxJar ||
       !https(artifact,"fill-data.papermc.io") || artifact.path(QUrl::FullyEncoded)!="/v1/objects/"+sha+"/"+name)
        return fail(QStringLiteral("Файл Paper не соответствует официальной версии, размеру или SHA-256."));
    error.clear();
    return Release{version,newest,sha.toLatin1(),size,artifact,family};
}
VanillaPrepare::Result install(const QString &version,const QString &build,const QString &destination,
                               const VanillaPrepare::Source &mojang,const FabricProfile::Document &doc,
                               const ContentDownload::Source &download,ContentTransfer &task,Family family) {
    const auto fail=[family](QString m){return VanillaPrepare::Result{m.replace(QStringLiteral("Paper"),title(family))};};
    const auto stopped=[&]{return fail(QStringLiteral("Подготовка Paper отменена. Существующие файлы не менялись."));};
    if(task.cancelled()) return stopped();
    const QFileInfo target(destination);
    if(!download || !QDir::isAbsolutePath(destination) || destination.startsWith("//") || !WorldZip::safeName(target.fileName()) ||
       target.exists() || PackFiles::redirected(target) || !PackFiles::plainDirectoryTree(target.absolutePath()))
        return fail(QStringLiteral("Для Paper нужна новая локальная папка сервера."));
    QString error;
    auto release=resolve(version,build,doc,task,error,family);
    if(!release) return task.cancelled()?stopped():fail(error);
    const auto raw=VanillaPrepare::versionMetadata(version,mojang,task,error);
    const auto java=PackReadiness::javaMajor(QJsonDocument::fromJson(raw).object());
    if(raw.isEmpty() || java!=21) return task.cancelled()?stopped():fail(error.isEmpty()?QStringLiteral("Поддерживается Paper для Java 21."):error);
    QTemporaryDir stage(QDir(target.absolutePath()).filePath(".wither-"+project(family)+"-XXXXXX"));
    if(!stage.isValid()) return fail(QStringLiteral("Не удалось создать временную папку Paper."));
    const QDir folder(stage.path());
    {
        QFile f(folder.filePath(jar(family)));
        if(!f.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return fail(QStringLiteral("Не удалось записать JAR Paper."));
        const bool bounded=family==Family::Purpur;
        const auto limit=bounded?MaxJar:release->size;
        task.expected.store(bounded?0:limit);
        ContentDownload::Sink sink(f,task,limit);
        if(!download(release->url,limit,sink,task) || sink.failed || !f.flush())
            return task.cancelled()?stopped():fail(QStringLiteral("Не удалось скачать JAR Paper."));
        if(bounded) release->size=f.size();
    }
    if(!validJar(stage.path(),*release,task,family==Family::Purpur?&release->sha256:nullptr))
        return task.cancelled()?stopped():fail(QStringLiteral("Контрольная сумма JAR Paper не совпала."));
    if(!writeNew(folder.filePath(marker(family)),receipt(*release)) || !writeNew(folder.filePath("version.json"),raw) ||
       !writeNew(folder.filePath("server.properties"),"server-ip=127.0.0.1\nserver-port=25565\nonline-mode=true\nenable-rcon=false\nenable-query=false\n"))
        return fail(QStringLiteral("Не удалось записать профиль Paper."));
    if(!task.beginCommit()) return stopped();
    const QFileInfo current(destination);
    if(current.exists() || PackFiles::redirected(current) || !PackFiles::plainDirectoryTree(current.absolutePath()) ||
       !QDir(current.absolutePath()).rename(QFileInfo(stage.path()).fileName(),current.fileName()))
        return fail(QStringLiteral("Папка сервера Paper уже занята или недоступна."));
    stage.setAutoRemove(false);
    return {{},java,1};
}
bool verify(const QString &root,const Release &release,ContentTransfer &task,QString &error) {
    QFile f(QDir(root).filePath(marker(release.family)));
    auto expected=release;
    QByteArray local;
    if(PackFiles::plainDirectoryTree(root) && !PackFiles::redirected(QFileInfo(f)) &&
       f.open(QIODevice::ReadOnly) && f.size()<=4096) local=f.read(4097);
    if(release.family==Family::Purpur) {
        // The API publishes an MD5 checksum, not a SHA-256 pin. Recheck that publisher
        // checksum plus the SHA-256 captured at installation, both against the same file.
        const auto stored=QJsonDocument::fromJson(local).object();
        const auto pin=stored["sha256"].toString();
        static const QRegularExpression hex(QStringLiteral(R"(\A[0-9a-f]{64}\z)"));
        if(hex.match(pin).hasMatch()) {
            expected.sha256=pin.toLatin1();expected.size=stored["size"].toInteger(-1);
        }
    }
    if(local!=receipt(expected) || !validJar(root,expected,task)) {
        error=QStringLiteral("Профиль или JAR %1 не прошёл проверку SHA-256.").arg(title(release.family));return false;
    }
    error.clear();return true;
}
}
