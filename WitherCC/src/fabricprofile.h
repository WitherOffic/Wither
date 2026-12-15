#pragma once
#include "contenttransfer.h"
#include <QUrl>
#include <QStringList>
#include <QList>
#include <optional>
#include <functional>

namespace FabricProfile {
using Document=std::function<QByteArray(const QUrl &,qint64,ContentTransfer &)>;
struct Library {QString path; QByteArray hash; qint64 size=-1; QUrl url;};
enum class Family { Fabric, Quilt };
enum class Side { Client, Server };
struct Profile {
    QString version,loader,id,mainClass;
    QStringList jvm;
    QList<Library> libraries;
    Side side=Side::Client;
    Family family=Family::Fabric;
    QString familyName() const;
    QString markerName() const;
    QStringList serverArguments() const;
};
bool safeVersion(const QString &version);
bool officialUrl(const QUrl &url);
std::optional<Profile> resolve(const QString &version,const QString &loader,const Document &document,
                               ContentTransfer &task,QString &error,Side side=Side::Client,Family family=Family::Fabric);
bool install(const QString &stage,const Profile &profile,const Document &document,ContentTransfer &task,QString &error,
             const QString &reuseRuntime={});
bool verify(const QString &root,const Profile &profile,ContentTransfer &task,QString &error,
            bool *damagedLibrary=nullptr);
}
