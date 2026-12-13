#pragma once
#include "modrinthcontent.h"

namespace PackModReview {
constexpr int MaxCandidates=64;

struct Row {
    QString name,project,version,type;
    QList<ModrinthContent::Asset> candidates;
    bool limited=false;
};
inline Row readDependency(QNetworkAccessManager &net,const QVariantMap &dep,const QString &game,const QString &loader,
                          QDeadlineTimer &limit,ContentTransfer &meter) {
    Row row;
    row.project=dep.value("project").toString(); row.version=dep.value("version").toString(); row.type=dep.value("type").toString();
    const auto exact=!row.version.isEmpty();
    if(row.project.isEmpty() && !exact) return row;
    if((!row.project.isEmpty() && !ModrinthContent::id(row.project)) || (exact && !ModrinthContent::id(row.version))) return row;
    const auto url=exact ? QUrl("https://api.modrinth.com/v2/version/"+row.version) :
                           ModrinthContent::api(row.project,{},game,loader);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if(limit.hasExpired() || meter.cancelled() || !buffer.open(QIODevice::WriteOnly)) return row;
    QDeadlineTimer requestLimit(qMin<qint64>(limit.remainingTime(),3500));
    if(!GitHubWorld::request(net,url,true,buffer,ModrinthContent::MetaLimit,requestLimit,meter,"application/json").ok) return row;
    const auto doc=QJsonDocument::fromJson(bytes);
    const auto variants=exact ? QJsonArray{doc.object()} : doc.array();
    row.limited=variants.size()>MaxCandidates;
    for(qsizetype i=0;i<qMin<qsizetype>(variants.size(),MaxCandidates);++i) {
        const auto choice=variants.at(i).toObject();
        const auto vid=choice.value("id").toString(), project=choice.value("project_id").toString();
        if(!ModrinthContent::id(vid) || !ModrinthContent::id(project) ||
           (exact && vid!=row.version) || (!row.project.isEmpty() && row.project!=project)) continue;
        const ModrinthContent::Link pin{"mod",project,vid,{}};
        if(const auto match=ModrinthContent::resolve(QJsonDocument(choice),pin,project,game,loader)) {
            row.candidates.append(*match);
            row.project=project;
            if(row.name.isEmpty()) row.name=choice.value("name").toString().simplified().left(120);
        }
    }
    return row;
}
struct Local {QString name; QByteArray hash; bool enabled=false;};
struct Inventory {QList<Local> rows; bool limited=false;};
enum class HashMode { MatchingSizes, All };
inline Inventory inventory(const QString &root,const QString &id,const QList<Row> &offers,QDeadlineTimer &limit,
                           const ContentTransfer &meter, HashMode mode=HashMode::MatchingSizes,
                           const QSet<QString> &published={}) {
    Inventory result;
    const auto emptyOrError=PackContentFiles::scan(root,id,1);
    result.limited=emptyOrError.contains("notice");
    const auto instance=PackFiles::ensureFolder(root,id,false);
    const auto folder=PackContentFiles::folder(instance,1,false);
    if(folder.isEmpty()) return result;
    QSet<qint64> relevant;
    for(const auto &offer:offers) for(const auto &file:offer.candidates) relevant.insert(file.size);
    QDirIterator rows(folder,QDir::Files|QDir::Dirs|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
    int seen=0; qint64 budget=4LL<<30;
    while(rows.hasNext()) {
        if(++seen>4096 || limit.hasExpired() || meter.cancelled()) {result.limited=true;break;}
        const auto item=rows.nextFileInfo();
        if(!PackContentFiles::isMod(item.fileName()) || published.contains(item.fileName())) continue;
        if(!PackContentFiles::validLeaf(item.fileName())) {
            if(mode==HashMode::All) result.limited=true;
            continue;
        }
        Local local{item.fileName(),{},!item.fileName().endsWith(".disabled",Qt::CaseInsensitive)};
        if(PackFiles::redirected(item)) result.limited=true;
        else if(item.isFile() && (mode==HashMode::All || relevant.contains(item.size()))) {
            if(item.size()>budget) {result.limited=true; break;}
            budget-=item.size();
            QFile in(item.absoluteFilePath());
            if(!in.open(QIODevice::ReadOnly)) result.limited=true;
            else {
                QCryptographicHash sha(QCryptographicHash::Sha512);
                qint64 left=item.size();
                while(left>0 && !meter.cancelled() && !limit.hasExpired()) {
                    const auto chunk=in.read(qMin<qint64>(128*1024,left));
                    if(chunk.isEmpty()) break;
                    sha.addData(chunk); left-=chunk.size();
                }
                const QFileInfo after(item.absoluteFilePath());
                if(left==0 && in.size()==item.size() && after.lastModified()==item.lastModified() && !PackFiles::redirected(after))
                    local.hash=sha.result();
                else result.limited=true;
            }
        }
        result.rows.append(local);
    }
    return result;
}
inline QVariantMap display(const Row &offer,const Inventory &local) {
    int active=0,disabled=0; bool conflict=false;
    QString filename;
    for(const auto &file:local.rows) {
        bool matches=false;
        for(const auto &asset:offer.candidates) {
            if(file.hash==asset.hash && file.hash.size()==64) matches=true;
            else if(file.name.compare(asset.name,Qt::CaseInsensitive)==0) conflict=true;
        }
        if(matches) { if(filename.isEmpty() || file.enabled) filename=file.name; if(file.enabled) ++active; else ++disabled; }
    }
    QString state;
    if(offer.type=="incompatible" && active) state="incompatible";
    else if(active>1) state="duplicate";
    else if(active) state="present";
    else if(disabled) state="disabled";
    else if(conflict) state="conflict";
    else if(offer.candidates.isEmpty() || offer.limited || local.limited) state="unverified";
    else state="not-found";
    return {{"title",offer.name.isEmpty()?(offer.project.isEmpty()?offer.version:offer.project):offer.name},
            {"project",offer.project},{"type",offer.type},{"state",state},{"file",filename}};
}
inline QVariantMap plan(QNetworkAccessManager &net,const QVariantMap &selected,const QString &project,const QString &game,
                        const QString &loader,const QString &root,const QString &pack,ContentTransfer &meter) {
    const auto family=ModrinthContent::clientLoader(loader);
    const auto file=selected.value("file").toString();
    const auto digest=selected.value("digest").toByteArray();
    const auto bytes=selected.value("bytes").toLongLong();
    if(!PackFiles::isCanonicalId(pack) || root.isEmpty() || family.isEmpty() || !ModrinthContent::id(project) ||
       !PackContentFiles::validLeaf(file) || !file.endsWith(".jar",Qt::CaseInsensitive) || digest.size()!=64 ||
       bytes<=0 || bytes>ModrinthContent::Limit) return {{"error",QStringLiteral("Не удалось подтвердить выбранный JAR.")}};
    QDeadlineTimer limit(16000);
    const auto declarations=selected.value("declarations").toList();
    QList<Row> rows{{selected.value("title").toString(),project,{},"selected",{{file,{},bytes,digest}},false}};
    QVariantList issues;
    if(declarations.size()>ModrinthContent::MaxDirectDependencies)
        issues.append(QStringLiteral("Показаны только первые 18 зависимостей."));
    for(qsizetype i=0;i<qMin<qsizetype>(declarations.size(),ModrinthContent::MaxDirectDependencies);++i) {
        if(meter.cancelled()) return {};
        rows.append(readDependency(net,declarations.at(i).toMap(),game,family,limit,meter));
    }
    QDeadlineTimer localLimit(10000);
    const auto known=inventory(root,pack,rows,localLimit,meter);
    if(known.limited) issues.append(QStringLiteral("Не все файлы сборки удалось проверить."));
    QVariantList result;
    for(const auto &entry:rows) result.append(display(entry,known));
    return meter.cancelled()?QVariantMap{}:QVariantMap{{"rows",result},{"issues",issues}};
}
}
