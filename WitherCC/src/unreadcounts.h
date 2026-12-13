#pragma once
#include <QJsonObject>
#include <QVariantMap>
#include <QVariantList>
#include <optional>

struct UnreadCounts {
    int total=0;
    QVariantMap byPeer;
    QVariantList conversations;
    QString cursor;
};
bool validUnreadCursor(const QString &cursor);
std::optional<UnreadCounts> parseUnreadCounts(const QJsonObject &body);
