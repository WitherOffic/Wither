#pragma once
#include "githubworlddownload.h"
#include "packmodgraph.h"
#include <QDateTime>
#include <QImageReader>
#include <QJsonArray>
#include <QUrlQuery>
#include <QVariantMap>
#include <optional>
#include <limits>

namespace ModrinthContent {
constexpr qint64 Limit=1LL<<30;
constexpr qint64 MetaLimit=2LL<<20;
struct Link {QString type,project,version; QUrl publicUrl;};
struct Asset {QString name; QUrl url; qint64 size; QByteArray hash;};
inline bool tls(const QUrl &url) {
    return url.isValid() && url.scheme()=="https" && url.authority()==url.host() &&
        !url.hasFragment() && !url.hasQuery();
}
inline bool token(const QString &value) {
    static const QRegularExpression allowed(R"(\A[A-Za-z0-9._+~-]{1,160}\z)");
    return value!="." && value!=".." && allowed.match(value).hasMatch();
}
inline bool id(const QString &value) {
    static const QRegularExpression allowed(R"(\A[A-Za-z0-9]{8}\z)");
    return allowed.match(value).hasMatch();
}
inline QString searchType(int kind) {
    return kind==1?QStringLiteral("mod"):kind==2?QStringLiteral("resourcepack"):kind==3?QStringLiteral("shader"):QString{};
}
inline QString clientLoader(const QString &loader) {
    const auto key=loader.trimmed().toLower();
    return key=="fabric" || key=="quilt" || key=="forge" || key=="neoforge"?key:QString{};
}
inline bool serverOnly(const QJsonValue &environment) {
    const auto name=environment.toString();
    if(name=="server_only" || name=="server_only_client_optional" || name=="dedicated_server_only") return true;
    for(const auto &item:environment.toArray()) if(item.isString() && serverOnly(item)) return true;
    return false;
}
inline std::optional<Link> parseLink(int kind,const QString &raw) {
    const auto type=searchType(kind);
    const QUrl url(raw.trimmed(),QUrl::StrictMode);
    if(type.isEmpty() || raw.size()>2048 || !tls(url) ||
       (url.host()!="modrinth.com" && url.host()!="www.modrinth.com")) return {};
    auto path=url.path(QUrl::FullyEncoded).mid(1);
    if(path.endsWith('/')) path.chop(1);
    auto parts=path.split('/');
    for(auto &part:parts) part=QUrl::fromPercentEncoding(part.toLatin1());
    if(parts.size()<2 || parts[0]!=type || !token(parts[1])) return {};
    QString version;
    if(parts.size()==4 && parts[2]=="version" && token(parts[3])) version=parts[3];
    else if(parts.size()!=2 && !(parts.size()==3 && parts[2]=="versions")) return {};
    return Link{type,parts[1],version,url};
}
inline QUrl api(const QString &project,const QString &version=QString{},const QString &game=QString{},const QString &loader=QString{}) {
    auto url=QUrl::fromEncoded((loader.isEmpty()?"https://api.modrinth.com/v3/project/":"https://api.modrinth.com/v2/project/")+
                              QUrl::toPercentEncoding(project));
    if(!game.isEmpty()) {
        auto path=url.toEncoded()+"/version";
        if(!version.isEmpty()) path+="/"+QUrl::toPercentEncoding(version);
        else {
            const auto term=[](const QString &s){return QUrl::toPercentEncoding(QString::fromUtf8(QJsonDocument(QJsonArray{s}).toJson(QJsonDocument::Compact)));};
            path+="?game_versions="+term(game);
            if(!loader.isEmpty()) path+="&loaders="+term(loader);
        }
        url=QUrl::fromEncoded(path);
    }
    return url;
}
inline std::optional<Asset> resolve(const QJsonDocument &data,const Link &link,const QString &project,const QString &game,const QString &loader={},bool forServer=false) {
    if(link.type=="mod" && clientLoader(loader).isEmpty() && !(forServer && (loader=="paper" || loader=="folia" || loader=="purpur"))) return {};
    const auto fits=[&](const QJsonObject &v) {
        return v.value("project_id").toString()==project && id(v.value("id").toString()) &&
               v.value("status").toString()=="listed" &&
               v.value("game_versions").toArray().contains(QJsonValue(game)) &&
               (link.type!="mod" || (v.value("loaders").toArray().contains(QJsonValue(loader)) && (forServer || !serverOnly(v.value("environment")))));
    };
    QJsonObject version;
    if(!link.version.isEmpty()) {
        const auto candidate=data.object();
        if(fits(candidate) && (candidate.value("id").toString()==link.version ||
                               candidate.value("version_number").toString()==link.version)) version=candidate;
    } else {
        QDateTime newest;
        for(const auto &row:data.array()) {
            const auto v=row.toObject();
            if(!fits(v) || v.value("version_type").toString()!="release") continue;
            const auto date=QDateTime::fromString(v.value("date_published").toString(),Qt::ISODate);
            if(date.isValid() && (!newest.isValid() || date>newest)) {newest=date; version=v;}
        }
    }
    QList<QJsonObject> candidates,primary;
    for(const auto &row:version.value("files").toArray()) {
        auto obj=row.toObject();
        if(!obj.value("filename").toString().endsWith(link.type=="mod"?".jar":".zip",Qt::CaseInsensitive)) continue;
        candidates.append(obj);
        if(obj.value("primary").toBool()) primary.append(obj);
    }
    const auto list=primary.isEmpty()?candidates:primary;
    if(list.size()!=1) return {};
    const auto file=list.first();
    const auto name=file.value("filename").toString();
    const auto hash=file.value("hashes").toObject().value("sha512").toString();
    const auto size=file.value("size").toInteger(-1);
    const QUrl url(file.value("url").toString(),QUrl::StrictMode);
    static const QRegularExpression hex(R"(\A[0-9a-fA-F]{128}\z)");
    const auto path=url.path(QUrl::FullyEncoded).split('/');
    if(!PackContentFiles::validLeaf(name) || !WorldZip::safeName(name) || !hex.match(hash).hasMatch() ||
       size<22 || size>Limit || !tls(url) || (url.host()!="cdn.modrinth.com" && url.host()!="cdn-raw.modrinth.com") ||
       path.size()!=6 || path[1]!="data" || path[2]!=project || path[3]!="versions" ||
       path[4]!=version.value("id").toString() || QUrl::fromPercentEncoding(path[5].toLatin1())!=name) return {};
    return Asset{name,url,size,QByteArray::fromHex(hash.toLatin1())};
}
constexpr int SearchPageSize=20, SearchMaxPage=249;
inline QUrl searchUrl(int kind,const QString &game,const QString &query,int page,const QString &loader={}) {
    const auto type=searchType(kind);
    const auto family=clientLoader(loader);
    if(type.isEmpty() || !token(game) || (kind==1 && family.isEmpty()) || query.size()>120 || page<0 || page>SearchMaxPage) return {};
    for(const auto ch:query) if(ch.category()==QChar::Other_Control || ch.category()==QChar::Other_Format) return {};
    const auto term=query.trimmed();
    QUrl url(QStringLiteral("https://api.modrinth.com/v2/search"));
    QJsonArray filters{QJsonArray{QStringLiteral("project_type:")+type},QJsonArray{QStringLiteral("versions:")+game}};
    if(kind==1) {
        filters.append(QJsonArray{QStringLiteral("categories:")+family});
        filters.append(QJsonArray{"client_side:required","client_side:optional"});
    }
    const auto facets=QJsonDocument(filters).toJson(QJsonDocument::Compact);
    url.setQuery("limit=20&offset="+QString::number(page*SearchPageSize)+"&index="+
        (term.isEmpty()?"downloads":"relevance")+"&facets="+QString::fromLatin1(QUrl::toPercentEncoding(QString::fromUtf8(facets)))+
        "&query="+QString::fromLatin1(QUrl::toPercentEncoding(term)),QUrl::StrictMode);
    return url;
}
inline bool mediaUrl(const QUrl &url);
inline GitHubWorld::Response metadata(QNetworkAccessManager &net,const QUrl &url,QByteArray &bytes,
                                     QDeadlineTimer &deadline,ContentTransfer &meter,PackModGraph::Source *source) {
    if(source) {
        if(meter.cancelled() || deadline.hasExpired()) return {};
        QJsonDocument data;
        try {data=source->read(url,meter);} catch(...) {return {};}
        bytes=data.toJson(QJsonDocument::Compact);
        return {200,{},!data.isNull() && bytes.size()<=MetaLimit};
    }
    QBuffer buffer(&bytes);
    if(!buffer.open(QIODevice::WriteOnly)) return {};
    return GitHubWorld::request(net,url,true,buffer,MetaLimit,deadline,meter,"application/json");
}
inline QVariantMap search(QNetworkAccessManager &net,int kind,const QString &game,const QString &term,int page,ContentTransfer &meter,const QString &loader={},PackModGraph::Source *source=nullptr) {
    const auto error=[](const QString &message)->QVariantMap{return {{"error",message}};};
    const auto url=searchUrl(kind,game,term,page,loader);
    if(url.isEmpty()) return error(QStringLiteral("Нужна точная версия Minecraft и запрос не длиннее 120 знаков."));
    QDeadlineTimer deadline(12000);
    QByteArray bytes;
    const auto response=metadata(net,url,bytes,deadline,meter,source);
    if(!response.ok) {
        if(meter.cancelled()) return error(QStringLiteral("Поиск отменён."));
        if(response.status==429) return error(QStringLiteral("Modrinth ограничил число запросов. Повтори позже."));
        return error(QStringLiteral("Не удалось загрузить результаты Modrinth. Проверь подключение."));
    }
    const auto data=QJsonDocument::fromJson(bytes).object();
    const auto hits=data.value("hits");
    const auto total=data.value("total_hits").toInteger(-1);
    if(!hits.isArray() || total<0 || total>std::numeric_limits<int>::max())
        return error(QStringLiteral("Modrinth вернул некорректный результат поиска."));
    const auto type=searchType(kind);
    QVariantList list;
    QVariantMap artwork;
    QSet<QString> seen;
    const auto values=hits.toArray();
    const auto limit=[](const QString &raw,int count){return raw.simplified().left(count);};
    for(qsizetype i=0;i<qMin<qsizetype>(values.size(),SearchPageSize);++i) {
        const auto row=values.at(i).toObject();
        const auto key=row.value("project_id").toString();
        const auto name=limit(row.value("title").toString(),140);
        if(!id(key) || seen.contains(key) || name.isEmpty() || row.value("project_type").toString()!=type ||
           !row.value("versions").toArray().contains(QJsonValue(game))) continue;
        const auto side=row.value("client_side").toString();
        if(kind==1 && (side!="required" && side!="optional")) continue;
        seen.insert(key);
        const QUrl art(row.value("icon_url").toString(),QUrl::StrictMode);
        if(mediaUrl(art)) artwork.insert(key,art);
        list.append(QVariantMap{{"id",key},{"title",name},{"author",limit(row.value("author").toString(),80)},
                                {"summary",limit(row.value("description").toString(),245)}});
    }
    return {{"rows",list},{"artwork",artwork},{"page",page},{"hasNext",page<SearchMaxPage && (page+1)*SearchPageSize<total}};
}

inline bool mediaUrl(const QUrl &url) {
    return url.toEncoded().size()<=2048 && tls(url) &&
        (url.host()=="cdn.modrinth.com" || url.host()=="cdn-raw.modrinth.com") &&
        url.path().startsWith("/data/") && !url.path().endsWith('/');
}
inline QVariantList gallery(const QJsonObject &project) {
    QVariantList pictures;
    QSet<QUrl> seen;
    const auto append=[&](const QString &raw,const QString &label) {
        const QUrl url(raw,QUrl::StrictMode);
        if(pictures.size()>=8 || !mediaUrl(url) || seen.contains(url)) return;
        seen.insert(url);
        pictures.append(QVariantMap{{"url",url},{"caption",label.simplified().left(100)}});
    };
    const auto photos=project.value("gallery").toArray();
    for(bool featured:{true,false}) for(const auto &row:photos) {
        if(pictures.size()>=8) break;
        const auto photo=row.toObject();
        if(photo.value("featured").toBool()==featured)
            append(photo.value("url").toString(),photo.value("name").toString());
    }
    if(pictures.isEmpty()) append(project.value("icon_url").toString(),{});
    return pictures;
}
inline QString renderMedia(QNetworkAccessManager &net,const QUrl &url,ContentTransfer &meter,
                           QDeadlineTimer deadline,int extent,qint64 inputLimit,qsizetype outputLimit) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if(!mediaUrl(url) || !buffer.open(QIODevice::WriteOnly)) return {};
    if(!GitHubWorld::request(net,url,true,buffer,inputLimit,deadline,meter,"image/png,image/jpeg,image/webp").ok) return {};
    buffer.close();
    if(meter.cancelled() || !buffer.open(QIODevice::ReadOnly)) return {};
    auto format=QImageReader::imageFormat(&buffer).toLower();
    if(format!="png" && format!="jpeg" && format!="webp") return {};
    if(!buffer.seek(0)) return {};
    QImageReader reader(&buffer,format);
    reader.setAutoDetectImageFormat(false);
    reader.setAutoTransform(true);
    const auto dimensions=reader.size();
    if(!dimensions.isValid() || dimensions.isEmpty() || dimensions.width()>8192 || dimensions.height()>8192 ||
       qint64(dimensions.width())*dimensions.height()>16000000 || meter.cancelled()) return {};
    const auto limit=dimensions.scaled(extent,extent,Qt::KeepAspectRatio).expandedTo({1,1});
    if(dimensions.width()>extent || dimensions.height()>extent) reader.setScaledSize(limit);
    const auto image=reader.read();
    if(image.isNull() || meter.cancelled() || deadline.hasExpired() || image.width()>extent || image.height()>extent) return {};
    QByteArray safe;
    QBuffer output(&safe);
    if(!output.open(QIODevice::WriteOnly) || !image.save(&output,"PNG") || safe.size()>outputLimit ||
       meter.cancelled() || deadline.hasExpired()) return {};
    return QStringLiteral("data:image/png;base64,")+QString::fromLatin1(safe.toBase64());
}

