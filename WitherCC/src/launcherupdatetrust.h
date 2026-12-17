#pragma once
#include <QByteArray>
#include <QString>
#include <QUrl>

class QIODevice;

namespace LauncherUpdateTrust {
constexpr qsizetype maxManifest=65536;
constexpr qint64 maxPackage=512LL*1024*1024;

struct Policy {
    QByteArray publicKey;
    QUrl feed;
    QString platform,package,currentVersion;
    bool requireImmutableLinuxAsset=false;
};

struct Release {
    QString version;
    QUrl url;
    qint64 bytes=0;
    QByteArray sha256;
};

enum class Status {Rejected, Current, Available};
struct Result {
    Status status=Status::Rejected;
    Release release;
};

bool supported();
bool configured(const Policy &policy);
bool signatureValid(const QByteArray &payload,const QByteArray &der,const QByteArray &spki);
Result check(const QByteArray &manifest,const Policy &policy);
// Explicit opt-in; regular signed ZIP updates never accept an executable.
Result checkWindowsInstaller(const QByteArray &manifest,const Policy &policy);
bool verifyPackage(QIODevice &localFile,const Release &release);
}
