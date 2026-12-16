#include "creationversions.h"

#include "fabricprofile.h"
#include "forgeserverprep.h"
#include "paperserver.h"
#include "witherhttp.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QVersionNumber>
#include <QXmlStreamReader>
#include <QtConcurrentRun>
#include <algorithm>
#include <utility>

namespace {
constexpr qint64 MiB = 1024 * 1024;
constexpr qint64 CatalogueTtl = 5 * 60 * 1000;
const QUrl Mojang(QStringLiteral("https://piston-meta.mojang.com/mc/game/version_manifest_v2.json"));
const QUrl Forge(QStringLiteral("https://maven.minecraftforge.net/net/minecraftforge/forge/maven-metadata.xml"));
const QUrl NeoForge(QStringLiteral("https://maven.neoforged.net/releases/net/neoforged/neoforge/maven-metadata.xml"));

bool allowedFamily(const QString &loader, bool server) {
    return loader=="Vanilla" || loader=="Fabric" || loader=="Quilt" || loader=="Forge" || loader=="NeoForge" ||
           (server && (loader=="Paper" || loader=="Folia" || loader=="Purpur"));
}
bool profileFamily(const QString &loader) { return loader=="Fabric" || loader=="Quilt"; }
bool paperFamily(const QString &loader) { return loader=="Paper" || loader=="Folia"; }
bool forgeFamily(const QString &loader) { return loader=="Forge" || loader=="NeoForge"; }

QUrl profileUrl(const QString &loader, const QString &path) {
    QUrl url(loader=="Quilt" ? "https://meta.quiltmc.org" : "https://meta.fabricmc.net");
    url.setPath((loader=="Quilt" ? QStringLiteral("/v3/versions/") : QStringLiteral("/v2/versions/")) + path);
    return url;
}
QUrl paperUrl(const QString &loader, const QString &path={}) {
    QUrl url(QStringLiteral("https://fill.papermc.io"));
    url.setPath(QStringLiteral("/v3/projects/") + loader.toLower() + path);
    return url;
}
bool releaseId(const QString &id) {
    static const QRegularExpression version(QStringLiteral(R"(\A[0-9]{1,3}(?:\.[0-9]{1,3}){1,2}\z)"));
    return version.match(id).hasMatch();
}
bool mojangSource(const QUrl &url) {
    return url.isValid() && url.scheme()=="https" && url.port(443)==443 && !url.authority().contains('@') &&
           !url.hasFragment() && !url.hasQuery() && (url.host()=="piston-meta.mojang.com" || url.host()=="launchermeta.mojang.com");
}
void numericNewest(QStringList &values) {
    std::sort(values.begin(),values.end(),[](const QString &a, const QString &b) {
        const auto cmp=QVersionNumber::compare(QVersionNumber::fromString(a),QVersionNumber::fromString(b));
        return cmp==0 ? a>b : cmp>0;
    });
}
QJsonDocument readJson(const CreationVersions::Source &source,const QUrl &url,qint64 max,ContentTransfer &task) {
    if(task.cancelled()) return {};
    const auto raw=source(url,max,task);
    return !task.cancelled() && !raw.isEmpty() && raw.size()<=max ? QJsonDocument::fromJson(raw) : QJsonDocument{};
}
QStringList readMaven(const CreationVersions::Source &source,const QUrl &url,ContentTransfer &task) {
    if(task.cancelled()) return {};
    const auto bytes=source(url,4*MiB,task);
    if(bytes.isEmpty() || bytes.size()>4*MiB || task.cancelled()) return {};
    QXmlStreamReader parser(bytes);
    QStringList out;
    while(!parser.atEnd()) {
        const auto token=parser.readNext();
        if(token==QXmlStreamReader::DTD || token==QXmlStreamReader::EntityReference || task.cancelled()) return {};
        if(token!=QXmlStreamReader::StartElement || parser.name()!=u"version") continue;
        const auto value=parser.readElementText().trimmed();
        if(out.size()>=30000) return {};
        if(FabricProfile::safeVersion(value)) out.append(value);
    }
    return parser.hasError() ? QStringList{} : out;
}
bool paperBuildHasJar(const QJsonObject &o, const QString &loader, const QString &game, int build) {
    static const QRegularExpression digest(QStringLiteral(R"(\A[0-9a-f]{64}\z)"));
    const auto jar=o["downloads"].toObject()["server:default"].toObject();
    const auto sha=jar["checksums"].toObject()["sha256"].toString();
    const QString name=loader.toLower()+"-"+game+"-"+QString::number(build)+".jar";
    const QUrl url(jar["url"].toString(),QUrl::StrictMode);
    const auto size=jar["size"].toInteger(-1);
    return jar["name"]==name && digest.match(sha).hasMatch() && size>0 && size<=200*MiB &&
           url.isValid() && url.scheme()=="https" && url.host()=="fill-data.papermc.io" && url.port(443)==443 &&
           !url.authority().contains('@') && !url.hasFragment() && !url.hasQuery() &&
           url.path(QUrl::FullyEncoded)=="/v1/objects/"+sha+"/"+name;
}
QStringList vanillaGames(const CreationVersions::Source &source,ContentTransfer &task) {
    static const QRegularExpression sha1(QStringLiteral(R"(\A[0-9a-f]{40}\z)"));
    const auto rows=readJson(source,Mojang,4*MiB,task).object()["versions"].toArray();
    QStringList result;
    if(rows.size()>10000) return result;
    for(const auto &row:rows) {
        const auto o=row.toObject();
        const auto id=o["id"].toString();
        if(o["type"]=="release" && releaseId(id) && sha1.match(o["sha1"].toString()).hasMatch() &&
           mojangSource(QUrl(o["url"].toString(),QUrl::StrictMode))) result.append(id);
    }
    result.removeDuplicates();
    return result;
}
}

