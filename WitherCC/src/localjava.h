#pragma once
#include "packreadiness.h"
#include <QUrl>

namespace LocalJava {
inline QString arch16(quint16 id,bool pe) {
    if(id==(pe?0x8664:62)) return "x86_64";
    if(id==(pe?0x014c:3)) return "x86";
    if(id==(pe?0xaa64:183)) return "arm64";
    return {};
}
inline QString machArch(quint32 id) {
    if(id==0x01000007) return "x86_64";
    if(id==0x0100000c) return "arm64";
    if(id==7) return "x86";
    return {};
}
inline QStringList machArchitectures(QIODevice &file) {
    const auto header=file.read(8);
    if(header.size()!=8) return {};
    const auto magic=qFromBigEndian<quint32>(header.constData());
    if(magic==0xcafebabe || magic==0xcafebabf) {
        const auto count=qFromBigEndian<quint32>(header.constData()+4);
        const auto width=magic==0xcafebabf?32:20;
        if(!count || count>16) return {};
        const auto table=file.read(count*width);
        if(table.size()!=count*width) return {};
        QStringList found;
        for(quint32 n=0;n<count;++n) {const auto arch=machArch(qFromBigEndian<quint32>(table.constData()+n*width)); if(!arch.isEmpty()) found.append(arch);}
        return found;
    }
    const auto little=magic==0xcffaedfe || magic==0xcefaedfe;
    if(!little && magic!=0xfeedfacf && magic!=0xfeedface) return {};
    const auto arch=machArch(little?qFromLittleEndian<quint32>(header.constData()+4):qFromBigEndian<quint32>(header.constData()+4));
    return arch.isEmpty()?QStringList{}:QStringList{arch};
}
inline QStringList binary(const QFileInfo &info) {
    if(!info.isFile() || PackFiles::redirected(info) || !PackFiles::plainDirectoryTree(info.absolutePath())) return {};
    QFile file(info.absoluteFilePath());
    if(!file.open(QIODevice::ReadOnly)) return {};
#if defined(Q_OS_WIN)
    const auto dos=file.read(64);
    if(dos.size()!=64 || !dos.startsWith("MZ")) return {};
    const auto at=qFromLittleEndian<quint32>(dos.constData()+0x3c);
    if(at<64 || at>1024*1024 || !file.seek(at)) return {};
    const auto header=file.read(24);
    if(header.size()!=24 || header.first(4)!=QByteArray("PE\0\0",4)) return {};
    const auto arch=arch16(qFromLittleEndian<quint16>(header.constData()+4),true);
    return arch.isEmpty()?QStringList{}:QStringList{arch};
#elif defined(Q_OS_LINUX)
    const auto header=file.read(20);
    if(header.size()!=20 || !header.startsWith("\x7f" "ELF") || (header[5]!=1 && header[5]!=2)) return {};
    const char *cpu=header.constData()+18;
    const auto arch=arch16(header[5]==1?qFromLittleEndian<quint16>(cpu):qFromBigEndian<quint16>(cpu),false);
    return arch.isEmpty()?QStringList{}:QStringList{arch};
#elif defined(Q_OS_MACOS)
    return machArchitectures(file);
#else
    return {};
#endif
}
inline QString executable(const QString &home) {
#ifdef Q_OS_WIN
    return QDir(home).filePath("bin/java.exe");
#else
    return QDir(home).filePath("bin/java");
#endif
}
struct Invocation { QString executable; QStringList arguments; };
inline Invocation gameInvocationForHost(QString java,QStringList args,bool mac,const QString &arch,bool translated=false) {
    const auto flag=MacAppAbi::javaArchFlag(mac,arch,translated);
    if(!flag.isEmpty()) {
        args.prepend(java);
        args.prepend(flag);
        return {QStringLiteral("/usr/bin/arch"),std::move(args)};
    }
    return {std::move(java),std::move(args)};
}
inline Invocation nativeInvocation(QString java,QStringList args) {
    return gameInvocationForHost(std::move(java),std::move(args),PackReadiness::hostOs()=="osx",PackReadiness::gameArchitecture(),PackReadiness::macProcessTranslated());
}
inline QVariantMap inspect(const QUrl &folder,int required) {
    const auto error=[](const QString &message){return QVariantMap{{"state","unavailable"},{"message",message}};};
    auto home=QDir::fromNativeSeparators(folder.toLocalFile());
    if(!folder.isLocalFile() || !folder.host().isEmpty() || !QDir::isAbsolutePath(home) || home.startsWith("//") ||
       !PackFiles::plainDirectoryTree(home)) return error(QStringLiteral("Выбери обычную локальную папку Java."));
#if defined(Q_OS_MACOS)
    const auto inside=QDir(home).filePath("Contents/Home");
    if(PackFiles::plainDirectoryTree(inside)) home=inside;
#endif
    const auto release=QDir(home).filePath("release");
    const QFileInfo metadata(release);
    QFile file(release);
    if(!metadata.isFile() || PackFiles::redirected(metadata) || metadata.size()>32*1024 || !file.open(QIODevice::ReadOnly))
        return error(QStringLiteral("В выбранной папке нет читаемого файла release."));
    const auto raw=file.read(32*1024+1);
    if(raw.size()>32*1024 || !file.atEnd()) return error(QStringLiteral("Файл release слишком большой."));
    QString version;
    bool seen=false;
    for(const auto &line:raw.split('\n')) {
        const auto trimmed=line.trimmed();
        if(!trimmed.startsWith("JAVA_VERSION=")) continue;
        if(seen) return error(QStringLiteral("В файле release несколько записей о версии Java."));
        seen=true;
        const auto value=trimmed.mid(13);
        if(value.size()>2 && value.startsWith('"') && value.endsWith('"'))
            version=QString::fromLatin1(value.sliced(1,value.size()-2));
    }
    static const QRegularExpression format(QStringLiteral("\\A(?:1\\.)?([0-9]{1,3})(?:[._+\\-][a-zA-Z0-9._+\\-]*)?\\z"));
    const auto matched=version.size()<=80?format.match(version):QRegularExpressionMatch{};
    const auto major=matched.hasMatch()?matched.captured(1).toInt():0;
    if(major<1 || major>100) return error(QStringLiteral("Не удалось определить Java из файла release."));
    const auto java=executable(home);
    const QFileInfo executableInfo(java);
#ifdef Q_OS_LINUX
    if(!executableInfo.isExecutable()) return error(QStringLiteral("У файла Java нет разрешения на запуск."));
#endif
    const auto candidates=binary(executableInfo);
    if(candidates.isEmpty()) return error(QStringLiteral("Не удалось проверить исполняемый файл Java для этой системы."));
    const auto host=PackReadiness::gameArchitecture();
    const auto detail=QStringLiteral("Java %1 · %2.").arg(version,candidates.join(", "));
    if(host.isEmpty() || !candidates.contains(host))
        return {{"state","architecture"},{"message",detail+QStringLiteral(" Архитектура отличается от Wither.")}};
    if(required<=0 || required>100) return {{"state","unknown"},{"message",detail+QStringLiteral(" Требование сборки неизвестно.")}};
    if(major<required) return {{"state","older"},{"message",detail+QStringLiteral(" Нужна Java %1.").arg(required)}};
    if(major>required) return {{"state","newer"},{"message",detail+QStringLiteral(" Манифест требует Java %1. Совместимость с более новой не подтверждена.").arg(required)}};
    return {{"state","match"},{"executable",java},{"message",detail+QStringLiteral(" Версия и архитектура совпали. Java не запускалась.")}};
}
}
