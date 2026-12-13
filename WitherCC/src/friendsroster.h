#pragma once
#include <QJsonObject>
#include <QVariantMap>
#include <optional>

// A view of the existing WPF GET /v1/friends envelope, without profile artwork or inferred levels.
std::optional<QVariantMap> parseFriendsRoster(const QJsonObject &body);
