#include "../src/witherinstalledgenerationauth.h"
#include <QCoreApplication>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    using namespace WitherInstalledUpdate::Generation;
    const auto args=app.arguments();
    if(args.size()!=5) return 1;
    const auto slot=args[1];
    const auto old=QDir(slot).filePath("active");
    const auto read=[](const QString &file){ QFile f(file);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray(); };
    const LauncherUpdateTrust::Policy policy{read(args[2]),QUrl("https://wither-update.test/release.json"),
        QStringLiteral("windows-x64"),QStringLiteral("portable-zip"),QStringLiteral("0.40.0")};
    const auto b=read(args[3]), c=read(args[4]);
    const auto bz=QUrl::fromLocalFile(QDir(slot).filePath("payloads/B.zip"));
    const auto cz=QUrl::fromLocalFile(QDir(slot).filePath("payloads/C.zip"));
    const CommittedHead a{QStringLiteral("0.40.0"),LauncherRollbackLab::treeDigest(old),{}};
    const auto checked=[&](const CommittedHead &head,const QByteArray &envelope,const QUrl &archive,const QByteArray &latest,const QUrl &newZip,ContentTransfer &transfer){
        ContentTransfer verifyPrevious; return authorize(policy,slot,head,envelope,archive,latest,newZip,verifyPrevious,transfer);
    };
    ContentTransfer transferA;
    const auto ab=checked(a,{},{},b,bz,transferA);
    if(!ab || ab.release.version!=QStringLiteral("0.40.2")) return 2;
    ContentTransfer transferDirect;
    if(const auto ac=checked(a,{},{},c,cz,transferDirect);
        !ac || ac.release.version!=QStringLiteral("0.40.3")) return 3;
    // Simulate already committed B exclusively in the disposable fixture, no production mutation.
    if(!QDir().rename(old,QDir(slot).filePath("old")) ||
       !QDir().rename(LauncherUpdateStage::runtimePath(*ab.verifiedStage),old)) return 4;
    const CommittedHead h{ab.release.version,ab.runtimeDigest,ab.envelopeDigest};
    ContentTransfer transferB;
    const auto bc=checked(h,b,bz,c,cz,transferB);
    if(!bc || bc.release.version!=QStringLiteral("0.40.3")) return 5;
    ContentTransfer stale;
    if(checked(h,b,bz,b,bz,stale)) return 6;
    auto bad=h; bad.signedEnvelopeDigest[0]=char(bad.signedEnvelopeDigest[0]^0xff);
    ContentTransfer mismatch;
    if(checked(bad,b,bz,c,cz,mismatch)) return 7;
    ContentTransfer wrongZip;
    if(checked(h,b,cz,c,cz,wrongZip)) return 8;
    const auto fakeRuntime=QDir(old).filePath(QStringLiteral("unexpected.txt"));
    QFile f(fakeRuntime);
    if(!f.open(QIODevice::WriteOnly) || f.write("mutated")!=7) return 9;
    f.close();
    ContentTransfer tampered;
    if(checked(h,b,bz,c,cz,tampered)) return 10;
    std::puts("PASS windows publisher-signed head authorization: A->C direct, A->B->C, replay, prior mismatch, wrong retained ZIP, active tree change");
    return 0;
}