CreationVersions::CreationVersions(bool server,bool live,QObject *parent,Source source)
    :QObject(parent),server_(server),live_(live),source_(source ? std::move(source) : Source(WitherHttp::publicDocument)) {
    age_.start();
    connect(&watcher_,&QFutureWatcher<Result>::finished,this,[this] {
        const auto result=watcher_.result();
        const auto completed=std::exchange(active_,std::nullopt);
        const auto task=std::exchange(task_,{});
        if(completed && task && !task->cancelled()) {
            if(result.error.isEmpty()) {
                if(cache_.size()>=96) cache_.clear();
                cache_.insert(cacheKey(*completed),{result,age_.elapsed()});
            }
            apply(*completed,result);
        }
        process();
    });
}

CreationVersions::~CreationVersions() { if(task_) task_->cancel(); }

void CreationVersions::load(const QString &loader,const QString &preferredGame) {
    loadCatalogue(loader,preferredGame,false);
}
void CreationVersions::loadForImport(const QString &loader,const QString &preferredGame) {
    loadCatalogue(loader,preferredGame,!server_);
}
void CreationVersions::loadCatalogue(const QString &loader,const QString &preferredGame,bool archiveImport) {
    archiveImport_=archiveImport;
    games_.clear(); builds_.clear(); game_.clear(); notice_.clear();
    loader_=allowedFamily(loader,server_) ? loader : QString{};
    if(loader_.isEmpty()) {
        cancel();
        notice_=tr("Этот загрузчик пока не поддерживается.");
        emit changed();
        return;
    }
    queue({loader_,{},preferredGame,archiveImport_});
}
bool CreationVersions::canInstallBuild(const QString &build) const {
    if(busy_ || game_.isEmpty() || build.isEmpty() || !builds_.contains(build)) return false;
    if(!forgeFamily(loader_)) return true;
    return server_ ? ForgeServerPrep::supported(game_,build,loader_) : ForgeClientPrep::launchSupported(game_,build,loader_);
}
void CreationVersions::selectGame(const QString &game) {
    if(loader_.isEmpty() || !games_.contains(game) || (game_==game && (busy_ || !builds_.isEmpty() || loader_=="Vanilla"))) return;
    game_=game; builds_.clear(); notice_.clear();
    if(loader_=="Vanilla") { emit changed(); return; }
    queue({loader_,game_,{},archiveImport_});
}
void CreationVersions::retry() {
    if(loader_.isEmpty()) return;
    cache_.remove(cacheKey({loader_,game_,{},archiveImport_}));
    if(forgeFamily(loader_)) cache_.remove(cacheKey({loader_,{},{},archiveImport_}));
    if(games_.isEmpty()) loadCatalogue(loader_,game_,archiveImport_);
    else if(!game_.isEmpty() && loader_!="Vanilla") {
        builds_.clear(); notice_.clear();
        queue({loader_,game_,{},archiveImport_});
    }
}
void CreationVersions::cancel() {
    pending_.reset();
    if(task_) task_->cancel();
    busy_=false;
    emit changed();
}
QString CreationVersions::cacheKey(const Request &query) { return query.loader + '/' + query.game + (query.archiveImport ? QStringLiteral("/archive") : QString{}); }

