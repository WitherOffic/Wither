#pragma once
#include "worldzip.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <optional>

namespace GitHubWorld {
constexpr qsizetype MetadataLimit=2*1024*1024;
struct Link { QString owner, repository, tag, file; QUrl publicUrl, metadataUrl; };
struct Asset { Link link; QByteArray sha256; qint64 size; };

inline bool plainHttps(const QUrl &url) {
    return url.isValid() && url.scheme()==QStringLiteral("https") &&
        url.port(443)==443 && !url.authority(QUrl::FullyEncoded).contains('@') &&
        !url.hasFragment();
}
inline std::optional<Link> parseLink(const QString &input) {
    if(input.size()>2048) return {};
    const QUrl url(input.trimmed(),QUrl::StrictMode);
    if(!plainHttps(url) || url.host()!=QStringLiteral("github.com") || url.hasQuery()) return {};
    auto parts=url.path(QUrl::FullyEncoded).split('/');
    if(parts.size()!=7 || !parts.first().isEmpty()) return {};
    parts.removeFirst();
    for(auto &part:parts) part=QUrl::fromPercentEncoding(part.toUtf8());
    static const QRegularExpression who(R"(\A[A-Za-z0-9][A-Za-z0-9-]{0,38}\z)"),
        repo(R"(\A[A-Za-z0-9_][A-Za-z0-9_.-]{0,99}\z)"), version(R"(\A[A-Za-z0-9_][A-Za-z0-9_.+-]{0,159}\z)");
    if(!who.match(parts[0]).hasMatch() || !repo.match(parts[1]).hasMatch() ||
       parts[2]!=QStringLiteral("releases") || parts[3]!=QStringLiteral("download") ||
       !version.match(parts[4]).hasMatch() || !WorldZip::safeName(parts[5]) ||
       !parts[5].endsWith(".zip",Qt::CaseInsensitive) || parts[5].size()<=4) return {};
    const auto tag=QString::fromLatin1(QUrl::toPercentEncoding(parts[4]));
    const auto file=QString::fromLatin1(QUrl::toPercentEncoding(parts[5]));
    const auto project=parts[0]+'/'+parts[1];
    return Link{parts[0],parts[1],parts[4],parts[5],
        QUrl(QStringLiteral("https://github.com/")+project+QStringLiteral("/releases/download/")+tag+'/'+file,QUrl::StrictMode),
        QUrl(QStringLiteral("https://api.github.com/repos/")+project+QStringLiteral("/releases/tags/")+tag,QUrl::StrictMode)};
}
inline std::optional<Asset> readRelease(const Link &requested,const QByteArray &json) {
    if(json.isEmpty() || json.size()>MetadataLimit) return {};
    const auto release=QJsonDocument::fromJson(json).object();
    const auto draft=release.value("draft");
    const auto assets=release.value("assets");
    if(release.value("tag_name").toString()!=requested.tag ||
       !draft.isBool() || draft.toBool() || !assets.isArray()) return {};
    QJsonObject entry;
    for(const auto &candidate:assets.toArray()) {
        const auto info=candidate.toObject();
        if(info.value("name").toString()!=requested.file || info.value("state").toString()!=QStringLiteral("uploaded")) continue;
        if(!entry.isEmpty()) return {};
        entry=info;
    }
    const auto actual=parseLink(entry.value("browser_download_url").toString());
    if(!actual || actual->owner.compare(requested.owner,Qt::CaseInsensitive)!=0 ||
       actual->repository.compare(requested.repository,Qt::CaseInsensitive)!=0 ||
       actual->tag!=requested.tag || actual->file!=requested.file) return {};
    static const QRegularExpression digestPattern(R"(\Asha256:([a-fA-F0-9]{64})\z)");
    const auto digest=digestPattern.match(entry.value("digest").toString());
    const auto size=entry.value("size").toInteger(-1);
    // Keep the accepted GitHub asset within the ZIP reader's actual compressed limit.
    if(!digest.hasMatch() || size<22 || size>WorldZip::FileLimit) return {};
    return Asset{requested,QByteArray::fromHex(digest.captured(1).toLatin1()),size};
}
inline bool allowedDownloadHop(const QUrl &url,int hop) {
    if(hop<0 || hop>=6 || !plainHttps(url)) return false;
    const auto host=url.host();
    return hop==0?parseLink(url.toString(QUrl::FullyEncoded)).has_value():
        host==QStringLiteral("release-assets.githubusercontent.com") || host==QStringLiteral("objects.githubusercontent.com");
}

// Used only with an open private staged file; verification itself does not use the network.
enum class ArchiveState { Verified, Cancelled, Unmatched, InvalidWorld };
inline ArchiveState checkStagedArchive(QFile &file,const Asset &asset,ContentTransfer &meter) {
    if(meter.cancelled()) return ArchiveState::Cancelled;
    if(asset.sha256.size()!=32 || asset.size<22 || asset.size>WorldZip::FileLimit ||
       !file.isOpen() || !file.isReadable() || !file.seek(0) || file.size()!=asset.size)
        return ArchiveState::Unmatched;
    QCryptographicHash sha(QCryptographicHash::Sha256);
    QByteArray bytes(256*1024,Qt::Uninitialized);
    qint64 read=0;
    while(read<asset.size) {
        if(meter.cancelled()) return ArchiveState::Cancelled;
        const auto n=file.read(bytes.data(),qMin<qint64>(bytes.size(),asset.size-read));
        if(n<=0) return ArchiveState::Unmatched;
        sha.addData(QByteArrayView(bytes.constData(),n));
        read+=n;
    }
    if(meter.cancelled()) return ArchiveState::Cancelled;
    if(!file.atEnd() || file.size()!=asset.size || sha.result()!=asset.sha256) return ArchiveState::Unmatched;
    WorldZip::Layout layout;
    const bool valid=WorldZip::inspect(file,layout,meter) && WorldZip::verifyWorldPayload(file,layout,meter);
    if(meter.cancelled()) return ArchiveState::Cancelled;
    return valid?ArchiveState::Verified:ArchiveState::InvalidWorld;
}
}
