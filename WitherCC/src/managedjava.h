#pragma once
#include "localjava.h"
#include "witherhttp.h"
#include <QElapsedTimer>
#include <QJsonArray>
#include <QLockFile>
#include <QProcess>
#include <QStorageInfo>
#include <QTemporaryDir>

namespace ManagedJava {
inline QString find(const QStringList &homes,int major) {
    for(const auto &home:homes) {
        const auto candidate=LocalJava::inspect(QUrl::fromLocalFile(home),major);
        if(candidate["state"]=="match") return candidate["executable"].toString();
    }
    return {};
}
inline QStringList appendHomes(QStringList homes,const QString &cache,int major) {
    if(!cache.isEmpty() && PackFiles::plainDirectoryTree(cache)) {
        const auto key=QString::number(major)+"-"+PackReadiness::gameArchitecture()+"-*";
        for(const auto &info:QDir(cache).entryInfoList({key},QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks,QDir::Time))
            if(!PackFiles::redirected(info) && PackFiles::plainDirectoryTree(info.absoluteFilePath())) homes.append(info.absoluteFilePath());
    }
    return homes;
}
inline QString publishedHome(QString home) {
#ifdef Q_OS_MACOS
    home=QDir(home).filePath("Contents/Home");
#endif
    return home;
}
inline bool archiveUrl(const QUrl &url,int major,bool first) {
    if(!url.isValid() || url.scheme()!="https" || !url.userInfo().isEmpty() ||
       url.hasFragment() || (url.port(-1)!=-1 && url.port()!=443)) return false;
    if(url.host()=="github.com")
        return !url.hasQuery() && url.path().startsWith(
            QStringLiteral("/adoptium/temurin%1-binaries/releases/download/").arg(major));
    return !first && (url.host()=="release-assets.githubusercontent.com" || url.host()=="objects.githubusercontent.com");
}
inline bool unpack(const QString &archive,const QString &destination,ContentTransfer &task) {
#ifdef Q_OS_WIN
    const auto windows=qEnvironmentVariable("SystemRoot");
    if(windows.isEmpty() || !QDir::isAbsolutePath(windows)) return false;
    const auto tar=QDir(windows).filePath("System32/tar.exe");
#else
    const QString tar="/usr/bin/tar";
#endif
    if(!QFileInfo(tar).isExecutable() || task.cancelled()) return false;
    QProcess proc;
    proc.setStandardOutputFile(QProcess::nullDevice());
    proc.setStandardErrorFile(QProcess::nullDevice());
    proc.start(tar,{"-xf",archive,"-C",destination});
    if(!proc.waitForStarted(4000)) return false;
    QElapsedTimer clock;
    clock.start();
    while(proc.state()!=QProcess::NotRunning && !task.cancelled() && clock.elapsed()<120000)
        proc.waitForFinished(200);
    if(proc.state()!=QProcess::NotRunning) {
        proc.kill();
        proc.waitForFinished(4000);
        return false;
    }
    return !task.cancelled() && proc.exitStatus()==QProcess::NormalExit && proc.exitCode()==0;
}
inline QString ensure(const QStringList &homes,const QString &cache,int major,ContentTransfer &task,QString &error) {
    error.clear();
    auto exe=find(appendHomes(homes,cache,major),major);
    if(!exe.isEmpty()) return exe;
    const auto unavailable=QStringLiteral("Подходящая Java %1 не найдена.").arg(major);
    const auto fail=[&](const QString &why){error=task.cancelled()?ContentTransfer::cancelMessage():why;return QString{};};
    if(task.cancelled() || cache.isEmpty() || major<8 || major>30) return fail(unavailable);
    const auto host=PackReadiness::hostOs(), native=PackReadiness::gameArchitecture();
    const auto os=host=="osx" ? QStringLiteral("mac") : host;
    const auto arch=native=="x86_64" ? QStringLiteral("x64") : native=="arm64" ? QStringLiteral("aarch64") : native;
    if((os!="windows" && os!="linux" && os!="mac") || (arch!="x64" && arch!="aarch64" && arch!="x86"))
        return fail(unavailable);
    if(!PackFiles::plainDirectoryTree(QFileInfo(cache).absolutePath()) || PackFiles::redirected(QFileInfo(cache)) ||
       !QDir().mkpath(cache) || !PackFiles::plainDirectoryTree(cache))
        return fail(QStringLiteral("Не удалось открыть локальный кеш Java."));
    const QDir base(cache);
    const auto lockPath=base.filePath(QString::number(major)+"-"+native+".lock");
    if(PackFiles::redirected(QFileInfo(lockPath))) return fail(QStringLiteral("Недопустимый путь кеша Java."));
    QLockFile lock(lockPath);
    lock.setStaleLockTime(0);
    QElapsedTimer wait;
    wait.start();
    for(;;) {
        if(task.cancelled()) return fail(unavailable);
        if(lock.tryLock(150)) break;
        if(lock.error()!=QLockFile::LockFailedError || wait.elapsed()>8*60*1000)
            return fail(QStringLiteral("Другая установка Java не завершилась. Повтори попытку."));
    }
    exe=find(appendHomes(homes,cache,major),major);
    if(!exe.isEmpty()) return exe;

    for(const auto &image:QStringList{"jre","jdk"}) {
        const QUrl endpoint(QStringLiteral("https://api.adoptium.net/v3/assets/latest/%1/hotspot?architecture=%2&image_type=%3&os=%4&vendor=eclipse")
                            .arg(major).arg(arch,image,os));
        auto rows=QJsonDocument::fromJson(WitherHttp::publicDocument(endpoint,256*1024,task)).array();
        if(rows.isEmpty() && image=="jdk" && !task.cancelled()) {
            const QUrl archived(QStringLiteral("https://api.adoptium.net/v3/assets/feature_releases/%1/ga?architecture=%2&image_type=jdk&os=%3&jvm_impl=hotspot&vendor=eclipse&page_size=1")
                                .arg(major).arg(arch,os));
            for(const auto &release:QJsonDocument::fromJson(WitherHttp::publicDocument(archived,256*1024,task)).array())
                for(const auto &binary:release.toObject()["binaries"].toArray()) rows.append(QJsonObject{{"binary",binary}});
        }
        for(const auto &row:rows) {
            if(task.cancelled()) return fail(unavailable);
            const auto bin=row.toObject()["binary"].toObject();
            const auto pkg=bin["package"].toObject();
            const QUrl url(pkg["link"].toString());
            const auto digest=pkg["checksum"].toString().toLatin1().toLower();
            const auto size=pkg["size"].toInteger(-1);
            static const QRegularExpression sha256(QStringLiteral("\\A[0-9a-f]{64}\\z"));
            if(bin["architecture"]!=arch || bin["os"]!=os || bin["image_type"]!=image || bin["jvm_impl"]!="hotspot" ||
               !archiveUrl(url,major,true) || !url.path().endsWith(os=="windows"?".zip":".tar.gz") ||
               !sha256.match(QString::fromLatin1(digest)).hasMatch() || size<=0 || size>512LL*1024*1024) continue;
            const QStorageInfo disk(cache);
            if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<5*size+32*1024*1024)
                return fail(QStringLiteral("Недостаточно места для Java %1.").arg(major));
            QTemporaryDir stage(base.filePath(".java-download-XXXXXX"));
            if(!stage.isValid() || !QDir().mkdir(stage.filePath("unpacked")))
                return fail(QStringLiteral("Не удалось создать временную папку Java."));
            QFile file(stage.filePath("runtime.archive"));
            if(!file.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return fail(QStringLiteral("Не удалось сохранить Java."));
            ContentDownload::Sink sink(file,task,size,true);
            task.expected.fetch_add(size);
            task.downloading=true;
            const bool downloaded=WitherHttp::downloadRuntime([major](const QUrl &next){return archiveUrl(next,major,false);})(url,size,sink,task);
            task.downloading=false;
            const bool flushed=file.flush();
            file.close();
            if(!downloaded || sink.failed || !flushed || file.size()!=size || !file.open(QIODevice::ReadOnly))
                return fail(QStringLiteral("Не удалось скачать Java %1 с Eclipse Adoptium. Проверь интернет и доступ к GitHub.").arg(major));
            const bool showJavaStages=task.activity.load()==ContentTransfer::GameJava;
            if(showJavaStages) task.activity=ContentTransfer::GameJavaVerify;
            QCryptographicHash sha(QCryptographicHash::Sha256);
            while(!file.atEnd()) {
                if(task.cancelled()) return fail(unavailable);
                const auto part=file.read(256*1024);
                if(part.isEmpty()) return fail(QStringLiteral("Не удалось прочитать скачанный архив Java."));
                sha.addData(part);
            }
            file.close();
            if(sha.result().toHex()!=digest) return fail(QStringLiteral("Контрольная сумма скачанной Java не совпала. Архив не установлен."));
            // Only the pinned publisher archive reaches the operating system's extractor.
            if(showJavaStages) task.activity=ContentTransfer::GameJavaExtract;
            const auto extracted=stage.filePath("unpacked");
            if(!unpack(file.fileName(),extracted,task)) return fail(QStringLiteral("Не удалось распаковать Java %1.").arg(major));
            QString found;
            for(const auto &dir:QDir(extracted).entryInfoList(QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks))
                if(!find({dir.absoluteFilePath()},major).isEmpty()) {
                    if(!found.isEmpty()) return fail(QStringLiteral("В архиве несколько подходящих папок Java."));
                    found=dir.absoluteFilePath();
                }
            const auto key=QString::number(major)+"-"+native+"-"+QUuid::createUuid().toString(QUuid::WithoutBraces);
            const auto committed=base.filePath(key);
            if(task.cancelled() || found.isEmpty() || !QDir().rename(found,committed))
                return fail(QStringLiteral("Не удалось сохранить подходящую Java %1.").arg(major));
            return LocalJava::executable(publishedHome(committed));
        }
    }
    return fail(QStringLiteral("Не удалось найти официальный архив Java %1 для %2/%3. Проверь доступ к Eclipse Adoptium.").arg(major,0,10).arg(os,arch));
}
}
