#include "packmodgraph.h"
#include "packmodplan_p.h"

namespace PackModGraph {
namespace {
constexpr int MaxGraph = 36;
constexpr int MaxReads = MaxGraph * 3 + 12;
constexpr qint64 MaxFile = 512LL << 20;
constexpr qint64 MaxTotal = 1LL << 30;

struct Target {
    QString project, version;
    bool matches(const Target &other) const {
        return (project.isEmpty() || project == other.project) &&
               (version.isEmpty() || version == other.version);
    }
};
struct Node {
    Target key;
    QString title;
    ModrinthContent::Asset asset;
    QList<Target> denied;
};

class Resolver {
    Source &source;
    ContentTransfer &task;
    const QString game, loader;
    QHash<QUrl,QJsonDocument> cache;
    QDeadlineTimer deadline{30000};
    QMap<QString,QString> pins;
    QHash<QString,QString> owners;
    QList<Node> nodes;
    std::shared_ptr<Plan> plan;
    QVariantList issues, edges;
    bool stopped() const { return task.cancelled() || deadline.hasExpired(); }

    void issue(const QString &code, const QString &project, const QString &detail = {},
               const QString &related = {}) {
        if (issues.size() >= 60) return;
        QVariantMap item{{"code",code},{"project",project},{"detail",detail},{"related",related}};
        if (!issues.contains(item)) issues.append(item);
    }
    QJsonDocument read(const QUrl &url, const QString &owner) {
        if (stopped()) return {};
        if (!cache.contains(url)) {
            if (cache.size() >= MaxReads) { issue("read-limit",owner); return {}; }
            cache.insert(url,source.read(url,task));
        }
        const auto doc = cache.value(url);
        if (doc.isNull()) issue("metadata",owner,url.path());
        return doc;
    }
    QJsonObject exact(const QString &version, const QString &owner) {
        const auto row = read(QUrl("https://api.modrinth.com/v2/version/"+version),owner).object();
        if (row.value("id").toString() != version ||
            !ModrinthContent::id(row.value("project_id").toString())) {
            issue("version",owner,version);
            return {};
        }
        return row;
    }
    bool fits(const QJsonObject &v, const QString &project) const {
        return v.value("project_id").toString() == project &&
               ModrinthContent::id(v.value("id").toString()) &&
               v.value("status").toString() == "listed" &&
               v.value("game_versions").toArray().contains(game) &&
               v.value("loaders").toArray().contains(loader) &&
               !ModrinthContent::serverOnly(v.value("environment"));
    }
    QJsonObject latest(const QString &project) {
        const auto data = read(ModrinthContent::api(project,{},game,loader),project);
        if (!data.isArray()) { issue("versions",project); return {}; }
        QJsonObject best;
        bool stable = false;
        QDateTime published;
        for (const auto &item : data.array()) {
            const auto v = item.toObject();
            if (!fits(v,project)) continue;
            const bool release = v.value("version_type").toString() == "release";
            const auto date = QDateTime::fromString(v.value("date_published").toString(),Qt::ISODate);
            if (best.isEmpty() || (release && !stable) || (release == stable && date > published)) {
                best = v;
                stable = release;
                published = date;
            }
        }
        return best;
    }
    void dependency(Node &parent, const QJsonObject &dep, QStringList &queue) {
        const auto type = dep.value("dependency_type").toString();
        if (type == "optional" || type == "embedded") return;
        const auto &from = parent.key.project;
        const auto p = dep.value("project_id"), v = dep.value("version_id");
        Target child{p.toString(),v.toString()};
        const auto invalid = [](const QJsonValue &id) {
            return !id.isNull() && !id.isUndefined() && !ModrinthContent::id(id.toString());
        };
        if ((type != "required" && type != "incompatible") || invalid(p) || invalid(v) ||
            (child.project.isEmpty() && child.version.isEmpty())) {
            issue("dependency",from,type);
            return;
        }
        if (type == "required" && child.project.isEmpty()) {
            child.project = exact(child.version,from).value("project_id").toString();
            if (child.project.isEmpty()) return;
        }
        edges.append(QVariantMap{{"from",from},{"project",child.project},
                                  {"version",child.version},{"type",type}});
        if (type == "incompatible") { parent.denied.append(child); return; }
        if (!queue.contains(child.project)) {
            if (queue.size() >= MaxGraph) { issue("graph-limit",from,{},child.project); return; }
            queue.append(child.project);
        }
        if (child.version.isEmpty()) return;
        const auto old = pins.value(child.project);
        if (!old.isEmpty() && old != child.version)
            issue("pin-conflict",child.project,old+" / "+child.version,from);
        else pins.insert(child.project,child.version);
    }
    void visit(const QString &project, const QString &pin, const QVariantMap *selected, QStringList &queue) {
        const auto info = read(QUrl("https://api.modrinth.com/v2/project/"+project),project).object();
        if (ModrinthContent::serverOnly(info.value("environment")) || info.value("id").toString() != project || info.value("project_type").toString() != "mod" ||
            info.value("client_side").toString() == "unsupported") {
            issue("project",project);
            return;
        }
        auto row = pin.isEmpty() ? latest(project) : exact(pin,project);
        if (!fits(row,project)) { issue("incompatible-version",project,pin); return; }
        const auto version = row.value("id").toString();
        if (owners.contains(version) && owners.value(version) != project) {
            issue("version-owner",project,version,owners.value(version));
            return;
        }
        owners.insert(version,project);
        const auto files = row.value("files").toArray();
        if (files.size() > 40) { issue("jar",project,version); return; }
        QJsonArray allowed;
        for (const auto &file : files) {
            const auto type = file.toObject().value("file_type").toString();
            if (type != "sources" && type != "dev" && type != "javadoc") allowed.append(file);
        }
        row["files"] = allowed;
        const auto asset = ModrinthContent::resolve(QJsonDocument(row),{"mod",project,version,{}},project,game,loader);
        if (!asset || asset->size > MaxFile || asset->name.size() > 200) {
            issue("jar",project,version);
            return;
        }
        if (selected && (asset->hash != selected->value("digest").toByteArray() ||
                         asset->name != selected->value("file").toString() ||
                         asset->size != selected->value("bytes").toLongLong())) {
            issue("selection-changed",project,version);
            return;
        }
        const auto deps = row.value("dependencies");
        if (!deps.isArray() || deps.toArray().size() > 64) { issue("dependencies",project); return; }
        auto name = info.value("title").toString().simplified().left(120);
        if (name.isEmpty() || !PackFiles::plain(name)) name = project;
        Node node{{project,version},name,*asset,{}};
        QJsonArray seen;
        for (const auto &dep : deps.toArray()) {
            if (seen.contains(dep)) continue;
            seen.append(dep);
            if (stopped()) return;
            dependency(node,dep.toObject(),queue);
        }
        nodes.append(node);
    }
    // Rebuild reachable nodes and constraints together. A late pin may remove
    // an entire branch, including its pins, conflicts and diagnostics.
    bool resolve(const QString &project, const QVariantMap &selected) {
        QMap<QString,QString> preferred{{project,selected.value("id").toString()}};
        for (int pass = 0; pass < MaxGraph && !stopped(); ++pass) {
            nodes.clear();
            edges.clear();
            issues.clear();
            owners.clear();
            pins = {{project,selected.value("id").toString()}};
            QStringList queue{project};
            for (int i = 0; i < queue.size() && !stopped(); ++i) {
                const auto key = queue.at(i);
                visit(key,pins.value(key,preferred.value(key)),i == 0 ? &selected : nullptr,queue);
            }
            if (pins == preferred) return !stopped();
            preferred = pins;
        }
        edges.clear();
        issues.clear();
        if (!stopped()) issue("unstable-pins",project);
        return false;
    }

