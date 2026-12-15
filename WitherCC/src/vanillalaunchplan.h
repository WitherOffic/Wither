#pragma once
#include "contenttransfer.h"
#include <QProcessEnvironment>
#include <QStringList>
#include <memory>

class QTemporaryDir;
namespace FabricProfile { struct Profile; }
namespace ForgeClientPrep { struct Profile; }
namespace VanillaLaunch {
struct Plan {
    QString error,javaExecutable,workingDirectory,mainClass;
    QStringList jvm,game,classpath;
    QProcessEnvironment environment;
    std::shared_ptr<QTemporaryDir> natives,offlineNameBridge;
    int javaMajor=0,assets=0,nativeFiles=0;
    bool localOnly=false,offlineMetadataInvalid=false,damagedManagedFiles=false,missingArchiveFiles=false;
    bool multiplayerQuickPlay=false,singleplayerQuickPlay=false,logQuickPlay=false;
    bool appendQuickPlay(const QString &kind,const QString &target,const QString &log);
    bool appendLocalServer(quint16 port);
};
// Official metadata and optional checked loader profiles. The two loader profiles are mutually exclusive.
Plan prepare(const QString &gameRoot,const QString &version,const QByteArray &officialMetadata,
             const QStringList &javaHomes,int memoryMiB,ContentTransfer &task,const FabricProfile::Profile *fabric=nullptr,
             const QString &instanceGame={},const ForgeClientPrep::Profile *forge=nullptr,bool localOnly=false);
}
