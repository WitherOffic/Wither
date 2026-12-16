#pragma once
#include "vanillaprepare.h"
#include "worldzip.h"
#include "packreadiness.h"
#include <QRegularExpression>
#include <optional>
#include <QBuffer>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStorageInfo>

namespace ServerPrismImport {
struct Profile { QString game,loader,build,data; QByteArray metadata; };
inline std::optional<Profile> inspect(const QUrl &url) {
    const auto root=url.toLocalFile();
    if(!url.isLocalFile() || !url.host().isEmpty() || url.hasQuery() || url.hasFragment() ||
       !QDir::isAbsolutePath(root) || root.startsWith("//") || !PackFiles::plainDirectoryTree(root)) return {};
    QDir dir(root);
    QFile file(dir.filePath("mmc-pack.json"));
    if(PackFiles::redirected(QFileInfo(file)) || !file.open(QIODevice::ReadOnly) || file.size()>1024*1024) return {};
    Profile p; p.metadata=file.read(1024*1024+1); p.loader="Vanilla";
    const auto meta=QJsonDocument::fromJson(p.metadata).object();
    const auto components=meta["components"].toArray();
    if(meta["formatVersion"].toInt(-1)!=1 || components.isEmpty() || components.size()>256) return {};
    static const QMap<QString,QString> families{{"net.minecraftforge","Forge"},{"net.neoforged","NeoForge"},
        {"net.fabricmc.fabric-loader","Fabric"},{"org.quiltmc.quilt-loader","Quilt"}};
    static const QSet<QString> client{"org.lwjgl","org.lwjgl3","net.fabricmc.intermediary","org.quiltmc.hashed",
        "net.minecraft.java","net.adoptium.java","com.azul.java","com.ibm.java","net.minecraftforge.fml","org.apache.logging.log4j"};
    QSet<QString> seen;
    for(const auto &row:components) {
        const auto obj=row.toObject();const auto uid=obj["uid"].toString(), version=obj["version"].toString();
        if(uid.isEmpty() || uid.size()>128 || seen.contains(uid)) return {};
        seen.insert(uid);
        if(uid=="net.minecraft") p.game=version;
        else if(families.contains(uid)) {
            if(p.loader!="Vanilla" || obj["dependencyOnly"].toBool()) return {};
            p.loader=families.value(uid);p.build=version;
        } else if(!client.contains(uid)) return {}; // Extra components may alter the effective runtime.
    }
    const QRegularExpression version(R"(\A[0-9][A-Za-z0-9.+_-]{0,59}\z)");
    if(!version.match(p.game).hasMatch() || (p.loader!="Vanilla" && !version.match(p.build).hasMatch())) return {};
    for(const auto &name:QStringList{"minecraft",".minecraft"}) {
        const QFileInfo f(dir.filePath(name));
        if(PackFiles::redirected(f) || (f.exists() && (!f.isDir() || !p.data.isEmpty()))) return {};
        if(f.isDir()) p.data=f.absoluteFilePath();
    }
    if(p.data.isEmpty() || !PackFiles::plainDirectoryTree(p.data)) return {};
    return p;
}

enum class Side { Invalid, Client, Server, Unknown };
inline Side classify(QFile &jar,ContentTransfer &task) {
    WorldZip::Layout layout;
    if(!WorldZip::inspect(jar,layout,task,false) || !layout.payloadBytes) return Side::Invalid;
    bool client=false,server=false;
    for(const auto &e:layout.entries) if(!e.directory) {
        if(e.path=="plugin.yml" || e.path=="paper-plugin.yml") return Side::Client;
        if(e.path=="META-INF/mods.toml" || e.path=="META-INF/neoforge.mods.toml") {
            QBuffer buffer; qint64 count=0; ContentTransfer readTask;
            if(task.cancelled() || e.size>512*1024 || !buffer.open(QIODevice::WriteOnly) ||
               !WorldZip::extract(jar,buffer,e,readTask,count)) return Side::Invalid;
            const auto body=QString::fromUtf8(buffer.data()).section("[[",0,0);
            static const QRegularExpression clientOnly(R"((?m)^[ \t]*clientSideOnly[ \t]*=[ \t]*true[ \t]*(?:#[^\r\n]*)?\r?$)");
            client |= clientOnly.match(body).hasMatch();
            continue;
        }
        if(e.path!="fabric.mod.json" && e.path!="quilt.mod.json") continue;
        QBuffer buffer; qint64 count=0; ContentTransfer readTask;
        if(task.cancelled() || e.size>512*1024 || !buffer.open(QIODevice::WriteOnly) ||
           !WorldZip::extract(jar,buffer,e,readTask,count)) return Side::Invalid;
        const auto doc=QJsonDocument::fromJson(buffer.data());
        if(!doc.isObject()) return Side::Invalid;
        const auto obj=doc.object(), quilt=obj["quilt_loader"].toObject();
        for(const auto &decl:QList<QJsonValue>{obj["environment"],obj["minecraft"].toObject()["environment"],quilt["minecraft"].toObject()["environment"]}) {
            if(decl.isUndefined() || decl.isNull()) continue;
            auto v=decl.toString();
            if(e.path=="quilt.mod.json" && v=="dedicated_server") v="server";
            if(v!="client" && v!="server" && v!="*") return Side::Invalid;
            client |= v=="client";server |= v=="server" || v=="*";
        }
    }
    return client?Side::Client:server?Side::Server:Side::Unknown;
}

inline VanillaPrepare::Result transfer(const QUrl &url,const Profile &expected,const QString &target,
                                       bool includeUnknown,bool includeConfig,ContentTransfer &task) {
    const auto fail=[] {return VanillaPrepare::Result{QStringLiteral("Prism files could not be copied safely.")};};
    const auto profile=inspect(url);
    if(!profile || profile->data!=expected.data || profile->metadata!=expected.metadata ||
       !PackFiles::plainDirectoryTree(target)) return fail();
    const QDir origin(profile->data), dest(target);
    qint64 total=0; int copied=0, inspected=0;
    QSet<QString> names;
    const auto copy=[&](const QFileInfo &f,const QString &relative,bool mod)->bool {
        if(task.cancelled() || !PackReadiness::safeRelative(relative) || PackFiles::redirected(f) ||
           !f.isFile() || !PackFiles::plainDirectoryTree(f.absolutePath()) || f.size()<0 ||
           f.size()>256LL*1024*1024 || total+f.size()>2LL*1024*1024*1024 ||
           ++inspected>10000) return false;
        const auto key=WorldZip::portableKey(relative);
        if(names.contains(key)) return false;
        names.insert(key);
        QFile input(f.absoluteFilePath());
        if(!input.open(QIODevice::ReadOnly) || input.size()!=f.size()) return false;
        if(mod) {
            const auto side=classify(input,task);
            if(side==Side::Invalid) return false;
            if(side==Side::Client || (side==Side::Unknown && !includeUnknown)) return true;
            if(!input.seek(0)) return false;
        }
        const QFileInfo outInfo(dest.filePath(relative));
        const QStorageInfo disk(target);
        if((disk.isReady() && disk.bytesAvailable()<f.size()+64*1024*1024) ||
           PackFiles::redirected(outInfo) || !QDir().mkpath(outInfo.absolutePath()) ||
           !PackFiles::plainDirectoryTree(outInfo.absolutePath())) return false;
        QFile out(outInfo.absoluteFilePath());
        if(!out.open(QIODevice::ReadWrite|QIODevice::NewOnly)) return false;
        for(auto left=f.size();left>0;) {
            if(task.cancelled()) return false;
            const auto data=input.read(qMin<qint64>(left,128*1024));
            if(data.isEmpty() || out.write(data)!=data.size()) return false;
            left-=data.size();
        }
        const QFileInfo after(f.absoluteFilePath());
        if(!out.flush() || input.size()!=f.size() || after.lastModified()!=f.lastModified() || PackFiles::redirected(after)) return false;
        if(mod) {
            if(!out.seek(0)) return false;
            const auto side=classify(out,task);
            if(side!=Side::Server && !(includeUnknown && side==Side::Unknown)) return false;
        }
        total+=f.size();++copied;return true;
    };
    if(profile->loader!="Vanilla") {
        const auto path=origin.filePath("mods");const QFileInfo f(path);
        if(PackFiles::redirected(f) || (f.exists() && !PackFiles::plainDirectoryTree(path))) return fail();
        for(const auto &item:QDir(path).entryInfoList({"*.jar"},QDir::Files|QDir::Hidden|QDir::System))
            if(!copy(item,"mods/"+item.fileName(),true)) return fail();
    }
    if(includeConfig) for(const auto &prefix:QStringList{"config","defaultconfigs","kubejs","scripts"}) {
        const auto path=origin.filePath(prefix);const QFileInfo f(path);
        if(PackFiles::redirected(f) || (f.exists() && !PackFiles::plainDirectoryTree(path))) return fail();
        if(!f.isDir()) continue;
        QDirIterator entries(path,QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot,QDirIterator::Subdirectories);
        while(entries.hasNext()) {
            entries.next();const auto item=entries.fileInfo();
            if(task.cancelled() || PackFiles::redirected(item)) return fail();
            if(item.isDir()) continue;
            const auto rel=origin.relativeFilePath(item.absoluteFilePath());
            if(prefix=="kubejs" && rel.section('/',1,1).compare("client_scripts",Qt::CaseInsensitive)==0) continue;
            static const QSet<QString> safe{"json","json5","cfg","conf","toml","properties","yaml","yml","txt","snbt","xml","js","zs"};
            if(safe.contains(item.suffix().toLower()) && !copy(item,rel,false)) return fail();
        }
    }
    return {{},0,copied};
}
}