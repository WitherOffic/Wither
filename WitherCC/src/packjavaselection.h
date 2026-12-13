#pragma once
#include "localjava.h"
#include "packrestore.h"
#include <QSaveFile>

namespace PackJava {
inline QString path(const QString &instance) { return QDir(instance).filePath("java-selection.json"); }

inline bool validPath(const QString &home) {
    return home.size()<=4096 && PackFiles::plain(home) && QDir::isAbsolutePath(home) && !home.startsWith("//")
        && QDir::fromNativeSeparators(home)==home && QDir::cleanPath(home)==home;
}

inline QVariantMap read(const QString &instance) {
    if(instance.isEmpty() || !PackFiles::plainDirectoryTree(instance)) return {};
    const auto name=path(instance);
    const QFileInfo info(name);
    if(!info.exists() && !PackFiles::redirected(info)) return {};
    const auto fail=[] { return QVariantMap{{"error",QStringLiteral("Настройка Java повреждена или недоступна.")}}; };
    QFile file(name);
    if(!info.isFile() || PackFiles::redirected(info) || !file.open(QIODevice::ReadOnly)) return fail();
    constexpr auto max=32*1024;
    const auto raw=file.read(max+1);
    const auto json=QJsonDocument::fromJson(raw).object();
    const auto home=json["home"].toString();
    if(raw.size()>max || !file.atEnd() || json["version"].toInt()!=1 || !json["home"].isString() ||
        (!home.isEmpty() && !validPath(home))) return fail();
    return home.isEmpty()?QVariantMap{}:QVariantMap{{"folder",QUrl::fromLocalFile(home)},{"path",QDir::toNativeSeparators(home)}};
}

inline QString change(const QString &instance,const QString &version,const QString &loader,const QString &build,const QUrl &folder) {
    if(instance.isEmpty() || !PackFiles::plainDirectoryTree(instance))
        return QStringLiteral("Папка сборки недоступна.");
    const auto lockName=PackRestore::lockPath(instance);
    if(PackFiles::redirected(QFileInfo(lockName))) return QStringLiteral("Папка сборки недоступна.");
    QLockFile lock(lockName);
    if(!lock.tryLock(0)) return QStringLiteral("Сборка занята. Попробуй ещё раз.");
    const auto previous=read(instance);
    if(previous.contains("error")) return previous.value("error").toString();
    QString home;
    if(!folder.isEmpty()) {
        home=QDir::fromNativeSeparators(folder.toLocalFile());
        if(!folder.isLocalFile() || !folder.host().isEmpty() || !validPath(home))
            return QStringLiteral("Выбери обычную локальную папку Java.");
        QString error;
        const auto kind=PackReadiness::loaderKind(loader);
        const auto manifest=PackReadiness::manifestFor(instance,version,kind.isEmpty()?loader:QStringLiteral("Vanilla"),error);
        if(manifest.isEmpty()) return error;
        const auto profile=kind.isEmpty()?PackReadiness::LoaderProfile{}:
            PackReadiness::readLoader(QDir(instance).filePath("game"),kind,version,build);
        if(!kind.isEmpty() && profile.state!=PackReadiness::Match) return profile.notice;
        const auto required=PackReadiness::javaMajor(manifest,profile.data);
        const auto checked=LocalJava::inspect(folder,required);
        if(checked.value("state")!="match") return checked.value("message").toString();
        if(previous.value("folder").toUrl()==folder) return {};
    } else if(!previous.contains("folder")) {
        return {};
    }
    const auto bytes=QJsonDocument(QJsonObject{{"version",1},{"home",home}}).toJson(QJsonDocument::Compact);
    QSaveFile file(path(instance));
    file.setDirectWriteFallback(false);
    if(!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
        return QStringLiteral("Не удалось сохранить настройку Java.");
    return {};
}
}
