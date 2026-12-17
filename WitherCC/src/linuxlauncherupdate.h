#pragma once
#include "launcherupdatecheck.h"
#include <QStringList>

namespace LinuxLauncherUpdate {
QString ownedRuntime(const QString &executable,const QString &version,const QString &dataRoot);
QString handoff(const QString &application,const QString &root,const QStringList &restart,
             const LauncherUpdateCheck::OnlineHandoff &offer);
// Expected is the GitHub offer already verified by the launcher; the worker independently refreshes it.
QString handoffGitHub(const QString &application,const QString &root,const QStringList &restart,
                   const LauncherUpdateCheck::OnlineHandoff &offer,const LauncherUpdateTrust::Release &expected);
bool armed(const QString &request,const QString &runtime);
bool confirmClosed(const QString &request,const QString &runtime);
int worker(const QString &request,const LauncherUpdateTrust::Policy &policy);
using OfficialGitHubLatest = std::function<LauncherUpdateTrust::Result()>;
int workerGitHub(const QString &request,const QString &currentVersion,const OfficialGitHubLatest &fetchOfficialLatest);
bool bootReady(const QString &request,const QString &runtime,const QString &version);
}
