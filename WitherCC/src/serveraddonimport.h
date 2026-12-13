#pragma once
#include "worldzip.h"
#include <QBuffer>
#include <QDateTime>
#include <memory>
#include <functional>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QUrl>

namespace ServerAddonImport {
struct Entry { QString file,folder,format,staged; QByteArray hash; bool client=false,sideConfirmed=false; };
struct Batch {
    QTemporaryDir staging;
    QString profile,dir,loader;
    QList<Entry> files;
    QString provider;
    bool forceDisabled=false;
    std::function<QString(ContentTransfer &)> checkBeforeInstall;
    Batch(const QString &root):staging(QDir(root).filePath(".addons-XXXXXX")){}
};
struct Result { std::shared_ptr<Batch> batch; QString error; int enabled=0,disabled=0; };
inline QString msg(const char *v) { return QString::fromUtf8(v); }
inline bool incompatible(const Entry &e,const QString &loader) {
    const bool plugins=loader=="Paper" || loader=="Folia" || loader=="Purpur";
    return loader=="Vanilla" || (e.folder=="plugins" ? !plugins : plugins);
}
inline Result prepare(const QString &root,const QString &profile,const QString &dir,const QString &loader,
                      const QList<QUrl> &urls,ContentTransfer &task) {
    if(urls.isEmpty() || urls.size()>64 || !PackFiles::plainDirectoryTree(root) || !PackFiles::plainDirectoryTree(dir))
        return {{},msg("Выберите от 1 до 64 файлов JAR.")};
    QList<QFileInfo> sources; QSet<QString> paths; qint64 bytes=0;
    for(const auto &url:urls) {
        const auto path=url.toLocalFile(); const QFileInfo f(path);
        if(!url.isLocalFile() || !url.host().isEmpty() || url.hasQuery() || url.hasFragment() ||
           !QDir::isAbsolutePath(path) || path.startsWith("//") || !f.isFile() || PackFiles::redirected(f) ||
           !PackFiles::plainDirectoryTree(f.absolutePath()) || !WorldZip::safeName(f.fileName()) ||
           !f.fileName().endsWith(".jar",Qt::CaseInsensitive) || f.size()<22 || f.size()>256*1024*1024)
            return {{},msg("Выберите обычные файлы JAR размером до 256 МБ.")};
        const auto key=WorldZip::portableKey(f.canonicalFilePath());
        if(paths.contains(key)) continue;
        paths+=key; bytes+=f.size(); sources+=f;
    }
    const QStorageInfo disk(root);
    if(bytes>1024LL*1024*1024 || (disk.isReady() && disk.bytesAvailable()<bytes+64*1024*1024))
        return {{},msg("Недостаточно места или выбран слишком большой набор JAR.")};
    auto batch=std::make_shared<Batch>(root);
    if(!batch->staging.isValid()) return {{},msg("Не удалось подготовить папку для импорта.")};
    batch->profile=profile; batch->dir=dir; batch->loader=loader;
    task.expected.store(bytes);
    QSet<QString> names;
    for(const auto &f:sources) {
        if(task.cancelled()) return {{},ContentTransfer::cancelMessage()};
        Entry e; e.file=f.fileName(); e.folder="mods";
        e.staged=QDir(batch->staging.path()).filePath(QString::number(batch->files.size())+".jar");
        QFile in(f.absoluteFilePath()), out(e.staged);
        if(PackFiles::redirected(QFileInfo(in)) || !in.open(QIODevice::ReadOnly) || in.size()!=f.size() ||
           !out.open(QIODevice::ReadWrite|QIODevice::NewOnly))
            return {{},msg("Не удалось прочитать выбранный JAR.")};
        QCryptographicHash sha(QCryptographicHash::Sha256);
        for(qint64 left=f.size();left>0;) {
            if(task.cancelled()) return {{},ContentTransfer::cancelMessage()};
            const auto part=in.read(qMin<qint64>(left,128*1024));
            if(part.isEmpty() || out.write(part)!=part.size()) return {{},msg("Копирование JAR прервано.")};
            sha.addData(part); task.copied.fetch_add(part.size()); left-=part.size();
        }
        if(in.size()!=f.size() || !out.flush()) return {{},msg("Выбранный файл изменился во время проверки.")};
        e.hash=sha.result();
        WorldZip::Layout zip;
        if(!WorldZip::inspect(out,zip,task,false) || !zip.payloadBytes)
            return {{},task.cancelled()?ContentTransfer::cancelMessage():msg("Не удалось прочитать архив JAR: ")+e.file};
        bool plugin=false,mod=false;
        for(const auto &item:zip.entries) {
            if(item.directory) continue;
            const auto n=item.path;
            if(n=="plugin.yml" || n=="paper-plugin.yml") {plugin=true; e.format="Bukkit / Paper";}
            if(n=="META-INF/mods.toml" || n=="META-INF/neoforge.mods.toml" || n=="mcmod.info") {
                mod=true; if(!plugin) e.format=n.contains("neoforge")?"NeoForge":"Forge";
            }
            if(n=="fabric.mod.json" || n=="quilt.mod.json") {
                mod=true; if(!plugin) e.format=n.startsWith("fabric")?"Fabric":"Quilt";
                if(item.size>512*1024) return {{},msg("Слишком большие метаданные JAR: ")+e.file};
                QByteArray encoded; QBuffer buffer(&encoded); ContentTransfer descriptor;
                qint64 written=0;
                if(!buffer.open(QIODevice::WriteOnly) || !WorldZip::extract(out,buffer,item,descriptor,written))
                    return {{},msg("Повреждены метаданные JAR: ")+e.file};
                const auto data=QJsonDocument::fromJson(encoded);
                if(!data.isObject()) return {{},msg("Не удалось прочитать метаданные JAR: ")+e.file};
                const auto main=data.object()["environment"].toString();
                const auto nested=data.object()["minecraft"].toObject()["environment"].toString();
                e.client=e.client || main=="client" || nested=="client";
                e.sideConfirmed=e.sideConfirmed || main=="*" || main=="server" || nested=="*" || nested=="server";
            }
        }
        if(plugin && mod) return {{},msg("Не удалось однозначно определить тип JAR: ")+e.file};
        if(plugin) e.folder="plugins";
        const auto key=WorldZip::portableKey(e.folder+"/"+e.file);
        if(names.contains(key)) return {{},msg("В выборе два файла с одним именем: ")+e.file};
        names+=key; batch->files+=std::move(e);
    }
    return {batch,{}};
}
inline Result install(const QString &root,const Batch &batch,bool allDisabled,ContentTransfer &task) {
    if(!PackFiles::plainDirectoryTree(batch.dir) || !PackFiles::plainDirectoryTree(batch.staging.path()))
        return {{},msg("Рабочая папка сервера недоступна.")};
    const auto lockPath=QDir(root).filePath(".wither-local-servers.lock");
    QLockFile lock(lockPath); lock.setStaleLockTime(0);
    if(PackFiles::redirected(QFileInfo(lockPath)) || !lock.tryLock(0))
        return {{},msg("Остановите сервер перед добавлением файлов.")};
    struct Pending { QString source,dest; bool enabled; qint64 size; QDateTime modified; };
    QList<Pending> pending; QSet<QString> dirs;
    for(const auto &e:batch.files) {
        if(task.cancelled()) return {{},ContentTransfer::cancelMessage()};
        const auto folder=QDir(batch.dir).filePath(e.folder);
        const auto legacy=QDir(batch.dir).filePath("disabled-"+e.folder);
        const auto plainOrMissing=[](const QString &path) {
            const QFileInfo f(path);
            return !PackFiles::redirected(f) && (!f.exists() || PackFiles::plainDirectoryTree(path));
        };
        if(!plainOrMissing(folder) || !plainOrMissing(legacy))
            return {{},msg("Папка дополнений недоступна.")};
        const auto active=QDir(folder).filePath(e.file);
        const auto inactive=active+".disabled";
        for(const auto &path:{active,inactive,QDir(legacy).filePath(e.file)}) {
            const QFileInfo f(path);
            if(f.exists() || PackFiles::redirected(f)) return {{},msg("Файл уже есть в рабочей папке сервера: ")+e.file};
        }
        QFile in(e.staged); const QFileInfo f(in);
        QCryptographicHash sha(QCryptographicHash::Sha256);
        if(!f.isFile() || PackFiles::redirected(f) || !in.open(QIODevice::ReadOnly))
            return {{},msg("Подготовленный JAR недоступен.")};
        while(!in.atEnd()) {
            if(task.cancelled()) return {{},ContentTransfer::cancelMessage()};
            const auto part=in.read(128*1024);
            if(part.isEmpty()) return {{},msg("Подготовленный JAR недоступен.")};
            sha.addData(part);
        }
        if(sha.result()!=e.hash) return {{},msg("Подготовленный JAR изменился.")};
        const bool enabled=!allDisabled && !batch.forceDisabled && !e.client;
        pending.append(Pending{e.staged,enabled?active:inactive,enabled,f.size(),f.lastModified()});
        dirs+=folder;
    }
    if(batch.checkBeforeInstall) {
        const auto error=batch.checkBeforeInstall(task);
        if(!error.isEmpty()) return {{},error};
    }
    if(!task.beginCommit()) return {{},ContentTransfer::cancelMessage()};
    for(const auto &dir:dirs)
        if(PackFiles::redirected(QFileInfo(dir)) || !QDir().mkpath(dir) || !PackFiles::plainDirectoryTree(dir))
            return {{},msg("Не удалось создать папку дополнений.")};
    QList<Pending> moved;
    Result result;
    for(const auto &entry:pending) {
        const QFileInfo dest(entry.dest);
        if(!PackFiles::plainDirectoryTree(dest.absolutePath()) || dest.exists() || PackFiles::redirected(dest) ||
           !PackFiles::publishNewLocalFile(entry.source,entry.dest)) {
            bool restored=true;
            for(auto i=moved.crbegin();i!=moved.crend();++i) {
                const QFileInfo current(i->dest);
                restored=(PackFiles::plainDirectoryTree(current.absolutePath()) && current.isFile() &&
                          !PackFiles::redirected(current) && current.size()==i->size &&
                          current.lastModified()==i->modified && QFile::remove(i->dest)) && restored;
            }
            return {{},msg(restored?"Импорт не завершён. Существующие файлы не изменены.":
                         "Импорт прерван. Обновите список, чтобы увидеть добавленные файлы.")};
        }
        moved+=entry;
        if(entry.enabled) ++result.enabled; else ++result.disabled;
    }
    return result;
}
}
