#include "packlan.h"
#include "packlansend.h"
#include "packshareimport.h"
#include <QCoreApplication>
#include <QScopeGuard>
#include <QTcpServer>
#include <QTcpSocket>
#include <future>
#include <cstdio>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    for(const PackLanSend::InternetEndpoint &invalid:{
        PackLanSend::InternetEndpoint{"127.0.0.1","1.1.1.1",45000,45000},
        {"0.0.0.0","1.1.1.1",45000,45000},{"192.168.10.10","192.0.2.1",45000,45000},
        {"192.168.10.10","2606:4700::1111",45000,45000},{"192.168.10.10","1.1.1.1",80,45000}})
        if(PackLanSend::validInternetEndpoint(invalid)) return 1;
    QTemporaryDir root;
    if(!root.isValid() || !QDir().mkpath(root.filePath("source/game/config")) || !QDir().mkpath(root.filePath("receiver"))) return 2;
    const QByteArray dummy(70000,'z');
    QFile file(root.filePath("source/game/config/sample.txt"));
    if(!file.open(QIODevice::WriteOnly) || file.write(dummy)!=dummy.size()) return 3;
    file.close();
    ContentTransfer packaging;
    const auto archive=root.filePath("share.zip");
    const auto issue=PackShareZip::write(root.filePath("source"),QUrl::fromLocalFile(archive),
        QJsonObject{{"Format",3},{"Name","Sender fixture"},{"Minecraft","1.20.1"},{"Loader","Vanilla"},{"LoaderVersion",""}},packaging);
    if(!issue.isEmpty()) {std::fprintf(stderr,"%s\n",qUtf8Printable(issue));return 4;}
    QTcpServer reserve;
    if(!reserve.listen(QHostAddress::LocalHost,0)) return 5;
    const auto port=reserve.serverPort();
    reserve.close();
    ContentTransfer sender;
    std::promise<QString> emitted;
    auto ready=emitted.get_future();
    auto thread=std::async(std::launch::async,[&]{
        return PackLanSend::serveInternetFixture(port,archive,"Sender fixture",0,sender,
            [&](const QString &code){emitted.set_value(code);});
    });
    const auto release=qScopeGuard([&]{sender.cancel();});
    if(ready.wait_for(std::chrono::seconds(8))!=std::future_status::ready) {
        sender.cancel();
        if(thread.wait_for(std::chrono::seconds(6))==std::future_status::ready)
            std::fprintf(stderr,"%s\n",qUtf8Printable(thread.get()));
        return 6;
    }
    const auto code=ready.get();
    const auto invitation=PackLan::decode(code);
    const auto now=QDateTime::currentSecsSinceEpoch();
    if(!invitation || !invitation->internet || invitation->port!=port || invitation->expires<now+3500 ||
       invitation->expires>now+3600 || invitation->preview.value("name").toString()!="Sender fixture") return 7;
    ContentTransfer receiver;
    const auto got=PackLan::prepareInternetFixture(*invitation,root.filePath("receiver"),port,receiver);
    if(!got.error.isEmpty()) {std::fprintf(stderr,"%s\n",qUtf8Printable(got.error));return 8;}
    if(!got.stage || got.game!="1.20.1") return 9;
    QFile result(got.stage->filePath("instance/game/config/sample.txt"));
    if(!result.open(QIODevice::ReadOnly) || result.readAll()!=dummy) return 10;
    sender.cancel();
    if(thread.wait_for(std::chrono::seconds(5))!=std::future_status::ready || !thread.get().isEmpty()) return 11;
    QTcpSocket closed;
    closed.connectToHost(QHostAddress::LocalHost,port);
    if(closed.waitForConnected(500)) return 12;
    std::puts("Five invalid endpoints rejected; actual sender code was accepted by real pinned TLS receiver; ZIP validated, bytes identical and stop closed listener.");
    return 0;
}
