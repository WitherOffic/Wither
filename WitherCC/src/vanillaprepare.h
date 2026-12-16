#pragma once
#include "contentdownload.h"
#include "fabricprofile.h"
#include <QJsonObject>

namespace VanillaPrepare {
enum class Mode { Client, Server };
struct Source {
    std::function<QByteArray(const QUrl &,qint64,ContentTransfer &)> document;
    ContentDownload::Source artifact;
    std::function<ContentDownload::Source()> worker;
    QString cacheRoot; // Optional profile-local cache; official client artifacts only.
    std::function<bool(const QUrl &,qint64,QFile &,ContentTransfer &)> serverArtifact;
    std::function<bool(const QUrl &,qint64,QFile &,ContentTransfer &)> clientAssetFallback;
    QString reuseRuntime; // An existing separate runtime; reuse only official size+SHA-1 checked files.
    QString javaCacheRoot; // Explicit per-profile managed Java cache; empty disables provisioning.
    QStringList javaHomes;
    bool preflightOfflineClient=false; // Only for an explicit local Play intent.
};
struct Result {
    QString error;
    int java=0,files=0,cacheFiles=0;
};
Source official();
QByteArray versionMetadata(const QString &version,const Source &source,ContentTransfer &task,QString &error);
// An optional loader completes a verified client inside the private temporary stage before publication.
using ClientExtension=std::function<Result(const QString &,int,ContentTransfer &)>;
// destination is a new local directory. Does not launch Java, write EULA or modify an existing instance.
Result install(Mode mode,const QString &version,const QString &destination,
               const Source &source,ContentTransfer &task,const QString &fabricLoader={},
               const ClientExtension &extension={},FabricProfile::Family family=FabricProfile::Family::Fabric,
               const ClientExtension &serverContent={});
}