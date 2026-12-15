#pragma once
#include "packexternalimport.h"
#include "packmodprovenance.h"
#include <QLockFile>
#include <QLocale>
#include <QSaveFile>

namespace PackPending {
struct Row { QString path; QByteArray hash; qint64 size; };
struct Plan { bool valid=false; QVector<Row> rows; QJsonObject receipts; };
inline QJsonObject json(const QString &path,qint64 max) {
    const QFileInfo f(path);
    QFile file(path);
    if(!f.isFile() || PackFiles::redirected(f) || !file.open(QIODevice::ReadOnly) || file.size()>max) return {};
    return QJsonDocument::fromJson(file.read(max+1)).object();
}
inline Plan plan(const QString &instance) {
    if(!PackFiles::plainDirectoryTree(instance)) return {};
    const auto doc=json(QDir(instance).filePath("import-pending.json"),8*1024*1024);
    if(doc["Format"].toInt()!=1 || doc["Provider"].toString()!="Modrinth" || !doc["Required"].isArray()) return {};
    const auto records=doc["Required"].toArray();
    if(records.size()>15000) return {};
    const auto receiptFile=QDir(instance).filePath("import-verified.json");
    const QFileInfo receiptInfo(receiptFile);
    if(PackFiles::redirected(receiptInfo)) return {};
    QJsonObject receipts;
    if(receiptInfo.exists()) {
        const auto saved=json(receiptFile,8*1024*1024);
        if(saved["Format"].toInt()!=1 || !saved["Files"].isObject()) return {};
        receipts=saved["Files"].toObject();
        if(receipts.size()>records.size()) return {};
    }
    Plan result{true,{},receipts};
    QSet<QString> keys;
    static const QRegularExpression hex(QStringLiteral("\\A[0-9a-f]{128}\\z"));
    for(const auto &value:records) {
        const auto row=value.toObject();
        const auto local=row["Path"].toString(), digest=row["Sha512"].toString();
        const auto size=row["Bytes"].toInteger(-1);
        const auto key=WorldZip::portableKey(local);
        if(local.size()>800 || !PackExternalImport::allowed(local,false) || keys.contains(key) ||
           !hex.match(digest).hasMatch() || size<0 || size>WorldZip::ByteLimit) return {};
        keys.insert(key);
        result.rows.append({local,digest.toLatin1(),size});
    }
    return result;
}
inline QString receipt(const QFileInfo &info) {
    return info.lastModified().toUTC().toString(Qt::ISODateWithMs);
}
inline bool registered(const QString &game,const Row &row,const QJsonObject &receipts) {
    const QFileInfo target(QDir(game).filePath(row.path));
    const auto rec=receipts.value(row.path).toObject();
    return rec["Sha512"].toString().toLatin1()==row.hash && target.isFile() && target.size()==row.size &&
        !PackFiles::redirected(target) && PackFiles::plainDirectoryTree(target.absolutePath()) &&
        rec["Stamp"].toString()==receipt(target);
}
inline bool updated(const Row &row,const PackModProvenance::Coverage &history) {
    const auto supplied=history.payload({row.path,row.hash,row.size});
    return supplied.relative!=row.path || supplied.sha512!=row.hash || supplied.bytes!=row.size;
}
inline QString updatedError() {
    return QStringLiteral("У этого файла уже есть новая проверенная версия. Восстановление исходного файла отменено, чтобы не откатывать обновление. Верните файл новой версии или откатите обновление через резервную копию модов.");
}
inline bool intentionallyInactive(const QString &instance,const Row &row) {
    const auto located=PackModProvenance::locate(instance,row.path,true);
    return (located.exists() || PackFiles::redirected(located)) &&
        QDir(instance).relativeFilePath(located.absoluteFilePath())!="game/"+row.path;
}
inline QString inactiveError() {
    return QStringLiteral("Файл отключён или находится в архиве сборки. Чтобы вернуть его в игру, включите или восстановите его во вкладке модов.");
}
inline bool covered(const QString &instance,const Row &row,const QJsonObject &receipts,const PackModProvenance::Coverage &history) {
    const auto expected=history.payload({row.path,row.hash,row.size});
    const auto f=PackModProvenance::locate(instance,expected.relative,true);
    if(!f.isFile() || f.size()!=expected.bytes || PackFiles::redirected(f) || !PackFiles::plainDirectoryTree(f.absolutePath()))
        return false;
    const auto rec=receipts.value(row.path).toObject();
    const auto actualPath=QDir(instance).relativeFilePath(f.absoluteFilePath());
    const auto legacy=rec["CurrentPath"].isUndefined();
    return rec["Sha512"].toString().toLatin1()==row.hash && rec["Stamp"].toString()==receipt(f) &&
        (legacy ? actualPath=="game/"+row.path && expected.sha512==row.hash :
            rec["CurrentPath"].toString()==actualPath && rec["CurrentSha512"].toString().toLatin1()==expected.sha512);
}
inline QVariantMap display(const QString &instance,const QString &pack={}) {
    const auto data=plan(instance);
    if(!data.valid) return {{"available",false}};
    const auto game=QDir(instance).filePath("game");
    QVariantList list;
    const PackModProvenance::Coverage history(instance,pack);
    for(const auto &row:data.rows) if(!covered(instance,row,data.receipts,history)) {
        const QFileInfo info(QDir(game).filePath(row.path));
        list.append(QVariantMap{{"path",row.path},{"size",QLocale().formattedDataSize(row.size)},
            {"replaceable",info.isFile() && !PackFiles::redirected(info) && PackFiles::plainDirectoryTree(info.absolutePath())}});
    }
    return {{"available",true},{"rows",list}};
}
inline QByteArray stream(const QString &path,const Row &required,ContentTransfer &meter,QIODevice *output) {
    const QFileInfo before(path);
    if(meter.cancelled() || !before.isFile() || PackFiles::redirected(before) ||
       !PackFiles::plainDirectoryTree(before.absolutePath()) || before.size()!=required.size) return {};
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash sha(QCryptographicHash::Sha512);
    QByteArray bytes(256*1024,Qt::Uninitialized);
    qint64 left=required.size;
    while(left>0) {
        if(meter.cancelled()) return {};
        const auto n=file.read(bytes.data(),qMin<qint64>(left,bytes.size()));
        if(n<=0 || (output && output->write(bytes.constData(),n)!=n)) return {};
        sha.addData(QByteArrayView(bytes.constData(),n)); left-=n; meter.copied.fetch_add(n);
    }
    const QFileInfo after(path);
    return !meter.cancelled() && file.atEnd() && after.size()==before.size() &&
        after.lastModified()==before.lastModified() && !PackFiles::redirected(after)?sha.result().toHex():QByteArray{};
}
inline bool publish(const QString &game,const QString &rel,const QString &staged) {
    auto parent=game;
    auto parts=rel.split('/'); parts.removeLast();
    for(const auto &part:parts) {
        const auto next=QDir(parent).filePath(part);
        const QFileInfo info(next);
        if(PackFiles::redirected(info) || (!info.exists() && !QDir(parent).mkdir(part)) ||
           !PackFiles::plainDirectoryTree(next)) return false;
        parent=next;
    }
    const auto target=QDir(game).filePath(rel);
    return PackFiles::plainDirectoryTree(parent) && !PackFiles::redirected(QFileInfo(target)) &&
        PackFiles::publishNewLocalFile(staged,target);
}
inline bool saveReceipts(const QString &instance,const QJsonObject &receipts) {
    const auto path=QDir(instance).filePath("import-verified.json");
    if(!PackFiles::plainDirectoryTree(instance) || PackFiles::redirected(QFileInfo(path))) return false;
    QSaveFile out(path);
    const auto bytes=QJsonDocument(QJsonObject{{"Format",1},{"Files",receipts}}).toJson(QJsonDocument::Compact);
    return bytes.size()<=8*1024*1024 && out.open(QIODevice::WriteOnly) && out.write(bytes)==bytes.size() && out.commit();
}
struct Result { QString error; int remaining=-1; int added=0,conflicts=0,missing=0; QString rescue; };

struct RepairPoint { QString key,path; QByteArray hash; qint64 size=-1; QDateTime utc; };
inline RepairPoint readRepairPoint(const QString &instance,const QString &key) {
    static const QRegularExpression names(QStringLiteral("\\Arepair-backup-[a-zA-Z0-9]{6}\\z"));
    static const QRegularExpression hex(QStringLiteral("\\A[0-9a-f]{128}\\z"));
    if(!names.match(key).hasMatch()) return {};
    const auto folder=QDir(instance).filePath(key);
    if(!PackFiles::plainDirectoryTree(folder)) return {};
    const auto doc=json(QDir(folder).filePath("repair.json"),4096);
    const auto path=doc["Path"].toString();
    const auto sha=doc["Sha512"].toString();
    const auto n=doc["Bytes"].toInteger(-1);
    const auto date=QDateTime::fromString(doc["Utc"].toString(),Qt::ISODateWithMs);
    const QFileInfo original(QDir(folder).filePath("original.bak"));
    if(doc["Format"].toInt()!=1 || path.size()>800 || !PackExternalImport::allowed(path,false) ||
       !hex.match(sha).hasMatch() || n<0 || n>WorldZip::ByteLimit || !date.isValid() ||
       !original.isFile() || original.size()!=n || PackFiles::redirected(original)) return {};
    return {key,path,sha.toLatin1(),n,date};
}
inline QVariantList repairPoints(const QString &instance) {
    if(!PackFiles::plainDirectoryTree(instance)) return {};
    QDirIterator entries(instance,{"repair-backup-*"},QDir::Dirs|QDir::NoDotAndDotDot);
    QVector<RepairPoint> points;
    int visited=0;
    while(entries.hasNext() && visited++<400) {
        entries.next();
        auto point=readRepairPoint(instance,entries.fileName());
        if(!point.key.isEmpty()) points.append(std::move(point));
    }
    std::sort(points.begin(),points.end(),[](const auto &a,const auto &b){return a.utc>b.utc;});
    QVariantList list;
    for(const auto &point:points.mid(0,100))
        list.append(QVariantMap{{"key",point.key},{"path",point.path},{"date",QLocale().toString(point.utc.toLocalTime(),QLocale::ShortFormat)}});
    return list;
}

inline Result repair(const QString &instance,const QString &requested,const QUrl &file,ContentTransfer &meter,bool rollback=false,const QString &pack={}) {
    const auto fail=[](const QString &problem){return Result{problem,-1};};
    const auto cancelled=QStringLiteral("Замена отменена. Сборка не изменена.");
    const auto unavailable=QStringLiteral("Файл недоступен для замены.");
    auto src=file.toLocalFile();
    if(meter.cancelled()) return fail(cancelled);
    if(!PackFiles::plainDirectoryTree(instance) || (!rollback && (!file.isLocalFile() || !file.host().isEmpty() ||
       !QDir::isAbsolutePath(src) || src.startsWith("//") || src.startsWith("\\\\")))) return fail(unavailable);
    const auto lockfile=QDir(instance).filePath(".withercc-pending.lock");
    if(PackFiles::redirected(QFileInfo(lockfile))) return fail(unavailable);
    QLockFile lock(lockfile);
    if(!lock.tryLock(0)) return fail(QStringLiteral("Обработка файла уже выполняется."));
    auto data=plan(instance);
    if(!data.valid) return fail(unavailable);
    const auto point=rollback?readRepairPoint(instance,requested):RepairPoint{};
    if(rollback && point.key.isEmpty()) return fail(QStringLiteral("Копия недоступна или её размер изменился."));
    const auto wanted=rollback?point.path:requested;
    const auto row=std::find_if(data.rows.cbegin(),data.rows.cend(),[&](const Row &r){return r.path==wanted;});
    if(row==data.rows.cend()) return fail(unavailable);
    const PackModProvenance::Coverage history(instance,pack);
    if(updated(*row,history)) return fail(updatedError());
    if(intentionallyInactive(instance,*row)) return fail(inactiveError());
    const Row incoming=rollback?Row{point.path,point.hash,point.size}:*row;
    if(rollback) src=QDir(QDir(instance).filePath(point.key)).filePath("original.bak");
    const auto target=QDir(QDir(instance).filePath("game")).filePath(row->path);
    const QFileInfo original(target);
    if(!original.isFile() || PackFiles::redirected(original) ||
       !PackFiles::plainDirectoryTree(original.absolutePath()) || original.size()>WorldZip::ByteLimit) return fail(unavailable);
    const auto stamp=receipt(original);
    const Row old{row->path,{},original.size()};
    const auto disk=QStorageInfo(instance);
    if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<old.size+incoming.size)
        return fail(QStringLiteral("Недостаточно места для замены и резервной копии."));
    QSaveFile replacement(target);
    replacement.setDirectWriteFallback(false);
    if(!replacement.open(QIODevice::WriteOnly)) return fail(unavailable);
    if(stream(src,incoming,meter,&replacement)!=incoming.hash)
        return fail(meter.cancelled()?cancelled:QStringLiteral("Размер или SHA-512 не совпадают. Старый файл оставлен."));
    QTemporaryDir reserve(QDir(instance).filePath("repair-backup-XXXXXX"));
    if(!reserve.isValid()) return fail(unavailable);
    QFile saved(reserve.filePath("original.bak"));
    if(!saved.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return fail(unavailable);
    const auto digest=stream(target,old,meter,&saved);
    if(digest.isEmpty() || !saved.flush()) return fail(meter.cancelled()?cancelled:unavailable);
    saved.close();
    if(rollback && digest!=row->hash) return fail(QStringLiteral("Файл после замены изменился. Откат не перезапишет его."));
    if(!rollback && digest==row->hash) return fail(QStringLiteral("Установленный файл уже совпадает. Запусти сверку вместо замены."));
    QFile metadata(reserve.filePath("path.txt"));
    const auto note=row->path.toUtf8();
    if(!metadata.open(QIODevice::WriteOnly|QIODevice::NewOnly) || metadata.write(note)!=note.size() || !metadata.flush())
        return fail(unavailable);
    metadata.close();
    if(!rollback) {
        QSaveFile seal(reserve.filePath("repair.json"));
        const auto record=QJsonDocument(QJsonObject{{"Format",1},{"Path",row->path},
            {"Sha512",QString::fromLatin1(digest)},{"Bytes",old.size},
            {"Utc",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}}).toJson(QJsonDocument::Compact);
        if(!seal.open(QIODevice::WriteOnly) || seal.write(record)!=record.size() || !seal.commit()) return fail(unavailable);
    }
    const auto liveDigest=stream(target,old,meter,nullptr);
    if(liveDigest!=digest || receipt(QFileInfo(target))!=stamp)
        return fail(meter.cancelled()?cancelled:QStringLiteral("Установленный файл изменился. Замена отменена."));
    if(!meter.beginCommit()) return fail(cancelled);
    reserve.setAutoRemove(false);
    const auto folder=QFileInfo(reserve.path()).fileName();
    if(!replacement.commit())
        return fail(QStringLiteral("Не удалось заменить файл. Резервная копия: %1/original.bak.").arg(folder));
    const QFileInfo installed(target);
    if(rollback) data.receipts.remove(row->path);
    else data.receipts[row->path]=QJsonObject{{"Sha512",QString::fromLatin1(row->hash)},{"Stamp",receipt(installed)}};
    if(!saveReceipts(instance,data.receipts))
        return fail(QStringLiteral("Файл записан, но отметку не удалось сохранить. Запусти сверку. Копия: %1/original.bak.").arg(folder));
    int remaining=0;
    for(const auto &required:data.rows) if(!covered(instance,required,data.receipts,history)) ++remaining;
    Result result{{},remaining,1};
    result.rescue=folder+QStringLiteral("/original.bak");
    return result;
}

inline Result verifyInstalled(const QString &instance,ContentTransfer &meter,const QString &pack={}) {
    const auto fail=[](const QString &problem){return Result{problem,-1};};
    const auto cancelled=QStringLiteral("Проверка отменена. Сборка не изменена.");
    const auto unavailable=QStringLiteral("Не удалось прочитать список файлов Modrinth.");
    if(meter.cancelled()) return fail(cancelled);
    if(!PackFiles::plainDirectoryTree(instance)) return fail(unavailable);
    const auto lockfile=QDir(instance).filePath(".withercc-pending.lock");
    if(PackFiles::redirected(QFileInfo(lockfile))) return fail(unavailable);
    QLockFile lock(lockfile);
    if(!lock.tryLock(0)) return fail(QStringLiteral("Обработка файла уже выполняется."));
    const auto data=plan(instance);
    if(!data.valid) return fail(unavailable);
    const auto game=QDir(instance).filePath("game");
    const QFileInfo gameInfo(game);
    if(PackFiles::redirected(gameInfo) || (gameInfo.exists() && !PackFiles::plainDirectoryTree(game)))
        return fail(QStringLiteral("Папка сборки недоступна."));
    constexpr qint64 limit=8LL*1024*1024*1024;
    qint64 work=0;
    int checked=0, missing=0, mismatched=0;
    const PackModProvenance::Coverage history(instance,pack);
    QJsonObject verified;
    for(const auto &row:data.rows) {
        if(meter.cancelled()) return fail(cancelled);
        const auto expected=history.payload({row.path,row.hash,row.size});
        const auto before=PackModProvenance::locate(instance,expected.relative,true);
        const auto target=before.absoluteFilePath();
        const Row actual{expected.relative,expected.sha512,expected.bytes};
        if(PackFiles::redirected(before)) { ++mismatched; continue; }
        if(!before.exists()) { ++missing; continue; }
        if(!before.isFile() || !PackFiles::plainDirectoryTree(before.absolutePath()) || before.size()!=actual.size) {
            ++mismatched; continue;
        }
        if(actual.size>limit-work) return fail(QStringLiteral("Проверка превышает лимит 8 ГиБ. Статус файлов не изменён."));
        work+=actual.size;
        const auto stamp=receipt(before);
        const auto digest=stream(target,actual,meter,nullptr);
        const QFileInfo after(target);
        if(digest!=actual.hash || receipt(after)!=stamp || after.size()!=actual.size || !after.isFile() ||
           PackFiles::redirected(after) || !PackFiles::plainDirectoryTree(after.absolutePath())) {
            ++mismatched; continue;
        }
        const auto local=QDir(instance).relativeFilePath(target);
        QJsonObject rec{{"Sha512",QString::fromLatin1(row.hash)},{"Stamp",stamp}};
        if(local!="game/"+row.path || actual.hash!=row.hash) {
            rec["CurrentPath"]=local;
            rec["CurrentSha512"]=QString::fromLatin1(actual.hash);
        }
        verified[row.path]=rec;
        ++checked;
    }
    if(!meter.beginCommit()) return fail(cancelled);
    if(verified!=data.receipts && !saveReceipts(instance,verified))
        return fail(QStringLiteral("Не удалось сохранить результат проверки. Файлы сборки не изменены."));
    Result result{{},missing+mismatched,checked,mismatched};
    result.missing=missing;
    return result;
}

inline Result add(const QString &instance,const QString &requested,const QUrl &file,ContentTransfer &meter,const QString &pack={}) {
    const auto fail=[](const QString &problem){return Result{problem,-1};};
    const auto cancelled=QStringLiteral("Добавление отменено. Сборка не изменена.");
    const auto unavailable=QStringLiteral("Список Modrinth недоступен или выбранный файл не входит в этот список.");
    if(meter.cancelled()) return fail(cancelled);
    const auto src=file.toLocalFile();
    if(!PackFiles::plainDirectoryTree(instance) || !file.isLocalFile() || !file.host().isEmpty() ||
       !QDir::isAbsolutePath(src) || src.startsWith("//") || src.startsWith("\\\\")) return fail(unavailable);
    const auto lockfile=QDir(instance).filePath(".withercc-pending.lock");
    if(PackFiles::redirected(QFileInfo(lockfile))) return fail(unavailable);
    QLockFile lock(lockfile);
    if(!lock.tryLock(0)) return fail(QStringLiteral("Обработка файла уже выполняется."));
    auto data=plan(instance);
    if(!data.valid) return fail(unavailable);
    const auto row=std::find_if(data.rows.cbegin(),data.rows.cend(),[&](const Row &r){return r.path==requested;});
    if(row==data.rows.cend()) return fail(unavailable);
    const PackModProvenance::Coverage history(instance,pack);
    if(updated(*row,history)) return fail(updatedError());
    if(intentionallyInactive(instance,*row)) return fail(inactiveError());
    const auto game=QDir(instance).filePath("game");
    const auto target=QDir(game).filePath(row->path);
    const QFileInfo current(target);
    if(!PackFiles::plainDirectoryTree(game) || PackFiles::redirected(current)) return fail(unavailable);
    const auto mismatch=QStringLiteral("Размер или SHA-512 не совпадают с манифестом. Файл не добавлен.");
    const auto conflict=QStringLiteral("По этому имени уже есть другой файл. Перезаписи не было.");
    meter.expected=row->size;
    QString staged;
    const auto cleanup=qScopeGuard([&]{if(!staged.isEmpty()) QFile::remove(staged);});
    if(current.exists()) {
        const auto existing=stream(target,*row,meter,nullptr);
        if(existing!=row->hash) return fail(meter.cancelled()?cancelled:conflict);
    } else {
        {
            QTemporaryFile temp(QDir(instance).filePath(".withercc-pending-XXXXXX"));
            if(!temp.open()) return fail(unavailable);
            if(stream(src,*row,meter,&temp)!=row->hash) return fail(meter.cancelled()?cancelled:mismatch);
            if(!temp.flush()) return fail(QStringLiteral("Не удалось записать проверенный файл."));
            staged=temp.fileName(); temp.setAutoRemove(false);
        }
    }
    if(!meter.beginCommit()) return fail(cancelled);
    if(!staged.isEmpty() && !publish(game,row->path,staged)) return fail(conflict);
    const QFileInfo installed(target);
    data.receipts[row->path]=QJsonObject{{"Sha512",QString::fromLatin1(row->hash)},{"Stamp",receipt(installed)}};
    if(!saveReceipts(instance,data.receipts))
        return fail(QStringLiteral("Файл проверен, но не удалось записать отметку. Повтори проверку; файл не будет перезаписан."));
    int remaining=0;
    for(const auto &required:data.rows) if(!covered(instance,required,data.receipts,history)) ++remaining;
    return {{},remaining,1,0};
}
inline Result addFolder(const QString &instance,const QUrl &folder,ContentTransfer &meter,const QString &pack={}) {
    const auto fail=[](const QString &problem){return Result{problem,-1};};
    const auto cancelled=QStringLiteral("Проверка папки отменена. Сборка не изменена.");
    const auto unavailable=QStringLiteral("Выбери обычную локальную папку с файлами Modrinth.");
    const auto large=QStringLiteral("Папка превышает лимит проверки: 2 000 записей или 2 ГиБ подходящих файлов.");
    const auto game=QDir(instance).filePath("game");
    const auto root=folder.toLocalFile();
    if(meter.cancelled()) return fail(cancelled);
    if(!folder.isLocalFile() || !folder.host().isEmpty() || !QDir::isAbsolutePath(root) ||
       root.startsWith("//") || root.startsWith("\\\\") || !PackFiles::plainDirectoryTree(root) ||
       !PackFiles::plainDirectoryTree(game)) return fail(unavailable);
    const auto lockfile=QDir(instance).filePath(".withercc-pending.lock");
    if(PackFiles::redirected(QFileInfo(lockfile))) return fail(unavailable);
    QLockFile lock(lockfile);
    if(!lock.tryLock(0)) return fail(QStringLiteral("Обработка файла уже выполняется."));
    auto data=plan(instance);
    if(!data.valid) return fail(QStringLiteral("Список Modrinth недоступен."));
    const PackModProvenance::Coverage history(instance,pack);
    constexpr qint64 limit=2LL*1024*1024*1024;
    QTemporaryDir stage(QDir(instance).filePath(".withercc-pending-batch-XXXXXX"));
    if(!stage.isValid()) return fail(QStringLiteral("Не удалось подготовить временную папку."));
    struct Match { const Row *row; QString staged, existingStamp; };
    QVector<Match> matches;
    QHash<qint64,QHash<QByteArray,QVector<const Row *>>> missing;
    qint64 work=0;
    int conflicts=0;
    for(const auto &row:data.rows) {
        if(meter.cancelled()) return fail(cancelled);
        if(covered(instance,row,data.receipts,history)) continue;
        // Never feed an approved newer release into the original download
        // bucket. Only its own recheck or the explicit mod rollback can fix it.
        if(updated(row,history) || intentionallyInactive(instance,row)) {++conflicts;continue;}
        const auto dest=QDir(game).filePath(row.path);
        const QFileInfo found(dest);
        if(found.exists() || PackFiles::redirected(found)) {
            if(!found.isFile() || found.size()!=row.size || PackFiles::redirected(found)) { ++conflicts; continue; }
            if(row.size>limit-work) return fail(large);
            work+=row.size;
            if(stream(dest,row,meter,nullptr)==row.hash) matches.append({&row,{},receipt(found)});
            else ++conflicts;
        } else missing[row.size][row.hash].append(&row);
    }
    const QStorageInfo disk(instance);
    qint64 stagedBytes=0;
    int files=0, walked=0;
    QDirIterator entries(root,QDir::AllEntries|QDir::System|QDir::NoDotAndDotDot);
    while(entries.hasNext() && !missing.isEmpty()) {
        if(meter.cancelled()) return fail(cancelled);
        entries.next();
        if(++walked>2000) return fail(large);
        const auto info=entries.fileInfo();
        if(!info.isFile() || PackFiles::redirected(info) || !missing.contains(info.size())) continue;
        if(info.size()>limit-work) return fail(large);
        work+=info.size();
        const auto stamp=stream(info.absoluteFilePath(),Row{{},{},info.size()},meter,nullptr);
        if(stamp.isEmpty()) continue;
        auto bucket=missing.find(info.size());
        const auto wanted=bucket->value(stamp);
        if(wanted.isEmpty()) continue;
        for(const auto *row:wanted) {
            if(meter.cancelled()) return fail(cancelled);
            if(row->size>limit-stagedBytes || ++files>2000) return fail(large);
            if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<stagedBytes+row->size)
                return fail(QStringLiteral("Недостаточно места для проверенных файлов."));
            const auto temp=stage.filePath(QString::number(files));
            QFile out(temp);
            if(!out.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return fail(QStringLiteral("Не удалось подготовить файлы."));
            if(stream(info.absoluteFilePath(),*row,meter,&out)!=row->hash || !out.flush())
                return fail(meter.cancelled()?cancelled:QStringLiteral("Файл изменился или не читается. Повтори проверку."));
            stagedBytes+=row->size;
            matches.append({row,temp,{}});
        }
        bucket->remove(stamp);
        if(bucket->isEmpty()) missing.erase(bucket);
    }
    if(!meter.beginCommit()) return fail(cancelled);
    int added=0;
    for(const auto &match:matches) {
        const auto &row=*match.row;
        const auto dest=QDir(game).filePath(row.path);
        if(!match.staged.isEmpty()) {
            if(!publish(game,row.path,match.staged)) {++conflicts;continue;}
        } else {
            const QFileInfo found(dest);
            if(!found.isFile() || found.size()!=row.size || receipt(found)!=match.existingStamp ||
               PackFiles::redirected(found) || !PackFiles::plainDirectoryTree(found.absolutePath())) {++conflicts;continue;}
        }
        data.receipts[row.path]=QJsonObject{{"Sha512",QString::fromLatin1(row.hash)},{"Stamp",receipt(QFileInfo(dest))}};
        ++added;
    }
    if(added && !saveReceipts(instance,data.receipts))
        return fail(QStringLiteral("Файлы проверены, но не удалось записать отметки. Повтори проверку; файлы не перезапишутся."));
    int remaining=0;
    for(const auto &row:data.rows) if(!covered(instance,row,data.receipts,history)) ++remaining;
    return {{},remaining,added,conflicts};
}
}
