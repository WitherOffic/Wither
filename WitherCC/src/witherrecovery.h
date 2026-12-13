#pragma once
#include "launcherrollbacklab.h"
#include "launcherupdatetrust.h"
#include <memory>
class QUrl;

namespace WitherRecovery {
// Narrow lab-only ownership policy. No ordinary installation can be opened.
struct Ownership {
    QString root,owner,baselineVersion,dataRoot;
    QUrl feed;
    QByteArray baseline, publicSpki,workerHash;
    std::shared_ptr<void> pin,dataPin; // Prevent a directory swap while authenticated.
};
inline constexpr auto entryName="WitherRecovery.exe";
inline constexpr auto workerName="WitherRecoveryWorker.exe";
struct CloseTicket { QString nonce; quint64 oldPid=0; };
CloseTicket requestWorker(const Ownership &owner,const QByteArray &envelope,const QUrl &archive,const QByteArray &stageDigest);
bool workerArmed(const Ownership &owner,const CloseTicket &ticket);
bool confirmWindowClosed(const Ownership &owner,const CloseTicket &ticket);
int runWorker(const Ownership &owner);
inline constexpr auto ownerName=".wither-recovery-owner";
Ownership open(const QString &root);
Ownership openCurrentRuntime();
bool acceptsActivation(const Ownership &owner,const QString &data,const LauncherUpdateTrust::Policy &policy);
inline constexpr auto commitName=".wither-recovery-commit";
inline constexpr auto generationName=".wither-recovery-generation";
// Called by the stable entry under entry.lock after durable recovery has settled.
bool checkpointGeneration(const Ownership &owner,const LauncherRollbackLab::Plan &plan);
QByteArray confirmedRuntime(const Ownership &owner,const LauncherRollbackLab::Plan &plan);
LauncherRollbackLab::Result installApproved(const Ownership &owner,const QByteArray &manifest,const QUrl &archive,
                                            const LauncherRollbackLab::Hook &afterCommit={},const QByteArray &uiStageDigest={});
bool recheck(const Ownership &ownership,const QString &root,const QString &owner);
#ifdef WITHER_RECOVERY_FIXTURE
LauncherRollbackLab::Result runGenerationSelectorFixture(const Ownership &,const QByteArray &,const QUrl &,const LauncherRollbackLab::Hook &cut={},quint32 generation=2);
LauncherRollbackLab::Result recoverGenerationSelectorFixture(const Ownership &,quint32 generation=2,
    const std::function<bool(const QString &,const QString &)> &boot={});
bool provision(const QString &root,const QByteArray &publicSpki={},const QString &existingExternalProfile={},const QString &expectedVersion={});
#endif
}