    using Identities = QHash<QString,Target>;
    Identities identify(const PackModReview::Inventory &local) {
        Identities known;
        for (const auto &node : nodes) known.insert(node.asset.hash.toHex(),node.key);
        QStringList pending;
        for (const auto &file : local.rows) {
            if (file.hash.size() != 64) continue;
            const QString hash = file.hash.toHex();
            if (!known.contains(hash)) pending.append(hash);
        }
        pending.removeDuplicates();
        pending.sort();
        for (int i = 0; i < pending.size() && !stopped(); i += 64) {
            const auto batch = pending.mid(i,64);
            const auto doc = source.lookup(batch,task);
            if (!doc.isObject()) { issue("lookup",{}); break; }
            const auto result = doc.object();
            for (auto it = result.begin(); it != result.end(); ++it) {
                const auto hash = it.key().toLower();
                if (!batch.contains(hash)) continue;
                const auto row = it.value().toObject();
                Target key{row.value("project_id").toString(),row.value("id").toString()};
                bool confirmed = false;
                for (const auto &f : row.value("files").toArray()) {
                    const auto sha = f.toObject().value("hashes").toObject().value("sha512").toString();
                    if (sha.toLower() == hash) confirmed = true;
                }
                if (!confirmed || known.contains(hash) || !ModrinthContent::id(key.project) ||
                    !ModrinthContent::id(key.version)) issue("invalid-match",{});
                else known.insert(hash,key);
            }
        }
        return known;
    }

