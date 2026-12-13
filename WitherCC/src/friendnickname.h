#pragma once
#include <QJsonObject>
#include <QVariantMap>
#include <optional>

std::optional<QVariantMap> parseFriendRequests(const QJsonObject &body);
bool validFriendNickname(const QString &nickname);
std::optional<QVariantMap> parseFriendNickname(const QJsonObject &body,const QString &requested);
