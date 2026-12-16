#pragma once
#include "contentdownload.h"
#include "packfiles.h"
#include "modjarcache.h"
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryFile>
#include <QSet>
#include <QDir>
#include <QDateTime>
#include <QScopeGuard>

namespace MrpackFiles {
inline QString canonicalClientPath(const QString &path) {
    if(path.size()>800) return {};
    constexpr char slash='\\';
    const auto at=path.indexOf(slash);
    if(at<0) return path;
    // Some original Windows exporters wrote one or two backslashes before
    // the direct mod filename. Do not normalize other directories or paths.
    if(at!=4 || path.first(4).compare("mods",Qt::CaseInsensitive)!=0) return {};
    qsizetype start=at+1;
    if(start<path.size() && path.at(start)==slash) ++start;
    const auto name=path.sliced(start);
    if(name.contains(slash) || name.contains('/') ||
       !name.endsWith(".jar",Qt::CaseInsensitive) || !PackFiles::portableName(name)) return {};
    return "mods/"+name;
}

inline bool allowedUrl(const QUrl &url) {
    static const QSet<QString> hosts={"cdn.modrinth.com","github.com","raw.githubusercontent.com",
        "release-assets.githubusercontent.com","objects.githubusercontent.com","gitlab.com"};
    return url.isValid() && url.scheme()=="https" && url.port(443)==443 && hosts.contains(url.host())
        && !url.authority().contains('@') && !url.hasFragment() && url.path().size()>1;
}

inline bool officialArtifact(const QUrl &url) {
    if(!allowedUrl(url) || !ModJarCache::official(url) || url.host()!="cdn.modrinth.com") return false;
    // Current releases use an opaque version ID; older CDN releases used
    // the publisher's version label. Both use a direct artifact path.
    const auto encoded=url.path(QUrl::FullyEncoded);
    static const QRegularExpression forbidden(QStringLiteral(R"(%(?:2f|5c|00|2e|25(?:2f|5c|00|2e)))"),
                                                QRegularExpression::CaseInsensitiveOption);
    if(forbidden.match(encoded).hasMatch()) return false;
    // Historic Modrinth records include one extra literal slash before data.
    // Accept that exact CDN route; all other path and origin checks still apply.
    auto path=url.path(QUrl::FullyDecoded);
    if(encoded.startsWith("//data/")) path.remove(0,1);
    const auto parts=path.split('/');
    if(parts.size()!=6 || !parts[0].isEmpty() || parts[1]!="data" || parts[3]!="versions") return false;
    static const QRegularExpression project(QStringLiteral(R"(\A[A-Za-z0-9]{8}\z)"));
    static const QRegularExpression release(QStringLiteral(R"(\A[A-Za-z0-9](?:[A-Za-z0-9._+~ -]{0,126}[A-Za-z0-9._+~-])?\z)"));
    return project.match(parts[2]).hasMatch() && release.match(parts[4]).hasMatch() &&
           parts[5].size()<=512 && PackFiles::portableName(parts[5]);
}
inline QString fetch(const QJsonObject &row,const QList<QUrl> &urls,const QString &stage,
                     const QString &target,const ContentDownload::Source &source,ContentTransfer &meter,const QString &profile={}) {
    const auto relative=row["Path"].toString();
    const auto bytes=row["Bytes"].toInteger();
    const auto start=meter.copied.load();
    bool accepted=false;
    const auto reset=qScopeGuard([&]{
        meter.downloading=false;
        meter.verifying=false;
        // A discarded temporary response must not be reported as installed bytes.
        if(!accepted) meter.copied=start;
    });
    const auto io=QStringLiteral("Не удалось сохранить файл сборки %1.").arg(relative);
    QString failure=QStringLiteral("Не удалось скачать %1.").arg(relative);
    const auto digest=QByteArray::fromHex(row["Sha512"].toString().toLatin1());
    const auto publish=[&](QTemporaryFile &file)->QString {
        if(target.isEmpty()) return {};
        file.close();
        const auto parent=QFileInfo(target).absolutePath();
        if(!QDir().mkpath(parent) || !PackFiles::plainDirectoryTree(parent) ||
           PackFiles::redirected(QFileInfo(target)) || !file.rename(target)) return io;
        file.setAutoRemove(false);
        return {};
    };
    // Only the direct mods folder; overrides are never used as cache sources.
    const bool jar=!target.isEmpty() && relative.count('/')==1 &&
                   relative.section('/',0,0).compare("mods",Qt::CaseInsensitive)==0;
    const auto cached=jar && std::any_of(urls.cbegin(),urls.cend(),ModJarCache::official)
                      ? ModJarCache::entry(profile,relative.section('/',1),bytes,digest):QString{};
    if(!cached.isEmpty() && QFileInfo::exists(cached) && !meter.cancelled()) {
        QTemporaryFile file(QDir(stage).filePath("cached-XXXXXX"));
        if(!file.open()) return io;
        meter.verifying=true;
        const bool ok=ModJarCache::read(cached,file,bytes,digest,meter);
        meter.verifying=false;
        if(meter.cancelled()) return ContentTransfer::cancelMessage();
        if(ok) {
            if(!file.flush()) return io;
            meter.copied=start+bytes;
            const auto result=publish(file);
            accepted=result.isEmpty();
            return result;
        }
    }
    for(const auto &url:urls) {
        if(meter.cancelled()) break;
        QTemporaryFile file(QDir(stage).filePath("download-XXXXXX"));
        if(!file.open()) return io;
        meter.copied=start;
        ContentDownload::Sink sink(file,meter,bytes,true);
        meter.downloading=true;
        bool received=false;
        try { received=source(url,bytes,sink,meter); }
        catch(...) { received=false; }
        meter.downloading=false;
        if(meter.cancelled()) break;
        if(!file.flush()) return io;
        if(sink.failed || (received && file.size()!=bytes)) {
            failure=QStringLiteral("Размер %1 не совпадает с манифестом.").arg(relative);
            continue;
        }
        if(!received) continue;
        if(!file.seek(0)) return io;
        meter.verifying=true;
        QCryptographicHash hash(QCryptographicHash::Sha512);
        for(qint64 left=bytes;left>0 && !meter.cancelled();) {
            const auto part=file.read(qMin<qint64>(left,128*1024));
            if(part.isEmpty()) return io;
            hash.addData(part);
            left-=part.size();
        }
        meter.verifying=false;
        if(meter.cancelled()) break;
        if(hash.result()!=digest) {
            failure=QStringLiteral("SHA-512 файла %1 не совпадает с манифестом.").arg(relative);
            continue;
        }
        if(ModJarCache::official(url)) ModJarCache::remember(cached,file,bytes,digest,meter);
        if(meter.cancelled()) return ContentTransfer::cancelMessage();
        const auto result=publish(file);
        accepted=result.isEmpty();
        return result;
    }
    return meter.cancelled()?ContentTransfer::cancelMessage():failure;
}
}
