#pragma once
#include "../src/discordpresence.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QPointer>
#include <QRegularExpression>
#include <QUuid>
#include <QVariant>
#include <QtEndian>
#include <cstdio>

class WitherDiscordFixture final : public QLocalServer {
public:
    WitherDiscord::Snapshot snapshot{"TestPlayer",{}};
    bool start() {
        setSocketOptions(QLocalServer::UserAccessOption);
        connect(this,&QLocalServer::newConnection,this,[this]{
            while(auto *conn=nextPendingConnection()) {
                conn->setParent(this);
                peer_=conn;
                ++connections_;
                connect(conn,&QLocalSocket::readyRead,conn,[this,conn,buffer=QByteArray()]() mutable {
                    buffer+=conn->readAll();
                    while(buffer.size()>=8) {
                        const auto opcode=qFromLittleEndian<quint32>(buffer.constData());
                        const auto size=qFromLittleEndian<quint32>(buffer.constData()+4);
                        if(size>65536){ok_=false;conn->abort();return;}
                        if(buffer.size()<8+qsizetype(size)) return;
                        const auto raw=buffer.mid(8,size);buffer.remove(0,8+size);
                        if(opcode==4) {if(raw!="test-heartbeat") ok_=false;else ++pongs_;continue;}
                        const auto row=QJsonDocument::fromJson(raw).object();
                        if(opcode==0) {
                            if(row.value("client_id")!=QString::fromLatin1(WitherDiscord::appId) || row.value("v").toInt()!=1) ok_=false;
                            ++hellos_;
                            conn->write(WitherDiscord::frame(3,"test-heartbeat"));
                            const auto ready=WitherDiscord::frame(1,R"({"evt":"READY","cmd":"DISPATCH"})");
                            conn->write(ready.left(7));conn->flush();
                            QTimer::singleShot(20,conn,[conn,ready]{
                                if(conn->state()==QLocalSocket::ConnectedState){conn->write(ready.mid(7));conn->flush();}
                            });
                        } else if(opcode==1 && row.value("cmd")=="SET_ACTIVITY" &&
                                  QRegularExpression(QStringLiteral("^[0-9a-f]{32}$")).match(row.value("nonce").toString()).hasMatch()) {
                            const auto args=row.value("args").toObject();
                            if(args.value("pid").toInteger()!=QCoreApplication::applicationPid() ||
                               (!args.value("activity").isNull() && !args.value("activity").isObject())) ok_=false;
                            received_.append(args.value("activity"));
                            const auto answer=QJsonDocument(QJsonObject{{"cmd","SET_ACTIVITY"},{"nonce",row.value("nonce")}}).toJson(QJsonDocument::Compact);
                            conn->write(WitherDiscord::frame(1,R"({"evt":"ERROR","nonce":"stale"})"));
                            conn->write(WitherDiscord::frame(1,answer));conn->flush();
                        } else ok_=false;
                    }
                });
                connect(conn,&QLocalSocket::disconnected,conn,&QObject::deleteLater);
            }
        });
        return listen("Wither-discord-fixture-"+QUuid::createUuid().toString(QUuid::Id128));
    }
    QString name() const { return serverName(); }
    int verify(QObject *root,DiscordPresence &presence) {
        auto *prefs=root?root->findChild<QObject *>("launcherSettingsState"):nullptr;
        auto *profile=root?root->findChild<QObject *>("profileState"):nullptr;
        if(!prefs || !profile) return 759;
        const auto pause=[](int ms){QEventLoop loop;QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec();};
        const auto wait=[&](auto condition,int ms) {
            QElapsedTimer t;t.start();
            while(ok_ && !condition() && t.elapsed()<ms) pause(15);
            return ok_ && condition();
        };
        const auto change=[&](const QString &field,const QVariant &value) {
            return QMetaObject::invokeMethod(prefs,"write",Q_ARG(QString,field),Q_ARG(QVariant,value)) &&
                QMetaObject::invokeMethod(prefs,"save");
        };
        const auto latest=[&]{return received_.isEmpty()?QJsonObject{}:received_.constLast().toObject();};
        const auto buttons=[&]{return latest().value("buttons").toArray();};
        if(!wait([&]{return !latest().isEmpty();},2500) || connections_!=1 || hellos_!=1 || pongs_!=1 ||
           latest().contains("state") || buttons().size()!=1 ||
           buttons().at(0).toObject().value("url")!=QString(WitherDiscord::landing)+"friend/TestPlayer") return 760;
        const auto date=qint64(1760000000);
        snapshot.game=WitherDiscord::Game{QStringLiteral("  SkyBlock\u202e pack  "),date,
            {{"project","Proj1234"},{"release","Vers1234"},{"sha512",QString(128,'B')},{"path","C:/Private"},{"server","private.invalid"}}};
        presence.refresh();
        if(!wait([&]{return latest().value("state")==QStringLiteral("SkyBlock pack");},1800) ||
           buttons().size()!=2 || latest().value("timestamps").toObject().value("start").toInteger()!=date ||
           buttons().at(1).toObject().value("url")!=QString(WitherDiscord::landing)+"pack/Proj1234/Vers1234/"+QString(128,'b') ||
           QJsonDocument(latest()).toJson().contains("private.invalid")) return 761;
        if(!change("discord",1) || !wait([&]{return !latest().contains("state") && buttons().size()==1;},1600)) return 762;
        if(!change("links",false) || !wait([&]{return !latest().contains("buttons");},1600)) return 763;
        if(!change("links",true) || !change("discord",2)) return 764;
        snapshot.game->published["sha512"]="not-a-published-pin";
        presence.refresh();
        if(!wait([&]{return latest().contains("state") && buttons().size()==1;},1600)) return 764;
        if(!profile->setProperty("offline",true) || !wait([&]{
            return latest().value("details")==QStringLiteral("В лаунчере Wither") && !latest().contains("state") && buttons().isEmpty();
        },1600)) return 765;
        if(!profile->setProperty("offline",false) || !change("language",1) ||
           !wait([&]{return latest().value("details")=="Playing Minecraft via Wither";},1600)) return 766;
        snapshot.game.reset();
        presence.refresh();
        if(!wait([&]{return latest().value("details")=="In the Wither launcher";},1600)) return 767;
        // An oversized frame must drop the socket; reconnect starts with a fresh handshake.
        const auto beforeReconnect=received_.size();
        if(!peer_ || peer_->write(QByteArray::fromHex("0100000001000100"))!=8) return 768;
        peer_->flush();
        if(!wait([&]{return connections_==2 && hellos_==2 && pongs_==2;},9700) ||
           !wait([&]{return received_.size()>beforeReconnect && latest().value("details")=="In the Wither launcher";},1600)) return 768;
        if(!change("discord",0) || !wait([&]{return !received_.isEmpty() && received_.constLast().isNull();},1600)) return 769;
        pause(150);
        if(connections_!=2 || (peer_ && peer_->state()==QLocalSocket::ConnectedState)) return 770;
        if(!change("discord",1) || !wait([&]{return connections_==3 && !latest().isEmpty();},2000)) return 771;
        presence.shutdown();
        if(!wait([&]{return !received_.isEmpty() && received_.constLast().isNull();},1300)) return 772;
        std::puts("Discord fixture: real preferences, ready + split frames, ping/pong, valid public links only, offline privacy, exit clear and recovery after bounded frame rejection.");
        return 0;
    }
private:
    QPointer<QLocalSocket> peer_;
    QList<QJsonValue> received_;
    int connections_=0,hellos_=0,pongs_=0;
    bool ok_=true;
};
