#include "witherrecovery.h"
#include "packfiles.h"
#include <QCoreApplication>
#include <QLockFile>
#include <QProcess>
#include <cstdio>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    if(app.arguments().size()!=1) return 20;
    const QFileInfo self(QCoreApplication::applicationFilePath());
    if(self.fileName()!=WitherRecovery::entryName || PackFiles::redirected(self)) return 21;
    const auto owner=WitherRecovery::open(self.absolutePath());
    if(!owner.pin) return 21;
    const QDir root(owner.root);
    const auto guardPath=root.filePath("entry.lock");
    if(PackFiles::redirected(QFileInfo(guardPath))) return 21;
    QLockFile guard(guardPath);
    guard.setStaleLockTime(0);
    if(!guard.tryLock(0)) return 22;
    const auto check=[&](const QString &path,const QString &id){return WitherRecovery::recheck(owner,path,id);};
    if(!check(owner.root,owner.owner)) return 21;
    QByteArray expected=owner.baseline;
    LauncherRollbackLab::Plan accepted;
    const auto recovered=LauncherRollbackLab::recoverChecked(owner.root,owner.owner,owner.baseline,check,
        [&](const LauncherRollbackLab::Plan &plan){
            const auto sealed=WitherRecovery::confirmedRuntime(owner,plan);
            if(sealed.size()!=32) return false;
            expected=sealed;accepted=plan;return true;
        });
    using Result=LauncherRollbackLab::Result;
    if(recovered!=Result::NotStarted && recovered!=Result::RolledBack && recovered!=Result::Committed) return 23;
    const QFileInfo generation(root.filePath(WitherRecovery::generationName));
    if(recovered!=Result::Committed && (generation.exists() || PackFiles::redirected(generation))) return 23;
    if(recovered==Result::NotStarted) {
        for(const auto *lane:{"candidate","backup","rejected","decision.json","awaiting.json","old-moved.json","new-moved.json","probe-data",WitherRecovery::commitName}) {
            const QFileInfo art(root.filePath(lane));
            if(art.exists() || PackFiles::redirected(art)) return 23;
        }
    }
    const auto image=root.filePath("active/bin/Wither.exe");
    const auto data=owner.dataRoot;
    if(!check(owner.root,owner.owner) || LauncherRollbackLab::treeDigest(root.filePath("active"))!=expected ||
       !QFileInfo(image).isFile() || PackFiles::redirected(QFileInfo(image))) return 23;
    if(recovered==Result::Committed && !WitherRecovery::checkpointGeneration(owner,accepted)) return 23;
    QProcess launcher;
    launcher.setProgram(image);
    launcher.setArguments({"--portable-data",data});
    launcher.setWorkingDirectory(QFileInfo(image).absolutePath());
    qint64 pid=0;
    if(!launcher.startDetached(&pid) || pid<=0) return 24;
    std::printf("WITHER_BOOT %lld\n",static_cast<long long>(pid));
    return 0;
}

