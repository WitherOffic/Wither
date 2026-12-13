#include "discordlink.h"
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLocalSocket>
#include <QRegularExpression>
#include <QTimer>
#include <cstdio>
#include <QVariant>

namespace {
constexpr int packetSize=192; // WPF's zero-padded ASCII format.
}
std::optional<WitherDiscordLink::Link> WitherDiscordLink::parseToken(const QString &token) {
    if(token.size()>=packetSize || token.isEmpty()) return {};
    static const QRegularExpression nick(R"(\A[A-Za-z0-9_]{3,16}\z)");
    static const QRegularExpression id(R"(\A[A-Za-z0-9]{8}\z)");
    static const QRegularExpression hash(R"(\A[A-Fa-f0-9]{128}\z)");
    const auto parts=token.split('/');
    if(parts.size()==2 && parts[0]=="friend" && nick.match(parts[1]).hasMatch())
        return Link{token,parts[1],{},{},{}};
    if(parts.size()==4 && parts[0]=="pack" && id.match(parts[1]).hasMatch() &&
       id.match(parts[2]).hasMatch() && hash.match(parts[3]).hasMatch()) {
        const auto digest=parts[3].toLower();
        return Link{"pack/"+parts[1]+"/"+parts[2]+"/"+digest,{},parts[1],parts[2],digest};
    }
    return {};
}
std::optional<WitherDiscordLink::Link> WitherDiscordLink::parseUri(const QString &uri) {
    const QString prefix="wither-offic://open/";
    // Do not decode escapes or interpret query/fragment/authority semantics.
    if(!uri.startsWith(prefix) || uri.size()>=prefix.size()+packetSize) return {};
    return parseToken(uri.mid(prefix.size()));
}

QString DiscordLinkReceiver::nameFor(const QString &scope) {
    auto root=QFileInfo(scope).canonicalFilePath();
    if(root.isEmpty() || !QFileInfo(root).isDir()) return {};
#ifdef Q_OS_WIN
    root=root.toCaseFolded();
#endif
    const auto data=(QDir::homePath()+QChar(0)+root).toUtf8();
    return "Wither-discord-link-v1-"+QString::fromLatin1(QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex());
}

bool DiscordLinkReceiver::listenFor(const QString &scope,Handler deliver) {
    const auto name=nameFor(scope);
    if(name.isEmpty() || isListening() || !deliver) return false;
    setSocketOptions(UserAccessOption);
    setMaxPendingConnections(4);
    if(!listen(name)) return false;
    connect(this,&QLocalServer::newConnection,this,[this,deliver=std::move(deliver)] {
        while(auto *peer=nextPendingConnection()) {
            if(active_>=4) {peer->abort();peer->deleteLater();continue;}
            ++active_;
            peer->setReadBufferSize(packetSize+1);
            auto *expiry=new QTimer(peer);
            expiry->setSingleShot(true);
            connect(expiry,&QTimer::timeout,peer,[peer]{peer->abort();peer->deleteLater();});
            connect(peer,&QObject::destroyed,this,[this]{--active_;});
            connect(peer,&QLocalSocket::disconnected,peer,&QObject::deleteLater);
            const auto read=[peer,expiry,deliver] {
                const auto n=peer->bytesAvailable();
                if(n<packetSize || peer->property("witherInviteComplete").toBool()) return;
                peer->setProperty("witherInviteComplete",true);
                expiry->stop();
                const auto data=peer->read(packetSize+1);
                const auto end=data.indexOf('\0');
                bool accepted=false;
                if(data.size()==packetSize && end>0 && data.mid(end)==QByteArray(packetSize-end,'\0')) {
                    const auto parsed=WitherDiscordLink::parseToken(QString::fromLatin1(data.constData(),end));
                    if(parsed) accepted=deliver(*parsed);
                }
                const auto nwrite=peer->write(accepted?"\1":"\0",1);
                const auto flushed=peer->flush();
                if(qEnvironmentVariableIsSet("WITHER_DISCORD_LINK_TRACE"))
                    std::fprintf(stderr,"Discord local server ack=%d bytes=%lld flushed=%d state=%d pending=%lld\n",accepted,
                                 static_cast<long long>(nwrite),flushed,int(peer->state()),static_cast<long long>(peer->bytesToWrite()));
                // Keep the connection alive briefly for the Windows named-pipe client
                // to consume the acknowledgement. It closes immediately after reading.
                expiry->start(500);
            };
            connect(peer,&QLocalSocket::readyRead,peer,read);
            expiry->start(1200);
            read();
        }
    });
    return true;
}
bool DiscordLinkReceiver::forward(const QString &scope,const WitherDiscordLink::Link &link) {
    const auto expected=WitherDiscordLink::parseToken(link.token);
    const auto name=nameFor(scope);
    if(!expected || name.isEmpty()) return false;
    QLocalSocket peer;
    QElapsedTimer bound;bound.start();
    peer.connectToServer(name,QIODevice::ReadWrite);
    if(!peer.waitForConnected(400) && peer.state()!=QLocalSocket::ConnectedState) return false;
    auto packet=expected->token.toLatin1();
    packet.append(QByteArray(packetSize-packet.size(),'\0'));
    if(peer.write(packet)!=packetSize) return false;
    peer.flush();
    const auto timeLeft=1200-int(bound.elapsed());
    if(!peer.bytesAvailable() && timeLeft>0) peer.waitForReadyRead(timeLeft);
    const auto ack=peer.read(1);
    if(qEnvironmentVariableIsSet("WITHER_DISCORD_LINK_TRACE"))
        std::fprintf(stderr,"Discord local client ack=%s state=%d time=%lld\n",
                     ack.toHex().constData(),int(peer.state()),static_cast<long long>(bound.elapsed()));
    return ack==QByteArray(1,'\1');
}
