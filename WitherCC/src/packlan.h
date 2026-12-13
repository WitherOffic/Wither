#pragma once
#include <QHostAddress>
#include <QVariantMap>
#include <optional>
class ContentTransfer;
namespace PackShareImport { struct Prepared; }

namespace PackLan {
struct Invite {
    QHostAddress host;
    quint16 port=0;
    QByteArray pin,key,digest;
    qint64 size=0;
    QVariantMap preview;
    bool internet=false;
    qint64 expires=0;
};
std::optional<Invite> decode(const QString &text);
bool available();
#ifdef WITHER_DIRECT_TEST
PackShareImport::Prepared prepareInternetFixture(const Invite &,const QString &,quint16,ContentTransfer &);
#endif
PackShareImport::Prepared prepare(const Invite &invite,const QString &root,ContentTransfer &meter);
}
