#include "packlansend.h"
#include "packpeeraddress.h"
#include <QNetworkProxy>
#include "contenttransfer.h"
#include <memory>
#include "packfiles.h"
#include "relaycode.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <QtEndian>
#ifdef Q_OS_WIN
#include <windows.h>
#include <wincrypt.h>
#include <ncrypt.h>
#endif

namespace {
using PackPeerAddress::localV4;
using PackPeerAddress::publicIp;
void wipe(QByteArray &bytes) {
    volatile char *p=bytes.data();
    for(qsizetype i=0;i<bytes.size();++i) p[i]=0;
}
bool identity(QSslCertificate &certificate,QSslKey &privateKey) {
#ifdef Q_OS_WIN
    NCRYPT_PROV_HANDLE provider=0;
    NCRYPT_KEY_HANDLE key=0;
    if(NCryptOpenStorageProvider(&provider,MS_KEY_STORAGE_PROVIDER,0)) return false;
    const auto release=qScopeGuard([&]{if(key) NCryptFreeObject(key); NCryptFreeObject(provider);});
    if(NCryptCreatePersistedKey(provider,&key,NCRYPT_RSA_ALGORITHM,nullptr,0,0)) return false;
    DWORD size=2048, policy=NCRYPT_ALLOW_EXPORT_FLAG|NCRYPT_ALLOW_PLAINTEXT_EXPORT_FLAG;
    if(NCryptSetProperty(key,NCRYPT_LENGTH_PROPERTY,reinterpret_cast<PBYTE>(&size),sizeof(size),0) ||
       NCryptSetProperty(key,NCRYPT_EXPORT_POLICY_PROPERTY,reinterpret_cast<PBYTE>(&policy),sizeof(policy),0) ||
       NCryptFinalizeKey(key,0)) return false;
    DWORD len=0;
    if(!CertStrToNameW(X509_ASN_ENCODING,L"CN=Wither direct sharing",CERT_X500_NAME_STR,nullptr,nullptr,&len,nullptr)) return false;
    QByteArray subject(len,0);
    if(!CertStrToNameW(X509_ASN_ENCODING,L"CN=Wither direct sharing",CERT_X500_NAME_STR,nullptr,
                       reinterpret_cast<PBYTE>(subject.data()),&len,nullptr)) return false;
    CERT_NAME_BLOB name{len,reinterpret_cast<PBYTE>(subject.data())};
    CRYPT_ALGORITHM_IDENTIFIER alg{const_cast<char *>(szOID_RSA_SHA256RSA),{}};
    const auto utc=[](const QDateTime &t) {
        const auto d=t.date(); const auto h=t.time();
        return SYSTEMTIME{WORD(d.year()),WORD(d.month()),0,WORD(d.day()),WORD(h.hour()),WORD(h.minute()),WORD(h.second()),0};
    };
    auto start=utc(QDateTime::currentDateTimeUtc().addSecs(-300)),end=utc(QDateTime::currentDateTimeUtc().addSecs(7200));
    const auto cert=CertCreateSelfSignCertificate(key,&name,CERT_CREATE_SELFSIGN_NO_KEY_INFO,nullptr,&alg,&start,&end,nullptr);
    if(!cert) return false;
    const auto freeCert=qScopeGuard([&]{CertFreeCertificateContext(cert);});
    if(NCryptExportKey(key,0,NCRYPT_PKCS8_PRIVATE_KEY_BLOB,nullptr,nullptr,0,&len,0)) return false;
    QByteArray der(len,0);
    const auto burn=qScopeGuard([&]{wipe(der);});
    if(NCryptExportKey(key,0,NCRYPT_PKCS8_PRIVATE_KEY_BLOB,nullptr,reinterpret_cast<PBYTE>(der.data()),len,&len,0)) return false;
    certificate=QSslCertificate(QByteArray(reinterpret_cast<const char *>(cert->pbCertEncoded),cert->cbCertEncoded),QSsl::Der);
    privateKey=QSslKey(der,QSsl::Rsa,QSsl::Der,QSsl::PrivateKey);
    return !certificate.isNull() && !privateKey.isNull();
#else
    Q_UNUSED(certificate);
    Q_UNUSED(privateKey);
    return false;
#endif
}
class Listener final:public QTcpServer {
protected:
    void incomingConnection(qintptr descriptor) override {
        auto *socket=new QSslSocket(this);
        if(!socket->setSocketDescriptor(descriptor)) {delete socket;return;}
        addPendingConnection(socket);
    }
};
}

