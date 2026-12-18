#include "managedjava.h"
#include "vanillaprepare.h"
#include "offlinelaunch.h"
#include "fabricprofile.h"
#include "packreadiness.h"
#include "witherhttp.h"
#include <QTemporaryDir>
#include "importstage.h"
#include <memory>
#include <QThreadPool>
#include <QMutex>
#include <QScopeGuard>
#include <QLockFile>
#include <QSaveFile>
#include <QStorageInfo>
#include <QtConcurrentRun>

namespace {
const QUrl indexUrl("https://piston-meta.mojang.com/mc/game/version_manifest_v2.json");
constexpr qint64 MiB=1024*1024;
bool https(const QUrl &u) {
    return u.isValid() && u.scheme()=="https" && u.port(443)==443 &&
        !u.authority().contains('@') && !u.hasQuery() && !u.hasFragment();
}
bool metaUrl(const QUrl &u) {
    return https(u) && (u.host()=="piston-meta.mojang.com" || u.host()=="launchermeta.mojang.com");
}
bool artifactUrl(const QUrl &u) {
    return https(u) && (metaUrl(u) || u.host()=="piston-data.mojang.com" ||
        u.host()=="launcher.mojang.com" || u.host()=="libraries.minecraft.net" ||
        u.host()=="resources.download.minecraft.net");
}
struct File {
    QString path, hash;
    QUrl url;
    qint64 bytes;
    bool operator==(const File &) const=default;
};

constexpr qint64 CacheShardLimit=64*MiB;
constexpr qsizetype CacheShardEntries=1024;
bool ensurePlainChild(const QString &path) {
    const QFileInfo p(path);
    if(!QDir::isAbsolutePath(path) || path.startsWith("//") || PackFiles::redirected(p) ||
       !PackFiles::plainDirectoryTree(p.absolutePath())) return false;
    if(!p.exists() && !QDir(p.absolutePath()).mkdir(p.fileName()) && !QFileInfo(path).isDir()) return false;
    return PackFiles::plainDirectoryTree(path);
}
// Copy verified bytes instead of linking a runtime file to the shared cache.
bool verifiedCopy(const QString &path,QIODevice &out,const File &f,ContentTransfer &task) {
    const QFileInfo info(path);
    QFile in(path);
    if(!info.isFile() || PackFiles::redirected(info) || info.size()!=f.bytes ||
       !in.open(QIODevice::ReadOnly) || in.size()!=f.bytes) return false;
    QCryptographicHash sha(QCryptographicHash::Sha1);
    qint64 remaining=f.bytes;
    while(remaining>0 && !task.cancelled()) {
        const auto data=in.read(qMin(remaining,256*1024LL));
        if(data.isEmpty() || out.write(data)!=data.size()) return false;
        sha.addData(data);
        remaining-=data.size();
    }
    return !task.cancelled() && !remaining && in.atEnd() && in.size()==f.bytes &&
           sha.result().toHex()==f.hash.toLatin1();
}
void remember(const QString &shard,const QString &entry,const QString &staged,const File &f,ContentTransfer &task) {
    if(task.cancelled() || !ensurePlainChild(shard)) return;
    const auto lockPath=QDir(shard).filePath(".write.lock");
    if(PackFiles::redirected(QFileInfo(lockPath))) return;
    QLockFile lock(lockPath);
    if(!lock.tryLock(1000) || task.cancelled() || !PackFiles::plainDirectoryTree(shard)) return;
    const QFileInfo existing(entry);
    if(PackFiles::redirected(existing) || (existing.exists() && !existing.isFile())) return;
    qint64 budget=CacheShardLimit-f.bytes;
    qsizetype count=1;
    const auto others=QDir(shard).entryInfoList({"*.blob"},QDir::Files|QDir::Hidden|QDir::NoSymLinks,QDir::NoSort);
    for(const auto &candidate:others) {
        if(candidate.filePath()==entry) continue;
        budget-=candidate.size();
        if(budget<0 || ++count>CacheShardEntries) return;
    }
    const QStorageInfo disk(shard);
    if(!disk.isReady() || disk.bytesAvailable()<512*MiB+f.bytes) return;
    QSaveFile out(entry);
    out.setDirectWriteFallback(false);
    if(out.open(QIODevice::WriteOnly) && verifiedCopy(staged,out,f,task) &&
       !task.cancelled() && PackFiles::plainDirectoryTree(shard) &&
       !PackFiles::redirected(QFileInfo(entry))) out.commit();
}

}

