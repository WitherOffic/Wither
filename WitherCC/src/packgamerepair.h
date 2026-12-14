#pragma once
#include "packreadiness.h"
#include "packpending.h"
#include "packrestore.h"
#include <functional>
#include <QSaveFile>
#include <QDirIterator>

namespace PackGameRepair {
inline QString cancelled() { return QStringLiteral("Копирование отменено. Файлы сборки не изменены."); }
struct Wanted {
    QString relative,digest;
    qint64 size=-1;
    bool operator==(const Wanted &) const=default;
};

inline Wanted wanted(const QString &instance,const QString &version,const QString &loader,const QString &build,const QString &key,ContentTransfer &meter,const QString &runtime={}) {
    QString notice;
    const auto kind=PackReadiness::loaderKind(loader);
    const auto manifest=PackReadiness::manifestFor(instance,version,kind.isEmpty()?loader:QStringLiteral("Vanilla"),notice,runtime);
    if(manifest.isEmpty()) return {};
    const auto game=runtime.isEmpty()?QDir(instance).filePath("game"):runtime;
    const auto profile=kind.isEmpty()?PackReadiness::LoaderProfile{}:
        PackReadiness::readLoader(game,kind,version,build);
    if(!kind.isEmpty() && profile.state!=PackReadiness::Match) return {};
    if(key=="client") {
        const auto row=manifest["downloads"].toObject()["client"].toObject();
        return {"versions/"+version+"/"+version+".jar",row["sha1"].toString(),row["size"].toInteger(-1)};
    }
    if(key=="assetIndex") {
        const auto row=manifest["assetIndex"].toObject();
        const auto id=row["id"].toString();
        if(WorldZip::safeName(id)) return {"assets/indexes/"+id+".json",row["sha1"].toString(),row["size"].toInteger(-1)};
    }
    if(!PackReadiness::safeRelative(key)) return {};
    if(key.startsWith("assets/objects/")) {
        const auto digest=key.section('/',-1);
        if(!PackReadiness::sha1(digest) || key!="assets/objects/"+digest.left(2)+"/"+digest) return {};
        const auto index=manifest["assetIndex"].toObject();
        const auto id=index["id"].toString();
        if(!WorldZip::safeName(id)) return {};
        qint64 budget=16LL*1024*1024;
        QByteArray payload;
        if(PackReadiness::check(game,"assets/indexes/"+id+".json",index["size"].toInteger(-1),
                                index["sha1"].toString(),budget,meter,&payload)!=PackReadiness::Match) return {};
        const auto objects=QJsonDocument::fromJson(payload).object()["objects"].toObject();
        qint64 size=-1;
        for(auto it=objects.constBegin();it!=objects.constEnd();++it) {
            if(meter.cancelled()) return {};
            const auto row=it.value().toObject();
            if(row["hash"].toString()!=digest) continue;
            const auto bytes=row["size"].toInteger(-1);
            if(bytes<=0 || (size!=-1 && bytes!=size)) return {};
            size=bytes;
        }
        if(size>0) return {key,digest,size};
    } else if(key.startsWith("libraries/")) {
        const auto relative=key.mid(10);
        const auto os=PackReadiness::hostOs(), arch=PackReadiness::gameArchitecture();
        Wanted found;
        bool conflict=false;
        const auto consider=[&](const QString &path,const QJsonObject &spec) {
            if(path!=relative) return;
            const Wanted next{key,spec["sha1"].toString(),spec["size"].toInteger(-1)};
            if(!found.relative.isEmpty() && found!=next) conflict=true;
            found=next;
        };
        const auto declared=manifest["libraries"].toArray();
        for(qsizetype i=0;i<qMin<qsizetype>(declared.size(),10000);++i) {
            if(meter.cancelled()) return {};
            const auto spec=declared.at(i).toObject();
            if(PackReadiness::applicable(spec,os,arch)!=PackReadiness::Applies) continue;
            const auto downloads=spec["downloads"].toObject();
            const auto artifact=downloads["artifact"].toObject();
            consider(artifact["path"].toString(),artifact);
            const auto classifier=PackReadiness::nativeClassifier(spec,os,arch);
            if(!classifier.isEmpty()) {
                const auto native=downloads["classifiers"].toObject()[classifier].toObject();
                consider(native["path"].toString(),native);
            }
        }
        for(const auto &value:profile.data["libraries"].toArray()) {
            if(meter.cancelled()) return {};
            const auto spec=value.toObject();
            if(PackReadiness::applicable(spec,os,arch)!=PackReadiness::Applies ||
               spec.contains("natives") || spec["extract"].isObject()) continue;
            const auto path=PackReadiness::mavenJar(spec["name"].toString());
            const auto artifact=spec["downloads"].toObject()["artifact"].toObject();
            if(artifact.contains("path") && artifact["path"].toString()!=path) continue;
            consider(path,artifact);
        }
        if(!conflict) return found;
    }
    return {};
}

struct Original {
    QByteArray sha1,sha256;
    qint64 size=-1;
    bool operator==(const Original &) const=default;
};

inline Original original(const QString &path,QIODevice *backup,ContentTransfer &meter) {
    const QFileInfo info(path);
    const auto length=info.size();
    if(!info.isFile() || length<0 || length>512LL*1024*1024 || PackFiles::redirected(info) ||
       !PackFiles::plainDirectoryTree(info.absolutePath())) return {};
    QFile read(path);
    if(!read.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash sha1(QCryptographicHash::Sha1),sha256(QCryptographicHash::Sha256);
    qint64 remaining=length;
    while(remaining>0) {
        if(meter.cancelled()) return {};
        const auto block=read.read(qMin<qint64>(remaining,256*1024));
        if(block.isEmpty() || (backup && backup->write(block)!=block.size())) return {};
        sha1.addData(block); sha256.addData(block); remaining-=block.size();
    }
    const QFileInfo after(path);
    if(!read.atEnd() || !after.isFile() || PackFiles::redirected(after) || after.size()!=length ||
       after.lastModified()!=info.lastModified() || meter.cancelled()) return {};
    return {sha1.result().toHex(),sha256.result().toHex(),length};
}

inline QString replaceStaged(const QString &instance,const QString &target,const QString &staged,const Wanted &expected,const QString &key,
                             ContentTransfer &meter,const std::function<bool()> &stillExpected) {
    const auto failed=QStringLiteral("Не удалось заменить файл с сохранением прежней копии.");
    const auto changed=QStringLiteral("Прежний файл изменился. Проверь сборку ещё раз.");
    const auto rescue=QDir(instance).filePath("game-file-rescues");
    const QFileInfo rescueInfo(rescue);
    if(PackFiles::redirected(rescueInfo) || (!rescueInfo.exists() && !QDir(instance).mkdir("game-file-rescues")) ||
       !PackFiles::plainDirectoryTree(rescue)) return failed;
    QTemporaryDir entry(QDir(rescue).filePath("repair-XXXXXX"));
    if(!entry.isValid() || !PackFiles::plainDirectoryTree(entry.path())) return failed;
    QFile backup(QDir(entry.path()).filePath("previous.bin"));
    if(!backup.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return failed;
    const auto prior=original(target,&backup,meter);
    if(meter.cancelled()) return cancelled();
    if(prior.size<0 || !backup.flush()) return failed;
    backup.close();
    if(prior.size==expected.size && prior.sha1==expected.digest.toLatin1())
        return QStringLiteral("Установленный файл уже совпадает. Замена не нужна.");
    const auto meta=QJsonDocument(QJsonObject{{"path",expected.relative},{"bytes",prior.size},
        {"sha256",QString::fromLatin1(prior.sha256)},{"date",QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
        {"key",key},{"installedSha1",expected.digest},{"installedBytes",expected.size}}).toJson();
    QFile receipt(QDir(entry.path()).filePath("receipt.json"));
    if(!receipt.open(QIODevice::WriteOnly|QIODevice::NewOnly) || receipt.write(meta)!=meta.size() || !receipt.flush()) return failed;
    receipt.close();
    QSaveFile next(target);
    next.setDirectWriteFallback(false);
    QFile verified(staged);
    if(!verified.open(QIODevice::ReadOnly) || !next.open(QIODevice::WriteOnly)) return failed;
    QCryptographicHash sha(QCryptographicHash::Sha1);
    qint64 left=expected.size;
    while(left>0) {
        if(meter.cancelled()) return cancelled();
        const auto block=verified.read(qMin<qint64>(left,256*1024));
        if(block.isEmpty() || next.write(block)!=block.size()) return failed;
        sha.addData(block); left-=block.size();
    }
    if(!verified.atEnd() || sha.result().toHex()!=expected.digest.toLatin1()) return failed;
    if(!stillExpected() || original(target,nullptr,meter)!=prior) return meter.cancelled()?cancelled():changed;
    if(!meter.beginCommit()) return cancelled();
    // Keep the original even if the last filesystem operation fails.
    entry.setAutoRemove(false);
    return next.commit()?QString{}:failed;
}

inline QString copyMissing(const QString &instance,const QString &version,const QString &loader,const QString &build,
                           const QString &key,const QUrl &url,ContentTransfer &meter,const Wanted *planned=nullptr,bool replace=false,const QString &runtime={}) {
    if(meter.cancelled()) return cancelled();
    const auto raw=QDir::fromNativeSeparators(url.toLocalFile());
    const QFileInfo source(raw);
    const auto invalid=QStringLiteral("Укажи обычный локальный файл с ожидаемым размером.");
    if(!url.isLocalFile() || !url.host().isEmpty() || !QDir::isAbsolutePath(raw) || raw.startsWith("//") ||
       !source.isFile() || PackFiles::redirected(source) || !PackFiles::plainDirectoryTree(source.absolutePath()))
        return invalid;
    if(instance.isEmpty() || !PackFiles::plainDirectoryTree(instance))
        return QStringLiteral("Папка сборки недоступна.");
    const auto lockPath=PackRestore::lockPath(instance);
    if(PackFiles::redirected(QFileInfo(lockPath))) return QStringLiteral("Папка сборки недоступна.");
    QLockFile lock(lockPath);
    if(!lock.tryLock(0)) return QStringLiteral("Сборка занята. Попробуй ещё раз.");
    const auto expected=wanted(instance,version,loader,build,key,meter,runtime);
    if(planned && expected!=*planned) return QStringLiteral("Манифест изменился. Проверь файлы ещё раз.");
    if(!PackReadiness::safeRelative(expected.relative) || !PackReadiness::sha1(expected.digest) ||
       expected.size<=0 || expected.size>(key=="assetIndex"?16LL:512LL)*1024*1024)
        return QStringLiteral("Для этого файла нет проверяемой записи в локальном манифесте.");
    const auto game=runtime.isEmpty()?QDir(instance).filePath("game"):runtime;
    const auto occupied=[&] {
        const QFileInfo target(QDir(game).filePath(expected.relative));
        return target.exists() || PackFiles::redirected(target);
    };
    const auto noOverwrite=QStringLiteral("Файл уже есть. Wither его не заменил.");
    if(!replace && occupied()) return noOverwrite;
    const auto target=QDir(game).filePath(expected.relative);
    const QFileInfo targetInfo(target);
    if(replace && (!targetInfo.isFile() || PackFiles::redirected(targetInfo) || !PackFiles::plainDirectoryTree(targetInfo.absolutePath())))
        return QStringLiteral("Прежний файл недоступен. Проверь сборку ещё раз.");
    if(source.size()!=expected.size) return invalid;
    QFile input(raw);
    if(!input.open(QIODevice::ReadOnly)) return invalid;
    QString staged;
    const auto clean=qScopeGuard([&]{if(!staged.isEmpty()) QFile::remove(staged);});
    const auto failed=QStringLiteral("Не удалось сохранить файл в папку сборки.");
    {
        QTemporaryFile temp(QDir(instance).filePath(".withercc-game-file-XXXXXX"));
        if(!temp.open()) return failed;
        QCryptographicHash sha(QCryptographicHash::Sha1);
        qint64 left=expected.size;
        while(left>0) {
            if(meter.cancelled()) return cancelled();
            const auto part=input.read(qMin<qint64>(left,256*1024));
            if(part.isEmpty() || temp.write(part)!=part.size()) return failed;
            sha.addData(part);
            left-=part.size();
        }
        if(!input.atEnd() || sha.result().toHex()!=expected.digest.toLatin1())
            return QStringLiteral("Контрольная сумма не совпала. Ничего не установлено.");
        if(!temp.flush()) return failed;
        staged=temp.fileName();
        temp.setAutoRemove(false);
    }
    const auto stillExpected=[&]{return wanted(instance,version,loader,build,key,meter,runtime)==expected;};
    if(!stillExpected()) return QStringLiteral("Манифест изменился. Проверь файлы ещё раз.");
    if(replace) return replaceStaged(runtime.isEmpty()?instance:runtime,target,staged,expected,key,meter,stillExpected);
    if(planned ? meter.cancelled() : !meter.beginCommit()) return cancelled();
    if(occupied()) return noOverwrite;
    return PackPending::publish(game,expected.relative,staged)?QString{}:occupied()?noOverwrite:failed;
}

struct Rescue {
    QString path,key,stamp,dir,sha256,installed;
    qint64 bytes=-1,installedBytes=-1;
    bool usable=false,used=false;
};

inline Rescue rescue(const QString &instance,const QString &id) {
    static const QRegularExpression idPattern(QStringLiteral("\\Arepair-[A-Za-z0-9]{6}\\z"));
    static const QRegularExpression digest(QStringLiteral("\\A[0-9a-f]{64}\\z"));
    if(instance.isEmpty() || !idPattern.match(id).hasMatch()) return {};
    const auto dir=QDir(instance).filePath("game-file-rescues/"+id);
    if(!PackFiles::plainDirectoryTree(dir)) return {};
    const QFileInfo metadata(QDir(dir).filePath("receipt.json"));
    QFile f(metadata.absoluteFilePath());
    if(!metadata.isFile() || metadata.size()>8192 || PackFiles::redirected(metadata) || !f.open(QIODevice::ReadOnly)) return {};
    const auto raw=f.read(8193);
    const auto obj=QJsonDocument::fromJson(raw).object();
    const auto path=obj["path"].toString(), expected=obj["sha256"].toString();
    const auto size=obj["bytes"].toInteger(-1);
    const QFileInfo previous(QDir(dir).filePath("previous.bin"));
    if(raw.size()>8192 || !f.atEnd() || !PackReadiness::safeRelative(path) || !digest.match(expected).hasMatch() ||
       size<0 || size>512LL*1024*1024 || !previous.isFile() || PackFiles::redirected(previous) || previous.size()!=size) return {};
    const auto date=QDateTime::fromString(obj["date"].toString(),Qt::ISODate);
    const auto installed=obj["installedSha1"].toString(), key=obj["key"].toString();
    const auto installedBytes=obj["installedBytes"].toInteger(-1);
    const QFileInfo before(QDir(dir).filePath("before-undo.bin"));
    return {path,key,date.isValid()?date.toUTC().toString(Qt::ISODate):QString{},dir,expected,installed,size,installedBytes,
        PackReadiness::sha1(installed) && installedBytes>0 && installedBytes<=512LL*1024*1024 && !key.isEmpty(),
        before.exists() || PackFiles::redirected(before)};
}

inline QVariantList listRescues(const QString &instance) {
    if(instance.isEmpty()) return {};
    const auto root=QDir(instance).filePath("game-file-rescues");
    if(!PackFiles::plainDirectoryTree(root)) return {};
    QDirIterator entries(root,QDir::Dirs|QDir::NoDotAndDotDot);
    QList<QVariantMap> sorted;
    for(int scanned=0;scanned<2000 && entries.hasNext();++scanned) {
        entries.next();
        const auto id=entries.fileName();
        const auto row=rescue(instance,id);
        if(row.path.isEmpty()) continue;
        sorted.append({{"id",id},{"path",row.path},{"stamp",row.stamp},{"usable",row.usable},{"used",row.used}});
    }
    std::sort(sorted.begin(),sorted.end(),[](const auto &a,const auto &b) {return a.value("stamp").toString()>b.value("stamp").toString();});
    QVariantList result;
    for(qsizetype i=0;i<qMin<qsizetype>(25,sorted.size());++i) result.append(sorted.at(i));
    return result;
}

inline QString undoReplacement(const QString &instance,const QString &version,const QString &loader,const QString &build,
                              const QString &id,ContentTransfer &meter,const QString &runtime={}) {
    if(meter.cancelled()) return cancelled();
    const auto failed=QStringLiteral("Не удалось вернуть прежний файл.");
    const auto changed=QStringLiteral("Текущий файл или версия в манифесте изменились. Откат не выполнен.");
    if(instance.isEmpty() || !PackFiles::plainDirectoryTree(instance)) return failed;
    const auto lockPath=PackRestore::lockPath(instance);
    if(PackFiles::redirected(QFileInfo(lockPath))) return failed;
    QLockFile lock(lockPath);
    if(!lock.tryLock(0)) return QStringLiteral("Сборка занята. Попробуй ещё раз.");
    // Refuse unknown runtime paths before even opening a rescue receipt.
    if(!runtime.isEmpty()) {
        QString reason;
        if(PackReadiness::manifestFor(instance,version,QStringLiteral("Vanilla"),reason,runtime).isEmpty()) return failed;
    }
    const auto point=rescue(runtime.isEmpty()?instance:runtime,id);
    if(!point.usable || point.used) return QStringLiteral("Эта копия недоступна для автоматического возврата.");
    const auto expected=wanted(instance,version,loader,build,point.key,meter,runtime);
    if(expected.relative!=point.path || expected.size!=point.installedBytes || expected.digest!=point.installed)
        return meter.cancelled()?cancelled():changed;
    const auto target=QDir(runtime.isEmpty()?QDir(instance).filePath("game"):runtime).filePath(point.path);
    QString keepPath;
    Original installed;
    const auto tidy=qScopeGuard([&]{if(!keepPath.isEmpty()) QFile::remove(keepPath);});
    {
        QTemporaryFile keep(QDir(point.dir).filePath(".before-undo-XXXXXX"));
        if(!keep.open()) return failed;
        installed=original(target,&keep,meter);
        if(installed.size!=point.installedBytes || installed.sha1!=point.installed.toLatin1())
            return meter.cancelled()?cancelled():changed;
        if(!keep.flush()) return failed;
        keepPath=keep.fileName();
        keep.setAutoRemove(false);
    }
    QSaveFile restored(target);
    restored.setDirectWriteFallback(false);
    if(!restored.open(QIODevice::WriteOnly)) return failed;
    const auto expectedCopy=original(QDir(point.dir).filePath("previous.bin"),&restored,meter);
    if(expectedCopy.size!=point.bytes || expectedCopy.sha256!=point.sha256.toLatin1())
        return meter.cancelled()?cancelled():QStringLiteral("Резервная копия повреждена. Откат не выполнен.");
    if(wanted(instance,version,loader,build,point.key,meter,runtime)!=expected || original(target,nullptr,meter)!=installed)
        return meter.cancelled()?cancelled():changed;
    if(!meter.beginCommit()) return cancelled();
    if(!PackFiles::plainDirectoryTree(point.dir) ||
       !PackFiles::publishNewLocalFile(keepPath,QDir(point.dir).filePath("before-undo.bin"))) return failed;
    return restored.commit()?QString{}:failed;
}

inline QVariantMap copyFolder(const QString &instance,const QString &version,const QString &loader,const QString &build,
                              const QStringList &keys,const QUrl &folder,ContentTransfer &meter,const QString &runtime={}) {
    const auto source=QDir::fromNativeSeparators(folder.toLocalFile());
    const auto game=runtime.isEmpty()?QDir(instance).filePath("game"):runtime;
    if(!folder.isLocalFile() || !folder.host().isEmpty() || !QDir::isAbsolutePath(source) || source.startsWith("//") ||
       !PackFiles::plainDirectoryTree(source) || instance.isEmpty() || !PackFiles::plainDirectoryTree(game))
        return {{"message",QStringLiteral("Выбери обычную локальную папку другой установки Minecraft.")}};
    if(WorldZip::portableKey(QDir::cleanPath(source))==WorldZip::portableKey(QDir::cleanPath(game)))
        return {{"message",QStringLiteral("Нельзя копировать из папки этой же сборки.")}};
    if(keys.isEmpty() || keys.size()>62) return {{"message",QStringLiteral("Нет списка файлов для восстановления.")}};
    int restored=0,unavailable=0,rejected=0,unprocessed=0;
    qint64 budget=2LL*1024*1024*1024;
    QSet<QString> seen;
    for(const auto &key:keys) {
        if(meter.cancelled()) break;
        if(seen.contains(key)) continue;
        seen.insert(key);
        const auto expected=wanted(instance,version,loader,build,key,meter,runtime);
        if(meter.cancelled()) break;
        if(!PackReadiness::safeRelative(expected.relative) || !PackReadiness::sha1(expected.digest) || expected.size<=0) {
            ++rejected;
            continue;
        }
        const QFileInfo f(QDir(source).filePath(expected.relative));
        if(!f.exists() && !PackFiles::redirected(f)) {
            ++unavailable;
            continue;
        }
        if(!f.isFile() || PackFiles::redirected(f) || !PackFiles::plainDirectoryTree(f.absolutePath()) || f.size()!=expected.size) {
            ++rejected;
            continue;
        }
        if(expected.size>budget) {++unprocessed;continue;}
        budget-=expected.size;
        const auto result=copyMissing(instance,version,loader,build,key,QUrl::fromLocalFile(f.absoluteFilePath()),meter,&expected,false,runtime);
        if(result.isEmpty()) ++restored;
        else if(!meter.cancelled()) ++rejected;
    }
    const auto stopped=meter.cancelled();
    const auto line=QStringLiteral("Восстановлено: %1 · Нет в папке: %2 · Не подошло или уже есть: %3.")
        .arg(restored).arg(unavailable).arg(rejected);
    const auto tail=unprocessed?QStringLiteral(" Не обработано из-за лимита: %1.").arg(unprocessed):QString{};
    return {{"restored",restored},{"missing",unavailable},{"rejected",rejected},{"skipped",unprocessed},{"cancelled",stopped},
        {"message",(stopped?QStringLiteral("Копирование остановлено. Уже восстановленные файлы сохранены. "):QString{})+line+tail}};
}
}
