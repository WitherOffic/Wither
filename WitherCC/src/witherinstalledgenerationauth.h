#pragma once
#include "launcherupdatetrust.h"
#include "launcherupdatestage.h"
#include "launcherrollbacklab.h"
#include "contenttransfer.h"
#include "packfiles.h"
#include <QDir>
#include <QFileInfo>

namespace WitherInstalledUpdate {
namespace Generation {
// The stable, installer-authenticated selector supplies this value while it owns
// the slot lock. Nothing from a downloaded manifest can supply this authority.
struct CommittedHead {
    QString version;
    QByteArray runtimeDigest;
    QByteArray signedEnvelopeDigest; // Empty only for the compiled installer baseline.
};
struct Target {
    LauncherUpdateTrust::Release release;
    QByteArray runtimeDigest;
    QByteArray envelopeDigest;
    std::shared_ptr<const LauncherUpdateStage::Prepared> verifiedStage;
    explicit operator bool() const { return bool(verifiedStage); }
};
inline QByteArray envelopeDigest(const QByteArray &envelope) {
    return QCryptographicHash::hash(envelope,QCryptographicHash::Sha256);
}
inline bool slotChild(const QString &slot,const QString &raw) {
    if(!QDir::isAbsolutePath(raw) || QDir::cleanPath(raw)!=raw) return false;
    const auto relative=QDir(slot).relativeFilePath(raw);
    const QFileInfo f(raw);
    return relative.startsWith(QStringLiteral("payloads/")) && PackFiles::plain(relative) &&
        PackFiles::plainDirectoryTree(f.absolutePath()) && f.isFile() && !PackFiles::redirected(f);
}
inline Target authorize(const LauncherUpdateTrust::Policy &pinnedPolicy,const QString &pinnedSlot,
                        const CommittedHead &head,const QByteArray &retainedHeadEnvelope,
                        const QUrl &retainedHeadArchive,const QByteArray &latestEnvelope,
                        const QUrl &latestArchive,ContentTransfer &headTransfer,ContentTransfer &latestTransfer) {
    auto policy=pinnedPolicy;
    if(policy.platform!=QStringLiteral("windows-x64") || policy.package!=QStringLiteral("portable-zip") ||
       !LauncherUpdateTrust::configured(policy) || head.runtimeDigest.size()!=32 ||
       !PackFiles::plainDirectoryTree(pinnedSlot) || latestEnvelope.size()>LauncherUpdateTrust::maxManifest ||
       !latestArchive.isLocalFile() || !slotChild(pinnedSlot,latestArchive.toLocalFile())) return {};
    if(head.signedEnvelopeDigest.isEmpty()) {
        if(head.version!=pinnedPolicy.currentVersion || !retainedHeadEnvelope.isEmpty() || !retainedHeadArchive.isEmpty()) return {};
    } else {
        if(head.signedEnvelopeDigest.size()!=32 || retainedHeadEnvelope.size()>LauncherUpdateTrust::maxManifest ||
           envelopeDigest(retainedHeadEnvelope)!=head.signedEnvelopeDigest ||
           !retainedHeadArchive.isLocalFile() || !slotChild(pinnedSlot,retainedHeadArchive.toLocalFile())) return {};
        const auto verifiedHead=LauncherUpdateTrust::check(retainedHeadEnvelope,pinnedPolicy);
        if(verifiedHead.status!=LauncherUpdateTrust::Status::Available || verifiedHead.release.version!=head.version) return {};
        const auto fromPublisher=LauncherUpdateStage::prepare(retainedHeadArchive,verifiedHead.release,policy.platform,headTransfer);
        if(!fromPublisher || !LauncherUpdateStage::intact(*fromPublisher) ||
           LauncherRollbackLab::treeDigest(LauncherUpdateStage::runtimePath(*fromPublisher))!=head.runtimeDigest) return {};
    }
    const auto active=QDir(pinnedSlot).filePath(QStringLiteral("active"));
    if(LauncherRollbackLab::treeDigest(active)!=head.runtimeDigest) return {};
    policy.currentVersion=head.version;
    const auto latest=LauncherUpdateTrust::check(latestEnvelope,policy);
    if(latest.status!=LauncherUpdateTrust::Status::Available) return {};
    auto ok=LauncherUpdateStage::prepare(latestArchive,latest.release,policy.platform,latestTransfer);
    if(!ok || !LauncherUpdateStage::intact(*ok)) return {};
    const auto digest=LauncherRollbackLab::treeDigest(LauncherUpdateStage::runtimePath(*ok));
    if(digest.size()!=32 || digest==head.runtimeDigest ||
       LauncherRollbackLab::treeDigest(active)!=head.runtimeDigest) return {};
    return {latest.release,digest,envelopeDigest(latestEnvelope),std::move(ok)};
}
}
}
