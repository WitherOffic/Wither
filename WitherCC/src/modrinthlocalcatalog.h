#pragma once
#include "modjarcache.h"
#include "modrinthcontent.h"
#include "witherhttp.h"
#include <QDirIterator>

namespace ModrinthLocalCatalog {
inline const QRegularExpression &blobPattern() {
    static const QRegularExpression p(R"(\A([a-f0-9]{128})-([1-9][0-9]{1,8})\.blob\z)");
    return p;
}
inline QString storedHash(const QFileInfo &p) {
    if(!p.isFile() || PackFiles::redirected(p)) return {};
    const auto m=blobPattern().match(p.fileName());
    if(!m.hasMatch() || p.size()!=m.captured(2).toLongLong() || p.size()>ModJarCache::shardLimit ||
       QFileInfo(p.absolutePath()).fileName()!=m.captured(1).left(2)) return {};
    return m.captured(1);
}
inline bool knownHash(const QString &profile,const QString &hash) {
    static const QRegularExpression p(R"(\A[a-f0-9]{128}\z)");
    if(profile.isEmpty() || !p.match(hash).hasMatch()) return false;
    const auto shard=QDir(profile).filePath("mod-cache-v1/"+hash.left(2));
    if(!PackFiles::plainDirectoryTree(shard)) return false;
    for(const auto &candidate:QDir(shard).entryInfoList({hash+"-*.blob"},QDir::Files|QDir::NoSymLinks))
        if(storedHash(candidate)==hash) return true;
    return false;
}
inline bool route(const QUrl &u) {
    if(!u.isValid() || u.scheme()!="https" || u.authority()!="api.modrinth.com" || u.hasFragment() ||
       u.url().size()>4000) return false;
    static const QRegularExpression allowed(R"(\A/v[23]/(?:search|project/[A-Za-z0-9_.-]{1,128}(?:/version(?:/[A-Za-z0-9_.-]{1,128})?)?|version/[A-Za-z0-9]{8})\z)");
    return allowed.match(u.path()).hasMatch() && !u.path().split('/').contains("..") &&
           !u.path().split('/').contains(".");
}
class PublicSource final : public PackModGraph::Source {
    const QString profile;
public:
    explicit PublicSource(QString root) : profile(std::move(root)) {}
    bool liveMedia() const override { return true; }
    QJsonDocument read(const QUrl &u,ContentTransfer &task) override {
        if(!route(u)) return {};
        return QJsonDocument::fromJson(WitherHttp::publicDocument(u,ModrinthContent::MetaLimit,task));
    }
    QJsonDocument lookup(const QStringList &hashes,ContentTransfer &task) override {
        if(hashes.size()>64) return {};
        QStringList publicHashes;
        // Never send hashes of arbitrary user JARs. Only public content which
        // was put in this launcher's verified-download cache is eligible.
        for(const auto &h:hashes) {
            if(task.cancelled()) return {};
            if(knownHash(profile,h) && !publicHashes.contains(h)) publicHashes.append(h);
        }
        return WitherHttp::lookupPublicModrinthHashes(publicHashes,task);
    }
};
constexpr int PageSize=48;
inline QVariantMap page(const QString &profile,const QString &game,const QString &loader,
                        const QString &query,int pageNumber,PackModGraph::Source &source,ContentTransfer &task) {
    const auto failed=[] {return QVariantMap{{"error",QStringLiteral("Не удалось сверить версии сохранённых модов с Modrinth.")}};};
    if(pageNumber<0 || pageNumber>249 || query.size()>120 || loader.isEmpty() || !ModrinthContent::token(game)) return failed();
    const auto base=QDir(profile).filePath("mod-cache-v1");
    QVariantList rows;
    const auto result=[&](bool next) {return QVariantMap{{"page",pageNumber},{"hasNext",next},{"rows",rows}};};
    if(!PackFiles::plainDirectoryTree(base)) return result(false);
    QMap<QString,qint64> selected;
    int skip=pageNumber*PageSize;
    for(int i=0;i<256 && selected.size()<=PageSize;++i) {
        if(task.cancelled()) return {};
        const auto shard=QDir(base).filePath(QString::number(i,16).rightJustified(2,QChar('0')));
        if(!PackFiles::plainDirectoryTree(shard)) continue;
        QDirIterator entries(shard,{"*.blob"},QDir::Files|QDir::NoSymLinks);
        QList<QPair<QString,qint64>> local;
        int scanned=0;
        while(entries.hasNext() && scanned++<1024) {
            if(task.cancelled()) return {};
            entries.next();
            const auto info=entries.fileInfo();
            const auto hash=storedHash(info);
            if(!hash.isEmpty()) local.append({hash,info.size()});
        }
        std::sort(local.begin(),local.end());
        for(const auto &[hash,size]:local) {
            if(skip>0) {--skip;continue;}
            if(!selected.contains(hash)) selected.insert(hash,size);
            if(selected.size()>PageSize) break;
        }
    }
    const bool next=selected.size()>PageSize && pageNumber<249;
    if(selected.size()>PageSize) selected.erase(std::prev(selected.end()));
    if(selected.isEmpty()) return result(false);
    const auto versions=source.lookup(selected.keys(),task);
    if(!versions.isObject() || task.cancelled()) return failed();
    const auto mapped=versions.object();
    const auto term=query.simplified();
    QSet<QString> seen;
    for(auto it=selected.cbegin();it!=selected.cend();++it) {
        const auto row=mapped.value(it.key()).toObject();
        const auto pid=row.value("project_id").toString(), vid=row.value("id").toString();
        if(!ModrinthContent::id(pid) || !ModrinthContent::id(vid) || seen.contains(vid)) continue;
        const auto asset=ModrinthContent::resolve(QJsonDocument(row),{"mod",pid,vid,{}},pid,game,loader);
        if(!asset || asset->size!=it.value() || asset->hash.toHex()!=it.key().toLatin1()) continue;
        const auto title=asset->name.left(180);
        const auto version=row.value("version_number").toString().simplified().left(80);
        if(!term.isEmpty() && !title.contains(term,Qt::CaseInsensitive) && !version.contains(term,Qt::CaseInsensitive)) continue;
        seen.insert(vid);
        rows.append(QVariantMap{{"id",pid},{"pinnedVersion",vid},{"digestHex",it.key()},{"title",title},{"author",version}});
    }
    return result(next);
}
}
