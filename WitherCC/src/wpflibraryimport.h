#pragma once
#include "packclone.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

namespace WpfLibraryImport {
struct Pack { QString id,name,game,loader,build,source; int memory=2048; };
struct Preview { QString error; QVector<Pack> rows; QByteArray token; int skipped=0; int unavailable=0; };
inline QByteArray boundedFile(const QString &path,qint64 max) {
    const QFileInfo info(path);
    QFile file(path);
    if(!info.isFile() || PackFiles::redirected(info) || !PackFiles::plainDirectoryTree(info.absolutePath()) ||
       info.size()<2 || info.size()>max || !file.open(QIODevice::ReadOnly)) return {};
    const auto bytes=file.read(max+1);
    return bytes.size()==info.size() && file.atEnd()?bytes:QByteArray{};
}
inline Preview inspect(const QString &home,const QSet<QString> &existing) {
    const auto fail=[] {return Preview{QStringLiteral("Не удалось прочитать библиотеку WPF. Выбери папку со старым Wither.")};};
    if(home.isEmpty() || !QDir::isAbsolutePath(home) || !PackFiles::plainDirectoryTree(home)) return fail();
    const QDir root(QDir(home).filePath("data/game"));
    const auto bytes=boundedFile(root.filePath("instances.json"),OwnedPackCatalog::limit);
    const auto doc=QJsonDocument::fromJson(bytes);
    if(!doc.isArray() || doc.array().size()>5000) return fail();
    Preview result;
    QCryptographicHash sha(QCryptographicHash::Sha256);
    sha.addData(bytes);
    QSet<QString> ids,folders;
    const auto rows=doc.array();
    for(const auto &value:rows) {
        const auto row=value.toObject();
        const auto uid=QUuid::fromString(row["Id"].toString());
        if(uid.isNull()) return fail();
        const auto id=uid.toString(QUuid::WithoutBraces);
        const auto folder=row["Folder"].isNull() || row["Folder"].isUndefined()?uid.toString(QUuid::Id128):row["Folder"].toString();
        const auto key=WorldZip::portableKey(folder);
        if(folder.size()>90 || !WorldZip::safeName(folder) || ids.contains(id) || folders.contains(key)) return fail();
        ids.insert(id);folders.insert(key);
        if(existing.contains(id)) {++result.skipped;continue;}
        const QDir slot(root.filePath("instances/"+folder));
        const auto game=slot.filePath("game");
        const auto name=row["Name"].toString().simplified(), version=row["Minecraft"].toString(),loader=row["Loader"].toString();
        auto build=row["LoaderVersion"].toString();
        const QFileInfo transaction(slot.filePath("package-transaction.json")),package(slot.filePath("package.json"));
        if(!PackFiles::plainDirectoryTree(game) || transaction.exists() || PackFiles::redirected(transaction) || PackFiles::redirected(package)) {
            ++result.skipped;++result.unavailable;continue;
        }
        if(package.exists()) {
            const auto payload=boundedFile(package.absoluteFilePath(),128*1024);
            const auto current=QJsonDocument::fromJson(payload).object().value("Current").toObject();
            if(current.isEmpty()) {++result.skipped;++result.unavailable;continue;}
            sha.addData(payload);
            if(current["Build"].isString()) build=current["Build"].toString();
        }
        if(loader=="Vanilla") build.clear();
        if(!PackFiles::validManifestFields(name,version,loader,build) || !PackShareZip::validateVersions(version,loader,build).isEmpty()) {
            ++result.skipped;++result.unavailable;continue;
        }
        const int mem=qBound(512,row["MemoryMiB"].toInt(2048),32768);
        result.rows.append({id,name,version,loader,build,game,mem-mem%512});
        sha.addData(id.toUtf8());
    }
    result.token=sha.result().toHex();
    return result;
}
struct Ready { QString error; QVector<PackClone::Stage> packs; };
inline Ready copy(const QString &root,const QString &home,const Preview &plan,const QSet<QString> &ids,ContentTransfer &transfer) {
    const auto fail=[](const QString &why){return Ready{why,{}};};
    if(transfer.cancelled()) return fail(PackClone::cancelled());
    if(inspect(home,ids).token!=plan.token) return fail(QStringLiteral("Библиотека WPF изменилась. Открой перенос заново."));
    Ready result;
    int index=0;
    for(const auto &p:plan.rows) {
        transfer.expected=0;
        transfer.copied=0;
        transfer.scannedFiles=0;
        transfer.verifiedFiles=0;
        transfer.verifying=false;
        transfer.migrationPack=++index;
        const auto staged=PackClone::prepareGame(root,p.id,true,transfer,p.source);
        if(!staged.directory || !staged.error.isEmpty()) return fail(staged.error);
        result.packs.append(staged);
    }
    if(transfer.cancelled()) return fail(PackClone::cancelled());
    if(inspect(home,ids).token!=plan.token) return fail(QStringLiteral("Библиотека WPF изменилась. Открой перенос заново."));
    return result;
}
}
