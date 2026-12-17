#pragma once
#include "launcherupdatecheck.h"
#include "stablebootstrapupdatepipe.h"
#include "windowsgithubmedia.h"
#include <QTemporaryFile>
#include <QFileInfo>

#ifdef Q_OS_WIN
namespace WindowsGitHubActivation {
inline WitherInstalledUpdate::Slot ownedSlot(const QString &profile) {
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Wither"),QSettings::Registry64Format);
    const auto home=QDir::fromNativeSeparators(reg.value(QStringLiteral("InstallLocation")).toString());
    auto slot=WitherInstalledUpdate::open(QDir(home).filePath(QStringLiteral("Wither.exe")));
    if(!slot || profile.compare(slot.profile,Qt::CaseInsensitive)!=0) return {};
    return slot;
}
struct Prepared {
    std::shared_ptr<QTemporaryFile> file;
    std::vector<std::shared_ptr<void>> pins;
    LauncherUpdateCheck::WindowsInstallerHandoff source;
    WitherInstalledUpdate::FullInstaller::Verified published;
    QString destination;
    bool promote() {
        if(!file || QFileInfo::exists(destination) || QFileInfo(destination).isSymLink() || !file->rename(destination)) return false;
        file->setAutoRemove(false);
        // Keep a read-only pin until the normal process exit. Bootstrap/Setup revalidate independently.
        published=WindowsGitHubMedia::hold(destination,source.release);
        return bool(published);
    }
};
inline std::shared_ptr<Prepared> prepare(const WitherInstalledUpdate::Slot &slot,
                                        LauncherUpdateCheck::WindowsInstallerHandoff source) {
    if(!slot || !source.github || !source.download || !source.media ||
       source.result!=LauncherUpdateCheck::HandoffResult::Ready ||
       source.release.sha256.size()!=32 || source.release.bytes<=0) return {};
    auto result=std::make_shared<Prepared>();
    const QDir handoff(QDir(slot.root).filePath(QStringLiteral("handoff")));
    result->destination=handoff.filePath(QStringLiteral("WitherInstaller.exe"));
    if(!WitherInstalledUpdate::Detail::pinTree(handoff.path(),result->pins) ||
       QFileInfo::exists(result->destination) || QFileInfo(result->destination).isSymLink()) return {};
    result->source=std::move(source);
    QFile input(result->source.media->file);
    if(!input.open(QIODevice::ReadOnly)) return {};
    result->file=std::make_shared<QTemporaryFile>(handoff.filePath(QStringLiteral("withergithub-XXXXXX")));
    if(!result->file->open()) return {};
    QCryptographicHash sha(QCryptographicHash::Sha256);
    qint64 count=0;
    const auto &expected=result->source.release;
    while(count<expected.bytes) {
        const auto block=input.read(qMin<qint64>(256*1024,expected.bytes-count));
        if(block.isEmpty() || result->file->write(block)!=block.size()) return {};
        count+=block.size();
        sha.addData(block);
    }
    if(!input.atEnd() || sha.result()!=expected.sha256 || !result->file->flush()) return {};
    result->file->close();
    return result;
}
}
#endif