bool PackLanSend::available() {
#ifdef Q_OS_WIN
    return QSslSocket::supportsSsl();
#else
    return false;
#endif
}
static QStringList assignedAddresses(bool internet) {
    QStringList rows;
    for(const auto &net:QNetworkInterface::allInterfaces()) {
        if(!net.flags().testFlag(QNetworkInterface::IsUp) || !net.flags().testFlag(QNetworkInterface::IsRunning)) continue;
        for(const auto &entry:net.addressEntries())
            if(localV4(entry.ip()) || (internet && publicIp(entry.ip()))) rows.append(entry.ip().toString());
    }
    rows.removeDuplicates();
    rows.sort();
    return rows;
}
QStringList PackLanSend::addresses() { return assignedAddresses(false); }
QStringList PackLanSend::internetAddresses() { return assignedAddresses(true); }

bool PackLanSend::validInternetEndpoint(const InternetEndpoint &endpoint) {
    const QHostAddress bind(endpoint.bindAddress), advertised(endpoint.publicAddress);
    return endpoint.localPort>=1024 && endpoint.publicPort>=1024 &&
           advertised.toString()==endpoint.publicAddress && publicIp(advertised) &&
           bind.toString()==endpoint.bindAddress && bind.protocol()==advertised.protocol() &&
           (localV4(bind) || (publicIp(bind) && bind==advertised)) &&
           internetAddresses().contains(endpoint.bindAddress);
}

static QString servePeer(const QHostAddress &bind,quint16 bindPort,const QHostAddress &advertised,
                         quint16 advertisedPort,bool fixture,const QString &archive,const QString &title,int mods,
                         ContentTransfer &meter,const std::function<void(const QString &)> &publish) {
    if(!PackLanSend::available() || !publish || (fixture && !bind.isLoopback()))
        return QStringLiteral("Direct sharing is unavailable.");
    const bool internet=!advertised.isNull();
    const QFileInfo metadata(archive);
    QFile file(archive);
    if(!metadata.isAbsolute() || PackFiles::redirected(metadata) || !PackFiles::plainDirectoryTree(metadata.absolutePath()) ||
       !file.open(QIODevice::ReadOnly) || file.size()<22 || file.size()>RelayCode::limit)
        return QStringLiteral("Не удалось открыть подготовленный ZIP.");
    const qint64 size=file.size();
    QCryptographicHash sha(QCryptographicHash::Sha256);
    while(!file.atEnd()) {
        if(meter.cancelled()) return {};
        const auto part=file.read(131072);
        if(part.isEmpty()) return QStringLiteral("Не удалось прочитать подготовленный ZIP.");
        sha.addData(part);
    }
    QSslCertificate cert;
    QSslKey privateKey;
    if(meter.cancelled()) return {};
    if(!identity(cert,privateKey)) return QStringLiteral("Не удалось создать временный ключ для передачи.");
    auto config=QSslConfiguration::defaultConfiguration();
    config.setLocalCertificate(cert);
    config.setPrivateKey(privateKey);
    config.setProtocol(QSsl::TlsV1_2OrLater);
    config.setPeerVerifyMode(QSslSocket::VerifyNone); // Client demonstrates possession of the scoped random code.
    Listener server;
    server.setProxy(QNetworkProxy::NoProxy);
    server.setMaxPendingConnections(1);
    server.setListenBacklogSize(4);
    if(!server.listen(bind,bindPort)) return QStringLiteral("Не удалось открыть локальную передачу.");
    QByteArray key(32,0);
    auto *random=QRandomGenerator::system();
    for(int i=0;i<32;i+=4) qToBigEndian(random->generate(),reinterpret_cast<uchar *>(key.data()+i));
    const auto burn=qScopeGuard([&]{wipe(key);});
    const auto expires=QDateTime::currentSecsSinceEpoch()+3600;
    QJsonObject invite{{"Ip",(internet?advertised:bind).toString()},
        {"Port",int(internet?advertisedPort:server.serverPort())},
        {"Cert",QString::fromLatin1(cert.digest(QCryptographicHash::Sha256).toHex())},
        {"Key",QString::fromLatin1(key.toHex())},{"Size",size},{"Digest",QString::fromLatin1(sha.result().toHex())},
        {"Internet",internet},{"Preview",QJsonObject{{"Name",RelayCode::clean(title,64)},{"ModCount",qBound(0,mods,100000)}}}};
    if(internet) invite.insert("Expires",QJsonValue(expires));
    const auto bytes=QJsonDocument(invite).toJson(QJsonDocument::Compact);
    const auto code=(internet?QStringLiteral("wither-net:"):QStringLiteral("wither-pack:"))+
        QString::fromLatin1(bytes.toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals));
    if(code.size()>1024) return QStringLiteral("Не удалось создать локальный код.");
    if(meter.cancelled()) return {};
    publish(code);
    meter.expected.store(size);meter.copied.store(0);
    QElapsedTimer life;life.start();
    const auto active=[&]{return !meter.cancelled() && life.elapsed()<3600000 && QDateTime::currentSecsSinceEpoch()<expires;};
    while(active()) {
        if(!server.hasPendingConnections()) server.waitForNewConnection(160);
        auto *raw=server.nextPendingConnection();
        if(!raw) continue;
        const std::unique_ptr<QSslSocket> socket(static_cast<QSslSocket *>(raw));
        if(fixture ? !socket->peerAddress().isLoopback() :
           (internet ? !(localV4(socket->peerAddress()) || publicIp(socket->peerAddress())) : !localV4(socket->peerAddress()))) continue;
        socket->setReadBufferSize(64);
        socket->setSslConfiguration(config);
        socket->startServerEncryption();
        QElapsedTimer idle;idle.start();
        while(!socket->isEncrypted() && active() && idle.elapsed()<5000 && socket->state()!=QAbstractSocket::UnconnectedState)
            socket->waitForEncrypted(160);
        if(!socket->isEncrypted() || !active()) continue;
        QByteArray header;
        const auto eraseHeader=qScopeGuard([&]{wipe(header);});
        idle.restart();
        while(header.size()<40 && active() && idle.elapsed()<5000 && socket->state()!=QAbstractSocket::UnconnectedState) {
            if(!socket->bytesAvailable()) socket->waitForReadyRead(160);
            header+=socket->read(40-header.size());
        }
        if(header.size()!=40 || !active()) continue;
        unsigned char mismatch=0;
        for(int i=0;i<32;++i) mismatch|=static_cast<unsigned char>(header[i]^key[i]);
        const auto offset=qFromBigEndian<quint64>(reinterpret_cast<const uchar *>(header.constData()+32));
        if(mismatch || offset>=quint64(size) || !file.seek(qint64(offset))) continue;
        const auto send=[&](const QByteArray &part) {
            if(!active() || socket->write(part)!=part.size()) return false;
            idle.restart();
            while(socket->bytesToWrite()+socket->encryptedBytesToWrite()>0 && active() &&
                  socket->state()!=QAbstractSocket::UnconnectedState && idle.elapsed()<25000)
                socket->waitForBytesWritten(160);
            return active() && socket->state()!=QAbstractSocket::UnconnectedState &&
                   socket->bytesToWrite()+socket->encryptedBytesToWrite()==0;
        };
        if(!send(QByteArray(1,'\1'))) continue;
        while(file.pos()<size && active()) {
            const auto part=file.read(qMin<qint64>(131072,size-file.pos()));
            if(part.isEmpty() || !send(part)) break;
            meter.copied.store(file.pos());
        }
        socket->disconnectFromHost();
    }
    if(meter.cancelled()) return {};
    return QStringLiteral("Срок локальной передачи истёк.");
}

