#include "launcherupdatetrust.h"
#include <QCryptographicHash>
#include <QIODevice>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QVersionNumber>
#include <algorithm>
#include <cstring>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#elif defined(WITHER_UPDATE_OPENSSL)
#include <openssl/evp.h>
#include <openssl/x509.h>
#endif

namespace LauncherUpdateTrust {
namespace {
// DER SubjectPublicKeyInfo prefix: id-ecPublicKey, named prime256v1, uncompressed point.
const QByteArray p256Prefix=QByteArray::fromHex("3059301306072a8648ce3d020106082a8648ce3d03010703420004");
bool p256(const QByteArray &key) {return key.size()==91 && key.startsWith(p256Prefix);}
QVersionNumber version(const QString &v) {
    static const QRegularExpression pattern(QStringLiteral(R"(\A(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\z)"));
    return pattern.match(v).hasMatch()?QVersionNumber::fromString(v):QVersionNumber{};
}
bool safeHttps(const QUrl &url) {
    return url.isValid() && url.scheme()==QStringLiteral("https") && !url.host().isEmpty() &&
           !url.hasFragment() && !url.authority(QUrl::FullyEncoded).contains('@') &&
           (url.port(443)>0 && url.port(443)<=65535) && !url.path().isEmpty();
}
bool sameOrigin(const QUrl &a,const QUrl &b) {
    return a.host()==b.host() && a.port(443)==b.port(443);
}
QByteArray base64(const QJsonValue &value) {
    const auto raw=value.toString().toLatin1();
    const auto data=QByteArray::fromBase64Encoding(raw,QByteArray::AbortOnBase64DecodingErrors);
    return data && data.decoded.toBase64()==raw ? data.decoded : QByteArray{};
}
QByteArray derToRaw(const QByteArray &der) {
    // An ECDSA P-256 signature fits one-byte DER lengths. Require canonical unsigned integers.
    if(der.size()<8 || der.size()>72 || uchar(der[0])!=0x30 || uchar(der[1])!=der.size()-2) return {};
    QByteArray raw(64,'\0');
    qsizetype pos=2;
    for(int part=0;part<2;++part) {
        if(pos+2>der.size() || uchar(der[pos++])!=0x02) return {};
        const auto n=qsizetype(uchar(der[pos++]));
        if(n<1 || n>33 || pos+n>der.size()) return {};
        const auto first=uchar(der[pos]);
        if(first&0x80) return {};
        const bool prefix=first==0;
        if(prefix && (n<2 || !(uchar(der[pos+1])&0x80))) return {};
        const auto size=n-int(prefix);
        if(size>32) return {};
        std::memcpy(raw.data()+part*32+32-size,der.constData()+pos+int(prefix),size);
        pos+=n;
    }
    return pos==der.size()?raw:QByteArray{};
}
}

bool supported() {
#if defined(Q_OS_WIN) || defined(WITHER_UPDATE_OPENSSL)
    return true;
#else
    return false;
#endif
}

bool configured(const Policy &policy) {
    return supported() && p256(policy.publicKey) && safeHttps(policy.feed) &&
           !policy.platform.isEmpty() && !policy.package.isEmpty() && !version(policy.currentVersion).isNull();
}

bool signatureValid(const QByteArray &payload,const QByteArray &der,const QByteArray &spki) {
    if(payload.isEmpty() || payload.size()>maxManifest || !p256(spki)) return false;
    auto raw=derToRaw(der);
    if(raw.isEmpty()) return false;
#if defined(Q_OS_WIN)
    BCRYPT_ALG_HANDLE alg=nullptr;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_ECDSA_P256_ALGORITHM,nullptr,0)<0) return false;
    BCRYPT_ECCKEY_BLOB header{BCRYPT_ECDSA_PUBLIC_P256_MAGIC,32};
    QByteArray blob(reinterpret_cast<const char*>(&header),sizeof(header));
    blob.append(spki.last(64));
    BCRYPT_KEY_HANDLE key=nullptr;
    bool ok=false;
    if(BCryptImportKeyPair(alg,nullptr,BCRYPT_ECCPUBLIC_BLOB,&key,
                          reinterpret_cast<PUCHAR>(blob.data()),ULONG(blob.size()),0)>=0) {
        auto hash=QCryptographicHash::hash(payload,QCryptographicHash::Sha256);
        ok=BCryptVerifySignature(key,nullptr,reinterpret_cast<PUCHAR>(hash.data()),32,
                                 reinterpret_cast<PUCHAR>(raw.data()),64,0)>=0;
        BCryptDestroyKey(key);
    }
    BCryptCloseAlgorithmProvider(alg,0);
    return ok;
