#pragma once
#include <QCryptographicHash>
#include <QRegularExpression>
#include <QString>

namespace OfflinePlayer {
inline bool validName(const QString &name) {
    static const QRegularExpression allowed(QStringLiteral(R"(\A[A-Za-z\x{0410}-\x{044F}\x{0401}\x{0451}0-9_]{3,16}\z)"));
    return allowed.match(name).hasMatch();
}
inline QString uuid(const QString &nickname) {
    auto bytes=QCryptographicHash::hash((QStringLiteral("OfflinePlayer:")+nickname).toUtf8(),QCryptographicHash::Md5);
    bytes[6]=char((uchar(bytes.at(6))&15)|48);
    bytes[8]=char((uchar(bytes.at(8))&63)|128);
    return QString::fromLatin1(bytes.toHex());
}
}