inline QString media(QNetworkAccessManager &net,const QUrl &url,ContentTransfer &meter) {
    return renderMedia(net,url,meter,QDeadlineTimer(9000),1440,5LL<<20,8*1024*1024);
}
inline QVariantMap thumbnails(QNetworkAccessManager &net,const QVariantMap &icons,ContentTransfer &meter) {
    const QDeadlineTimer deadline(12000);
    QVariantMap decoded;
    QMap<QUrl,QString> perUrl;
    for(auto it=icons.cbegin();it!=icons.cend() && decoded.size()<SearchPageSize;++it) {
        if(meter.cancelled() || deadline.hasExpired()) break;
        const auto url=it.value().toUrl();
        if(!id(it.key()) || !mediaUrl(url)) continue;
        if(!perUrl.contains(url)) perUrl.insert(url,renderMedia(net,url,meter,
            QDeadlineTimer(qMin<qint64>(2100,deadline.remainingTime())),96,1LL<<20,64*1024));
        decoded.insert(it.key(),perUrl.value(url));
    }
    return meter.cancelled()?QVariantMap{}:decoded;
}
constexpr int MaxDirectDependencies=18;
inline QVariantList dependencies(const QJsonArray &rows) {
    QVariantList result;
    for(const auto &item:rows) {
        const auto row=item.toObject();
        const auto type=row.value("dependency_type").toString();
        if(type!="required" && type!="optional" && type!="incompatible") continue;
        const auto project=row.value("project_id").toString(), version=row.value("version_id").toString();
        const auto normalize=[](const QString &id){return ModrinthContent::id(id)?id:QString{};};
        const auto p=normalize(project),v=normalize(version);
        const QVariantMap dep{{"type",type},{"project",p},{"version",v}};
        if(!p.isEmpty() || !v.isEmpty())
            if(result.contains(dep)) continue;
        result.append(dep);
        if(result.size()>MaxDirectDependencies) break;
    }
    return result;
}
inline QVariantMap preview(QNetworkAccessManager &net,const Link &link,const QString &game,ContentTransfer &meter,const QString &loader={},PackModGraph::Source *source=nullptr) {
    const auto family=link.type=="mod"?clientLoader(loader):QString{};
    if(link.type=="mod" && family.isEmpty()) return {{"error",QStringLiteral("Для модов нужен Fabric, Quilt, Forge или NeoForge.")}};
    QDeadlineTimer deadline(45000);
    const auto get=[&](const QUrl &url,QByteArray &bytes) {
        return metadata(net,url,bytes,deadline,meter,source);
    };
    const auto error=[&](const QString &message)->QVariantMap {return {{"error",message}};};
    const auto requestError=[&](int status) {
        if(meter.cancelled()) return error(QStringLiteral("Поиск отменён."));
        if(status==404) return error(QStringLiteral("Modrinth не нашёл публичный проект или эту версию."));
        if(status==429) return error(QStringLiteral("Modrinth ограничил число запросов. Повтори позже."));
        return error(QStringLiteral("Не удалось прочитать данные Modrinth. Проверь подключение."));
    };
    const auto label=[](QString text,qsizetype max) {return text.simplified().left(max);};
    QByteArray bytes;
    const auto projectResponse=get(api(link.project),bytes);
    if(!projectResponse.ok) return requestError(projectResponse.status);
    const auto p=QJsonDocument::fromJson(bytes).object();
    const auto projectId=p.value("id").toString();
    if(!id(projectId) || !p.value("project_types").toArray().contains(QJsonValue(link.type)) ||
       (link.type=="mod" && serverOnly(p.value("environment"))))
        return error(QStringLiteral("Ссылка ведёт на проект другого типа."));
    bytes.clear();
    const auto versionResponse=get(api(projectId,link.version,game,family),bytes);
    if(!versionResponse.ok) return requestError(versionResponse.status);
    QJsonParseError parse;
    const auto v=QJsonDocument::fromJson(bytes,&parse);
    if(parse.error!=QJsonParseError::NoError || (link.version.isEmpty()?!v.isArray():!v.isObject()))
        return error(QStringLiteral("Modrinth вернул некорректный список версий."));
    const auto rows=link.version.isEmpty()?v.array():QJsonArray{v.object()};
    struct Row {QDateTime published; bool stable; QVariantMap view;};
    QList<Row> choices;
    QSet<QString> seen;
    for(const auto &row:rows) {
        if(meter.cancelled()) return requestError(0);
        const auto obj=row.toObject();
        const auto vid=obj.value("id").toString();
        if(!id(vid) || seen.contains(vid)) continue;
        auto pin=link;
        if(pin.version.isEmpty()) pin.version=vid;
        const auto asset=resolve(QJsonDocument(obj),pin,projectId,game,family);
        if(!asset) continue;
        const auto number=label(obj.value("version_number").toString(),100);
        const auto title=label(obj.value("name").toString(),120);
        const auto channel=obj.value("version_type").toString();
        QStringList loaders;
        for(const auto &value:obj.value("loaders").toArray()) {
            const auto loader=label(value.toString(),32);
            if(!loader.isEmpty() && !loaders.contains(loader,Qt::CaseInsensitive)) loaders.append(loader);
            if(loaders.size()>=8) break;
        }
        seen.insert(vid);
        const auto channelLabel=channel=="release"?QStringLiteral("Релиз"):channel=="beta"?QStringLiteral("Бета"):
            channel=="alpha"?QStringLiteral("Альфа"):QStringLiteral("Другой выпуск");
        const QString name=number.isEmpty()?(title.isEmpty()?vid:title):number;
        int required=0,optional=0,incompatible=0;
        if(link.type=="mod") for(const auto &dep:obj.value("dependencies").toArray()) {
            const auto type=dep.toObject().value("dependency_type").toString();
            if(type=="required") ++required;
            if(type=="optional") ++optional;
            if(type=="incompatible") ++incompatible;
        }
        choices.append({QDateTime::fromString(obj.value("date_published").toString(),Qt::ISODate),channel=="release",
            {{"id",vid},{"label",name+QStringLiteral("  ·  MC ")+game+QStringLiteral("  ·  ")+channelLabel},{"channel",channelLabel},
             {"loaders",loaders.join(", ")},{"file",asset->name},{"size",QLocale().formattedDataSize(asset->size)},
             {"digest",asset->hash},{"bytes",asset->size},{"required",required},{"optional",optional},{"incompatible",incompatible},
             {"declarations",link.type=="mod"?dependencies(obj.value("dependencies").toArray()):QVariantList{}}}});
    }
    std::stable_sort(choices.begin(),choices.end(),[](const Row &a,const Row &b){
        if(a.stable!=b.stable) return a.stable;
        return a.published>b.published;
    });
    QVariantList list;
    for(const auto &choice:choices) {
        if(list.size()==100) break;
        list.append(choice.view);
    }
    const auto title=label(p.value("name").toString(p.value("title").toString()),140);
    return {{"title",title.isEmpty()?link.project:title},{"summary",label(p.value("summary").toString(p.value("description").toString()),380)},
        {"game",game},{"project",projectId},{"gallery",gallery(p)},{"versions",list},{"more",choices.size()>100}};
}

