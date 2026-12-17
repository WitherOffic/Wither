#pragma once
#include "launcherupdatetrust.h"
#include <QHash>
#include <QSet>
#include <memory>

class QTemporaryDir;
struct ContentTransfer;

namespace LauncherUpdateStage {
struct Prepared;
std::shared_ptr<const Prepared> prepare(const QUrl &selectedFile,const LauncherUpdateTrust::Release &release,
                                       const QString &platform,ContentTransfer &transfer,const QString &sameVolumeParent={});
bool supported(const QString &platform);
bool linuxRuntimeEntryAllowed(const QString &path,bool directory);
bool linuxRuntimeVersion(const QString &root,const QString &version);
QString runtimePath(const Prepared &stage);
bool intact(const Prepared &stage);
void retainLinuxRollback(const Prepared &stage);
}
