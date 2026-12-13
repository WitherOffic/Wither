#include "contentdownload.h"
#include "servercurseforge.h"
#include <QEventLoop>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

namespace ServerCurseForge {
namespace {
QString tr(const char *text) { return QString::fromUtf8(text); }
QByteArray key() {
    const auto value=qgetenv("WITHER_CURSEFORGE_API_KEY");
    if(value.size()>512 || value.isEmpty()) return {};
    for(const char c:value) if(c<33 || c>126) return {};
    return value;
}
int loaderId(const QString &loader) {
    return loader=="forge"?1:loader=="fabric"?4:loader=="quilt"?5:loader=="neoforge"?6:0;
}
bool supported(const Target &target) {return target.supported() && (target.plugin() || loaderId(target.loader));}
int category(const Target &target) {return target.plugin()?5:6;}
bool project(const QJsonObject &o,const Target &t) {
    return o["id"].toInt()>0 && o["isAvailable"]==QJsonValue(true) &&
        o["gameId"].toInt()==432 && o["classId"].toInt()==category(t);
}
QUrl api(const QString &path,const Target &target,int page=0,const QString &query={}) {
    QUrl url("https://api.curseforge.com/v1/mods"+path);
    if(!page) return url;
    QUrlQuery args;
    args.addQueryItem("gameVersion",target.game);
    if(!target.plugin()) args.addQueryItem("modLoaderType",QString::number(loaderId(target.loader)));
    args.addQueryItem("pageSize",QString::number(page));
    if(path=="/search") {
        args.addQueryItem("gameId","432");args.addQueryItem("classId",QString::number(category(target)));
        args.addQueryItem("searchFilter",QString::fromLatin1(QUrl::toPercentEncoding(query)));
    }
    url.setQuery(args);
    return url;
}
QByteArray exactHash(const QJsonValue &hashes) {
    static const QRegularExpression hex(R"(\A[0-9a-fA-F]{40}\z)");
    // Require SHA-1 metadata; do not silently fall back to a malformed or duplicate value.
    QByteArray result;
    for(const auto &item:hashes.toArray()) {
        const auto row=item.toObject();
        if(row["algo"].toInt()!=1) continue;
        const auto value=row["value"].toString();
        if(!result.isEmpty() || !hex.match(value).hasMatch()) return {};
        result=QByteArray::fromHex(value.toLatin1());
    }
    return result;
}
bool fileHash(const QString &path,const File &expected,ContentTransfer &task) {
    const QFileInfo f(path);
    QFile file(path);
    if(!f.isFile() || PackFiles::redirected(f) || !PackFiles::plainDirectoryTree(f.absolutePath()) ||
       f.size()!=expected.size || !file.open(QIODevice::ReadOnly)) return false;
    QCryptographicHash sha(QCryptographicHash::Sha1);
    qint64 n=0;
    while(!file.atEnd()) {
        if(task.cancelled()) return false;
        const auto part=file.read(128*1024);
        if(part.isEmpty() || part.size()>expected.size-n) return false;
        n+=part.size();sha.addData(part);
    }
    return !task.cancelled() && n==expected.size && sha.result()==expected.hash;
}
}
bool keyAvailable() {return !key().isEmpty();}
Read manualApi(QNetworkAccessManager &net,QDeadlineTimer &deadline) {
    const auto token=key();
    return [&net,&deadline,token](const QUrl &url,ContentTransfer &task) {
        static const QRegularExpression route(R"(\A/v1/mods/(search|[1-9][0-9]{0,9}(/files)?)\z)");
        if(token.isEmpty() || task.cancelled() || deadline.hasExpired() || url.scheme()!="https" ||
           url.authority()!="api.curseforge.com" || url.hasFragment() || !route.match(url.path()).hasMatch())
            return QJsonDocument{};
        QNetworkRequest req(url);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
        req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
        req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
        req.setTransferTimeout(int(qMin<qint64>(15000,deadline.remainingTime())));
        req.setRawHeader("Accept","application/json");
        req.setRawHeader("Accept-Encoding","identity");
        req.setRawHeader("x-api-key",token);
        auto *reply=net.get(req);
        reply->setReadBufferSize(64*1024);
        QByteArray data;
        QEventLoop loop;
        QTimer poll;bool bad=false;
        const auto abort=[&]{bad=true;if(reply->isRunning()) reply->abort();};
        const auto read=[&]{
            if(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()!=200) {abort();return;}
            while(reply->bytesAvailable()) {
                const auto part=reply->read(16384);
                if(part.isEmpty()) break;
                if(part.size()>2*1024*1024-data.size()) {abort();return;}
                data+=part;
            }
        };
        QObject::connect(&poll,&QTimer::timeout,&loop,[&] {if(task.cancelled() || deadline.hasExpired())abort();});
        QObject::connect(reply,&QIODevice::readyRead,&loop,read);
        QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
        poll.start(50);
        if(!reply->isFinished())loop.exec();
        read();
        const auto result=!bad && !task.cancelled() && reply->error()==QNetworkReply::NoError?
            QJsonDocument::fromJson(data):QJsonDocument{};
        delete reply;
        return result;
    };
}
Result search(const Target &target,const QString &query,const Read &read,ContentTransfer &task) {
    if(!supported(target) || query.trimmed().isEmpty() || query.size()>120 || !read)
        return {tr("Введите название дополнения для поддерживаемого сервера.")};
    for(const auto c:query) if(c.category()==QChar::Other_Control || c.category()==QChar::Other_Format)
        return {tr("Проверьте текст поиска.")};
    const auto raw=read(api("/search",target,20,query.trimmed()),task).object().value("data");
    if(!raw.isArray()) return {tr("Каталог CurseForge недоступен. Проверьте разрешённый ключ или повторите позже.")};
    Result result;QSet<int> seen;
    const auto rows=raw.toArray();
    for(qsizetype i=0;i<qMin<qsizetype>(20,rows.size());++i) {
        const auto o=rows.at(i).toObject();const auto id=o["id"].toInt();
        const auto name=o["name"].toString().simplified().left(140);
        if(!project(o,target) || name.isEmpty() || seen.contains(id)) continue;
        seen.insert(id);
        result.projects.append(QVariantMap{{"id",id},{"name",name},{"summary",o["summary"].toString().simplified().left(180)}});
    }
    return result;
}
Result releases(const Target &target,int id,const Read &read,ContentTransfer &task) {
    if(!supported(target) || id<1 || !read) return {tr("Нужен совместимый проект CurseForge.")};
    const auto detail=read(api("/"+QString::number(id),target),task).object().value("data").toObject();
    if(!project(detail,target) || detail["id"].toInt()!=id) return {tr("CurseForge не подтвердил нужный проект.")};
    const auto fileData=read(api("/"+QString::number(id)+"/files",target,50),task).object().value("data");
    if(!fileData.isArray() || fileData.toArray().size()>50) return {tr("Не удалось получить выпуски CurseForge.")};
    QList<File> accepted;QSet<int> seen;
    const QStringList loaders{"forge","fabric","quilt","neoforge","liteloader","rift","cauldron"};
    for(const auto &item:fileData.toArray()) {
        if(task.cancelled()) return {ContentTransfer::cancelMessage()};
        const auto o=item.toObject();const auto fid=o["id"].toInt();
        const auto name=o["fileName"].toString();const auto bytes=o["fileLength"].toInteger(-1);
        const auto sha=exactHash(o["hashes"]);const auto tags=o["gameVersions"].toArray();
        if(fid<1 || seen.contains(fid) || o["modId"].toInt()!=id || o["gameId"].toInt()!=432 ||
           o["isAvailable"]!=QJsonValue(true) || o["releaseType"].toInt()!=1 ||
           o["isEarlyAccessContent"].toBool() || o["isServerPack"].toBool() ||
           !WorldZip::safeName(name) || name.size()>255 || !name.endsWith(".jar",Qt::CaseInsensitive) ||
           bytes<22 || bytes>256LL*1024*1024 || sha.size()!=20 || !tags.contains(target.game)) continue;
        QSet<QString> kinds;
        for(const auto &tag:tags) if(loaders.contains(tag.toString().toLower())) kinds.insert(tag.toString().toLower());
        if(!target.plugin() && !kinds.isEmpty() && !kinds.contains(target.loader)) continue;
        const auto dep=o["dependencies"];
        if(!dep.isArray() || dep.toArray().size()>64) continue;
        QList<int> needed;bool conflict=false,bad=false;
        for(const auto &r:dep.toArray()) {
            const auto link=r.toObject();const auto type=link["relationType"].toInt();
            if(type==5) conflict=true;
            if(type!=3 && type!=6) continue;
            const auto dependency=link["modId"].toInt();
            if(dependency<1) {bad=true;break;}
            if(!needed.contains(dependency)) needed.append(dependency);
        }
        if(bad) continue;
        seen.insert(fid);
        accepted.append({id,fid,name,bytes,sha,QDateTime::fromString(o["fileDate"].toString(),Qt::ISODate),needed,conflict,
            detail["allowModDistribution"]!=QJsonValue(true) || o["downloadUrl"].toString().isEmpty()});
    }
    std::sort(accepted.begin(),accepted.end(),[](const File &a,const File &b){return a.date==b.date?a.id>b.id:a.date>b.date;});
    if(accepted.isEmpty()) return {tr("Нет стабильного совместимого JAR с проверяемым размером и SHA-1.")};
    return {{},{},accepted};
}
Result plan(const Target &target,int id,int exact,const Read &read,ContentTransfer &task) {
    if(exact<1) return {tr("Выберите выпуск CurseForge.")};
    QSet<int> visiting,done; QSet<QString> names; QList<File> all; qint64 bytes=0;
    std::function<QString(int,int)> visit=[&](int id,int version) -> QString {
        if(task.cancelled()) return ContentTransfer::cancelMessage();
        if(done.contains(id)) return {};
        if(visiting.contains(id)) return tr("Цикл обязательных зависимостей CurseForge.");
        if(visiting.size()+done.size()>=20) return tr("Слишком много обязательных зависимостей.");
        visiting.insert(id);
        const auto options=releases(target,id,read,task);
        if(!options.error.isEmpty()) return tr("Проект %1 · ").arg(id)+options.error;
        const auto chosen=std::find_if(options.files.cbegin(),options.files.cend(),[&](const auto &f){return !version || f.id==version;});
        if(chosen==options.files.cend() || chosen->conflict || names.contains(WorldZip::portableKey(chosen->name)) ||
           (bytes+=chosen->size)>512LL*1024*1024)
            return tr("Выпуск недоступен, объявляет конфликт или совпадает имя JAR.");
        names.insert(WorldZip::portableKey(chosen->name));
        for(const auto dep:chosen->required) if(const auto problem=visit(dep,0);!problem.isEmpty()) return problem;
        all.append(*chosen); visiting.remove(id);done.insert(id);
        return {};
    };
    const auto error=visit(id,exact);
    return {error,{},error.isEmpty()?all:QList<File>{}};
}
ServerAddonImport::Result prepare(const QString &root,const QString &profile,const QString &dir,const QString &loader,
    const Target &target,const QList<File> &files,const QUrl &folder,ContentTransfer &task) {
    const auto fail=[](const QString &s){return ServerAddonImport::Result{{},s};};
    const auto base=folder.toLocalFile();
    if(!supported(target) || files.isEmpty() || !folder.isLocalFile() || !folder.host().isEmpty() ||
       folder.hasQuery() || folder.hasFragment() || !QDir::isAbsolutePath(base) || base.startsWith("//") ||
       !PackFiles::plainDirectoryTree(base) || !PackFiles::plainDirectoryTree(dir))
        return fail(tr("Выберите обычную локальную папку со скачанными JAR."));
    const auto installDir=QDir(dir).filePath(target.plugin()?"plugins":"mods");
    QList<QUrl> picked;QList<File> pending,reused;QStringList missing;
    for(const auto &entry:files) {
        if(task.cancelled()) return fail(ContentTransfer::cancelMessage());
        const auto old=QDir(installDir).filePath(entry.name);
        if(QFileInfo::exists(old) || PackFiles::redirected(QFileInfo(old))) {
            if(!fileHash(old,entry,task)) return fail(tr("Одноимённый JAR на сервере отличается; замены не будет: ")+entry.name);
            reused.append(entry);picked.append(QUrl::fromLocalFile(old));pending.append(entry);continue;
        }
        const auto local=QDir(base).filePath(entry.name);
        if(!QFileInfo::exists(local)) {missing.append(entry.name);continue;}
        picked.append(QUrl::fromLocalFile(local));pending.append(entry);
    }
    if(!missing.isEmpty()) return fail(tr("Не хватает обязательных файлов: ")+missing.join(", "));
    if(pending.size()==reused.size()) return fail(tr("Все файлы этого выпуска уже установлены."));
    auto staged=ServerAddonImport::prepare(root,profile,dir,loader,picked,task);
    if(!staged.batch) return staged;
    if(staged.batch->files.size()!=pending.size()) return fail(tr("Несколько записей ссылаются на один файл."));
    bool unknown=false;
    for(qsizetype i=0;i<staged.batch->files.size();++i) {
        const auto &entry=staged.batch->files.at(i);const auto &wanted=pending.at(i);
        if(entry.file!=wanted.name || !fileHash(entry.staged,wanted,task))
            return fail(task.cancelled()?ContentTransfer::cancelMessage():tr("Размер или SHA-1 не совпал: ")+wanted.name);
        const auto family=entry.format.toLower();
        if(entry.client || (entry.folder=="plugins")!=target.plugin() ||
           (!target.plugin() && family!=target.loader && !(target.loader=="quilt" && family=="fabric")))
            return fail(tr("JAR не соответствует загрузчику или предназначен для клиента: ")+entry.file);
        unknown|=!target.plugin() && !entry.sideConfirmed;
    }
    // Inspect reused JAR metadata too, but do not modify those files.
    QSet<QString> reusedNames;
    for(const auto &f:reused) reusedNames.insert(f.name);
    staged.batch->files.removeIf([&](const auto &f){return reusedNames.contains(f.file);});
    // Existing dependencies are validated again while installation owns the server lock.
    staged.batch->checkBeforeInstall=[installDir,reused](ContentTransfer &transfer) {
        for(const auto &f:reused)
            if(!fileHash(QDir(installDir).filePath(f.name),f,transfer))
                return tr("Уже установленная зависимость изменилась: ")+f.name;
        return QString{};
    };
    staged.batch->forceDisabled=unknown;
    staged.batch->provider="CurseForge";
    return staged;
}
}


