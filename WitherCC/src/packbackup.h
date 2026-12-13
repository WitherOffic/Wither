#pragma once
#include "packshareimport.h"
#include <QLocale>
#include <QLockFile>
#include <QUuid>
#include <functional>

namespace PackBackup {
inline QString location(const QString &root,const QString &id,bool create=false) {
    if(!PackFiles::isCanonicalId(id) || !PackFiles::plainDirectoryTree(root)) return {};
    auto current=root;
    for(const auto &part:{QStringLiteral("instance-backups"),id}) {
        current=QDir(current).filePath(part);
        if(PackFiles::redirected(QFileInfo(current)) ||
           (create && !QDir().mkpath(current)) || !PackFiles::plainDirectoryTree(current)) return {};
    }
    return current;
}
inline QString cancelled() { return QStringLiteral("Операция с копией отменена. Сборка не изменена."); }
inline QByteArray digest(const QString &path,ContentTransfer &meter,QFile *held=nullptr) {
    const QFileInfo original(path);
    if(!original.isFile() || original.size()<=0 || original.size()>PackShareZip::limit ||
       PackFiles::redirected(original) || !PackFiles::plainDirectoryTree(original.absolutePath())) return {};
    QFile owned(path);
    QFile &f=held?*held:owned;
    if((!f.isOpen() && !f.open(QIODevice::ReadOnly)) || !f.seek(0)) return {};
    meter.expected=original.size(); meter.copied=0;
    QCryptographicHash sha(QCryptographicHash::Sha256);
    QByteArray buffer(256*1024,Qt::Uninitialized);
    qint64 left=original.size();
    while(left>0) {
        if(meter.cancelled()) return {};
        const auto n=f.read(buffer.data(),qMin<qint64>(left,buffer.size()));
        if(n<=0) return {};
        sha.addData(QByteArrayView(buffer.constData(),n));
        left-=n; meter.copied.fetch_add(n);
    }
    const QFileInfo after(path);
    if(!f.atEnd() || after.size()!=original.size() || after.lastModified()!=original.lastModified() ||
       PackFiles::redirected(after)) return {};
    return sha.result().toHex();
}
inline const QString dailyPrefix="daily-";
inline QDate autoDate(const QString &key) {
    if(!key.startsWith(dailyPrefix)) return {};
    const auto value=key.mid(dailyPrefix.size());
    const auto date=QDate::fromString(value,Qt::ISODate);
    return date.isValid() && date.toString(Qt::ISODate)==value?date:QDate{};
}
inline bool validPoint(const QString &name) {
    static const QRegularExpression form(QStringLiteral("\\A[0-9]{8}T[0-9]{9}Z-[a-f0-9]{8}\\z"));
    return autoDate(name).isValid() || form.match(name).hasMatch();
}
inline QJsonObject seal(const QString &point,const QString &id,const QString &name) {
    if(!validPoint(name) || !PackFiles::plainDirectoryTree(point)) return {};
    const auto note=QDir(point).filePath("seal.json");
    const auto archive=QDir(point).filePath("backup.zip");
    if(PackFiles::redirected(QFileInfo(note)) || PackFiles::redirected(QFileInfo(archive)) ||
       !QFileInfo(note).isFile() || !QFileInfo(archive).isFile()) return {};
    QFile f(note);
    if(!f.open(QIODevice::ReadOnly) || f.size()>16*1024) return {};
    const auto obj=QJsonDocument::fromJson(f.read(16*1024+1)).object();
    const auto created=QDateTime::fromString(obj["Created"].toString(),Qt::ISODateWithMs);
    static const QRegularExpression hash(QStringLiteral("\\A[a-f0-9]{64}\\z"));
    const auto size=QFileInfo(archive).size();
    if(obj["Format"].toInt()!=1 || obj["Id"].toString()!=id || obj["Point"].toString()!=name ||
       !created.isValid() || !hash.match(obj["Sha256"].toString()).hasMatch() ||
       size<=0 || size>PackShareZip::limit || obj["Bytes"].toDouble()!=double(size)) return {};
    if(autoDate(name).isValid() ? obj["AutoDay"].toString()!=autoDate(name).toString(Qt::ISODate) : obj.contains("AutoDay")) return {};
    return obj;
}
inline QVariantList list(const QString &root,const QString &id) {
    const auto home=location(root,id);
    if(home.isEmpty()) return {};
    QVariantList result;
    QDirIterator entries(home,QDir::Dirs|QDir::NoDotAndDotDot);
    int seen=0;
    while(entries.hasNext() && ++seen<=1024) {
        entries.next();
        const auto name=entries.fileName();
        const auto obj=seal(entries.filePath(),id,name);
        if(obj.isEmpty()) continue;
        const auto when=QDateTime::fromString(obj["Created"].toString(),Qt::ISODateWithMs);
        result.append(QVariantMap{{"key",name},{"label",QLocale().toString(when.toLocalTime(),QLocale::ShortFormat)+
            QStringLiteral(" · ")+QLocale().formattedDataSize(qint64(obj["Bytes"].toDouble()))+
            (autoDate(name).isValid()?QStringLiteral(" · авто"):QString{} )},{"created",when},{"code",QVariant{}}});
    }
    std::sort(result.begin(),result.end(),[](const auto &a,const auto &b){return a.toMap().value("created").toDateTime()>b.toMap().value("created").toDateTime();});
    return result;
}
inline QString create(const QString &root,const QString &id,const QJsonObject &pack,ContentTransfer &meter,
                      const QDateTime &date=QDateTime::currentDateTime(),const QString &daily={}) {
    if(meter.cancelled()) return cancelled();
    const auto source=PackFiles::ensureFolder(root,id,false);
    if(source.isEmpty() || !PackFiles::plainDirectoryTree(QDir(source).filePath("game")))
        return QStringLiteral("У сборки пока нет локальной папки игры.");
    const auto home=location(root,id,true);
    const auto error=QStringLiteral("Не удалось сохранить резервную копию. Сборка не изменена.");
    if(home.isEmpty()) return error;
    QTemporaryDir stage(QDir(home).filePath(".withercc-backup-XXXXXX"));
    if(!stage.isValid()) return error;
    const auto now=date.toUTC();
    const auto key=!daily.isEmpty()?daily:now.toString("yyyyMMdd'T'HHmmsszzz'Z'-")+QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    QJsonObject point={{"Format",1},{"Id",id},{"Point",key},{"Created",now.toString(Qt::ISODateWithMs)},{"LastExitCode",QJsonValue::Null},{"Pack",pack}};
    if(!daily.isEmpty()) point["AutoDay"]=date.date().toString(Qt::ISODate);
    const auto zip=stage.filePath("backup.zip");
    const auto problem=PackShareZip::write(source,QUrl::fromLocalFile(zip),point,meter,true);
    if(!problem.isEmpty()) return meter.cancelled()?cancelled():problem;
    {
        QFile f(zip);
        WorldZip::Layout layout;
        if(!f.open(QIODevice::ReadOnly) || !WorldZip::inspect(f,layout,meter,false)) return meter.cancelled()?cancelled():error;
    }
    const auto hash=digest(zip,meter);
    if(hash.isEmpty()) return meter.cancelled()?cancelled():error;
    auto obj=point;
    obj["Bytes"]=QFileInfo(zip).size(); obj["Sha256"]=QString::fromLatin1(hash);
    {
        QFile f(stage.filePath("seal.json"));
        const auto bytes=QJsonDocument(obj).toJson(QJsonDocument::Compact);
        if(!f.open(QIODevice::WriteOnly|QIODevice::NewOnly) || f.write(bytes)!=bytes.size() || !f.flush()) return error;
    }
    if(!meter.beginCommit()) return cancelled();
    return PackShareImport::directoryMove(stage.path(),QDir(home).filePath(key))?QString{}:error;
}
inline bool pruneAutomatic(const QString &home,const QString &id,const QDate &firstKept) {
    QDirIterator rows(home, QDir::Dirs|QDir::NoDotAndDotDot);
    QStringList expired;
    int seen=0;
    while(rows.hasNext() && ++seen<=1024) {
        rows.next();
        const auto day=autoDate(rows.fileName());
        if(day.isValid() && day<firstKept) expired.append(rows.fileName());
    }
    bool ok=true;
    for(const auto &name:expired) {
        const auto folder=QDir(home).filePath(name);
        if(seal(folder,id,name).isEmpty()) continue;
        const auto members=[](const QString &path) {
            return QDir(path).entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System,QDir::Name);
        };
        const QStringList expected={"backup.zip","seal.json"};
        if(members(folder)!=expected) continue;
        const auto pending=QDir(home).filePath(".withercc-expired-"+QUuid::createUuid().toString(QUuid::WithoutBraces));
        if(!PackShareImport::directoryMove(folder,pending)) {ok=false;continue;}
        if(!PackFiles::plainDirectoryTree(pending) || members(pending)!=expected || seal(pending,id,name).isEmpty()) {
            PackShareImport::directoryMove(pending,folder);
            ok=false;
            continue;
        }
        // Only these two known files in a checked owned directory. Never recurse or touch manual points.
        if(!QFile::remove(QDir(pending).filePath("backup.zip")) ||
           !QFile::remove(QDir(pending).filePath("seal.json")) || !QDir(home).rmdir(QFileInfo(pending).fileName())) ok=false;
    }
    return ok;
}
struct DailyResult { bool taken=false; QString error; };
inline DailyResult captureDaily(const QString &root,const QString &id,const QJsonObject &pack,int days,
                                const QDateTime &localNow,ContentTransfer &meter,const std::function<bool()> &stillEnabled={}) {
    if(days<1 || days>7 || !localNow.isValid()) return {};
    if(meter.cancelled()) return {false,cancelled()};
    const auto home=location(root,id,true);
    if(home.isEmpty()) return {false,QStringLiteral("Папка ежедневных копий недоступна.")};
    const auto lockfile=QDir(home).filePath(".withercc-daily.lock");
    if(PackFiles::redirected(QFileInfo(lockfile))) return {false,QStringLiteral("Блокировка ежедневных копий недоступна.")};
    QLockFile lock(lockfile);
    if(!lock.tryLock(0)) return {};
    const auto key=dailyPrefix+localNow.date().toString(Qt::ISODate);
    const auto spot=QDir(home).filePath(key);
    if(!seal(spot,id,key).isEmpty()) return {};
    const QFileInfo target(spot);
    if(target.exists() || PackFiles::redirected(target))
        return {false,QStringLiteral("Сегодняшняя точка уже есть, но повреждена. Она сохранена; можно создать ручную копию.")};
    if(stillEnabled && !stillEnabled()) return {};
    const auto problem=create(root,id,pack,meter,localNow,key);
    if(!problem.isEmpty()) return {false,problem};
    return {true,((stillEnabled && !stillEnabled()) || pruneAutomatic(home,id,localNow.date().addDays(1-days)))?QString{}:
        QStringLiteral("Копия сохранена, но часть старых автоматических архивов не удалось убрать.")};
}
inline QString verify(const QString &root,const QString &id,const QString &key,ContentTransfer &meter) {
    if(meter.cancelled()) return cancelled();
    const auto home=location(root,id);
    if(home.isEmpty() || !validPoint(key)) return QStringLiteral("Копия больше не доступна.");
    const auto point=QDir(home).filePath(key);
    const auto obj=seal(point,id,key);
    if(obj.isEmpty()) return QStringLiteral("Не удалось прочитать данные резервной копии.");
    const auto actual=digest(QDir(point).filePath("backup.zip"),meter);
    if(meter.cancelled()) return cancelled();
    return actual==obj["Sha256"].toString().toLatin1()?QString{}:
        QStringLiteral("ZIP повреждён или изменился: контрольная сумма не совпала.");
}
}
