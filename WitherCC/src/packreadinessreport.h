#pragma once
#include "packreadiness.h"
#include <QDateTime>

namespace PackReadinessReport {
inline QString render(const QVariantMap &result,const QString &version,const QString &loader) {
    const auto rows=result.value("rows").toList();
    if(rows.isEmpty()) return {};
    static const QRegularExpression safeTag(QStringLiteral("\\A[A-Za-z0-9_.+\\-]{1,80}\\z"));
    static const QRegularExpression platform(QStringLiteral("\\A(?:windows|osx|linux) (?:x86|x86_64|arm64)\\z"));
    const auto name=[](const QString &row) {
        static const QHash<QString,QString> labels{
            {"client",QStringLiteral("Клиентский JAR")},{"libraries",QStringLiteral("Библиотеки Minecraft")},
            {"index",QStringLiteral("Индекс ресурсов")},{"assets",QStringLiteral("Объекты ресурсов")},
            {"natives",QStringLiteral("Нативные архивы")},{"loaderProfile",QStringLiteral("Профиль загрузчика")},
            {"loaderChecked",QStringLiteral("Библиотеки загрузчика, контрольные суммы")},
            {"loaderPresent",QStringLiteral("Библиотеки загрузчика, только наличие")},
            {"loaderClient",QStringLiteral("Изменённый клиент, только наличие")}};
        return labels.value(row);
    };
    QStringList lines{QStringLiteral("Wither — проверка файлов игры"),
        QStringLiteral("Снимок: %1").arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODate))};
    if(safeTag.match(version).hasMatch()) lines.append(QStringLiteral("Minecraft: %1").arg(version));
    if(safeTag.match(loader).hasMatch()) lines.append(QStringLiteral("Загрузчик: %1").arg(loader));
    const auto os=result.value("platform").toString();
    if(platform.match(os).hasMatch()) lines.append(QStringLiteral("Платформа: %1").arg(os));
    const auto java=result.value("java").toInt();
    if(java>=1 && java<=100) lines.append(QStringLiteral("Требование манифеста: Java %1").arg(java));
    lines.append(QString());
    for(const auto &value:rows) {
        const auto row=value.toMap();
        const auto key=row.value("key").toString(), caption=name(key);
        if(caption.isEmpty()) continue;
        const auto number=[&](const QString &field){return std::max(0,row.value(field).toInt());};
        const auto prefix=key=="loaderPresent" || key=="loaderClient"?QStringLiteral("найдено"):QStringLiteral("совпало");
        lines.append(QStringLiteral("%1: %2 %3; нет %4; ошибки %5; пропущено %6.")
                     .arg(caption,prefix).arg(number("matched")).arg(number("missing")).arg(number("bad")).arg(number("skipped")));
    }
    const auto issues=result.value("issues").toList();
    if(!issues.isEmpty()) lines.append({QString{},QStringLiteral("Проблемные файлы (относительно папки игры):")});
    for(const auto &value:issues) {
        const auto row=value.toMap();
        const auto path=row.value("path").toString();
        if(!PackReadiness::safeRelative(path) ||
           !(path.startsWith("versions/") || path.startsWith("libraries/") || path.startsWith("assets/"))) continue;
        lines.append((row.value("state")==QStringLiteral("Нет файла")?QStringLiteral("Нет: "):QStringLiteral("Ошибка: "))+path);
    }
    const auto omitted=result.value("omitted").toInt();
    if(omitted>0) lines.append(QStringLiteral("Не показано строк: %1.").arg(omitted));
    lines.append({QString{},
        QStringLiteral("Снимок локальной проверки; ничего не скачано и не запущено."),
        QStringLiteral("Файлы без контрольных сумм проверены только на наличие; пропущенные правила не подтверждены.")});
    return lines.join('\n')+'\n';
}

inline QString save(const QUrl &url,const QString &content) {
    const auto raw=QDir::fromNativeSeparators(url.toLocalFile());
    const QFileInfo target(raw);
    const auto choose=QStringLiteral("Выбери новый локальный файл .txt.");
    if(content.isEmpty() || !url.isLocalFile() || !url.host().isEmpty() || !target.isAbsolute() || raw.startsWith("//") ||
       !WorldZip::safeName(target.fileName()) || !target.fileName().endsWith(".txt",Qt::CaseInsensitive) ||
       !PackFiles::plainDirectoryTree(target.absolutePath())) return choose;
    const auto occupied=QStringLiteral("Файл уже есть. Отчёт его не перезаписал.");
    if(target.exists() || PackFiles::redirected(target)) return occupied;
    const auto bytes=content.toUtf8();
    if(bytes.size()>128*1024) return choose;
    const auto failed=QStringLiteral("Не удалось сохранить отчёт.");
    QString staged;
    const auto cleanup=qScopeGuard([&]{if(!staged.isEmpty()) QFile::remove(staged);});
    {
        QTemporaryFile output(QDir(target.absolutePath()).filePath(".withercc-report-XXXXXX"));
        if(!output.open() || output.write(bytes)!=bytes.size() || !output.flush()) return failed;
        staged=output.fileName();
        output.setAutoRemove(false);
    }
    if(!PackFiles::plainDirectoryTree(target.absolutePath())) return failed;
    return PackFiles::publishNewLocalFile(staged,target.absoluteFilePath())?QString{}:QFileInfo::exists(target.absoluteFilePath())?occupied:failed;
}
}
