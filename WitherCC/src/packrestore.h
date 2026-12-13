#pragma once
#include "packbackup.h"
#include <QLockFile>
#include <QSaveFile>

namespace PackRestore {
inline QString lockPath(const QString &instance) { return QDir(instance).filePath(".withercc-restore.lock"); }
inline QString markerPath(const QString &instance) { return QDir(instance).filePath(".withercc-restore.json"); }
inline QString rescueName(const QString &id) { return "before-restore-"+id; }
inline QString recover(const QString &instance) {
    const auto marker=markerPath(instance);
    const QFileInfo journal(marker);
    if(PackFiles::redirected(journal)) return QStringLiteral("Журнал восстановления недоступен.");
    if(!journal.exists()) return {};
    QString token;
    {
        QFile f(marker);
        if(!journal.isFile() || !f.open(QIODevice::ReadOnly) || f.size()>1024)
            return QStringLiteral("Не удалось прочитать журнал восстановления.");
        token=QJsonDocument::fromJson(f.read(1025)).object().value("Transaction").toString();
    }
    if(!PackFiles::isCanonicalId(token)) return QStringLiteral("Журнал восстановления повреждён.");
    const auto target=QDir(instance).filePath("game");
    const auto rescue=QDir(instance).filePath(rescueName(token));
    if(!PackFiles::plainDirectoryTree(target)) {
        if(QFileInfo::exists(target) || PackFiles::redirected(QFileInfo(target)) ||
           !PackShareImport::directoryMove(rescue,target))
            return QStringLiteral("Не удалось вернуть предыдущую папку игры. Файлы не удалены: %1").arg(QDir::toNativeSeparators(rescue));
    }
    if(!QFile::remove(marker)) return QStringLiteral("Не удалось закрыть журнал восстановления.");
    return {};
}
inline QString extract(QFile &archive,const QJsonObject &seal,const QString &output,ContentTransfer &meter) {
    const auto invalid=QStringLiteral("Файлы ZIP не прошли проверку. Сборка не изменена.");
    const auto io=QStringLiteral("Не удалось распаковать копию. Сборка не изменена.");
    WorldZip::Layout layout;
    if(!WorldZip::inspect(archive,layout,meter,false)) return meter.cancelled()?PackBackup::cancelled():invalid;
    const QString prefix="instance/game/";
    const auto allowed=[](const QString &path) {
        const auto parts=path.split('/');
        for(qsizetype i=0;i<parts.size();++i)
            if(!WorldZip::safeName(parts[i]) || PackShareZip::snapshotExcluded(parts[i],int(i))) return false;
        return !path.isEmpty();
    };
    qint64 expected=0;
    const WorldZip::Entry *manifest=nullptr,*inventory=nullptr;
    for(const auto &row:layout.entries) {
        if(!row.directory && row.path=="wither-backup.json") manifest=&row;
        else if(!row.directory && row.path=="wither-files.json") inventory=&row;
        else if(!row.path.startsWith(prefix) || !allowed(row.path.mid(prefix.size()))) return invalid;
        else expected+=row.size;
    }
    const auto metadata=[&](const WorldZip::Entry *row,quint32 max) {
        QBuffer buf;
        qint64 written=0;
        if(!row || row->size>max || !buf.open(QIODevice::WriteOnly) ||
           !WorldZip::extract(archive,buf,*row,meter,written)) return QJsonDocument{};
        return QJsonDocument::fromJson(buf.data());
    };
    const auto doc=metadata(manifest,16*1024);
    const auto list=metadata(inventory,32*1024*1024);
    auto point=seal; point.remove("Bytes"); point.remove("Sha256");
    if(doc.object()!=point || !list.isArray()) return meter.cancelled()?PackBackup::cancelled():invalid;
    struct Record { qint64 size; QByteArray hash; };
    QHash<QString,Record> expectedFiles;
    static const QRegularExpression hex(QStringLiteral("\\A[0-9a-f]{64}\\z"));
    for(const auto &item:list.array()) {
        if(meter.cancelled()) return PackBackup::cancelled();
        const auto row=item.toObject();
        const auto path=row["Path"].toString(), digest=row["Sha256"].toString();
        const auto bytes=row["Size"].toInteger(-1);
        if(!allowed(path) || expectedFiles.contains(path) || !hex.match(digest).hasMatch() || bytes<0) return invalid;
        expectedFiles.insert(path,{bytes,digest.toLatin1()});
    }
    const QStorageInfo disk(output);
    if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<expected+16*1024*1024)
        return QStringLiteral("Для восстановления не хватает места. Сборка не изменена.");
    meter.expected=expected; meter.copied=0;
    qint64 written=0;
    for(const auto &row:layout.entries) {
        if(meter.cancelled()) return PackBackup::cancelled();
        if(!row.path.startsWith(prefix)) continue;
        const auto rel=row.path.mid(prefix.size());
        const auto target=QDir(output).filePath(rel);
        if(row.directory) { if(!QDir().mkpath(target)) return io; continue; }
        const auto found=expectedFiles.find(rel);
        if(found==expectedFiles.end() || found->size!=row.size) return invalid;
        QFile file(target);
        QCryptographicHash sha(QCryptographicHash::Sha256);
        if(!QDir().mkpath(QFileInfo(target).absolutePath()) || !file.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return io;
        if(!WorldZip::extractFile(archive,file,row,meter,written,&sha) || sha.result().toHex()!=found->hash)
            return meter.cancelled()?PackBackup::cancelled():invalid;
        expectedFiles.erase(found);
    }
    return expectedFiles.isEmpty()?QString{}:invalid;
}
struct Result { QString error,rescue; };
inline Result run(const QString &root,const QString &id,const QString &point,ContentTransfer &meter) {
    const auto fail=[](const QString &s){return Result{s,{}};};
    if(meter.cancelled()) return fail(PackBackup::cancelled());
    if(!PackBackup::validPoint(point)) return fail(QStringLiteral("Выбери существующую дату копии."));
    const auto home=PackBackup::location(root,id);
    const auto instance=PackFiles::ensureFolder(root,id,true);
    if(home.isEmpty() || instance.isEmpty()) return fail(QStringLiteral("Папка копии или сборки недоступна."));
    if(PackFiles::redirected(QFileInfo(lockPath(instance)))) return fail(QStringLiteral("Файл блокировки недоступен."));
    QLockFile lock(lockPath(instance));
    if(!lock.tryLock(0)) return fail(QStringLiteral("Восстановление уже выполняется в другом окне."));
    const auto recovered=recover(instance);
    if(!recovered.isEmpty()) return fail(recovered);
    const auto where=QDir(home).filePath(point);
    const auto seal=PackBackup::seal(where,id,point);
    const auto path=QDir(where).filePath("backup.zip");
    const auto invalid=QStringLiteral("Копия повреждена или изменена. Сборка не изменена.");
    const QFileInfo before(path);
    QFile archive(path);
    if(seal.isEmpty() || PackBackup::digest(path,meter,&archive)!=seal["Sha256"].toString().toLatin1())
        return fail(meter.cancelled()?PackBackup::cancelled():invalid);
    QTemporaryDir stage(QDir(instance).filePath(".withercc-restore-stage-XXXXXX"));
    if(!stage.isValid() || !QDir(stage.path()).mkdir("game")) return fail(QStringLiteral("Не удалось подготовить папку восстановления."));
    const auto result=extract(archive,seal,stage.filePath("game"),meter);
    if(!result.isEmpty()) return fail(result);
    const QFileInfo after(path);
    if(after.size()!=before.size() || after.lastModified()!=before.lastModified() || PackFiles::redirected(after))
        return fail(invalid);
    const auto target=QDir(instance).filePath("game");
    const auto uuid=QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto rescue=QDir(instance).filePath(rescueName(uuid));
    const QFileInfo original(target);
    const bool hadOriginal=original.exists();
    if(PackFiles::redirected(original) || (hadOriginal && !PackFiles::plainDirectoryTree(target)))
        return fail(QStringLiteral("Папка игры недоступна. Сборка не изменена."));
    if(!meter.beginCommit()) return fail(PackBackup::cancelled());
    if(hadOriginal) {
        QSaveFile marker(markerPath(instance));
        const auto data=QJsonDocument(QJsonObject{{"Transaction",uuid}}).toJson(QJsonDocument::Compact);
        if(!marker.open(QIODevice::WriteOnly) || marker.write(data)!=data.size() || !marker.commit())
            return fail(QStringLiteral("Не удалось сохранить журнал восстановления. Сборка не изменена."));
        if(!PackShareImport::directoryMove(target,rescue)) {
            QFile::remove(markerPath(instance));
            return fail(QStringLiteral("Не удалось сохранить прежнюю папку. Закрой игру и повтори."));
        }
    }
    if(!PackShareImport::directoryMove(stage.filePath("game"),target)) {
        const auto reason=hadOriginal?recover(instance):QString{};
        return fail(reason.isEmpty()?QStringLiteral("Не удалось поставить восстановленные файлы. Сборка не изменена."):reason);
    }
    if(hadOriginal) QFile::remove(markerPath(instance));
    return {{},hadOriginal?rescue:QString{}};
}
}
