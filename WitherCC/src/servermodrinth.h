#pragma once
#include "importstage.h"
#include "servermodrinthoffer.h"
#include "modpackcatalog.h"
#include "servermrpack.h"

namespace ServerModrinth {
constexpr qint64 Limit=64LL*1024*1024;

inline bool archiveUrl(const QUrl &u,const QString &project,const QString &id,const QString &file) {
    return ModrinthContent::tls(u) && u.host()=="cdn.modrinth.com" && WorldZip::safeName(file) &&
        file.endsWith(".mrpack",Qt::CaseInsensitive) && u.path()=="/data/"+project+"/versions/"+id+"/"+file;
}
inline Offer lookup(const QString &url,const ModpackCatalog::Document &document,ContentTransfer &task) {
    const auto fail=[](const QString &reason){return Offer{reason};};
    const auto ref=ModpackCatalog::link(url);
    if(!ref || ref->version.isEmpty() || !document)
        return fail(QStringLiteral("Вставь ссылку Modrinth на конкретную версию сборки."));
    const auto p=QJsonDocument::fromJson(document(ModpackCatalog::api("project/"+ref->project),1024*1024,task)).object();
    const auto project=p["id"].toString();
    const auto title=ModpackCatalog::label(p["title"],84);
    if(task.cancelled()) return fail(ContentTransfer::cancelMessage());
    if(!ModrinthContent::id(project) || p["project_type"]!="modpack" || title.isEmpty() ||
       (ref->project!=project && p["slug"]!=ref->project))
        return fail(QStringLiteral("Публичная сборка Modrinth не найдена."));
    if(p["server_side"]=="unsupported") return fail(QStringLiteral("Автор пометил эту сборку как клиентскую."));
    const auto v=QJsonDocument::fromJson(document(ModpackCatalog::api("version/"+ref->version),1024*1024,task)).object();
    if(task.cancelled()) return fail(ContentTransfer::cancelMessage());
    if(v["id"]!=ref->version || v["project_id"]!=project || v["status"]!="listed" || v["environment"]=="client_only")
        return fail(QStringLiteral("Точный публичный серверный выпуск не найден."));
    auto games=ModpackCatalog::labels(v["game_versions"],32),loaders=ModpackCatalog::labels(v["loaders"],8);
    if(games.isEmpty() || loaders.isEmpty()) return fail(QStringLiteral("В выпуске не указаны Minecraft и загрузчик."));
    const auto files=v["files"].toArray();
    if(files.isEmpty() || files.size()>64) return fail(QStringLiteral("В выпуске нет проверяемого архива."));
    QList<Offer> options,primary;
    for(const auto &candidate:files){
        const auto row=candidate.toObject();
        const auto name=row["filename"].toString();
        if(!name.endsWith(".mrpack",Qt::CaseInsensitive)) continue;
        const QUrl artifact(row["url"].toString(),QUrl::StrictMode);
        const auto hash=row["hashes"].toObject()["sha512"].toString().toLower();
        const auto size=row["size"].toInteger(-1);
        static const QRegularExpression hex(QStringLiteral(R"(\A[0-9a-f]{128}\z)"));
        if(!archiveUrl(artifact,project,ref->version,name) || !hex.match(hash).hasMatch() || size<22 || size>Limit)
            return fail(QStringLiteral("Файл выпуска не соответствует допустимому адресу, размеру или SHA-512."));
        auto release=ModpackCatalog::label(v["name"],100);
        if(release.isEmpty()) release=ref->version;
        Offer offer{{},url.trimmed(),title,release,ref->version,project,artifact,games,loaders,hash,name,size};
        options.append(offer);
        if(row["primary"].toBool(false)) primary.append(offer);
    }
    const auto &selected=primary.isEmpty()?options:primary;
    if(selected.size()!=1) return fail(QStringLiteral("Для выпуска нельзя однозначно выбрать .mrpack."));
    return selected.first();
}
inline VanillaPrepare::Result install(const Offer &offer,const QString &dest,const QStringList &javaHomes,
                                      const ContentDownload::Source &archiveDownload,const ContentDownload::Source &mods,
                                      ContentTransfer &task) {
    const auto fail=[](const QString &msg){return VanillaPrepare::Result{msg};};
    if(task.cancelled()) return fail(ContentTransfer::cancelMessage());
    const QFileInfo target(dest);
    if(offer.archive.isEmpty() || !archiveDownload || target.exists() || PackFiles::redirected(target) ||
       !PackFiles::plainDirectoryTree(target.absolutePath()))
        return fail(QStringLiteral("Нужны проверенный выпуск и новая папка сервера."));
    ImportStage::Directory buffer(QDir(target.absolutePath()).filePath(".wither-server-archive-XXXXXX"));
    if(!buffer.isValid()) return fail(QStringLiteral("Не удалось создать временную папку."));
    const auto path=buffer.filePath("server.mrpack");
    task.expected=offer.size;task.copied=0;
    const auto receipt=QJsonObject{{"Path",offer.filename},{"Sha512",offer.digest},{"Bytes",offer.size}};
    const auto err=MrpackFiles::fetch(receipt,{offer.archive},buffer.path(),path,archiveDownload,task);
    if(!err.isEmpty()) return fail(err);
    return ServerMrpack::install(path,dest,VanillaPrepare::official(),mods,task,javaHomes,offer.games,offer.loaders);
}
}