void CreationVersions::queue(Request query) {
    if(task_) task_->cancel();
    pending_=std::move(query);
    busy_=true;
    emit changed();
    process();
}

void CreationVersions::process() {
    if(active_ || !pending_) return;
    auto query=std::exchange(pending_,std::nullopt).value();
    if(!live_) { apply(query,fixture(query)); return; }
    if(!query.game.isEmpty() && forgeFamily(query.loader)) {
        const auto catalogue=cache_.constFind(cacheKey({query.loader,{},{},query.archiveImport}));
        if(catalogue!=cache_.cend() && age_.elapsed()-catalogue->observed < CatalogueTtl) {
            apply(query,{catalogue->data.bulkBuilds.value(query.game),{},{}});
            return;
        }
    }
    const auto key=cacheKey(query);
    const auto ready=cache_.constFind(key);
    if(ready!=cache_.cend() && age_.elapsed()-ready->observed < CatalogueTtl) {
        const auto result=ready->data;
        apply(query,result);
        return;
    }
    task_=std::make_shared<ContentTransfer>();
    active_=query;
    watcher_.setFuture(QtConcurrent::run([server=server_,query,source=source_,task=task_] {
        return request(server,query,source,*task);
    }));
}

void CreationVersions::apply(const Request &query,const Result &result) {
    if(query.loader!=loader_ || query.archiveImport!=archiveImport_ || (!query.game.isEmpty() && query.game!=game_)) return;
    if(!result.error.isEmpty()) {
        notice_=result.error;
        busy_=false;
        emit changed();
        return;
    }
    if(query.game.isEmpty()) {
        games_=result.rows;
        game_=games_.contains(query.preferredGame) ? query.preferredGame : games_.value(0);
        if(game_.isEmpty()) notice_=tr("Для этого загрузчика нет поддерживаемых версий Minecraft.");
        else if(loader_!="Vanilla") {
            if(result.bulkBuilds.contains(game_)) builds_=result.bulkBuilds.value(game_);
            else { queue({loader_,game_,{},archiveImport_}); return; }
        }
    } else {
        builds_=result.rows;
        if(builds_.isEmpty()) notice_=query.archiveImport
            ? tr("Эта версия Minecraft есть в каталоге %1, но Wither пока не умеет устанавливать для неё загрузчик.").arg(loader_)
            : tr("Для этой версии Minecraft нет поддерживаемых сборок %1.").arg(loader_);
    }
    busy_=false;
    emit changed();
}

