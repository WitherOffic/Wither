#pragma once
#include "packexternalimport.h"

namespace PinnedModpack {
using Document=std::function<QByteArray(const QUrl &,qint64,ContentTransfer &)>;
inline PackShareImport::Prepared prepare(const QString &root,const QString &label,const QSet<QString> &existing,
                                        const QJsonObject &pin,const QVariantMap &invite,ContentTransfer &task,
                                        const Document &document,const ContentDownload::Source &download,bool catalogue=false) {
    const auto fail=[](const QString &message){return PackShareImport::Prepared{message};};
    if(!PackFiles::validSource(pin) || !document || !download || !PackFiles::plainDirectoryTree(root) || task.cancelled())
        return fail(QStringLiteral("Точный выпуск сборки недоступен."));
    const auto project=pin["Project"].toString(), version=pin["Version"].toString(), digest=pin["Sha512"].toString().toLower();
    const auto url=QUrl("https://api.modrinth.com/v2/version/"+version);
    const auto raw=document(url,1024*1024,task);
    const auto meta=QJsonDocument::fromJson(raw).object();
    const auto files=meta["files"].toArray();
    const auto game=invite.value("game").toString(), loader=invite.value("loader").toString(),build=invite.value("build").toString();
    if(task.cancelled() || raw.size()>1024*1024 || meta["id"]!=version || meta["project_id"]!=project ||
       (catalogue ? (meta["status"]!="listed" || (!game.isEmpty() && meta["version_type"]!="release")) :
                   (!meta["game_versions"].toArray().contains(game) ||
                    !meta["loaders"].toArray().contains(loader.toLower()))) ||
       files.isEmpty() || files.size()>64) return fail(QStringLiteral("Метаданные выбранного выпуска Modrinth изменились."));
    QUrl chosen;
    qint64 size=-1;
    const auto prefix="/data/"+project+"/versions/"+version+"/";
    for(const auto &item:files) {
        const auto row=item.toObject();
        if(row["hashes"].toObject()["sha512"].toString().toLower()!=digest) continue;
        const QUrl candidate(row["url"].toString(),QUrl::StrictMode);
        const auto filename=row["filename"].toString();
        const auto bytes=row["size"].toInteger(-1);
        if(!chosen.isEmpty() || !MrpackFiles::allowedUrl(candidate) || candidate.host()!="cdn.modrinth.com" ||
           candidate.hasQuery() || !WorldZip::safeName(filename) || !filename.endsWith(".mrpack",Qt::CaseInsensitive) ||
           candidate.path()!=prefix+filename || bytes<22 || bytes>64LL*1024*1024)
            return fail(QStringLiteral("Неоднозначный или неожиданный архив выпуска Modrinth."));
        chosen=candidate;size=bytes;
    }
    if(chosen.isEmpty()) return fail(QStringLiteral("Архив с нужной SHA-512 в выпуске Modrinth не найден."));
    ImportStage::Directory buffer(QDir(root).filePath(".wither-invite-XXXXXX"));
    if(!buffer.isValid()) return fail(QStringLiteral("Не удалось создать временную папку."));
    const auto path=buffer.filePath("release.mrpack");
    QFile output(path);
    if(!output.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return fail(QStringLiteral("Не удалось создать временный архив."));
    task.expected=size;task.copied=0;task.downloading=true;
    ContentDownload::Sink sink(output,task,size);
    const bool downloaded=download(chosen,size,sink,task) && !sink.failed && output.flush() && output.size()==size;
    output.close();task.downloading=false;
    if(!downloaded || task.cancelled() || !output.open(QIODevice::ReadOnly))
        return fail(task.cancelled()?ContentTransfer::cancelMessage():QStringLiteral("Не удалось скачать точный выпуск Modrinth."));
    QCryptographicHash sha512(QCryptographicHash::Sha512),sha256(QCryptographicHash::Sha256);
    while(!output.atEnd()) {
        if(task.cancelled()) return fail(ContentTransfer::cancelMessage());
        const auto block=output.read(256*1024);
        if(block.isEmpty()) return fail(QStringLiteral("Не удалось прочитать архив."));
        sha512.addData(block);sha256.addData(block);
    }
    output.close();
    if(sha512.result().toHex()!=digest.toLatin1()) return fail(QStringLiteral("Скачанный архив не прошёл проверку SHA-512."));
    const auto fingerprint=sha256.result().toHex();
    const auto preview=PackExternalImport::read(root,path,label,existing,task,1,true,fingerprint,download);
    if(!preview.error.isEmpty()) return preview;
    if(catalogue ? (!meta["game_versions"].toArray().contains(preview.game) ||
                    !meta["loaders"].toArray().contains(preview.loader.toLower()) ||
                    (!game.isEmpty() && preview.game!=game) || (!loader.isEmpty() && preview.loader!=loader)) :
                   (preview.game!=game || preview.loader!=loader || preview.build!=build))
        return fail(QStringLiteral("Minecraft или загрузчик в архиве не совпадает с выпуском Modrinth."));
    auto installed=PackExternalImport::read(root,path,label,existing,task,1,false,fingerprint,download);
    if(installed.error.isEmpty() && (installed.pending || installed.game!=preview.game ||
       installed.loader!=preview.loader || installed.build!=preview.build))
        return fail(QStringLiteral("Не все обязательные файлы выпуска проверены."));
    return installed;
}
} // namespace PinnedModpack
