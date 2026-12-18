#pragma once
#include "packfiles.h"
#include <QDateTime>
#include <QLocale>
#include <QLockFile>
#include <QSaveFile>
#include <QVariantMap>

namespace PackHistory {
constexpr int limit=120;
constexpr qint64 byteLimit=32768;
struct Event { const char *key; const char *title; int group; };
inline const Event *find(const QString &key) {
    static const Event events[]={
        {"created","Сборка добавлена в библиотеку",1},
        {"manifest-in","Импортирован манифест .with",1},
        {"share-in","Импортирован ZIP Wither",1},
        {"external-in","Импортированы вложенные файлы сборки",1},
        {"manifest-out","Сохранён манифест .with",1},
        {"share-out","Сохранён ZIP для передачи",1},
        {"clone-new","Создана отдельная копия сборки",1},
        {"clone-source","Создан клон этой сборки",1},
        {"settings","Изменены настройки сборки",1},
        {"cover","Изменена обложка",1},
        {"compare","Завершено сравнение сборок",1},
        {"mod-enabled","Мод включён",2},
        {"mod-disabled","Мод отключён",2},
        {"mods-in","Добавлен мод",2},
        {"mods-updated","Обновлены моды",2},
        {"mods-restored","Восстановлены предыдущие версии модов",2},
        {"mods-removed","Моды перенесены в резервную копию",2},
        {"mods-returned","Моды возвращены из резервной копии",2},
        {"pending-verified","Добавлен проверенный файл Modrinth",2},
        {"game-options","Сохранены настройки Minecraft",1},
        {"restored-options","Восстановлены настройки Minecraft из копии",1},
        {"shader-options","Сохранены настройки шейдеров",2},
        {"active-resources","Сохранён список активных ресурспаков",2},
        {"pending-repaired","Заменён файл Modrinth с сохранением прежнего",2},
        {"pending-rollback","Восстановлен прежний файл Modrinth",2},
        {"resources-in","Добавлен ресурспак",2},
        {"shaders-in","Добавлен шейдерпак",2},
        {"world-in","Добавлен мир",2},
        {"content-archive","Файлы перенесены в архив сборки",2},
        {"content-recover","Файлы возвращены из архива сборки",2},
        {"backup-manual","Создана ручная резервная копия",3},
        {"backup-daily","Создана ежедневная резервная копия",3},
        {"backup-verified","Проверена целостность ZIP",3},
        {"backup-restore","Файлы восстановлены из резервной копии",3}
    };
    for(const auto &event:events) if(key==QLatin1StringView(event.key)) return &event;
    return nullptr;
}
inline QString folder(const QString &root,bool create) {
    if(!PackFiles::plainDirectoryTree(root)) return {};
    const auto path=QDir(root).filePath("pack-history");
    if(PackFiles::redirected(QFileInfo(path)) || (create && !QDir().mkpath(path))) return {};
    return PackFiles::plainDirectoryTree(path)?path:QString{};
}
inline bool read(const QString &path,QJsonArray &rows) {
    rows=QJsonArray{};
    const QFileInfo info(path);
    if(PackFiles::redirected(info)) return false;
    if(!info.exists()) return true;
    QFile file(path);
    if(!info.isFile() || !file.open(QIODevice::ReadOnly) || file.size()>byteLimit) return false;
    const auto bytes=file.read(byteLimit+1);
    if(bytes.size()>byteLimit) return false;
    const auto parsed=QJsonDocument::fromJson(bytes).object();
    const auto value=parsed.value("Entries");
    if(parsed.value("Format").toInt()!=1 || !value.isArray() || value.toArray().size()>limit) return false;
    for(const auto &row:value.toArray()) {
        const auto obj=row.toObject();
        const auto key=obj.value("Event").toString();
        if(obj.size()!=2 || !find(key) ||
           !QDateTime::fromString(obj.value("Utc").toString(),Qt::ISODateWithMs).isValid()) return false;
        rows.append(obj);
    }
    return true;
}
inline bool append(const QString &root,const QString &id,const QString &key,
                   const QDateTime &now=QDateTime::currentDateTimeUtc()) {
    if(!PackFiles::isCanonicalId(id) || !now.isValid() || !find(key)) return false;
    const auto dir=folder(root,true);
    if(dir.isEmpty()) return false;
    const auto path=QDir(dir).filePath(id+".json");
    const auto lockfile=path+".lock";
    if(PackFiles::redirected(QFileInfo(lockfile))) return false;
    QLockFile lock(lockfile);
    if(!lock.tryLock(0)) return false;
    QJsonArray rows;
    if(!read(path,rows)) return false;
    if(rows.size()>=limit) rows.removeFirst();
    rows.append(QJsonObject{{"Event",key},{"Utc",now.toUTC().toString(Qt::ISODateWithMs)}});
    const auto data=QJsonDocument(QJsonObject{{"Format",1},{"Entries",rows}}).toJson(QJsonDocument::Compact);
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data)==data.size() && file.commit();
}
inline QVariantMap display(const QString &root,const QString &id) {
    if(!PackFiles::isCanonicalId(id)) return {{"available",false}};
    const auto dir=folder(root,false);
    if(dir.isEmpty()) {
        const QFileInfo raw(QDir(root).filePath("pack-history"));
        return {{"available",!raw.exists() && !PackFiles::redirected(raw)},{"rows",QVariantList{}}};
    }
    QJsonArray entries;
    if(!read(QDir(dir).filePath(id+".json"),entries)) return {{"available",false}};
    QVariantList result;
    for(qsizetype i=entries.size();i>0;--i) {
        const auto row=entries.at(i-1).toObject();
        const auto key=row["Event"].toString();
        const auto *event=find(key);
        const auto when=QDateTime::fromString(row["Utc"].toString(),Qt::ISODateWithMs).toLocalTime();
        result.append(QVariantMap{{"key",key},{"label",QString::fromUtf8(event->title)},{"group",event->group},
            {"time",QLocale().toString(when,QLocale::ShortFormat)}});
    }
    return {{"available",true},{"rows",result}};
}
}