CreationVersions::Result CreationVersions::fixture(const Request &q) {
    if(q.game.isEmpty()) {
        if(paperFamily(q.loader) || q.loader=="Purpur") return {{"1.21.1","1.21.4","1.21.8"},{},{}};
        if(q.loader=="NeoForge") return {{"1.21.1"},{},{}};
        if(q.loader=="Forge") return {{"1.20.1","1.12.2"},{},{}};
        if(profileFamily(q.loader)) return {{"1.21.1","1.20.1"},{},{}};
        return {{"1.21.1","1.20.1","1.12.2"},{},{}};
    }
    if(q.loader=="Fabric") return {{"0.16.14","0.16.10"},{},{}};
    if(q.loader=="Quilt") return {{"0.28.1","0.27.1"},{},{}};
    if(q.loader=="Forge") return q.game=="1.12.2" ? Result{{"14.23.5.2860","14.23.5.2859"},{},{}} : Result{{"47.4.0","47.3.0"},{},{}};
    if(q.loader=="NeoForge") return {{"21.1.168","21.1.133"},{},{}};
    if(paperFamily(q.loader) || q.loader=="Purpur") return {{"42","41"},{},{}};
    return {};
}

QString CreationVersions::compatibleArchiveBuild(const QString &game,const QString &loader,const QString &preferred,
                                                  const ArchiveVersionFilter &accept,ContentTransfer &task) {
    if(!accept || task.cancelled()) return {};
    const auto builds=request(false,{loader,game,{}},Source(WitherHttp::publicDocument),task).rows;
    if(task.cancelled()) return {};
    if(!preferred.isEmpty() && builds.contains(preferred) && accept(preferred)) return preferred;
    for(const auto &candidate:builds) if(accept(candidate)) return candidate;
    return {};
}