inline QString import(QNetworkAccessManager &net,const Link &link,const QString &game,const QString &root,
                      const QString &pack,int kind,ContentTransfer &meter,const QByteArray &expectedDigest={}) {
    if(kind!=2 && kind!=3) return QStringLiteral("Установка модов из каталога ещё не подключена.");
    QDeadlineTimer deadline(15*60*1000);
    const auto networkError=QStringLiteral("Не удалось получить данные Modrinth. Проверь подключение или выбери локальный ZIP.");
    const auto resultError=[&](int status) {
        if(meter.cancelled()) return ContentTransfer::cancelMessage();
        if(status==404) return QStringLiteral("Modrinth не нашёл публичный проект или версию по этой ссылке.");
        if(status==429) return QStringLiteral("Modrinth ограничил число запросов. Попробуй позже.");
        return networkError;
    };
    const auto get=[&](const QUrl &url,QByteArray &bytes) {
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        return GitHubWorld::request(net,url,true,buffer,MetaLimit,deadline,meter,"application/json");
    };
    QByteArray projectBytes;
    const auto projectResponse=get(api(link.project),projectBytes);
    if(!projectResponse.ok) return resultError(projectResponse.status);
    const auto project=QJsonDocument::fromJson(projectBytes).object();
    const auto projectId=project.value("id").toString();
    if(!id(projectId) || !project.value("project_types").toArray().contains(QJsonValue(link.type)))
        return QStringLiteral("Ссылка ведёт на проект другого типа.");
    QByteArray releaseBytes;
    const auto version=get(api(projectId,link.version,game),releaseBytes);
    if(!version.ok) return resultError(version.status);
    const auto asset=resolve(QJsonDocument::fromJson(releaseBytes),link,projectId,game);
    if(!asset)
        return QStringLiteral("Для Minecraft %1 нет однозначного ZIP-релиза Modrinth с размером и SHA-512.").arg(game);
    if(!expectedDigest.isEmpty() && asset->hash!=expectedDigest)
        return QStringLiteral("Файл релиза изменился. Открой проект заново, чтобы проверить новую версию.");
    const auto folder=PackContentFiles::folder(PackFiles::ensureFolder(root,pack,false),kind,false);
    if(!folder.isEmpty()) {
        if(QFileInfo::exists(QDir(folder).filePath(asset->name)))
            return QStringLiteral("Такое имя уже занято. Файл не скачан, сборка не изменена.");
        const auto warning=PackContentFiles::duplicateWarning(PackContentFiles::matchingArchive(folder,kind,asset->size,asset->hash,meter));
        if(!warning.isEmpty()) return warning;
    }
    if(meter.cancelled()) return ContentTransfer::cancelMessage();
    QTemporaryDir stage;
    if(!stage.isValid()) return QStringLiteral("Не удалось создать временную папку для ZIP.");
    const auto path=stage.filePath(asset->name);
    {
        QFile file(path);
        if(!file.open(QIODevice::ReadWrite|QIODevice::NewOnly)) return networkError;
        meter.expected.store(asset->size);
        const auto payload=GitHubWorld::request(net,asset->url,false,file,asset->size,deadline,meter);
        if(!payload.ok || !file.flush()) return resultError(payload.status);
        meter.downloading.store(false);
        meter.verifying.store(true);
        WorldZip::Layout layout;
        if(!WorldZip::inspect(file,layout,meter,false) ||
           std::none_of(layout.entries.cbegin(),layout.entries.cend(),[&](const auto &entry){
               return !entry.directory && entry.size>0 &&
                   (kind==2?entry.path.compare("pack.mcmeta",Qt::CaseInsensitive)==0:
                            entry.path.startsWith("shaders/",Qt::CaseInsensitive));
           }))
            return meter.cancelled()?ContentTransfer::cancelMessage():
                QStringLiteral("ZIP не содержит читаемого ресурспака или шейдерпака нужного типа. Сборка не изменена.");
    }
    meter.copied.store(0); meter.verifying.store(false);
    return PackContentFiles::importFile(root,pack,kind,path,meter,asset->hash);
}
}
