#include "packlan.h"
#include "packpeeraddress.h"
#include "packshareimport.h"
#include "relaycode.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QScopeGuard>
#include <QSslCertificate>
#include <QSslError>
#include <QSslSocket>
#include <QNetworkProxy>
#include <QStorageInfo>
#include <QThread>
#include <QtEndian>

namespace {
using PackPeerAddress::localV4;
using PackPeerAddress::publicIp;
bool validRoute(const PackLan::Invite &invite) {
    if(!invite.internet) return localV4(invite.host);
    const auto now=QDateTime::currentSecsSinceEpoch();
    return publicIp(invite.host) && invite.expires>now && invite.expires<=now+65*60;
}
QByteArray binary(const QJsonValue &value) {
    static const QRegularExpression hex(R"(\A[0-9a-fA-F]{64}\z)");
    const auto text=value.toString();
    return hex.match(text).hasMatch()?QByteArray::fromHex(text.toLatin1()):QByteArray{};
}
void wipe(QByteArray &bytes) {
    volatile char *p=bytes.data();
    for(qsizetype i=0;i<bytes.size();++i) p[i]=0;
}
bool equal(const QByteArray &a,const QByteArray &b) {
    if(a.size()!=b.size()) return false;
    unsigned char delta=0;
    for(qsizetype i=0;i<a.size();++i) delta|=static_cast<unsigned char>(a[i]^b[i]);
    return delta==0;
}
bool certificateMatches(const QSslCertificate &cert,const QByteArray &pin) {
    const auto now=QDateTime::currentDateTimeUtc();
    return !cert.isNull() && cert.effectiveDate()<=now && cert.expiryDate()>now &&
           equal(cert.digest(QCryptographicHash::Sha256),pin);
}
enum class Result { Done, Interrupted, Pin, Rejected, Disk };
Result copy(const PackLan::Invite &invite,const QHostAddress &host,quint16 port,
            QFile &file,QCryptographicHash &sha,ContentTransfer &meter) {
    if(!validRoute(invite)) return Result::Interrupted;
    QSslSocket socket;
    socket.setProtocol(QSsl::TlsV1_2OrLater);
    if(invite.internet) socket.setProxy(QNetworkProxy::NoProxy);
    socket.setPeerVerifyMode(QSslSocket::VerifyPeer);
    socket.setReadBufferSize(256*1024);
    bool rejectedCertificate=false;
    QObject::connect(&socket,&QSslSocket::sslErrors,&socket,[&](const QList<QSslError> &errors){
        if(!certificateMatches(socket.peerCertificate(),invite.pin)) {rejectedCertificate=true;return;}
        for(const auto &err:errors) {
            switch(err.error()) {
            case QSslError::SelfSignedCertificate: case QSslError::SelfSignedCertificateInChain:
            case QSslError::UnableToGetLocalIssuerCertificate: case QSslError::UnableToVerifyFirstCertificate:
            case QSslError::CertificateUntrusted: case QSslError::HostNameMismatch: break;
            default: rejectedCertificate=true;return;
            }
        }
        // Only this connection and only the exact, still-valid certificate in the code.
        socket.ignoreSslErrors(errors);
    });
    QElapsedTimer idle;idle.start();
    socket.connectToHostEncrypted(host.toString(),port);
    while(!socket.isEncrypted() && !meter.cancelled() && validRoute(invite) && idle.elapsed()<8000) {
        socket.waitForEncrypted(160);
        if(rejectedCertificate || socket.state()==QAbstractSocket::UnconnectedState) break;
    }
    if(rejectedCertificate) return Result::Pin;
    if(!socket.isEncrypted() || meter.cancelled() || !validRoute(invite)) return Result::Interrupted;
    if(!certificateMatches(socket.peerCertificate(),invite.pin)) return Result::Pin;
    auto header=invite.key;
    header.resize(40);
    qToBigEndian<quint64>(quint64(file.pos()),reinterpret_cast<uchar *>(header.data()+32));
    const auto written=socket.write(header);
    wipe(header);
    if(written!=40) return Result::Interrupted;
    auto read=[&](qint64 bytes,int deadline) {
        idle.restart();
        while(!meter.cancelled() && validRoute(invite) && !socket.bytesAvailable() && idle.elapsed()<deadline &&
              socket.state()!=QAbstractSocket::UnconnectedState)
            socket.waitForReadyRead(160);
        return meter.cancelled() || !validRoute(invite)?QByteArray{}:socket.read(bytes);
    };
    const auto response=read(1,8000);
    if(response.isEmpty()) return Result::Interrupted;
    if(response[0]!=1) return Result::Rejected;
    while(file.pos()<invite.size) {
        const auto data=read(qMin<qint64>(131072,invite.size-file.pos()),25000);
        if(data.isEmpty()) return Result::Interrupted;
        if(file.write(data)!=data.size()) return Result::Disk;
        sha.addData(data);
        meter.copied.store(file.pos());
    }
    return Result::Done;
}
}