VanillaPrepare::Source VanillaPrepare::official() {
    return {[](const QUrl &u,qint64 max,ContentTransfer &task) {
        return (metaUrl(u) || FabricProfile::officialUrl(u))?WitherHttp::publicDocument(u,max,task):QByteArray{};
    },WitherHttp::download(artifactUrl),[]{return WitherHttp::downloadSession(artifactUrl);},{},
       [](const QUrl &u,qint64 bytes,QFile &out,ContentTransfer &task) {
           return WitherHttp::downloadOfficialServerArtifact(artifactUrl,u,bytes,out,task);
       },WitherHttp::recoverOfficialClientAsset};
}

QByteArray VanillaPrepare::versionMetadata(const QString &version,const Source &source,ContentTransfer &task,QString &error) {
    const auto fail=[&](const QString &m){error=m;return QByteArray{};};
    if(!source.document || !WorldZip::safeName(version) || version.size()>80)
        return fail(QStringLiteral("Некорректная версия Minecraft."));
    const auto index=source.document(indexUrl,4*MiB,task);
    const auto versions=QJsonDocument::fromJson(index).object()["versions"].toArray();
    if(index.size()>4*MiB || versions.isEmpty() || versions.size()>10000)
        return fail(QStringLiteral("Официальный список версий Minecraft недоступен или повреждён."));
    QJsonObject release;
    for(const auto &row:versions) if(row.toObject()["id"].toString()==version) {
        if(!release.isEmpty()) return fail(QStringLiteral("Версия Minecraft неоднозначна."));
        release=row.toObject();
    }
    const QUrl location(release["url"].toString());
    const auto digest=release["sha1"].toString();
    if(release["type"]!="release" || !metaUrl(location) || !PackReadiness::sha1(digest))
        return fail(QStringLiteral("Эта официальная версия Minecraft не найдена или не поддерживается."));
    const auto raw=source.document(location,2*MiB,task);
    const auto data=QJsonDocument::fromJson(raw).object();
    const auto java=PackReadiness::javaMajor(data);
    if(raw.isEmpty() || raw.size()>2*MiB || QCryptographicHash::hash(raw,QCryptographicHash::Sha1).toHex()!=digest.toLatin1() ||
       java<8 || java>100 || data["id"].toString()!=version || data.contains("inheritsFrom"))
        return fail(QStringLiteral("Манифест Minecraft не прошёл проверку версии, Java или SHA-1."));
    error.clear();
    return raw;
}

