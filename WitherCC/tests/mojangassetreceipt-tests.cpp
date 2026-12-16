#include "../src/mojangassetreceipt.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cstdio>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QTemporaryDir root(QDir::current().filePath("asset-receipt-test-XXXXXX"));
    if(!root.isValid()) return 1;
    const auto digest=QString::fromLatin1(QCryptographicHash::hash("clean",QCryptographicHash::Sha1).toHex());
    const auto relative="assets/objects/"+digest.left(2)+"/"+digest;
    const auto path=root.filePath(relative);
    if(!QDir().mkpath(QFileInfo(path).absolutePath())) return 2;
    const auto put=[&](const QByteArray &v,const QDateTime &stamp={}) {
        QFile file(path);
        if(!file.open(QIODevice::ReadWrite|QIODevice::Truncate) || file.write(v)!=v.size() || !file.flush()) return false;
        return !stamp.isValid() || file.setFileTime(stamp,QFileDevice::FileModificationTime);
    };
    if(!put("clean")) return 3;
    ContentTransfer task;
    using namespace PackReadiness;
    const auto validate=[&](MojangAssetReceipt::Session &session) {
        qint64 budget=500;
        const auto fast=session.check(root.path(),digest,5,budget,task);
        return fast?*fast:check(root.path(),relative,5,digest,budget,task);
    };
    MojangAssetReceipt::Session cold(root.path());
    if(validate(cold)!=Match || cold.reused) return 4;
    MojangAssetReceipt::Session warm(root.path());
    if(validate(warm)!=Match || (warm.enabled() && warm.reused!=1)) return 5;
    std::printf("Asset receipt fixture: NTFS=%d warm skipped SHA passes=%lld\n",warm.enabled(),static_cast<long long>(warm.reused));
    if(!put("wrong",QFileInfo(path).lastModified())) return 6;
    MojangAssetReceipt::Session changed(root.path());
    if(validate(changed)!=Unreadable || changed.reused) return 7;
    return 0;
}