#include "localserverstatus.h"
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QTcpSocket>
#include <QThread>
#include <QtEndian>
#ifdef Q_OS_WIN
#include <winsock2.h>
#include <iphlpapi.h>
#endif

namespace LocalStatus {
namespace {
constexpr int maxPacket=512*1024;
constexpr int timeout=3000;
constexpr int chunk=16384;
const QByteArray ip=QByteArray::fromHex("7f000001");
const QByteArray mapped=QByteArray::fromHex("00000000000000000000ffff7f000001");

QByteArray request(quint16 port) {
    // Handshake (protocol -1), status state 1, packet 0 with no payload.
    auto data=QByteArray::fromHex("1300ffffffff0f09")+"127.0.0.1";
    data.append(char(port>>8));
    data.append(char(port&255));
    data.append(QByteArray::fromHex("010100"));
    return data;
}

enum class Decode { More,Invalid,Ok };
Decode varint(QByteArrayView bytes,int &cursor,quint32 &out) {
    out=0;
    for(int shift=0;shift<=28;shift+=7) {
        if(cursor==bytes.size()) return Decode::More;
        const auto next=quint8(bytes[cursor++]);
        if(shift==28 && next>15) return Decode::Invalid;
        out|=quint32(next&127)<<shift;
        if(!(next&128)) return Decode::Ok;
    }
    return Decode::Invalid;
}

bool boundedDepth(QByteArrayView json) {
    bool quoted=false,escape=false;
    int depth=0;
    for(char c:json) {
        if(escape) {escape=false;continue;}
        if(quoted && c=='\\') {escape=true;continue;}
        if(c=='"') quoted=!quoted;
        if(quoted) continue;
        if(c=='[' || c=='{') {if(++depth>32) return false;}
        if(c==']' || c=='}') {if(--depth<0) return false;}
    }
    return !quoted && !depth;
}

Decode decode(const QByteArray &bytes,QVariantMap &out) {
    int pos=0;
    quint32 length=0,id=0,size=0;
    const auto header=varint(bytes,pos,length);
    if(header!=Decode::Ok) return header;
    if(!length || length>maxPacket) return Decode::Invalid;
    if(bytes.size()-pos<length) return Decode::More;
    if(bytes.size()-pos!=length || varint(bytes,pos,id)!=Decode::Ok || id ||
       varint(bytes,pos,size)!=Decode::Ok || !size || bytes.size()-pos!=size)
        return Decode::Invalid;
    const auto json=bytes.mid(pos);
    if(!boundedDepth(json)) return Decode::Invalid;
    const auto status=QJsonDocument::fromJson(json).object();
    if(!status.contains("description") && !status.contains("players") && !status.contains("version"))
        return Decode::Invalid;
    const auto players=status["players"].toObject();
    const int online=players["online"].toInt(-1),capacity=players["max"].toInt(-1);
    if(online>=0) out["online"]=online;
    if(capacity>=0) out["capacity"]=capacity;
    return Decode::Ok;
}

#ifdef Q_OS_WIN
qint64 tableOwner(bool ipv6,quint16 server,quint16 client) {
    QByteArray data;
    ULONG size=0;
    for(int i=0;i<3;++i) {
        const auto code=GetExtendedTcpTable(data.isEmpty()?nullptr:data.data(),&size,FALSE,
            ipv6?AF_INET6:AF_INET,client?TCP_TABLE_OWNER_PID_CONNECTIONS:TCP_TABLE_OWNER_PID_LISTENER,0);
        if(code==NO_ERROR && size<=data.size())
            return ownerInTable(QByteArrayView(data.constData(),size),ipv6,server,client);
        if(code!=ERROR_INSUFFICIENT_BUFFER || size<4 || size>16*1024*1024) return -1;
        data.resize(size);
    }
    return -1;
}
#endif

class Loopback final:public Connection {
    QTcpSocket socket;
public:
    Loopback() {
        socket.setProxy(QNetworkProxy::NoProxy);
        socket.setReadBufferSize(maxPacket+6);
    }
    qint64 owner(quint16 server,quint16 client) override {
#ifdef Q_OS_WIN
        const auto pid=tableOwner(false,server,client);
        return pid==0?tableOwner(true,server,client):pid;
#else
        Q_UNUSED(server)
        Q_UNUSED(client)
        return -1; // Never send a request to an unverified endpoint.
#endif
    }
    quint16 connectLocal(quint16 port,int ms) override {
        socket.connectToHost(QHostAddress::LocalHost,port);
        if(!socket.waitForConnected(ms) || socket.localAddress()!=QHostAddress::LocalHost ||
           socket.peerAddress()!=QHostAddress::LocalHost || socket.peerPort()!=port) return 0;
        return socket.localPort();
    }
    bool sendRequest(const QByteArray &bytes,int ms) override {
        return socket.write(bytes)==bytes.size() &&
               (!socket.bytesToWrite() || (socket.waitForBytesWritten(ms) && !socket.bytesToWrite()));
    }
    QByteArray receive(int ms) override {
        if(!socket.bytesAvailable() && !socket.waitForReadyRead(ms)) return {};
        return socket.read(chunk);
    }
};
}

qint64 ownerInTable(QByteArrayView bytes,bool ipv6,quint16 server,quint16 client) {
    if(bytes.size()<4 || !server) return -1;
    const auto count=qFromLittleEndian<quint32>(bytes.data());
    const int stride=ipv6?56:24;
    if(count>(bytes.size()-4)/stride) return -1;
    const auto &address=ipv6?mapped:ip;
    qint64 owner=0;
    for(quint32 i=0;i<count;++i) {
        const auto row=bytes.sliced(4+i*stride,stride);
        auto number=[&](int pos){return qFromLittleEndian<quint32>(row.data()+pos);};
        auto port=[&](int pos){return qFromBigEndian<quint16>(row.data()+pos);};
        if(number(ipv6?48:0)!=(client?5u:2u) || port(ipv6?20:8)!=server ||
           row.sliced(ipv6?0:4,address.size())!=address || (ipv6 && number(16))) continue;
        if(client && (port(ipv6?44:16)!=client || row.sliced(ipv6?24:12,address.size())!=address ||
                      (ipv6 && number(40)))) continue;
        const auto pid=number(stride-4);
        if(!pid || (owner && owner!=pid)) return -1;
        owner=pid;
    }
    return owner;
}

std::unique_ptr<Connection> nativeConnection() {return std::make_unique<Loopback>();}

QVariantMap query(Target target,qint64 pid,const Source &source,const std::atomic_bool &cancelled) {
    auto result=[&](const QString &kind) {
        return QVariantMap{{"kind",kind},{"port",target.port}};
    };
    if(cancelled || !target.port || pid<=0 || !source) return {};
    if(!target.enabled) return result("disabled");
    QDeadlineTimer deadline(timeout,Qt::PreciseTimer);
    const auto remaining=[&]{return int(deadline.remainingTime());};
    auto connection=source();
    if(!connection) return result("unknown-owner");
    const auto listener=connection->owner(target.port,0);
    if(listener!=pid) return result(listener<0?"unknown-owner":listener==0?"unavailable":"different-process");
    if(cancelled) return {};
    if(!remaining()) return result("unavailable");
    const auto client=connection->connectLocal(target.port,remaining());
    if(!client) return result("unavailable");
    auto owner=connection->owner(target.port,client);
    if(!owner && remaining()>50 && !cancelled) {
        QThread::msleep(50);
        owner=connection->owner(target.port,client);
    }
    if(owner!=pid) return result(owner<=0?"unknown-owner":"different-process");
    if(cancelled) return {};
    if(!remaining()) return result("tcp-only");
    QElapsedTimer elapsed;
    elapsed.start();
    if(!connection->sendRequest(request(target.port),remaining())) return result("tcp-only");
    QByteArray packet;
    auto response=result("minecraft");
    while(!cancelled && remaining()) {
        const auto part=connection->receive(remaining());
        if(part.isEmpty() || part.size()>maxPacket+5-packet.size() || !remaining()) break;
        packet+=part;
        const auto state=decode(packet,response);
        if(state==Decode::Invalid) break;
        if(state==Decode::Ok) {
            if(cancelled) return {};
            response["responseMs"]=(elapsed.nsecsElapsed()+999999)/1000000;
            return response;
        }
    }
    return cancelled?QVariantMap{}:result("tcp-only");
}
}
