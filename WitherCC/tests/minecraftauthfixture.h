#pragma once
#include "../src/minecraftauth.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QUrlQuery>
#include <QTcpSocket>
#include <atomic>
namespace MinecraftAuthFixture {
using Route=WitherHttp::MinecraftRoute;
using Result=WitherHttp::Result;
inline Result next(Route route,const QByteArray &body,const QByteArray &bearer,ContentTransfer &task,
                   std::atomic_int &called,bool noLicense=false) {
    if(task.cancelled()) return {};
    ++called;
    using Obj=QJsonObject;
    switch(route) {
    case Route::MicrosoftToken:
        if(!bearer.isEmpty()) return {};
        if(body.contains("grant_type=refresh_token")) {
            if(!body.contains("refresh_token=fake-refresh")) return {};
            return {200,Obj{{"access_token","fake-microsoft"},{"scope","XboxLive.signin XboxLive.offline_access"},
                            {"refresh_token","fake-rotated"}},true};
        }
        if(!body.contains("code=example") || !body.contains("code_verifier=")) return {};
        return {200,Obj{{"access_token","fake-microsoft"},{"scope","XboxLive.signin XboxLive.offline_access"},
                        {"refresh_token","fake-refresh"}},true};
    case Route::Xbox:
        if(!body.contains("d=fake-microsoft") || !bearer.isEmpty()) return {};
        return {200,Obj{{"Token","fake-xbox"}},true};
    case Route::Xsts:
        if(!body.contains("fake-xbox") || !bearer.isEmpty()) return {};
        return {200,Obj{{"Token","fake-xsts"},{"DisplayClaims",Obj{{"xui",QJsonArray{Obj{{"uhs","1234"}}}}}}},true};
    case Route::MinecraftLogin:
        if(!body.contains("XBL3.0 x=1234;fake-xsts") || !bearer.isEmpty()) return {};
        return {200,Obj{{"access_token","fake-minecraft"},{"expires_in",3600}},true};
    case Route::Entitlements:
        if(bearer!="fake-minecraft" || !body.isEmpty()) return {};
        return {200,Obj{{"items",noLicense?QJsonArray{}:QJsonArray{Obj{{"name","game_minecraft"}}}}},true};
    case Route::Profile:
        if(bearer!="fake-minecraft" || !body.isEmpty()) return {};
        return {200,Obj{{"name","FixturePlayer"},{"id","1234567890ab4def8123456789ab0123"}},true};
    }
    return {};
}
inline void callback(QObject *owner,const QUrl &auth,bool wrong=false,bool cancel=false,
                     std::function<void(QByteArray)> response={}) {
    const QUrlQuery q(auth);
    const QUrl redirect(q.queryItemValue("redirect_uri",QUrl::FullyDecoded));
    const auto port=redirect.port();
    const auto state=wrong?QByteArray(43,'z'):q.queryItemValue("state",QUrl::FullyDecoded).toLatin1();
    auto *socket=new QTcpSocket(owner);
    QObject::connect(socket,&QTcpSocket::connected,socket,[socket,state,port,cancel]{
        socket->write("GET /?state="+state+(cancel?"&error=access_denied":"&code=example")+
                      " HTTP/1.1\r\nHost: localhost:"+QByteArray::number(port)+"\r\n\r\n");
    });
    QObject::connect(socket,&QTcpSocket::readyRead,socket,[socket]{
        socket->setProperty("reply",socket->property("reply").toByteArray()+socket->readAll());
    });
    QObject::connect(socket,&QTcpSocket::disconnected,socket,[socket,response]{
        const auto bytes=socket->property("reply").toByteArray()+socket->readAll();
        if(response) response(bytes);
        socket->deleteLater();
    });
    socket->connectToHost(QHostAddress::LocalHost,quint16(port));
}
}