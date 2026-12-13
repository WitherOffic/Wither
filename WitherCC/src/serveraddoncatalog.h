#pragma once
#include "modrinthcontent.h"
#include "serveraddonimport.h"

namespace ServerAddonCatalog {
struct Target {
    QString game,loader;
    bool plugin() const { return loader=="paper" || loader=="folia" || loader=="purpur"; }
    bool supported() const { return ModrinthContent::token(game) &&
        (plugin() || !ModrinthContent::clientLoader(loader).isEmpty()); }
    QString type() const { return plugin()?"plugin":"mod"; }
    bool operator==(const Target &) const = default;
};
struct Release { QString project,version; ModrinthContent::Asset file; bool client=false; };
struct Result { QString error; QVariantList rows; QList<Release> plan; };
inline QString msg(const char *text) { return QString::fromUtf8(text); }
inline bool server(const QJsonObject &o) {
    const auto side=o.value("server_side").toString();
    return side=="required" || side=="optional";
}
inline bool environment(const QJsonObject &o) {
    static const QStringList allowed{"client_and_server","server_only","server_only_client_optional",
           "dedicated_server_only","client_or_server","client_or_server_prefers_both"};
    return allowed.contains(o.value("environment").toString());
}
inline QUrl searchUrl(const Target &target,const QString &query) {
    if(!target.supported() || query.size()>100) return {};
    for(auto ch:query) if(ch.category()==QChar::Other_Control || ch.category()==QChar::Other_Format) return {};
    const auto encode=[](const QString &s){return QUrl::toPercentEncoding(s);};
    QJsonArray facets{QJsonArray{"all_project_types:"+target.type()},QJsonArray{"versions:"+target.game},
        QJsonArray{"categories:"+target.loader},QJsonArray{"server_side:required","server_side:optional"}};
    return QUrl::fromEncoded("https://api.modrinth.com/v2/search?limit=20&index=relevance&query="+
        encode(query.trimmed())+"&facets="+QUrl::toPercentEncoding(QJsonDocument(facets).toJson(QJsonDocument::Compact)));
}
using Read = std::function<QJsonDocument(const QUrl &,ContentTransfer &)>;
inline Read network(QNetworkAccessManager &net,QDeadlineTimer &deadline) {
    return [&net,&deadline](const QUrl &url,ContentTransfer &task) {
        QByteArray bytes;
        if(!ModrinthContent::metadata(net,url,bytes,deadline,task,nullptr).ok) return QJsonDocument{};
        return QJsonDocument::fromJson(bytes);
    };
}
inline Result search(const Target &target,const QString &query,const Read &read,ContentTransfer &task) {
    const auto url=searchUrl(target,query);
    if(url.isEmpty()) return {msg("Для этого ядра и версии нет каталога совместимых дополнений.")};
    const auto hits=read(url,task).object().value("hits");
    if(!hits.isArray()) return {msg("Каталог недоступен. Попробуйте ещё раз.")};
    Result result; QSet<QString> seen;
    const auto values=hits.toArray();
    for(qsizetype i=0;i<qMin<qsizetype>(20,values.size());++i) {
        const auto row=values.at(i).toObject(); const auto id=row.value("project_id").toString();
        const auto title=row.value("title").toString().simplified().left(140);
        if(!ModrinthContent::id(id) || title.isEmpty() || seen.contains(id) || !server(row) ||
           !row.value("versions").toArray().contains(target.game)) continue;
        seen.insert(id);
        result.rows.append(QVariantMap{{"id",id},{"title",title},
            {"summary",row.value("description").toString().simplified().left(155)}});
    }
    return result;
}
inline Result resolve(const Target &target,const QString &root,const Read &read,ContentTransfer &task) {
    using namespace ModrinthContent;
    Result result;
    QHash<QString,QString> selected;
    QSet<QString> pending,names;
    QHash<QString,QJsonObject> exactRows;
    if(!target.supported() || !id(root)) return {msg("Нужен совместимый проект Modrinth.")};
    const auto exactRow=[&](const QString &exact) {
        if(!exactRows.contains(exact))
            exactRows.insert(exact,read(QUrl("https://api.modrinth.com/v2/version/"+exact),task).object());
        return exactRows.value(exact);
    };
    qint64 total=0;
    std::function<QString(const QString &,const QString &)> visit=[&](const QString &key,const QString &exact)->QString {
        if(task.cancelled()) return ContentTransfer::cancelMessage();
        if(!id(key) || (!exact.isEmpty() && !id(exact))) return msg("Некорректный ID зависимости Modrinth.");
        if(selected.contains(key))
            return !exact.isEmpty() && selected.value(key)!=exact ? msg("Дополнения требуют разные версии одной зависимости.") : QString{};
        if(pending.contains(key)) return msg("В зависимостях найден цикл.");
        if(selected.size()+pending.size()>=12) return msg("Слишком много обязательных зависимостей.");
        pending.insert(key);
        const auto project=read(QUrl("https://api.modrinth.com/v2/project/"+key),task).object();
        const auto type=project.value("project_type").toString();
        if(project.value("id").toString()!=key || (type!="mod" && type!="plugin") || !server(project))
            return msg("Совместимость проекта с сервером не подтверждена.");
        QJsonObject version;
        const auto fits=[&](const QJsonObject &v) {
            return v.value("project_id").toString()==key && id(v.value("id").toString()) &&
                   v.value("status").toString()=="listed" &&
                   v.value("game_versions").toArray().contains(target.game) &&
                   v.value("loaders").toArray().contains(target.loader) &&
                   (v.value("environment").toString().isEmpty() ? server(project) : environment(v));
        };
        if(!exact.isEmpty()) {
            const auto v=exactRow(exact);
            if(fits(v) && v.value("id").toString()==exact) version=v;
        } else {
            auto versions=api(key,{},target.game,target.loader);
            versions.setQuery(versions.query(QUrl::FullyEncoded)+"&include_changelog=false",QUrl::StrictMode);
            const auto candidates=read(versions,task).array();
            QDateTime newest;
            for(const auto &value:candidates) {
                const auto v=value.toObject();
                if(!fits(v) || v.value("version_type").toString()!="release") continue;
                const auto date=QDateTime::fromString(v.value("date_published").toString(),Qt::ISODate);
                if(date.isValid() && (!newest.isValid() || date>newest)) { newest=date; version=v; }
            }
        }
        if(version.isEmpty()) return msg("Нет стабильной совместимой версии · ")+project.value("title").toString().left(140);
        const auto versionId=version.value("id").toString();
        const auto dependencies=version.value("dependencies");
        if(!dependencies.isArray() || dependencies.toArray().size()>64) return msg("Не удалось проверить зависимости.");
        for(const auto &value:dependencies.toArray()) {
            const auto dep=value.toObject();const auto kind=dep.value("dependency_type").toString();
            if(kind=="incompatible") return msg("Версия объявляет несовместимости. Проверьте проект и импортируйте вручную.");
            if(kind!="required") continue;
            auto child=dep.value("project_id").toString();
            const auto pinned=dep.value("version_id").toString();
            if(child.isEmpty() && id(pinned)) child=exactRow(pinned).value("project_id").toString();
            if(const auto problem=visit(child,pinned);!problem.isEmpty()) return problem;
        }
        const auto asset=ModrinthContent::resolve(QJsonDocument(version),{"mod",key,versionId,{}},
                                                 key,target.game,target.loader,true);
        if(!asset || asset->size>256LL*1024*1024 || names.contains(WorldZip::portableKey(asset->name)) ||
           (total+=asset->size)>512LL*1024*1024)
            return msg("Modrinth не предоставил однозначный JAR с SHA-512 или превышен лимит загрузки.");
        names.insert(WorldZip::portableKey(asset->name));
        result.plan.append({key,versionId,*asset,project.value("client_side").toString()=="required" ||
            version.value("environment").toString()=="client_and_server"});
        selected.insert(key,versionId);
        pending.remove(key);
        return {};
    };
    result.error=visit(root,{});
    if(!result.error.isEmpty()) result.plan.clear();
    return result;
}
inline ServerAddonImport::Result install(const QString &root,const QString &profile,const QString &dir,
          const QString &loader,const Target &target,const QList<Release> &plan,ContentTransfer &task,
          const ContentDownload::Source &source={}) {
    if(plan.isEmpty() || !PackFiles::plainDirectoryTree(root) || !PackFiles::plainDirectoryTree(dir))
        return {{},msg("Папка сервера больше недоступна.")};
    QTemporaryDir stage(QDir(root).filePath(".modrinth-XXXXXX"));
    if(!stage.isValid()) return {{},msg("Не удалось создать временную папку.")};
    QNetworkAccessManager net; QDeadlineTimer deadline(5*60*1000); QList<QUrl> paths;
    for(const auto &entry:plan) {
        const auto &asset=entry.file;
        const auto path=stage.filePath(asset.name);
        QFile file(path);
        if(!file.open(QIODevice::ReadWrite|QIODevice::NewOnly))
            return {{},msg("Не удалось открыть временный JAR.")};
        task.expected.store(asset.size);
        task.copied.store(0);
        bool downloaded=false;
        if(source) {
            ContentDownload::Sink sink(file,task,asset.size);
            downloaded=source(asset.url,asset.size,sink,task) && !sink.failed;
        } else downloaded=GitHubWorld::request(net,asset.url,false,file,asset.size,deadline,task).ok;
        if(!downloaded || !file.flush() || file.size()!=asset.size || !file.seek(0))
            return {{},task.cancelled()?ContentTransfer::cancelMessage():msg("Не удалось скачать JAR · ")+asset.name};
        QCryptographicHash sha(QCryptographicHash::Sha512);
        while(!file.atEnd()) {
            if(task.cancelled()) return {{},ContentTransfer::cancelMessage()};
            const auto chunk=file.read(128*1024);
            if(chunk.isEmpty()) return {{},msg("Не удалось проверить скачанный JAR.")};
            sha.addData(chunk);
        }
        if(sha.result()!=asset.hash) return {{},msg("SHA-512 не совпал · ")+asset.name};
        paths.append(QUrl::fromLocalFile(path));
    }
    task.copied.store(0);
    const auto staged=ServerAddonImport::prepare(root,profile,dir,loader,paths,task);
    if(!staged.batch) return staged;
    for(const auto &file:staged.batch->files) {
        const auto family=file.format.toLower();
        const bool same=family==target.loader ||
            (target.loader=="quilt" && family=="fabric"); // matches recognized Quilt-compatible Fabric files
        if(file.client || (file.folder=="plugins")!=target.plugin() || (!target.plugin() && !same))
            return {{},msg("Содержимое JAR не соответствует серверу · ")+file.file};
    }
    task.copied.store(0);
    return ServerAddonImport::install(root,*staged.batch,false,task);
}
}