CreationVersions::Result CreationVersions::request(bool server,const Request &q,const Source &source,ContentTransfer &task) {
    const auto unavailable=[&] { return Result{{},{},tr("Официальный каталог %1 недоступен. Попробуй снова.").arg(q.loader=="Vanilla"?"Minecraft":q.loader)}; };
    if(!allowedFamily(q.loader,server) || (!q.game.isEmpty() && !releaseId(q.game)) || task.cancelled()) return unavailable();

    if(forgeFamily(q.loader)) {
        const bool neo=q.loader=="NeoForge";
        const auto rows=readMaven(source,neo?NeoForge:Forge,task);
        if(rows.isEmpty()) return unavailable();
        QHash<QString, QStringList> groups;
        for(const auto &entry:rows) {
            QString game,build;
            if(neo) {
                static const QRegularExpression legacy(QStringLiteral(R"(\A([0-9]{2})\.([0-9]{1,3})\.[0-9]{1,6}(?:-beta(?:\.[0-9]+)?)?\z)"));
                static const QRegularExpression calendar(QStringLiteral(R"(\A(2[6-9]|[3-9][0-9])\.([1-9][0-9]{0,2})\.([0-9]{1,3})\.[0-9]{1,6}(?:-beta(?:\.[0-9]+)?)?\z)"));
                const auto old=legacy.match(entry), modern=calendar.match(entry);
                if(modern.hasMatch())
                    game=modern.captured(1)+"."+modern.captured(2)+(modern.captured(3)=="0"?QString{}:"."+modern.captured(3));
                else if(old.hasMatch())
                    game="1."+old.captured(1)+(old.captured(2)=="0"?QString{}:"."+old.captured(2));
                else continue;
                build=entry;
            } else {
                const auto dash=entry.indexOf('-');
                if(dash<=0) continue;
                game=entry.left(dash);
                build=entry.mid(dash+1);
                static const QRegularExpression forgeBuild(QStringLiteral(R"(\A[0-9]{1,6}(?:\.[0-9]{1,6}){1,4}(?:-[A-Za-z0-9][A-Za-z0-9.-]{0,40})?\z)"));
                if(!forgeBuild.match(build).hasMatch()) continue;
            }
            if(!releaseId(game) || (!q.game.isEmpty() && game!=q.game)) continue;
            const bool supported=server ? ForgeServerPrep::supported(game,build,q.loader) :
                ForgeClientPrep::launchSupported(game,build,q.loader);
            // The import selector can show every official version. Installation remains a separate capability.
            if(supported || q.archiveImport) groups[game].append(build);
        }
        for(auto &builds:groups) { builds.removeDuplicates(); numericNewest(builds); }
        if(!q.game.isEmpty()) return {groups.value(q.game),{},{}};
        auto games=groups.keys(); numericNewest(games);
        return {games,groups,{}};
    }
    if(q.loader=="Purpur") {
        QUrl url("https://api.purpurmc.org");
        url.setPath(q.game.isEmpty()?"/v2/purpur":"/v2/purpur/"+q.game);
        const auto body=readJson(source,url,2*MiB,task).object();
        if(body["project"]!="purpur") return unavailable();
        QStringList result;
        if(q.game.isEmpty()) {
            if(!body["versions"].isArray() || body["versions"].toArray().size()>3000) return unavailable();
            for(const auto &row:body["versions"].toArray())
                if(PaperServer::safeVersion(row.toString())) result.append(row.toString());
        } else {
            const auto builds=body["builds"].toObject().value("all");
            if(body["version"]!=q.game || !builds.isArray() || builds.toArray().size()>3000) return unavailable();
            for(const auto &row:builds.toArray())
                if(PaperServer::safeBuild(row.toString())) result.append(row.toString());
        }
        result.removeDuplicates();numericNewest(result);return {result,{},{}};
    }
    if(paperFamily(q.loader)) {
        if(q.game.isEmpty()) {
            const auto body=readJson(source,paperUrl(q.loader),2*MiB,task).object();
            if(body["project"].toObject()["id"]!=q.loader.toLower() || !body["versions"].isObject()) return unavailable();
            const auto groups=body["versions"].toObject();
            QStringList result;
            for(const auto &group:groups) for(const auto &v:group.toArray())
                if(PaperServer::safeVersion(v.toString())) result.append(v.toString());
            result.removeDuplicates(); numericNewest(result);
            return {result,{},{}};
        }
        const auto doc=readJson(source,paperUrl(q.loader,"/versions/"+q.game+"/builds"),4*MiB,task);
        if(!doc.isArray() || doc.array().size()>3000) return unavailable();
        QStringList builds;
        for(const auto &row:doc.array()) {
            const auto o=row.toObject();
            const int id=o["id"].toInt(-1);
            if(o["channel"]=="STABLE" && PaperServer::safeBuild(QString::number(id)) && paperBuildHasJar(o,q.loader,q.game,id))
                builds.append(QString::number(id));
        }
        builds.removeDuplicates(); numericNewest(builds);
        return {builds,{},{}};
    }
    if(q.game.isEmpty()) {
        auto games=vanillaGames(source,task);
        if(games.isEmpty()) return unavailable();
        if(profileFamily(q.loader)) {
            const auto doc=readJson(source,profileUrl(q.loader,"game"),2*MiB,task);
            if(!doc.isArray() || doc.array().size()>10000) return unavailable();
            QSet<QString> supported;
            for(const auto &value:doc.array()) {
                const auto version=value.toObject()["version"].toString();
                if(releaseId(version)) supported.insert(version);
            }
            games.removeIf([&](const QString &version){ return !supported.contains(version); });
        }
        return {games,{},{}};
    }
    if(profileFamily(q.loader)) {
        const auto doc=readJson(source,profileUrl(q.loader,"loader/"+q.game),6*MiB,task);
        if(!doc.isArray() || doc.array().size()>5000) return unavailable();
        QStringList stable, others;
        for(const auto &row:doc.array()) {
            const auto build=row.toObject()["loader"].toObject();
            const auto id=build["version"].toString();
            if(!FabricProfile::safeVersion(id)) continue;
            (build["stable"].toBool(false) || !id.contains('-') ? stable : others).append(id);
        }
        numericNewest(stable);
        numericNewest(others);
        stable.append(others);
        stable.removeDuplicates();
        return {stable,{},{}};
    }
    return {};
}
