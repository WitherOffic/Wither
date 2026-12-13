#include "../src/processwitness.h"
#include "../src/playtimereceipt.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <qt_windows.h>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    if(app.arguments().contains("--synthetic-held-child")) {
        Sleep(3500);
        return 0;
    }
    const auto exe=app.applicationFilePath();
    const auto path=QDir::toNativeSeparators(exe);
    const auto launch=[&](PROCESS_INFORMATION &pi) {
        auto command='"'+path+QStringLiteral("\" --synthetic-held-child");
        STARTUPINFOW start{};
        start.cb=sizeof(start);
        return CreateProcessW(reinterpret_cast<const wchar_t *>(path.utf16()),reinterpret_cast<wchar_t *>(command.data()),
            nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&start,&pi)!=FALSE;
    };
    PROCESS_INFORMATION native{},other{};
    const auto cleanup=qScopeGuard([&]{
        for(auto *child : {&native,&other}) {
            if(child->hProcess) {
                if(WaitForSingleObject(child->hProcess,0)==WAIT_TIMEOUT) TerminateProcess(child->hProcess,2);
                CloseHandle(child->hProcess);
            }
            if(child->hThread) CloseHandle(child->hThread);
        }
    });
    if(!launch(native) || !launch(other)) return 1;
    auto proof=PlaytimeProof::ProcessWitness::launched(native.hProcess,exe);
    if(!proof || proof->fingerprint().pid!=native.dwProcessId || !proof->alive() || proof->exitTime100ns()) return 2;
    auto wrong=proof->fingerprint();
    wrong.pid=other.dwProcessId;
    if(PlaytimeProof::ProcessWitness::recover(wrong)) return 3;
    wrong=proof->fingerprint();
    ++wrong.creation100ns;
    if(PlaytimeProof::ProcessWitness::recover(wrong)) return 4;
    wrong=proof->fingerprint();
    wrong.image="C:/wrong-image.exe";
    if(PlaytimeProof::ProcessWitness::recover(wrong)) return 5;
    wrong=proof->fingerprint();
    wrong.firstUptimeMs=PlaytimeProof::ProcessWitness::uptimeMs()+5000;
    if(PlaytimeProof::ProcessWitness::recover(wrong)) return 6;
    QTemporaryDir scope,otherScope;
    const auto root=QDir::fromNativeSeparators(scope.path()), otherRoot=QDir::fromNativeSeparators(otherScope.path());
    const QString run="a75c114d-d5a7-4af1-beea-18611352f72f",pack="37fe181a-af52-47cc-a18e-f0b89bd81997";
    const QString key="local:37fe181aaf5247cca18ef0b89bd81997", owner="51b2d42ea8f846b9a1f701920af0a29b";
    if(!scope.isValid() || !otherScope.isValid() ||
       PlaytimeProof::saveReceipt(root,run,pack,"local:wrong",owner,*proof) ||
       PlaytimeProof::recoverReceipt(root,pack,key,owner) ||
       !PlaytimeProof::saveReceipt(root,run,pack,key,owner,*proof) ||
       !PlaytimeProof::saveReceipt(root,run,pack,key,owner,*proof)) return 11;
    const auto original=proof->fingerprint();
    proof.reset(); // Reopen using only disk, not a held launcher witness.
    const auto receipt=PlaytimeProof::recoverReceipt(root,pack,key,owner);
    if(!receipt || receipt->runId!=run || receipt->process->fingerprint().creation100ns!=original.creation100ns ||
       receipt->process->fingerprint().pid!=original.pid || !receipt->process->alive()) return 12;
    if(PlaytimeProof::recoverReceipt(root,pack,key,QString(32,'1')) ||
       PlaytimeProof::recoverReceipt(root,pack,"modrinth:another",owner) ||
       PlaytimeProof::recoverReceipt(root,"2f62e5c4-495a-489e-8871-634f90c97bd4","modrinth:another",owner)) return 13;
    const auto file=scope.filePath("active-java-run.v1.bin"),copy=otherScope.filePath("active-java-run.v1.bin");
    QFile body(file);
    if(!body.open(QIODevice::ReadOnly)) return 14;
    const auto sealed=body.readAll(); body.close();
    if(sealed.isEmpty() || sealed.contains(owner.toLatin1()) || sealed.contains(key.toLatin1()) ||
       !QFile::copy(file,copy) || PlaytimeProof::recoverReceipt(otherRoot,pack,key,owner)) return 15;
    if(!QFile::remove(copy)) return 16;
    const auto nativeCopy=QDir::toNativeSeparators(copy).toStdWString();
    const auto nativeFile=QDir::toNativeSeparators(file).toStdWString();
    if(!CreateHardLinkW(nativeCopy.c_str(),nativeFile.c_str(),nullptr) ||
       PlaytimeProof::recoverReceipt(root,pack,key,owner) ||
       PlaytimeProof::saveReceipt(root,run,pack,key,owner,*receipt->process) || !QFile::remove(copy)) return 17;
    if(!body.open(QIODevice::WriteOnly|QIODevice::Truncate) || body.write("invalid ciphertext")!=18) return 18;
    body.close();
    if(PlaytimeProof::recoverReceipt(root,pack,key,owner) ||
       !PlaytimeProof::saveReceipt(root,run,pack,key,owner,*receipt->process)) return 19;
    if(WaitForSingleObject(native.hProcess,5000)!=WAIT_OBJECT_0 || receipt->process->alive() ||
       !receipt->process->exitTime100ns() || PlaytimeProof::recoverReceipt(root,pack,key,owner) ||
       PlaytimeProof::saveReceipt(root,run,pack,key,owner,*receipt->process)) return 20;
    return 0;
}
