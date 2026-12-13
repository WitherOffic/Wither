#pragma once
#include <QDir>
#include <QJsonObject>
#include <QTemporaryDir>

namespace ServerLoader {
struct Plan {
    QString family,game,build,entry;
    int java=0;
    QStringList user,loader;
    QStringList missing;
    QByteArray argumentsHash,userHash;
    bool exactBuild=false;
    bool operator==(const Plan &) const =default;
    bool nogui=false;
    // Materialize the exact checked arguments, including platform path separators.
    bool write(const QTemporaryDir &folder,QStringList &command) const;
};

// Discovery never writes. Only the repair path may accept missing files.
QString prepare(const QDir &root,const QJsonObject &server,const QJsonObject &version,Plan &plan,
                bool collectMissing=false);
}
