#pragma once
#include "contenttransfer.h"
#include <QIODevice>
#include <QJsonObject>
#include <QUrl>
#include <functional>

namespace RelayUpload {
struct Reply {
    int status=0;
    QJsonObject body;
};
struct Transport {
    std::function<Reply(ContentTransfer &)> config;
    std::function<Reply(const QByteArray &id,qint64 size,ContentTransfer &)> permit;
    std::function<int(const QUrl &confirmed,const QByteArray &ticket,const QByteArray &id,int index,
                      const QByteArray &encrypted,ContentTransfer &)> put;
    bool allowLoopbackFixture=false;
};
struct Result {
    QString code, error;
    explicit operator bool() const { return error.isEmpty() && !code.isEmpty(); }
};
bool available();
bool allowedOrigin(const QUrl &,bool test=false);
// Archive must be a read-only, already approved local snapshot at offset zero. Run off the UI thread.
// Nothing is published to chat by this worker. The capability is returned only after all chunks succeed.
Result send(QIODevice &archive,qint64 length,const QJsonObject &preview,const Transport &,ContentTransfer &);
}
