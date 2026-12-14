#pragma once
#include "../src/playerhead.h"
#include <QThread>

namespace PlayerHeadFixture {
inline QString fakeId() { return QStringLiteral("1234567890ab4def8123456789abcdef"); }
inline QString fakeHash() { return QString(64,'a'); }
inline QByteArray wire(const QUrl &url,qint64,ContentTransfer &task) {
    const auto id=fakeId();
    const QString hermit="20200000000040008000000000000001";
    const QString fast="20200000000040008000000000000007";
    const auto suffix=url.path().section('/',-1);
    const bool slowPeer=suffix=="Hermit" || suffix==hermit;
    const bool fastPeer=suffix=="FastPal" || suffix==fast;
    if((slowPeer || fastPeer) && (url.host()=="api.mojang.com" || url.host()=="sessionserver.mojang.com")) {
        const QString other=slowPeer?hermit:fast;
        const QString name=slowPeer?"Hermit":"FastPal";
        if(url.host()=="api.mojang.com") {
            if(slowPeer) for(int i=0;i<35 && !task.cancelled();++i) QThread::msleep(20);
            return QJsonDocument(QJsonObject{{"name",name},{"id",other}}).toJson();
        }
        const auto skin=QJsonObject{{"url","https://textures.minecraft.net/texture/"+fakeHash()}};
        const auto body=QJsonDocument(QJsonObject{{"profileName",name},{"profileId",other},
            {"textures",QJsonObject{{"SKIN",skin}}}}).toJson(QJsonDocument::Compact).toBase64();
        return QJsonDocument(QJsonObject{{"id",other},{"name",name},
            {"properties",QJsonArray{QJsonObject{{"name","textures"},{"value",QString::fromLatin1(body)}}}}}).toJson();
    }
    if(url==QUrl("https://api.mojang.com/users/profiles/minecraft/FreshGuest"))
        return QJsonDocument(QJsonObject{{"name","FreshGuest"},{"id",id}}).toJson();
    if(url==QUrl("https://sessionserver.mojang.com/session/minecraft/profile/"+id)) {
        const auto texture=QJsonObject{{"url","http://textures.minecraft.net/texture/"+fakeHash()}};
        const auto textureBody=QJsonObject{{"profileName","FreshGuest"},{"profileId",id},
            {"textures",QJsonObject{{"SKIN",texture}}}};
        return QJsonDocument(QJsonObject{{"id",id},{"name","FreshGuest"},
            {"properties",QJsonArray{QJsonObject{{"name","textures"},
                {"value",QString::fromLatin1(QJsonDocument(textureBody).toJson(QJsonDocument::Compact).toBase64())}}}}}).toJson();
    }
    if(url==QUrl("https://textures.minecraft.net/texture/"+fakeHash())) {
        QImage skin(64,64,QImage::Format_ARGB32);
        skin.fill(Qt::transparent);
        for(int y=8;y<16;++y)
            for(int x=8;x<16;++x) skin.setPixelColor(x,y,y<10?QColor("#42334b"):QColor("#dcaa85"));
        skin.setPixelColor(10,12,QColor("#547d79"));
        skin.setPixelColor(13,12,QColor("#547d79"));
        QBuffer file; file.open(QIODevice::WriteOnly);
        return skin.save(&file,"PNG")?file.data():QByteArray{};
    }
    return {};
}
inline QVariantMap account(const QString &id,const QString &nick,ContentTransfer &task) {
    if(id!="1234567890ab4def8123456789ab0123" || nick!="FixturePlayer") return {};
    return PlayerHead::accountSkin(id,nick,task,[&](const QUrl &url,qint64 limit,ContentTransfer &meter) {
        if(url==QUrl("https://sessionserver.mojang.com/session/minecraft/profile/"+id)) {
            const auto body=QJsonObject{{"profileId",id},{"profileName",nick},
                {"textures",QJsonObject{{"SKIN",QJsonObject{{"url","http://textures.minecraft.net/texture/"+fakeHash()},
                    {"metadata",QJsonObject{{"model","slim"}}}}}}}};
            return QJsonDocument(QJsonObject{{"id",id},{"name",nick},
                {"properties",QJsonArray{QJsonObject{{"name","textures"},
                    {"value",QString::fromLatin1(QJsonDocument(body).toJson(QJsonDocument::Compact).toBase64())}}}}}).toJson();
        }
        if(url.host()=="textures.minecraft.net") return wire(url,limit,meter);
        return QByteArray{};
    });
}
inline bool rules() {
    ContentTransfer normal;
    if(PlayerHead::lookup("FreshGuest",normal,wire).isEmpty()) {std::fputs("Baseline synthetic portrait missing.\n",stderr);return false;}
    for(int test=0;test<6;++test) {
        ContentTransfer task;
        bool attemptedImage=false;
        const auto face=PlayerHead::lookup("FreshGuest",task,[&](const QUrl &url,qint64 limit,ContentTransfer &meter) {
            if(url.host()=="textures.minecraft.net") {
                attemptedImage=true;
                return test==4?QByteArray("\x89PNG\r\n\x1a\n"):test==5?QByteArray(int(limit)+1,'x'):wire(url,limit,meter);
            }
            auto data=QJsonDocument::fromJson(wire(url,limit,meter)).object();
            if(test==0 && url.host()=="api.mojang.com") data["name"]="Different";
            if(test==1 && url.host()=="sessionserver.mojang.com") data["id"]=QString(32,'b');
            if((test==2 || test==3) && url.host()=="sessionserver.mojang.com") {
                auto p=data["properties"].toArray().at(0).toObject();
                auto value=QByteArray::fromBase64(p["value"].toString().toLatin1());
                if(test==2) value.replace("textures.minecraft.net","textures.minecraft.net.example.com");
                else value.replace("textures.minecraft.net","someone@textures.minecraft.net");
                p["value"]=QString::fromLatin1(value.toBase64());
                data["properties"]=QJsonArray{p};
            }
            return QJsonDocument(data).toJson();
        });
        if(!face.isEmpty() || (test<4 && attemptedImage)) {std::fprintf(stderr,"Portrait rule %d failed.\n",test);return false;}
    }
    return true;
}
}