#elif defined(WITHER_UPDATE_OPENSSL)
    auto *bytes=reinterpret_cast<const unsigned char*>(spki.constData());
    auto *key=d2i_PUBKEY(nullptr,&bytes,spki.size());
    if(!key) return false;
    auto *context=EVP_MD_CTX_new();
    const bool ok=context && EVP_DigestVerifyInit(context,nullptr,EVP_sha256(),nullptr,key)==1 &&
        EVP_DigestVerify(context,reinterpret_cast<const unsigned char*>(der.constData()),der.size(),
                         reinterpret_cast<const unsigned char*>(payload.constData()),payload.size())==1;
    EVP_MD_CTX_free(context);
    EVP_PKEY_free(key);
    return ok;
#else
    return false;
#endif
}

static Result checkKind(const QByteArray &manifest,const Policy &policy,bool installer) {
    if(!configured(policy) || manifest.isEmpty() || manifest.size()>maxManifest) return {};
    const auto envelope=QJsonDocument::fromJson(manifest).object();
    if(envelope.size()!=2) return {};
    const auto payload=base64(envelope.value("Payload")),sig=base64(envelope.value("Signature"));
    if(!signatureValid(payload,sig,policy.publicKey)) return {};
    const auto body=QJsonDocument::fromJson(payload).object();
    if(body.value("Product")!=QStringLiteral("WitherCC") || body.value("Channel")!=QStringLiteral("stable") ||
       body.value("Platform")!=policy.platform || body.value("Package")!=policy.package) return {};
    const auto remoteText=body.value("Version").toString();
    const auto remote=version(remoteText);
    const auto urlText=body.value("Url").toString();
    const QUrl url(urlText,QUrl::StrictMode);
    const auto size=body.value("Size").toInteger(-1);
    const auto hex=body.value("Sha256").toString();
    static const QRegularExpression digest(QStringLiteral(R"(\A[0-9a-fA-F]{64}\z)"));
    const bool target=installer ?
        policy.platform==QStringLiteral("windows-x64") && policy.package==QStringLiteral("full-installer-exe") &&
        policy.feed.path()==QStringLiteral("/updates/windows-x64/stable.json") && !policy.feed.hasQuery() &&
        url==policy.feed.resolved(QUrl(remoteText+QStringLiteral("/WitherInstaller.exe"))) && !url.hasQuery() :
        policy.package!=QStringLiteral("full-installer-exe") && url.path().endsWith(QStringLiteral(".zip"),Qt::CaseInsensitive);
    if(remote.isNull() || size<128 || size>maxPackage || !digest.match(hex).hasMatch() ||
       !safeHttps(url) || !sameOrigin(url,policy.feed) || !target) return {};
    if(policy.requireImmutableLinuxAsset &&
       (policy.platform!=QStringLiteral("linux-x64") || policy.package!=QStringLiteral("portable-zip") ||
        policy.feed.toEncoded()!=QByteArrayLiteral("https://witherlauncher.top/updates/linux-x64/stable.json") ||
        urlText!=QStringLiteral("https://witherlauncher.top/updates/linux-x64/Wither-%1-linux-x64-update.zip").arg(remoteText))) return {};
    if(QVersionNumber::compare(remote,version(policy.currentVersion))<=0) return {Status::Current,{}};
    return {Status::Available,{remoteText,url,size,QByteArray::fromHex(hex.toLatin1())}};
}

Result check(const QByteArray &manifest,const Policy &policy) {
    return checkKind(manifest,policy,false);
}

Result checkWindowsInstaller(const QByteArray &manifest,const Policy &policy) {
#ifdef Q_OS_WIN
    return checkKind(manifest,policy,true);
#else
    Q_UNUSED(manifest);Q_UNUSED(policy);
    return {};
#endif
}

bool verifyPackage(QIODevice &file,const Release &release) {
    if(!file.isOpen() || !file.isReadable() || file.isSequential() || release.bytes<128 ||
       release.bytes>maxPackage || release.sha256.size()!=32 || file.size()!=release.bytes || !file.seek(0)) return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 remaining=release.bytes;
    while(remaining>0) {
        const auto chunk=file.read(qMin<qint64>(131072,remaining));
        if(chunk.isEmpty()) return false;
        hash.addData(chunk);
        remaining-=chunk.size();
    }
    return file.atEnd() && hash.result()==release.sha256;
}
}
