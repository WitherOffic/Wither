#pragma once
#include <QLocalServer>
#include <QString>
#include <functional>
#include <optional>

namespace WitherDiscordLink {
struct Link { QString token,nickname,project,version,sha512; };
std::optional<Link> parseToken(const QString &token);
std::optional<Link> parseUri(const QString &uri);
}

class DiscordLinkReceiver final : public QLocalServer {
public:
    using Handler=std::function<bool(const WitherDiscordLink::Link &)>;
    bool listenFor(const QString &scope, Handler deliver);
    static bool forward(const QString &scope,const WitherDiscordLink::Link &link);
private:
    static QString nameFor(const QString &scope);
    int active_=0;
};
