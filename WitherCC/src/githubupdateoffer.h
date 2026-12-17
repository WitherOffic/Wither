#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QUrl>
#include <QVersionNumber>

namespace GitHubUpdate {
constexpr qsizetype maxResponse = 256 * 1024;
constexpr qint64 maxPackage = 512LL * 1024 * 1024;

enum class State { Rejected, Current, Available };
struct Offer {
    State state = State::Rejected;
    QString version;
    QUrl download;
    qint64 bytes = 0;
    QByteArray sha256;
};

inline QUrl latestEndpoint() {
    return QUrl(QStringLiteral("https://api.github.com/repos/WitherOffic/Wither/releases/latest"));
}
inline bool canonicalVersion(const QString &value) {
    static const QRegularExpression pattern(QStringLiteral(R"(\A(0|[1-9][0-9]{0,3})(\.(0|[1-9][0-9]{0,3})){2}\z)"));
    return pattern.match(value).hasMatch();
}
// Only program-selected installable artifacts qualify, never API-supplied filenames.
inline bool compatibleAsset(const QString &platform, const QString &asset) {
    if (platform == u"windows-x64")
        return asset == u"WitherInstaller.exe" || asset == u"Wither-windows-x64.zip";
    if (platform == u"linux-x64") return asset == u"Wither-linux-x64-update.zip";
    if (platform == u"linux-arm64") return asset == u"Wither-linux-arm64-update.zip";
    return false;
}
inline Offer selectLatest(const QByteArray &body, const QString &current,
                          const QString &platform, const QString &exactAsset) {
    if (!canonicalVersion(current) || !compatibleAsset(platform, exactAsset) ||
        body.isEmpty() || body.size() > maxResponse) return {};
    const auto doc = QJsonDocument::fromJson(body);
    if (!doc.isObject()) return {};
    const auto root = doc.object();
    const auto draft = root.value("draft");
    const auto pre = root.value("prerelease");
    if (!draft.isBool() || !pre.isBool() || draft.toBool() || pre.toBool()) return {};
    const auto tag = root.value("tag_name").toString();
    if (!tag.startsWith(u'v') || !canonicalVersion(tag.mid(1))) return {};
    const auto version = tag.mid(1);
    const auto releases = QStringLiteral("https://github.com/WitherOffic/Wither/releases/");
    if (root.value("html_url").toString() != releases + QStringLiteral("tag/") + tag) return {};
    if (QVersionNumber::compare(QVersionNumber::fromString(version), QVersionNumber::fromString(current)) <= 0)
        return {State::Current, {}, {}, 0, {}};
    const auto expected = releases + QStringLiteral("download/") + tag + u'/' + exactAsset;
    static const QRegularExpression digestPattern(QStringLiteral(R"(\Asha256:[0-9a-f]{64}\z)"));
    Offer offer;
    bool seen = false;
    for (const auto &entry : root.value("assets").toArray()) {
        const auto asset = entry.toObject();
        if (asset.value("name").toString() != exactAsset) continue;
        if (seen) return {}; // duplicated filename: not a unique asset
        seen = true;
        const auto digest = asset.value("digest").toString();
        const auto bytes = asset.value("size").toInteger();
        if (asset.value("state").toString() != u"uploaded" || bytes <= 0 || bytes > maxPackage ||
            asset.value("browser_download_url").toString() != expected ||
            !digestPattern.match(digest).hasMatch()) return {};
        offer = {State::Available, version, QUrl(expected, QUrl::StrictMode),
                 bytes, QByteArray::fromHex(digest.mid(7).toLatin1())};
    }
    return offer;
}

// A caller may follow one absolute GitHub CDN redirect. Do not copy cookies or
// Authorization headers, and verify exact size and digest before any staging.
inline bool allowedDownloadRedirect(const QUrl &to) {
    if (!to.isValid() || to.isRelative() || to.scheme() != u"https" ||
        to.port() != -1 || to.authority() != to.host() || to.hasFragment()) return false;
    return to.host() == u"release-assets.githubusercontent.com" &&
           to.path(QUrl::FullyEncoded).startsWith(QStringLiteral("/github-production-release-asset/"));
}
}
