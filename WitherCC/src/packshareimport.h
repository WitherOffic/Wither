#pragma once
#include "packsharezip.h"
#include <QBuffer>
#include "importstage.h"
#include <memory>
#include <limits>

namespace PackShareImport {
struct Prepared {
    QString error;
    std::shared_ptr<ImportStage::Directory> stage;
    QString name,game,loader,build;
    QString format;
    int pending=0;
    int embedded=0;
    QByteArray fingerprint;
    bool officialModrinthDownloads=false;
    QStringList unresolvedMods, versionConflicts;
};
inline bool directoryMove(const QString &source,const QString &target) {
    if(!PackFiles::plainDirectoryTree(source) || !PackFiles::plainDirectoryTree(QFileInfo(target).absolutePath())) return false;
    const QFileInfo targetInfo(target);
    if(targetInfo.exists() || PackFiles::redirected(targetInfo)) return false;
#ifdef Q_OS_WIN
    return MoveFileExW(QDir::toNativeSeparators(source).toStdWString().c_str(),
        QDir::toNativeSeparators(target).toStdWString().c_str(),0);
#else
    return QDir().rename(source,target);
#endif
}
inline bool payloadPath(const QString &path,bool directory) {
    const auto parts=path.split('/');
    return !parts.isEmpty() && (directory || parts.size()>1) &&
        PackShareZip::folders().contains(parts.first(),Qt::CaseInsensitive) &&
        std::none_of(parts.cbegin(),parts.cend(),[](const auto &part){return PackShareZip::privateName(part);});
}
inline Prepared read(const QString &root,const QString &path,const QString &rename,const QSet<QString> &existing,ContentTransfer &meter,bool preview=false) {
    const auto fail=[](const QString &e){return Prepared{e};};
    const auto cancelled=QStringLiteral("Импорт ZIP отменён. Сборка не добавлена.");
    const auto invalid=QStringLiteral("Нужен целый ZIP сборки Wither с манифестом и списком файлов (формат 3).");
    const auto badInventory=QStringLiteral("Список файлов ZIP не совпадает с содержимым архива.");
    const auto storage=QStringLiteral("Не удалось распаковать ZIP в библиотеку Wither.");
    if(meter.cancelled()) return fail(cancelled);
    const QFileInfo info(path);
    QFile file(path);
    if(!info.isAbsolute() || !info.isFile() || PackFiles::redirected(info) ||
       !PackFiles::plainDirectoryTree(info.absolutePath()) || !file.open(QIODevice::ReadOnly)) return fail(invalid);
    const auto sourceSize=info.size();
    const auto sourceWritten=info.lastModified();
    WorldZip::Layout layout;
    if(!WorldZip::inspect(file,layout,meter,false)) return fail(meter.cancelled()?cancelled:invalid);
    const WorldZip::Entry *manifest=nullptr,*inventory=nullptr;
    qint64 expected=0;
    for(const auto &entry:layout.entries) {
        if(meter.cancelled()) return fail(cancelled);
        if(!entry.directory && entry.path=="wither-share.json") manifest=&entry;
        else if(!entry.directory && entry.path=="wither-files.json") inventory=&entry;
        else {
            if(!payloadPath(entry.path,entry.directory))
                return fail(QStringLiteral("В ZIP есть файлы, не относящиеся к передаваемой сборке."));
            expected+=entry.size;
        }
    }
    const auto metadata=[&](const WorldZip::Entry *entry,quint32 max) {
        QByteArray data;
        QBuffer buf(&data);
        qint64 written=0;
        if(!entry || !entry->size || entry->size>max || !buf.open(QIODevice::WriteOnly) ||
           !WorldZip::extract(file,buf,*entry,meter,written)) return QJsonDocument{};
        meter.copied.store(0);
        return QJsonDocument::fromJson(data);
    };
    const auto doc=metadata(manifest,16*1024);
    if(!doc.isObject()) return fail(meter.cancelled()?cancelled:invalid);
    const auto m=doc.object();
    const auto name=m.value("Name").toString(), game=m.value("Minecraft").toString(),
               loader=m.value("Loader").toString(), build=m.value("LoaderVersion").toString();
    if(m.value("Format").toInt()!=3 || !(m.value("Source").isNull() || m.value("Source").isUndefined()) ||
       !PackFiles::validManifestFields(name,game,loader,build)) return fail(invalid);
    const auto versions=PackShareZip::validateVersions(game,loader,build);
    if(!versions.isEmpty()) return fail(versions);
    const auto title=rename.isEmpty()?name.simplified():rename;
    if(existing.contains(WorldZip::portableKey(title)))
        return fail(QStringLiteral("Сборка с таким названием уже есть. Укажи другое название."));
    const auto index=metadata(inventory,32*1024*1024);
    if(!index.isArray()) return fail(meter.cancelled()?cancelled:badInventory);
    const auto rows=index.array();
    if(rows.size()>PackShareZip::maxFiles) return fail(badInventory);
    struct Row { quint32 size; QString sha, path; };
    QHash<QString,Row> listed;
    static const QRegularExpression hex(QStringLiteral("\\A[0-9a-fA-F]{64}\\z"));
    for(const auto &r:rows) {
        if(meter.cancelled()) return fail(cancelled);
        const auto row=r.toObject();
        auto rel=row.value("Path").toString();
        rel.replace('\\','/');
        const auto size=row.value("Size").toInteger(-1);
        const auto sha=row.value("Sha256").toString();
        const auto key=WorldZip::portableKey(rel);
        if(rel.size()>800 || listed.contains(key) || !payloadPath(rel,false) ||
           size<0 || size>WorldZip::ByteLimit || size>std::numeric_limits<quint32>::max() || !hex.match(sha).hasMatch()) return fail(badInventory);
        listed.insert(key,{quint32(size),sha,rel});
    }
    if(preview) return {{},{},name.simplified(),game,loader,loader=="Vanilla"?QString{}:build,{},0,int(rows.size())};
    meter.expected=expected;
    meter.copied=0;
    if(!PackFiles::plainDirectoryTree(root)) return fail(storage);
    const auto instances=QDir(root).filePath("instances");
    if((!QFileInfo::exists(instances) && !QDir(root).mkdir("instances") && !QFileInfo(instances).isDir()) ||
       !PackFiles::plainDirectoryTree(instances)) return fail(storage);
    const QStorageInfo disk(instances);
    if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<expected+16*1024*1024)
        return fail(QStringLiteral("На диске недостаточно места для импорта ZIP."));
    auto stage=std::make_shared<ImportStage::Directory>(QDir(instances).filePath(".withercc-import-XXXXXX"));
    if(!stage->isValid() || !QDir(stage->path()).mkpath("instance/game")) return fail(storage);
    const QDir output(stage->filePath("instance/game"));
    qint64 written=0;
    for(const auto &e:layout.entries) {
        if(meter.cancelled()) return fail(cancelled);
        if(e.path=="wither-share.json" || e.path=="wither-files.json") continue;
        if(e.directory) { if(!output.mkpath(e.path)) return fail(storage); continue; }
        const auto key=WorldZip::portableKey(e.path);
        const auto found=listed.find(key);
        if(found==listed.end() || found->size!=e.size || found->path!=e.path) return fail(badInventory);
        const auto target=output.filePath(e.path);
        QFile dest(target);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if(!output.mkpath(QFileInfo(target).absolutePath()) || !dest.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return fail(storage);
        if(!WorldZip::extractFile(file,dest,e,meter,written,&hash) ||
           QString::fromLatin1(hash.result().toHex()).compare(found->sha,Qt::CaseInsensitive)!=0)
            return fail(meter.cancelled()?cancelled:QStringLiteral("Файл в ZIP не прошёл проверку целостности."));
        listed.erase(found);
    }
    if(!listed.isEmpty()) return fail(badInventory);
    const QFileInfo after(path);
    if(after.size()!=sourceSize || after.lastModified()!=sourceWritten || PackFiles::redirected(after))
        return fail(QStringLiteral("ZIP изменился во время чтения. Выбери его заново."));
    return {{},stage,name.simplified(),game,loader,loader=="Vanilla"?QString{}:build};
}
}