VanillaPrepare::Result VanillaPrepare::install(Mode mode,const QString &version,const QString &destination,
                                              const Source &source,ContentTransfer &task,const QString &fabricLoader,const ClientExtension &extension,FabricProfile::Family family,
                                              const ClientExtension &serverContent) {
    const auto fail=[](const QString &m){return Result{m};};
    const auto stopped=[&]{return fail(QStringLiteral("Подготовка Vanilla отменена. Существующие файлы не менялись."));};
    if(task.cancelled()) return stopped();
    const QFileInfo target(destination);
    if(!source.document || !source.artifact || !WorldZip::safeName(version) || version.size()>80 ||
       !QDir::isAbsolutePath(destination) || destination.startsWith("//") || !WorldZip::safeName(target.fileName()) ||
       target.exists() || PackFiles::redirected(target) || !PackFiles::plainDirectoryTree(target.absolutePath()))
        return fail(QStringLiteral("Для подготовки Vanilla нужна новая папка внутри локального каталога."));
    QString metadataError;
    task.activity=ContentTransfer::GameMetadata;
    auto reportedSource=source;
    reportedSource.document=[&source](const QUrl &url,qint64 maximum,ContentTransfer &meter) {
        if(meter.cancelled()) return QByteArray{};
        meter.downloading=true;
        const auto reset=qScopeGuard([&meter]{meter.downloading=false;});
        return source.document(url,maximum,meter);
    };
    const auto raw=versionMetadata(version,reportedSource,task,metadataError);
    if(task.cancelled()) return stopped();
    if(raw.isEmpty()) return fail(metadataError);
    const auto v=QJsonDocument::fromJson(raw).object();
    const int java=PackReadiness::javaMajor(v);
    if(mode==Mode::Client && !source.javaCacheRoot.isEmpty()) {
        task.activity=ContentTransfer::GameJava;
        QString javaError;
        if(ManagedJava::ensure(source.javaHomes,source.javaCacheRoot,java,task,javaError).isEmpty())
            return task.cancelled()?stopped():fail(javaError);
        // Download progress starts afresh for Minecraft files, after Java is ready.
        task.expected=0;
        task.copied=0;
    }
    const auto versionPath="versions/"+version+"/"+version;
    QMap<QString,File> files;
    qint64 bytes=0;
    const auto add=[&](const QString &path,const QJsonObject &o) {
        const File f{path,o["sha1"].toString(),QUrl(o["url"].toString()),o["size"].toInteger(-1)};
        if(!PackReadiness::safeRelative(path) || !PackReadiness::sha1(f.hash) || !artifactUrl(f.url) ||
           f.bytes<0 || f.bytes>256*MiB || files.size()>=50000) return false;
        const auto key=path.toCaseFolded();
        if(files.contains(key)) return files.value(key)==f;
        bytes+=f.bytes;
        if(bytes>1024*MiB) return false;
        files.insert(key,f);
        return true;
    };
    const bool server=mode==Mode::Server;
    const auto artifact=v["downloads"].toObject()[server?"server":"client"].toObject();
    if(!add(server?QStringLiteral("server.jar"):versionPath+".jar",artifact))
        return fail(QStringLiteral("Нет проверяемого JAR для выбранной версии Minecraft."));
    QString indexPath;
    if(!server){
        const auto idx=v["assetIndex"].toObject();
        const auto idxId=idx["id"].toString();
        indexPath="assets/indexes/"+idxId+".json";
        if(!WorldZip::safeName(idxId) || !add(indexPath,idx) || !v["libraries"].isArray())
            return fail(QStringLiteral("Некорректный индекс ресурсов или список библиотек."));
        const auto os=PackReadiness::hostOs(), arch=PackReadiness::gameArchitecture();
        if(os.isEmpty() || arch.isEmpty()) return fail(QStringLiteral("Эта платформа пока не поддерживается."));
        const auto libraries=v["libraries"].toArray();
        if(libraries.size()>1500) return fail(QStringLiteral("Слишком много библиотек."));
        for(const auto &row:libraries){
            const auto o=row.toObject();
            const auto applies=PackReadiness::applicable(o,os,arch);
            if(applies==PackReadiness::OtherPlatform) continue;
            if(applies!=PackReadiness::Applies) return fail(QStringLiteral("Есть непроверенное правило платформы."));
            const auto refs=o["downloads"].toObject();
            const auto lib=refs["artifact"].toObject();
            if(refs.contains("artifact") && !add("libraries/"+lib["path"].toString(),lib))
                return fail(QStringLiteral("Некорректный артефакт библиотеки."));
            if(o["natives"].toObject().contains(os)){
                const auto kind=PackReadiness::nativeClassifier(o,os,arch);
                const auto native=refs["classifiers"].toObject()[kind].toObject();
                if(kind.isEmpty() || !add("libraries/"+native["path"].toString(),native))
                    return fail(QStringLiteral("Нет проверяемой нативной библиотеки для этой платформы."));
            }
        }
        const auto log=v["logging"].toObject()["client"].toObject()["file"].toObject();
        if(!log.isEmpty() && (!WorldZip::safeName(log["id"].toString()) ||
                !add("assets/log_configs/"+log["id"].toString(),log)))
            return fail(QStringLiteral("Не удалось определить конфигурацию журнала."));
    }
    // Reject unsupported official loader profiles before preparing the base payload.
    std::optional<FabricProfile::Profile> fabricProfile;
    if(!fabricLoader.isEmpty()) {
        QString error;
        task.activity=ContentTransfer::GameLoader;
        fabricProfile=FabricProfile::resolve(version,fabricLoader,reportedSource.document,task,error,
            server?FabricProfile::Side::Server:FabricProfile::Side::Client,family);
        if(!fabricProfile) return task.cancelled()?stopped():fail(error);
    }
    const auto stageTemplate=QDir(target.absolutePath()).filePath(".vanilla-XXXXXX");
#ifdef Q_OS_WIN
    // Forge's installer child is contained in the launcher-lifetime job.
    const bool managedStage=true;
#else
    // Forge install extensions may use a child process on POSIX.
    const bool managedStage=server || !extension;
#endif
    const auto trackedStage=managedStage?std::make_unique<ImportStage::Directory>(stageTemplate):nullptr;
    const auto nativeStage=managedStage?nullptr:std::make_unique<QTemporaryDir>(stageTemplate);
    const auto stagingValid=managedStage?trackedStage->isValid():nativeStage->isValid();
    const auto stagePath=managedStage?trackedStage->path():nativeStage->path();
    const auto stageFile=[&](const QString &relative){return QDir(stagePath).filePath(relative);};
    if(!stagingValid) return fail(QStringLiteral("Не удалось создать временную папку."));
    task.expected=bytes;
    task.copied=0;
    const auto base=stagePath;
    const bool caching=!server && !source.cacheRoot.isEmpty() && ensurePlainChild(source.cacheRoot);
    std::atomic_int cacheHits{0};
    // A group can be entirely cached. Only workers reading from their download source
    // should raise the network flag, and one finishing worker must not clear the others.
    QMutex networkStateLock;
    int networkWorkers=0;
    const auto networkRead=[&](const auto &read) {
        {
            QMutexLocker lock(&networkStateLock);
            task.downloading=(++networkWorkers>0);
        }
        const auto leave=qScopeGuard([&]{
            QMutexLocker lock(&networkStateLock);
            task.downloading=(--networkWorkers>0);
        });
        return read();
    };
    const auto fetch=[&](const File &f,const ContentDownload::Source &download) -> QString {
        if(task.cancelled()) return QStringLiteral("Отменено.");
        const auto path=QDir(base).filePath(f.path);
        const auto parent=QFileInfo(path).absolutePath();
        if(!QFileInfo(parent).isDir() && !QDir().mkpath(parent) && !QFileInfo(parent).isDir())
            return QStringLiteral("Не удалось создать папку файла %1.").arg(f.path);
        QFile out(path);
        if(!out.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return QStringLiteral("Не удалось создать файл.");
        if(!server && !source.reuseRuntime.isEmpty()) {
            const auto prior=QDir(source.reuseRuntime).filePath(f.path);
            if(PackFiles::plainDirectoryTree(QFileInfo(prior).absolutePath())) {
                if(verifiedCopy(prior,out,f,task) && out.flush()) {
                    out.close();
                    task.copied.fetch_add(f.bytes);
                    ++cacheHits;
                    return {};
                }
                if(task.cancelled() || !out.resize(0) || !out.seek(0))
                    return QStringLiteral("Не удалось переиспользовать файл %1.").arg(f.path);
            }
        }
        QString shard,entry;
        if(caching && f.bytes<=CacheShardLimit) {
            shard=QDir(source.cacheRoot).filePath(f.hash.left(2));
            entry=QDir(shard).filePath(f.hash+"-"+QString::number(f.bytes)+".blob");
            if(PackFiles::plainDirectoryTree(shard) && QFileInfo::exists(entry)) {
                if(verifiedCopy(entry,out,f,task) && out.flush()) {
                    out.close();
                    task.copied.fetch_add(f.bytes);
                    ++cacheHits;
                    return {};
                }
                if(!out.resize(0) || !out.seek(0)) return QStringLiteral("Не удалось очистить временный файл %1.").arg(f.path);
            }
        }
        bool received=false;
        if(server && f.path=="server.jar" && source.serverArtifact)
            received=networkRead([&]{return source.serverArtifact(f.url,f.bytes,out,task);});
        else for(int attempt=0;attempt<(source.worker?3:1) && !task.cancelled();++attempt) {
            ContentDownload::Sink sink(out,task,f.bytes,!server);
            received=networkRead([&]{return download(f.url,f.bytes,sink,task);});
            if(sink.failed) return QStringLiteral("Не удалось сохранить %1.").arg(f.path);
            if(received) break;
            const auto part=out.pos();
            if(part<0 || part>f.bytes || !out.resize(0) || !out.seek(0))
                return QStringLiteral("Не удалось перезапустить загрузку %1.").arg(f.path);
            task.copied.fetch_sub(part);
        }
        if(!received && !server && f.path.startsWith("assets/objects/") &&
           source.clientAssetFallback && !task.cancelled())
            received=networkRead([&]{return source.clientAssetFallback(f.url,f.bytes,out,task);});
        if(!received || !out.flush()) return QStringLiteral("Не удалось скачать %1.").arg(f.path);
        out.close();
        qint64 budget=256*MiB;
        if(PackReadiness::check(base,f.path,f.bytes,f.hash,budget,task)!=PackReadiness::Match)
            return QStringLiteral("Файл %1 не прошёл сверку размера и SHA-1.").arg(f.path);
        if(!entry.isEmpty()) remember(shard,entry,path,f,task);
        return {};
    };
    // Fail a legacy local Play before downloading the asset index, thousands
    // of assets, libraries, or running any loader installer. Retain this JAR
    // in the inventory so post-installer integrity checks still include it.
    QString preflightPath;
    if(!server && source.preflightOfflineClient) {
        preflightPath=versionPath+".jar";
        const auto client=files.value(preflightPath.toCaseFolded());
        task.activity=ContentTransfer::GameClient;
        const auto error=fetch(client,source.artifact);
        if(task.cancelled()) return stopped();
        if(!error.isEmpty()) return fail(error);
        // ZIP inspection reports extracted class bytes through the same meter.
        // Keep cancellation live but restore download progress before resuming.
        const auto downloaded=task.copied.load();
        const bool supported=OfflineLaunch::flags(stageFile(preflightPath),task);
        task.copied=downloaded;
        task.expected=bytes;
        if(task.cancelled()) return stopped();
        if(!supported) return fail(OfflineLaunch::unsupportedMessage());
    }
    int indexCount=0;
    if(!server) {
        const auto indexFile=files.take(indexPath.toCaseFolded());
        if(indexFile.bytes>16*MiB) return fail(QStringLiteral("Слишком большой индекс ресурсов."));
        task.activity=ContentTransfer::GameAssets;
        const auto error=fetch(indexFile,source.artifact);
        if(task.cancelled()) return stopped();
        if(!error.isEmpty()) return fail(error);
        QFile index(QDir(base).filePath(indexPath));
        if(!index.open(QIODevice::ReadOnly)) return fail(QStringLiteral("Не удалось прочитать индекс ресурсов."));
        const auto data=QJsonDocument::fromJson(index.read(16*MiB+1)).object();
        if(!data["objects"].isObject() || data["virtual"].toBool() || data["map_to_resources"].toBool())
            return fail(QStringLiteral("Этот формат ресурсов пока не поддерживается."));
        const auto objects=data["objects"].toObject();
        if(objects.size()>50000) return fail(QStringLiteral("Слишком много объектов ресурсов."));
        for(auto it=objects.constBegin();it!=objects.constEnd();++it) {
            if(task.cancelled()) return stopped();
            const auto o=it.value().toObject();
            const auto hash=o["hash"].toString();
            if(!PackReadiness::sha1(hash)) return fail(QStringLiteral("Некорректная запись ресурса."));
            const auto rel=hash.left(2)+"/"+hash;
            const auto url="https://resources.download.minecraft.net/"+rel;
            if(!add("assets/objects/"+rel,QJsonObject{{"sha1",hash},{"size",o["size"]},{"url",url}}))
                return fail(QStringLiteral("Некорректный размер или повтор ресурса."));
        }
        indexCount=1;
    }
    task.expected=bytes;
    const auto queue=files.values();
    QSet<QString> folders;
    for(const auto &f:queue)
        folders.insert(QFileInfo(QDir(base).filePath(f.path)).absolutePath());
    for(const auto &folder:folders) {
        if(task.cancelled()) return stopped();
        if(!QDir().mkpath(folder)) return fail(QStringLiteral("Не удалось подготовить папки загрузки."));
    }
    // Keep like artifacts together so parallel downloads have a single truthful label.
    QList<File> assets, libraries, client;
    for(const auto &file:queue) {
        if(file.path==preflightPath) continue;
        if(file.path.startsWith("assets/")) assets.append(file);
        else if(file.path.startsWith("libraries/")) libraries.append(file);
        else client.append(file);
    }
    const auto fetchGroup=[&](const QList<File> &queue,ContentTransfer::Activity activity) {
        task.activity=activity;
        QString fetchError;
        if(source.worker && files.size()>1) {
            QThreadPool pool;
            pool.setMaxThreadCount(8);
            std::atomic_int next{0};
            std::atomic_bool failed{false};
            QMutex lock;
            for(int i=0;i<qMin<qsizetype>(8,queue.size());++i) {
                pool.start([&]{
                    const auto download=source.worker();
                    while(!task.cancelled() && !failed.load()) {
                        const auto n=next.fetch_add(1);
                        if(n>=queue.size()) break;
                        const auto err=fetch(queue.at(n),download);
                        if(!err.isEmpty()) {
                            QMutexLocker hold(&lock);
                            if(!failed.exchange(true)) fetchError=err;
                            break;
                        }
                    }
                });
            }
            pool.waitForDone();
        } else {
            for(const auto &f:queue) {
                fetchError=fetch(f,source.artifact);
                if(!fetchError.isEmpty()) break;
            }
        }
        return fetchError;
    };
    const auto runGroup=[&](const QList<File> &group,ContentTransfer::Activity activity) -> QString {
        return group.isEmpty() || task.cancelled() ? QString{} : fetchGroup(group,activity);
    };
    auto fetchError=runGroup(assets,ContentTransfer::GameAssets);
    if(fetchError.isEmpty()) fetchError=runGroup(libraries,ContentTransfer::GameLibraries);
    if(fetchError.isEmpty()) fetchError=runGroup(client,ContentTransfer::GameClient);
    if(task.cancelled()) return stopped();
    if(!fetchError.isEmpty()) return fail(fetchError);
    task.activity=ContentTransfer::GameFinish;
    const auto save=[&](const QString &path,const QByteArray &data) {
        const auto full=stageFile(path);
        if(!QDir().mkpath(QFileInfo(full).absolutePath())) return false;
        QFile file(full);
        return file.open(QIODevice::WriteOnly|QIODevice::NewOnly) && file.write(data)==data.size() && file.flush();
    };
    int fabricFiles=0;
    if(fabricProfile) {
        task.activity=ContentTransfer::GameLoader;
        QString error;
        if(!FabricProfile::install(base,*fabricProfile,reportedSource.document,task,error,source.reuseRuntime))
            return task.cancelled()?stopped():fail(error);
        fabricFiles=int(fabricProfile->libraries.size());
    }
    if(!save(server?QStringLiteral("version.json"):versionPath+".json",raw) ||
       (server && !save("server.properties","server-ip=127.0.0.1\nserver-port=25565\nonline-mode=true\nenable-rcon=false\nenable-query=false\n")))
        return fail(QStringLiteral("Не удалось записать метаданные Vanilla."));
    if(extension) {
        if(server || !fabricLoader.isEmpty()) return fail(QStringLiteral("Несовместимый режим установки загрузчика."));
        task.activity=ContentTransfer::GameLoader;
        const auto extra=extension(base,java,task);
        task.activity=ContentTransfer::GameVerify;
        if(task.cancelled()) return stopped();
        if(!extra.error.isEmpty()) return extra;
        // An external installer must not replace any official base files.
        qint64 budget=PackReadiness::Budget;
        const auto unchanged=[&](const File &f) {
            return PackReadiness::check(base,f.path,f.bytes,f.hash,budget,task)==PackReadiness::Match;
        };
        QFile localVersion(stageFile(versionPath+".json"));
        const QFileInfo localInfo(localVersion);
        if(PackFiles::redirected(localInfo) || !PackFiles::plainDirectoryTree(localInfo.absolutePath()) ||
           localInfo.size()!=raw.size() || !localVersion.open(QIODevice::ReadOnly) ||
           localVersion.read(raw.size()+1)!=raw ||
           !unchanged(File{indexPath,v["assetIndex"].toObject()["sha1"].toString(),{},
                           v["assetIndex"].toObject()["size"].toInteger(-1)}) ||
           !std::all_of(queue.cbegin(),queue.cend(),unchanged))
            return task.cancelled()?stopped():fail(QStringLiteral("Установщик изменил проверенные файлы Minecraft."));
        fabricFiles+=extra.files;
    }
    if(serverContent) {
        if(!server) return fail(QStringLiteral("Серверные файлы нельзя добавлять в клиентскую сборку."));
        const auto extra=serverContent(base,java,task);
        if(task.cancelled()) return stopped();
        if(!extra.error.isEmpty()) return extra;
        fabricFiles+=extra.files;
    }
    if(!task.beginCommit()) return stopped();
    const QFileInfo now(destination);
    if(now.exists() || PackFiles::redirected(now) || !PackFiles::plainDirectoryTree(now.absolutePath()) ||
       !QDir(now.absolutePath()).rename(QFileInfo(stagePath).fileName(),now.fileName()))
        return fail(QStringLiteral("Папка назначения уже занята или недоступна."));
    if(nativeStage) nativeStage->setAutoRemove(false);
    return {{},java,int(files.size())+indexCount+fabricFiles,cacheHits.load()};
}
