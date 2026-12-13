#pragma once
#include <QByteArray>
#include <QVariantMap>
#include <QUuid>
#include <atomic>
#include <functional>
#include <memory>

namespace LocalStatus {
// A restart invalidates pending joins even if Windows reuses the process ID and port.
struct Session {
    QUuid run;
    quint16 port;
    bool operator==(const Session &) const=default;
};
struct Target {
    quint16 port=25565;
    bool enabled=true;
    bool operator==(const Target &) const=default;
};

// Transport for one status exchange. No caller-supplied host, DNS, login or RCON.
struct Connection {
    virtual ~Connection()=default;
    // 0 means no matching endpoint, -1 means ownership cannot be established.
    virtual qint64 owner(quint16 server,quint16 client)=0;
    virtual quint16 connectLocal(quint16 server,int timeoutMs)=0;
    virtual bool sendRequest(const QByteArray &,int timeoutMs)=0;
    virtual QByteArray receive(int timeoutMs)=0;
};
using Source=std::function<std::unique_ptr<Connection>()>;
std::unique_ptr<Connection> nativeConnection();
QVariantMap query(Target target,qint64 pid,const Source &source,const std::atomic_bool &cancelled);

// Decode the Windows owner table for the exact loopback listener or connection.
qint64 ownerInTable(QByteArrayView table,bool ipv6,quint16 server,quint16 client);
}
