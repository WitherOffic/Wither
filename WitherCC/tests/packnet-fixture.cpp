#include "../src/packlan.h"
#include "../src/packshareimport.h"
#include <QCoreApplication>
#include <QFile>
#include <cstdio>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto a=app.arguments();
    if(a.size()==5) {
        QFile code(a[1]); if(!code.open(QIODevice::ReadOnly)) return 3;
        const auto invite=PackLan::decode(QString::fromUtf8(code.read(1025)));
        if(!invite || !invite->internet) return 4;
        ContentTransfer task;
        if(a[4]=="cancel") task.cancel();
        const auto got=PackLan::prepareInternetFixture(*invite,a[2],a[3].toUShort(),task);
        if(a[4]=="ok") {
            if(!got.error.isEmpty()) {std::fprintf(stderr,"%s\n",qUtf8Printable(got.error));return 5;}
            if(!got.stage) return 6;
            QFile sample(got.stage->filePath("instance/game/config/sample.txt"));
            if(!sample.open(QIODevice::ReadOnly) || sample.readAll()!="Wither direct fixture\n" || got.game!="1.20.1") return 7;
        } else {
            if(got.error.isEmpty() || got.stage) return 8;
            std::puts(qUtf8Printable(got.error));
        }
        return 0;
    }
    const auto clock=QDateTime::currentSecsSinceEpoch();
    const auto route=[&](const QString &ip,QString prefix,bool internet,qint64 expiry) {
        const QJsonObject data{{"Ip",ip},{"Port",45000},{"Size",712},{"Cert",QString(64,'a')},
            {"Key",QString(64,'b')},{"Digest",QString(64,'c')},{"Internet",internet},{"Expires",expiry},
            {"Preview",QJsonObject{{"Name","Interop test"},{"ModCount",2}}}};
        return PackLan::decode(prefix+QString::fromLatin1(QJsonDocument(data).toJson(QJsonDocument::Compact)
            .toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals)));
    };
    int cases=0;
    for(const QString ip:{"1.1.1.1","2606:4700::1111"}) {
        const auto value=route(ip,"wither-net:",true,clock+600);
        if(!value || !value->internet || value->expires!=clock+600 || !value->preview.value("internetDirect").toBool() ||
           value->preview.value("lan").toBool()) return 20;
        ++cases;
    }
    for(const QString ip:{"127.0.0.1","100.64.0.1","169.254.1.2","192.168.10.11","192.0.2.1",
                          "0.0.0.0","224.0.0.1","198.51.100.1","203.0.113.1",
                          "2001:db8::1","2002::1","3fff::1","::1","::ffff:1.1.1.1",
                          "fe80::1%12","localhost","01.1.1.1"}) {
        if(route(ip,"wither-net:",true,clock+600)) return 21;
        ++cases;
    }
    for(const auto expiry:{qint64(0),clock-3,clock,clock+65*60+10})
        {if(route("1.1.1.1","wither-net:",true,expiry)) return 22; ++cases;}
    if(route("1.1.1.1","wither-pack:",true,clock+60) || route("1.1.1.1","wither-net:",false,clock+60) ||
       route("1.1.1.1","wither-pack:",false,0)) return 23;
    const auto lan=route("192.168.0.10","wither-pack:",false,0);
    if(!lan || lan->internet || !lan->preview.value("lan").toBool()) return 24;
    cases+=4;
    std::printf("%d direct/LAN code checks passed without opening any sockets.\n",cases);
    return 0;
}
