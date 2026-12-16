#pragma once
#include "packfiles.h"
#include <QCoreApplication>

namespace ClientCrashAdvice {
enum class Kind { None, Heap, NativeMemory, Modules, Dependencies, Graphics };
inline Kind classify(QByteArray line) {
    line=line.trimmed().toLower();
    if(line.contains("[chat]") || line.contains("/info]") || line.contains("/debug]") || line.contains("/trace]")) return Kind::None;
    const auto contains=[&](const char *needle){return line.contains(needle);};
    if(contains("java.lang.outofmemoryerror: java heap space") ||
       contains("java.lang.outofmemoryerror: gc overhead limit exceeded")) return Kind::Heap;
    if(line.startsWith("could not reserve enough space") || contains("error occurred during initialization of vm") && contains("could not reserve enough space") ||
       contains("native memory allocation") && contains("failed")) return Kind::NativeMemory;
    if(contains("java.lang.module.resolutionexception:") && (contains("export package") || contains("exports package"))) return Kind::Modules;
    const bool diagnostic=line.startsWith("missing ") || contains("/error]") || contains("/fatal]") ||
        contains("modloadingexception:") || contains("loadingfailedexception:");
    if(diagnostic && (contains("missing mandatory dependencies") || contains("missing or unsupported mandatory dependencies"))) return Kind::Dependencies;
    if((line.startsWith("glfw error") || line.startsWith("failed to create gl context") || diagnostic || contains("exception:")) &&
       (contains("glfw error") || contains("failed to create gl context"))) return Kind::Graphics;
    return Kind::None;
}
inline QByteArray marker(Kind value) {
    return value==Kind::None ? QByteArray{} : "Wither crash diagnosis: "+QByteArray::number(int(value));
}
inline QString advice(Kind value) {
    auto tr=[](const char *text){return QCoreApplication::translate("ClientCrashAdvice",text);};
    switch(value) {
    case Kind::Heap: return tr("Java не хватило памяти. Увеличь объём памяти для этой сборки, не превышая лимит системы.");
    case Kind::NativeMemory: return tr("Java не удалось зарезервировать память. Закрой другие программы или уменьши объём памяти для сборки.");
    case Kind::Modules: return tr("Два модуля Java конфликтуют. Посмотри первую строку ResolutionException в журнале.");
    case Kind::Dependencies: return tr("Не найден обязательный мод или его версия несовместима. Имя мода и нужная версия указаны в журнале.");
    case Kind::Graphics: return tr("Minecraft не запустил графику. Проверь драйвер OpenGL и выбранную видеокарту.");
    default: return {};
    }
}
inline QString adviceFromJournal(const QString &path) {
    const QFileInfo info(path);
    if(!info.isFile() || !info.fileName().startsWith("client-") || !info.fileName().endsWith(".log") ||
       info.dir().dirName()!="wither-journals" || PackFiles::redirected(info) ||
       !PackFiles::plainDirectoryTree(info.absolutePath())) return {};
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly) || !file.seek(qMax<qint64>(0,file.size()-192*1024))) return {};
    // Only the final logger-authored marker can be consumed; child lines occur before the exit marker.
    const auto tail=file.read(192*1024).trimmed();
    const auto end=tail.lastIndexOf('\n');
    if(end<0 || !tail.mid(end+1).startsWith("Minecraft exit: ")) return {};
    const auto start=tail.lastIndexOf('\n',end-1);
    const auto line=tail.mid(start+1,end-start-1);
    for(int k=int(Kind::Heap); k<=int(Kind::Graphics); ++k) if(line==marker(Kind(k))) return advice(Kind(k));
    return {};
}
}