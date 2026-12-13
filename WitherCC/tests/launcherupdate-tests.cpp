#include "../src/launcherupdatetrust.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdio>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    if(argc!=2) return 2;
    const QDir fixtures(app.arguments().at(1));
    const auto read=[&](const QString &name){
        QFile f(fixtures.filePath(name));
        return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
    };
    using namespace LauncherUpdateTrust;
    Policy policy{read("public-key.spki"),QUrl("https://wither-update.test/release.json"),
                  "windows-x64","portable-zip","0.1.98"};
    int total=0,passed=0;
    const auto test=[&](const char *name,bool condition){
        ++total;passed+=condition;
        std::printf("%s %s\n",condition?"PASS":"FAIL",name);
    };
    const auto valid=read("cc-valid.json");
    const auto wpf=read("valid.json");
    const auto envelope=QJsonDocument::fromJson(wpf).object();
    const auto wpfPayload=QByteArray::fromBase64(envelope["Payload"].toString().toLatin1());
    const auto wpfSignature=QByteArray::fromBase64(envelope["Signature"].toString().toLatin1());
    test("Unconfigured trust fails closed",!configured({}) && check(valid,{}).status==Status::Rejected);
    test("WPF ECDSA / DER cross-verification",signatureValid(wpfPayload,wpfSignature,policy.publicKey));
    test("Even correctly signed WPF metadata is rejected",!wpf.isEmpty() && check(wpf,policy).status==Status::Rejected);
    const auto good=check(valid,policy);
    test("Valid signed WitherCC release",good.status==Status::Available && good.release.version=="0.1.99" &&
         good.release.sha256.size()==32 && good.release.bytes==512);
    for(const auto *name:{"cc-same.json","cc-older.json"}) {
        const auto data=read(name);
        test(name,!data.isEmpty() && check(data,policy).status==Status::Current);
    }
    for(const auto *name:{"cc-platform.json","cc-channel.json","cc-package.json","cc-product.json","cc-foreign.json",
           "cc-http.json","cc-port.json","cc-credentials.json","cc-fragment.json","cc-exe.json","cc-invalid-version.json",
           "cc-oversized.json","cc-fractional-size.json","cc-bad-digest.json","tampered.json","malformed-der.json"}) {
        const auto data=read(name);
        test(name,!data.isEmpty() && check(data,policy).status==Status::Rejected);
    }
    auto ccEnvelope=QJsonDocument::fromJson(valid).object();
    auto altered=QByteArray::fromBase64(ccEnvelope["Payload"].toString().toLatin1());
    if(!altered.isEmpty()) altered[altered.size()-1]^=1;
    ccEnvelope["Payload"]=QString::fromLatin1(altered.toBase64());
    test("Altered WitherCC payload",check(QJsonDocument(ccEnvelope).toJson(),policy).status==Status::Rejected);
    auto wrong=policy;wrong.publicKey=read("wrong-key.spki");
    test("Wrong signing key",configured(wrong) && check(valid,wrong).status==Status::Rejected);
    test("Malformed SPKI",!signatureValid(wpfPayload,wpfSignature,policy.publicKey+"Z"));
    test("Trailing DER",!signatureValid(wpfPayload,wpfSignature+"Z",policy.publicKey));
    test("Oversized envelope",check(QByteArray(maxManifest+1,' '),policy).status==Status::Rejected);
    const auto verify=[&](QByteArray image){
        QBuffer f(&image);return f.open(QIODevice::ReadOnly) && verifyPackage(f,good.release);
    };
    const auto file=read("payload.bin");
    test("Exact file size and digest",verify(file));
    test("Reject same-size corruption",!verify(read("payload-corrupt.bin")));
    test("Reject appended bytes",!verify(file+"x"));
    test("Reject missing last byte",!verify(file.chopped(1)));
    std::printf("%d/%d signed update checks passed.\n",passed,total);
    return passed==total?0:1;
}
