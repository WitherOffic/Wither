#pragma once
#include "processwitness.h"
#include <functional>

namespace PlaytimeProof {
// Local reattachment evidence, not a balance, time claim, or server session.
// The caller owns the installation scope lock and independently checks the registered pack and authorization.
struct RecoveredRun {
    QString runId, packId, packKey, owner;
    std::unique_ptr<ProcessWitness> process;
};
bool saveReceipt(const QString &installedRoot,const QString &runId,const QString &packId,
                 const QString &packKey,const QString &owner,const ProcessWitness &launched);
std::optional<RecoveredRun> recoverReceipt(const QString &installedRoot,const QString &registeredPackId,
                                           const QString &currentKey,const QString &verifiedOwner);
std::optional<RecoveredRun> recoverForOwner(const QString &installedRoot,const QString &verifiedOwner,
                                           const std::function<QString(const QString &)> &lookupPack);
}
