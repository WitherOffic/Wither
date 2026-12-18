#pragma once
#include "contenttransfer.h"
#include <QCoreApplication>
#include <QLocale>

namespace ArchiveTransferNotice {
inline QString step(const ContentTransfer &t,bool english) {
    const auto tr=[english](const char *ru,const char *en){return english?QString::fromUtf8(en):QCoreApplication::translate("Library",ru);};
    if(t.cancelled()) return tr("Отменяем импорт","Cancelling import");
    if(t.phase.load()==ContentTransfer::Committing) return tr("Сохраняем сборку в библиотеку","Saving the modpack to your library");
    if(t.verifying.load()) return tr("Проверяем файлы сборки","Checking modpack files");
    if(t.downloading.load()) return tr("Скачиваем файлы сборки","Downloading modpack files");
    switch(t.activity.load()) {
    case ContentTransfer::PackFolder: return tr("Копируем файлы сборки","Copying modpack files");
    case ContentTransfer::PackArchive:
        return t.expected.load()>0?tr("Распаковываем файлы сборки","Extracting modpack files"):
                                  tr("Читаем содержимое архива","Reading the archive");
    case ContentTransfer::PackCatalogue: return tr("Читаем данные сборки из каталога","Reading modpack data from the catalogue");
    default: return tr("Подготавливаем импорт","Preparing import");
    }
}
inline QString progress(qint64 done,qint64 total,const QLocale &locale,bool english) {
    if(total<=0) return {};
    return (english?QStringLiteral("Processed %1 of %2"):QStringLiteral("Обработано %1 из %2"))
        .arg(locale.formattedDataSize(qBound<qint64>(0,done,total)),locale.formattedDataSize(total));
}
}
