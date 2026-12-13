#pragma once
#include "pinnedmodpack.h"
#include "modrinthcontent.h"
#include <QUrlQuery>

namespace ModpackCatalog {
constexpr int PageSize=20, MaxPage=49;
using Document=PinnedModpack::Document;
struct Link {QString project, version;};
inline bool key(const QString &s) {
    static const QRegularExpression allowed(R"(\A[A-Za-z0-9][A-Za-z0-9_-]{0,95}\z)");
    return allowed.match(s).hasMatch();
}
inline std::optional<Link> link(const QString &raw) {
    const QUrl u(raw.trimmed(),QUrl::StrictMode);
    if(raw.size()>300 || !ModrinthContent::tls(u) || (u.host()!="modrinth.com" && u.host()!="www.modrinth.com")) return {};
    auto path=u.path(QUrl::FullyEncoded);
    if(path.endsWith('/')) path.chop(1);
    const auto parts=path.split('/');
    if(parts.size()<3 || !parts[0].isEmpty() || parts[1]!="modpack" || !key(parts[2])) return {};
    if(parts.size()==3 || (parts.size()==4 && parts[3]=="versions")) return Link{parts[2],{}};
    if(parts.size()==5 && parts[3]=="version" && ModrinthContent::id(parts[4])) return Link{parts[2],parts[4]};
    return {};
}
inline QUrl api(const QString &path) {return QUrl("https://api.modrinth.com/v2/"+path);}
inline QVariantMap error(const QString &text) { return {{"error",text}}; }
inline QString label(const QJsonValue &value,int max) {
    const auto s=value.toString().simplified().left(max);
    return PackFiles::plain(s)?s:QString{};
}
inline QStringList labels(const QJsonValue &array,int max) {
    QStringList out;
    for(const auto &item:array.toArray()) {
        const auto text=label(item,40);
        if(!text.isEmpty() && !out.contains(text)) out.append(text);
        if(out.size()==max) break;
    }
    return out;
}
inline QVariantMap search(const Document &document,const QString &raw,int page,ContentTransfer &task) {
    if(!document || raw.size()>100 || page<0 || page>MaxPage) return error(QStringLiteral("Некорректный запрос Modrinth."));
    const auto term=raw.simplified();
    if(!PackFiles::plain(term)) return error(QStringLiteral("Некорректный запрос Modrinth."));
    auto u=api("search");
    QUrlQuery q;
    q.addQueryItem("query",term);
    q.addQueryItem("facets","[[\"project_type:modpack\"]]");
    q.addQueryItem("index",term.isEmpty()?"downloads":"relevance");
    q.addQueryItem("limit",QString::number(PageSize));
    q.addQueryItem("offset",QString::number(page*PageSize));
    u.setQuery(q);
    const auto data=QJsonDocument::fromJson(document(u,2*1024*1024,task)).object();
    const auto hits=data.value("hits");
    const auto total=data.value("total_hits").toInteger(-1);
    if(task.cancelled() || !hits.isArray() || total<0 || hits.toArray().size()>PageSize)
        return error(QStringLiteral("Не удалось загрузить каталог сборок Modrinth."));
    QVariantList rows;
    QSet<QString> ids;
    for(const auto &item:hits.toArray()) {
        const auto r=item.toObject();
        const auto id=r.value("project_id").toString();
        const auto title=label(r.value("title"),100);
        if(!ModrinthContent::id(id) || r.value("project_type")!="modpack" || title.isEmpty() || ids.contains(id)) continue;
        ids.insert(id);
        auto row=QVariantMap{{"slug",id},{"name",title},{"author",label(r["author"],80)},
                             {"summary",label(r.value("description"),220)}};
        const QUrl icon(r["icon_url"].toString(),QUrl::StrictMode);
        if(ModrinthContent::mediaUrl(icon)) row.insert(QStringLiteral("icon"),icon.toString(QUrl::FullyEncoded));
        rows.append(row);
    }
    return {{"rows",rows},{"page",page},{"hasNext",page<MaxPage && (page+1)*PageSize<total}};
}
inline QVariantMap release(const QJsonObject &r,const QString &project) {
    const auto id=r.value("id").toString();
    if(!ModrinthContent::id(id) || r["project_id"]!=project || r["status"]!="listed" ||
       ModrinthContent::serverOnly(r["environment"])) return {};
    const auto games=labels(r["game_versions"],8), loaders=labels(r["loaders"],8);
    if(games.isEmpty() || loaders.isEmpty()) return {};
    const auto files=r.value("files").toArray();
    if(files.isEmpty() || files.size()>64) return {};
    struct File { QJsonObject pin; QString name; qint64 size; };
    QList<File> candidates,primary;
    const auto prefix="/data/"+project+"/versions/"+id+"/";
    for(const auto &item:files) {
        const auto f=item.toObject();
        const auto filename=f["filename"].toString();
        if(!filename.endsWith(".mrpack",Qt::CaseInsensitive)) continue;
        const QUrl u(f["url"].toString(),QUrl::StrictMode);
        const auto bytes=f["size"].toInteger(-1);
        const QJsonObject pin{{"Project",project},{"Version",id},{"Sha512",f["hashes"].toObject()["sha512"].toString().toLower()}};
        if(!PackFiles::validSource(pin) || !WorldZip::safeName(filename) || !MrpackFiles::allowedUrl(u) ||
           u.host()!="cdn.modrinth.com" || u.hasQuery() || u.path()!=prefix+filename || bytes<22 || bytes>64LL*1024*1024) return {};
        const auto option=File{pin,filename,bytes};
        candidates.append(option);
        if(f["primary"].toBool()) primary.append(option);
    }
    const auto options=primary.isEmpty()?candidates:primary;
    if(options.size()!=1) return {};
    const auto name=label(r["name"],100), number=label(r["version_number"],68);
    const auto channel=r["version_type"].toString();
    const auto &file=options.first();
    return {{"id",id},{"name",name.isEmpty()?(number.isEmpty()?id:number):name},{"number",number},
            {"game",games.join(", ")},{"loader",loaders.join(", ")},
            {"channel",channel=="release" || channel=="beta" || channel=="alpha" ? channel : QString{}},
            {"filename",file.name},{"bytes",file.size},{"pin",file.pin.toVariantMap()}};
}
// Compare publisher dates, never version strings. Only offer a stable
// release for the installed client's exact Minecraft / loader pair.
inline QVariantMap newer(const Document &document,const QJsonObject &installed,const QString &game,
                         const QString &loader,ContentTransfer &task) {
    const auto pid=installed["Project"].toString(), vid=installed["Version"].toString();
    const auto family=ModrinthContent::clientLoader(loader);
    if(!document || !PackFiles::validSource(installed) || !ModrinthContent::id(pid) ||
       !ModrinthContent::id(vid) || !ModrinthContent::token(game) || family.isEmpty()) return {};
    const auto info=QJsonDocument::fromJson(document(api("version/"+vid),1024*1024,task)).object();
    const auto current=release(info,pid);
    const auto date=QDateTime::fromString(info["date_published"].toString(),Qt::ISODate);
    if(task.cancelled() || current.value("id")!=vid || !date.isValid() ||
       current.value("pin").toMap().value("Sha512").toString()!=installed["Sha512"].toString().toLower() ||
       !info["game_versions"].toArray().contains(game) || !info["loaders"].toArray().contains(family))
        return error(QStringLiteral("Не удалось сверить текущий выпуск Modrinth. Ничего не изменено."));
    auto u=api("project/"+pid+"/version");
    QUrlQuery q;
    const auto flag=[](const QString &s){return QString::fromUtf8(QJsonDocument(QJsonArray{s}).toJson(QJsonDocument::Compact));};
    q.addQueryItem("game_versions",flag(game));
    q.addQueryItem("loaders",flag(family));
    u.setQuery(q);
    const auto doc=QJsonDocument::fromJson(document(u,12*1024*1024,task));
    if(task.cancelled() || !doc.isArray())
        return error(QStringLiteral("Не удалось прочитать список новых выпусков Modrinth."));
    QVariantMap selected;
    QDateTime latest=date;
    bool ambiguous=false;
    for(const auto &item:doc.array()) {
        const auto candidate=item.toObject();
        const auto stamp=QDateTime::fromString(candidate["date_published"].toString(),Qt::ISODate);
        if(task.cancelled()) return {};
        if(!stamp.isValid() || stamp<=date || stamp<latest || candidate["version_type"]!="release" ||
           !candidate["game_versions"].toArray().contains(game) || !candidate["loaders"].toArray().contains(family)) continue;
        auto found=release(candidate,pid);
        if(found.isEmpty() || found.value("id")==vid ||
           found.value("pin").toMap().value("Sha512").toString()==installed["Sha512"].toString().toLower()) continue;
        if(stamp==latest && selected.value("pin")!=found.value("pin")) {ambiguous=true;continue;}
        if(stamp>latest) {latest=stamp;selected=std::move(found);ambiguous=false;}
    }
    if(ambiguous) return error(QStringLiteral("Новый выпуск неоднозначен. Выбери точную версию в каталоге."));
    return {{"current",current.value("name")},{"next",selected},{"game",game},{"loader",loader}};
}
inline QVariantMap project(const Document &document,const Link &reference,ContentTransfer &task) {
    if(!document || !key(reference.project) || (!reference.version.isEmpty() && !ModrinthContent::id(reference.version))) return {};
    const auto info=QJsonDocument::fromJson(document(api("project/"+reference.project),1024*1024,task)).object();
    const auto id=info["id"].toString();
    const auto title=label(info["title"],84);
    if(task.cancelled() || !ModrinthContent::id(id) || info["project_type"]!="modpack" || title.isEmpty() ||
       (reference.project!=id && reference.project!=info["slug"].toString()))
        return error(QStringLiteral("Эта ссылка не ведёт на публичную сборку Modrinth."));
    const auto pinned=!reference.version.isEmpty();
    const auto u=api(pinned?"version/"+reference.version:"project/"+id+"/version");
    const auto doc=QJsonDocument::fromJson(document(u,12*1024*1024,task));
    const auto rows=pinned?QJsonArray{doc.object()}:doc.array();
    struct Item {QVariantMap row; QDateTime date; bool stable;};
    QList<Item> checked;
    QSet<QString> seen;
    for(const auto &entry:rows) {
        if(task.cancelled()) return {};
        if(checked.size()>=300) break;
        const auto r=entry.toObject();
        const auto version=r["id"].toString();
        if((pinned && version!=reference.version) || seen.contains(version)) continue;
        auto found=release(r,id);
        if(found.isEmpty()) continue;
        seen.insert(version);
        checked.append({std::move(found),QDateTime::fromString(r["date_published"].toString(),Qt::ISODate),r["version_type"]=="release"});
    }
    std::stable_sort(checked.begin(),checked.end(),[](const auto &a,const auto &b){
        return a.stable!=b.stable?a.stable>b.stable:a.date>b.date;
    });
    QVariantList versions;
    for(const auto &row:checked) versions.append(row.row);
    if(versions.isEmpty()) return error(QStringLiteral("Не найден проверяемый архив .mrpack для этой сборки."));
    auto pictures=ModrinthContent::gallery(info);
    for(auto &value:pictures) {
        auto photo=value.toMap();
        photo["url"]=photo["url"].toUrl().toString(QUrl::FullyEncoded);
        value=photo;
    }
    return {{"name",title},{"id",id},{"summary",label(info["description"],300)},
            {"description",label(info["body"],3800)},{"gallery",pictures},{"versions",versions}};
}
}