    QVariantMap compare(const QString &root, const QString &pack) {
        QDeadlineTimer localLimit(qMin<qint64>(deadline.remainingTime(),10000));
        const auto local = PackModReview::inventory(root,pack,{},localLimit,task,PackModReview::HashMode::All);
        if (local.limited) issue("inventory",{});
        if (plan) plan->inventory = snapshot(local);
        const auto known = identify(local);
        QList<Target> active;
        int unknown = 0;
        for (const auto &file : local.rows) {
            if (file.hash.isEmpty()) continue;
            const auto match = known.constFind(file.hash.toHex());
            if (match == known.cend()) ++unknown;
            else if (file.enabled) active.append(*match);
        }
        if (unknown) issue("unidentified",{},QString::number(unknown));

        QHash<QString,QString> names;
        QHash<QByteArray,QString> hashes;
        QVariantList rows;
        qint64 missing = 0;
        for (const auto &node : nodes) {
            if (stopped()) break;
            const auto &project = node.key.project;
            const auto &asset = node.asset;
            const auto folded = WorldZip::portableKey(asset.name);
            if (names.contains(folded)) issue("same-name",project,asset.name,names.value(folded));
            if (hashes.contains(asset.hash)) issue("same-jar",project,asset.name,hashes.value(asset.hash));
            names.insert(folded,project);
            hashes.insert(asset.hash,project);
            for (const auto &file : local.rows) {
                if (file.hash != asset.hash && known.value(file.hash.toHex()).project == project)
                    issue("other-version",project,file.name);
            }
            for (const auto &denied : node.denied) {
                for (const auto &other : nodes)
                    if (denied.matches(other.key)) issue("incompatible-graph",project,other.key.version,other.key.project);
                for (const auto &other : active)
                    if (denied.matches(other)) issue("incompatible-local",project,other.version,other.project);
            }
            const PackModReview::Row offer{node.title,project,node.key.version,
                rows.isEmpty() ? "selected" : "required",{asset},false};
            auto row = PackModReview::display(offer,local);
            const auto state = row.value("state").toString();
            if (state == "not-found") {
                missing += asset.size;
                if (plan) plan->pending.append(asset);
            }
            else if (state != "present") issue(state,project,asset.name);
            else if (plan) plan->required.insert(row.value("file").toString(),asset.hash);
            row.insert("version",node.key.version);
            row.insert("filename",asset.name);
            row.insert("bytes",asset.size);
            row.insert("sha512",QString::fromLatin1(asset.hash.toHex()));
            rows.append(row);
        }
        if (missing > MaxTotal) issue("total-size",{});
        if (plan) plan->bytes = missing;
        return {{"rows",rows},{"missingBytes",missing},{"unknownFiles",unknown}};
    }

public:
    Resolver(Source &src, ContentTransfer &meter, const QString &mc, const QString &family)
        : source(src), task(meter), game(mc), loader(family) {}

    QVariantMap run(const QVariantMap &selected, const QString &project, const QString &root, const QString &pack,
                    Ticket *ticket) {
        QVariantMap result;
        if (ticket) {
            ticket->reset();
            plan = std::make_shared<Plan>();
            plan->scope = {root,pack,game,loader,project,selected.value("id").toString()};
            plan->instancePresent = !PackFiles::ensureFolder(root,pack,false).isEmpty();
        }
        if (task.cancelled()) return {};
        if (loader.isEmpty() || !ModrinthContent::token(game) || !ModrinthContent::id(project) ||
            !ModrinthContent::id(selected.value("id").toString()) ||
            !PackFiles::isCanonicalId(pack) || !QDir::isAbsolutePath(root) || !PackFiles::plainDirectoryTree(root) ||
            selected.value("digest").toByteArray().size() != 64 ||
            !PackContentFiles::validLeaf(selected.value("file").toString()) ||
            !selected.value("file").toString().endsWith(".jar",Qt::CaseInsensitive) ||
            selected.value("bytes").toLongLong() < 22 || selected.value("bytes").toLongLong() > MaxFile)
            issue("input",project);
        else {
            if (ticket) {
                const auto recovery = PackModInstall::recover(root,pack,&task);
                if (!recovery.ok()) issue("recovery",project,recovery.code);
                if (recovery.code != "clean") result.insert("recovery",recovery.code);
            }
            if (issues.isEmpty() && resolve(project,selected) && !nodes.isEmpty()) {
                const auto comparison = compare(root,pack);
                result.insert(comparison);
            }
        }
        if (task.cancelled()) return {};
        if (deadline.hasExpired()) issue("timeout",project);
        result.insert("edges",edges);
        result.insert("problems",issues);
        const bool verified = issues.isEmpty() && !nodes.isEmpty();
        result.insert("verified",verified);
        if (ticket && verified && !plan->pending.isEmpty()) *ticket = plan;
        return result;
    }
};
}

QVariantMap review(Source &source, const QVariantMap &selected, const QString &project,
                   const QString &game, const QString &loader, const QString &root,
                   const QString &pack, ContentTransfer &task, Ticket *ticket) {
    return Resolver(source,task,game,ModrinthContent::clientLoader(loader)).run(selected,project,root,pack,ticket);
}
}
