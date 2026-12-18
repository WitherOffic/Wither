#pragma once
#include "contenttransfer.h"
#include <QCoreApplication>
#include <QLocale>
#include <QScopeGuard>
#include <utility>

namespace GamePreparationNotice {
// A synchronous, single-reader document request has no reliable byte total. The
// native/offline document lookup must not go through this network wrapper.
template <typename Read>
auto networkRead(ContentTransfer &work, Read &&read) {
    const bool previous=work.downloading.exchange(true);
    const auto restore=qScopeGuard([&]{work.downloading=previous;});
    return std::forward<Read>(read)();
}
inline bool measured(const ContentTransfer &work) {
    if(work.expected.load()<=0 || work.verifying.load() || work.phase.load()!=ContentTransfer::Copying) return false;
    switch(work.activity.load()) {
    case ContentTransfer::GameMetadata: case ContentTransfer::GameLoader:
    case ContentTransfer::GameVerify: case ContentTransfer::GameFinish:
    case ContentTransfer::GameModCheck: case ContentTransfer::GameLoaderCheck:
    case ContentTransfer::GameInstalledCheck: case ContentTransfer::GameNativeExtract:
    case ContentTransfer::GameLaunchConfig: case ContentTransfer::GameJavaVerify:
    case ContentTransfer::GameJavaExtract: return false;
    default: return true;
    }
}
inline QString text(const ContentTransfer &work, bool preparing, qint64 bytesPerSecond, const QLocale &locale=QLocale(), bool english=false) {
    const auto tr=[english](const char *ru,const char *en){return english?QString::fromUtf8(en):QCoreApplication::translate("VanillaClientControl",ru);};
    const auto phase=work.phase.load();
    if(phase==ContentTransfer::Cancelled) return tr("Отменяем подготовку…","Stopping preparation…");
    if(phase==ContentTransfer::Committing) return tr("Сохраняем файлы для запуска","Saving files for launch");
    if(work.verifying.load()) return tr("Проверяем файлы Minecraft","Checking Minecraft files");
    const auto network=work.downloading.load();
    QString step;
    switch(work.activity.load()) {
    case ContentTransfer::GameMetadata: step=network?tr("Скачиваем данные версии Minecraft","Downloading Minecraft version data"):tr("Читаем данные о версии Minecraft","Reading Minecraft version data"); break;
    case ContentTransfer::GameJava: step=network?tr("Скачиваем Java","Downloading Java"):tr("Подготавливаем Java","Preparing Java"); break;
    case ContentTransfer::GameAssets: step=network?tr("Скачиваем ресурсы Minecraft","Downloading Minecraft assets"):tr("Подготавливаем ресурсы Minecraft","Preparing Minecraft assets"); break;
    case ContentTransfer::GameLibraries: step=network?tr("Скачиваем библиотеки Minecraft","Downloading Minecraft libraries"):tr("Подготавливаем библиотеки Minecraft","Preparing Minecraft libraries"); break;
    case ContentTransfer::GameClient: step=network?tr("Скачиваем файлы игры Minecraft","Downloading Minecraft game files"):tr("Подготавливаем файлы игры Minecraft","Preparing Minecraft game files"); break;
    case ContentTransfer::GameLoader: step=network?tr("Скачиваем файлы загрузчика модов","Downloading mod loader files"):tr("Устанавливаем загрузчик модов","Installing the mod loader"); break;
    case ContentTransfer::GameModCheck: step=tr("Проверяем обязательные файлы сборки","Checking required modpack files"); break;
    case ContentTransfer::GameLoaderCheck: step=network?tr("Скачиваем данные загрузчика модов","Downloading mod loader data"):tr("Проверяем загрузчик модов","Checking the mod loader"); break;
    case ContentTransfer::GameInstalledCheck: step=tr("Проверяем установленные файлы Minecraft","Checking installed Minecraft files"); break;
    case ContentTransfer::GameNativeExtract: step=tr("Распаковываем библиотеки для этой системы","Extracting platform libraries"); break;
    case ContentTransfer::GameLaunchConfig: step=tr("Настраиваем запуск Minecraft","Configuring Minecraft launch"); break;
    case ContentTransfer::GameJavaVerify: step=tr("Проверяем архив Java","Checking the Java archive"); break;
    case ContentTransfer::GameJavaExtract: step=tr("Распаковываем Java","Extracting Java"); break;
    case ContentTransfer::GameVerify: step=tr("Проверяем файлы Minecraft после установки загрузчика","Checking Minecraft files after loader installation"); break;
    case ContentTransfer::GameFinish: step=tr("Сохраняем файлы для запуска","Saving files for launch"); break;
    default: break;
    }
    const auto total=work.expected.load();
    if(!network) return !step.isEmpty() ? step : total>0 ? (preparing?tr("Настраиваем сборку…","Setting up the modpack…"):tr("Готовим запуск…","Preparing to launch…")) : QString{};
    if(step.isEmpty()) step=tr("Скачиваем файлы для запуска Minecraft","Downloading files needed to launch Minecraft");
    // Processed bytes may include cached files; only network bytes contribute to speed.
    if(measured(work)) {
        const auto done=qBound<qint64>(0,work.copied.load(),total);
        step+=tr(" · Обработано %1 из %2"," · Processed %1 of %2").arg(locale.formattedDataSize(done),locale.formattedDataSize(total));
    }
    return measured(work) && bytesPerSecond>0 ? step+tr(" · скачивание: %1/с"," · download: %1/s").arg(locale.formattedDataSize(bytesPerSecond)) : step;
}
}