bool PackLan::available() {return QSslSocket::supportsSsl();}
std::optional<PackLan::Invite> PackLan::decode(const QString &text) {
    const bool direct=text.startsWith("wither-net:");
    const QString prefix=direct?"wither-net:":"wither-pack:";
    static const QRegularExpression chars(R"(\A[A-Za-z0-9_-]+\z)");
    if(text.size()<40 || text.size()>1024 || !text.startsWith(prefix) ||
       !chars.match(text.mid(prefix.size())).hasMatch()) return {};
    const auto bytes=QByteArray::fromBase64Encoding(text.mid(prefix.size()).toLatin1(),
        QByteArray::Base64UrlEncoding|QByteArray::AbortOnBase64DecodingErrors);
    if(!bytes) return {};
    const auto json=QJsonDocument::fromJson(bytes.decoded).object();
    const auto ip=json.value("Ip").toString();
    const QHostAddress host(ip);
    const int port=json.value("Port").toInt(-1);
    const auto size=json.value("Size").toInteger(-1);
    const auto pin=binary(json.value("Cert")),key=binary(json.value("Key")),digest=binary(json.value("Digest"));
    const auto internet=json.value("Internet");
    const auto expiry=json.value("Expires").toInteger();
    if(host.toString()!=ip || port<1024 || port>65535 || size<22 || size>RelayCode::limit ||
       (direct ? internet!=QJsonValue(true) : (!internet.isUndefined() && internet!=QJsonValue(false))) ||
       pin.isEmpty() || key.isEmpty() || digest.isEmpty()) return {};
    Invite out{host,quint16(port),pin,key,digest,size,{},direct,expiry};
    if(!validRoute(out)) return {};
    const auto data=json.value("Preview").toObject();
    if(data.value("Kind")=="screenshot") return {};
    const auto names=[](const QJsonValue &input,int limit) {
        QStringList result;
        const auto rows=input.toArray();
        for(qsizetype n=0;n<qMin<qsizetype>(8,rows.size());++n) {
            const auto leaf=RelayCode::clean(rows[n].toString(),limit);
            if(!leaf.isEmpty()) result.append(leaf);
        }
        return result;
    };
    out.preview={{"lan",!direct},{"internetDirect",direct},{"bytes",size},
        {"hasPreview",!data.isEmpty()},{"name",RelayCode::clean(data["Name"].toString(),64)},
        {"modCount",qBound(0,data["ModCount"].toInt(-1),100000)},{"folders",names(data["Folders"],24)},{"mods",names(data["Mods"],52)}};
    return out;
}

static PackShareImport::Prepared prepareAt(const PackLan::Invite &invite,const QString &root,
                                            const QHostAddress &host,quint16 port,ContentTransfer &meter) {
    const auto fail=[](const QString &s){return PackShareImport::Prepared{s};};
    const auto cancelled=QStringLiteral("Загрузка отменена. Сборка не добавлена.");
    if(!PackLan::available() || !validRoute(invite) || invite.port<1024 || invite.pin.size()!=32 ||
       invite.key.size()!=32 || invite.digest.size()!=32 || invite.size<22 || invite.size>RelayCode::limit)
        return fail(QStringLiteral("Код недействителен, истёк или TLS недоступен."));
    if(meter.cancelled()) return fail(cancelled);
    if(!QDir::isAbsolutePath(root) || !PackFiles::plainDirectoryTree(root))
        return fail(QStringLiteral("Папка библиотеки недоступна."));
    const QStorageInfo disk(root);
    if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<invite.size+64LL*1024*1024)
        return fail(QStringLiteral("Недостаточно места для архива."));
    QTemporaryDir stage(QDir(root).filePath(".wither-lan-XXXXXX"));
    if(!stage.isValid()) return fail(QStringLiteral("Не удалось создать временную папку."));
    const auto path=stage.filePath("archive.zip");
    QFile output(path);
    if(!output.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return fail(QStringLiteral("Не удалось создать временный архив."));
    meter.downloading.store(true);meter.expected.store(invite.size);meter.copied.store(0);
    QCryptographicHash sha(QCryptographicHash::Sha256);
    for(int attempt=0;attempt<3 && output.pos()<invite.size;++attempt) {
        if(meter.cancelled()) return fail(cancelled);
        if(!validRoute(invite)) break;
        const auto result=copy(invite,host,port,output,sha,meter);
        if(result==Result::Done) break;
        if(result==Result::Pin) return fail(QStringLiteral("Сертификат отправителя не совпал с кодом."));
        if(result==Result::Rejected) return fail(QStringLiteral("Отправитель не принял код."));
        if(result==Result::Disk) return fail(QStringLiteral("Не удалось записать архив на диск."));
        for(int i=0;attempt<2 && i<10 && !meter.cancelled();++i) QThread::msleep(100);
    }
    if(meter.cancelled()) return fail(cancelled);
    if(!validRoute(invite)) return fail(QStringLiteral("Код интернет-передачи истёк. Попроси друга создать новый."));
    if(output.pos()!=invite.size) return fail(invite.internet ?
        QStringLiteral("Не удалось скачать сборку. Проверь, что друг ещё раздаёт её и доступен через интернет.") :
        QStringLiteral("Не удалось скачать сборку. Проверь, что друг ещё раздаёт её и вы в одной сети."));
    if(!output.flush()) return fail(QStringLiteral("Не удалось записать архив на диск."));
    output.close();
    if(!equal(sha.result(),invite.digest)) return fail(QStringLiteral("Контрольная сумма не совпала. Архив не импортирован."));
    meter.downloading.store(false);
    return PackShareImport::read(root,path,{}, {},meter);
}

PackShareImport::Prepared PackLan::prepare(const Invite &invite,const QString &root,ContentTransfer &meter) {
    return prepareAt(invite,root,invite.host,invite.port,meter);
}

#ifdef WITHER_DIRECT_TEST
PackShareImport::Prepared PackLan::prepareInternetFixture(const Invite &invite,const QString &root,
                                                        quint16 fixture,ContentTransfer &meter) {
    if(!invite.internet || !fixture) return {QStringLiteral("Fixture transport refused")};
    return prepareAt(invite,root,QHostAddress(QHostAddress::LocalHost),fixture,meter);
}
#endif