QString PackLanSend::serve(const QString &address,const QString &archive,const QString &title,int mods,
                           ContentTransfer &meter,const std::function<void(const QString &)> &publish) {
    if(!addresses().contains(address)) return QStringLiteral("Выбери доступный адрес локальной сети.");
    return servePeer(QHostAddress(address),0,{},0,false,archive,title,mods,meter,publish);
}

QString PackLanSend::serveInternet(const InternetEndpoint &endpoint,const QString &archive,const QString &title,int mods,
                                   ContentTransfer &meter,const std::function<void(const QString &)> &publish) {
    if(!validInternetEndpoint(endpoint)) return QStringLiteral("Проверь локальный и публичный IP и порты.");
    return servePeer(QHostAddress(endpoint.bindAddress),endpoint.localPort,QHostAddress(endpoint.publicAddress),
                     endpoint.publicPort,false,archive,title,mods,meter,publish);
}

#ifdef WITHER_DIRECT_TEST
QString PackLanSend::serveInternetFixture(quint16 port,const QString &archive,const QString &title,int mods,
                                          ContentTransfer &meter,const std::function<void(const QString &)> &publish) {
    if(port<1024) return QStringLiteral("Fixture port refused.");
    return servePeer(QHostAddress::LocalHost,port,QHostAddress(QStringLiteral("1.1.1.1")),port,
                     true,archive,title,mods,meter,publish);
}
#endif