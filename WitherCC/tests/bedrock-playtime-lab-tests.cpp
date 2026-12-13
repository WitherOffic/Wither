#include "../src/bedrockplaytimebinding.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <cstdio>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QTcpServer server;
    if(!server.listen(QHostAddress::LocalHost)) return 1;
    const auto expires=QDateTime::currentDateTimeUtc().addSecs(3600);
    const MinecraftAuth::Identity owner{"Player","1234567890ab4def8123456789ab0123","","mc-lab",expires};
    auto other=owner;other.id="ab34567890ab4def8123456789ab0123";other.minecraftBearer="unexpected-other";
    std::optional<MinecraftAuth::Identity> account=owner;
    bool allowed=true,showTitle=true;
    std::atomic_bool owned=true,alive=false,release=true;
    const QString appId="Microsoft.MinecraftUWP_8wekyb3d8bbwe!App";
    WitherGameSession tracker(WitherHttp::Api(QUrl(QString("http://127.0.0.1:%1").arg(server.serverPort()))),250,20);
    WindowsEditionStatus edition([&](int){return WindowsEditions::Result{"installed","1.0",appId};},
       [&](const auto &cancel){
           while(!release && !cancel) QThread::msleep(1);
           if(cancel) return WindowsEditions::Result{};
           alive=true;
           return WindowsEditions::Result{"running","1.0",appId,{},[&]{return alive.load();},owned.load()};
       });
    BedrockPlaytimeBinding binding(edition,tracker,{
        [&]{return account;},[&]{return allowed;},[&]{return showTitle;}
    });
    const auto wait=[&](auto predicate,int timeout=2200){
        QElapsedTimer clock;clock.start();
        while(!predicate() && clock.elapsed()<timeout) {
            app.processEvents();QThread::msleep(1);
        }
        return predicate();
    };
    const auto check=[&](bool ok,const char *label){
        if(!ok) std::fprintf(stderr,"%s failed\n",label);
        return ok;
    };
    int starts=0,hearts=0,ends=0,exchanges=0;
    bool valid=true,duplicateProbe=true;
    const QString javaKey="local:514b32c90f894606a194cb0fef9d15b1";
    QString expectedKey="wither:bedrock",expectedTitle;
    QByteArray payloadStart,payloadBeat,payloadEnd;
    QString currentId;
    int lastSeq=0;
    QObject::connect(&server,&QTcpServer::newConnection,&app,[&]{
        while(auto *s=server.nextPendingConnection()) {
            QObject::connect(s,&QTcpSocket::disconnected,s,&QObject::deleteLater);
            QObject::connect(s,&QTcpSocket::readyRead,s,[&,s]{
                const auto data=s->property("request").toByteArray()+s->readAll();
                s->setProperty("request",data);
                const auto cut=data.indexOf("\r\n\r\n");
                if(cut<0 || s->property("handled").toBool()) return;
                const auto head=data.left(cut).toLower();
                const auto payload=data.mid(cut+4);
                for(const auto &row:head.split('\n'))
                    if(row.startsWith("content-length:") && payload.size()<row.mid(15).trimmed().toInt()) return;
                s->setProperty("handled",true);
                const auto path=head.split(' ').value(1);
                const auto body=QJsonDocument::fromJson(payload).object();
                QByteArray code="200 OK",output="{}";
                valid &= head.startsWith("post ");
                if(path=="/v1/auth/minecraft") {
                    ++exchanges;
                    valid &= head.contains("\r\nauthorization: bearer mc-lab");
                    output=R"({"token":"laboratory-only","expires_at":4102444800})";
                } else {
                    valid &= head.contains("\r\nauthorization: bearer laboratory-only") && !body.contains("seconds");
                    const auto id=body["session_id"].toString();
                    valid &= !QUuid(id).isNull();
                    if(path=="/v1/sessions/start") {
                        ++starts;
                        valid &= body["pack_key"].toString()==expectedKey &&
                            body["pack_title"].toString()==expectedTitle &&
                            body.contains("pack_title")==!expectedTitle.isEmpty() && !body.contains("seq");
                        if(duplicateProbe && starts==1) {
                            payloadStart=payload;code="503 Service Unavailable";
                        }
                        if(duplicateProbe && starts==2) valid &= payloadStart==payload;
                        if(duplicateProbe) {
                            if(!currentId.isEmpty()) valid &= currentId==id;
                            if(tracker.begin(owner,javaKey,"Java")) valid=false;
                        }
                        currentId=id;lastSeq=0;
                    } else {
                        valid &= id==currentId && !body.contains("pack_key") && !body.contains("pack_title");
                        const int seq=body["seq"].toInt(-1);
                        if(path=="/v1/sessions/heartbeat") {
                            ++hearts;
                            if(duplicateProbe && hearts==1) {payloadBeat=payload;code="503 Service Unavailable";}
                            if(duplicateProbe && hearts==2) valid &= payloadBeat==payload;
                            valid &= seq==lastSeq+1;
                            if(code=="200 OK") lastSeq=seq;
                        } else if(path=="/v1/sessions/end") {
                            ++ends;valid &= seq==lastSeq+1;
                            if(duplicateProbe && ends==1) {payloadEnd=payload;code="503 Service Unavailable";}
                            if(duplicateProbe && ends==2) valid &= payloadEnd==payload;
                        } else valid=false;
                    }
                }
                s->write("HTTP/1.1 "+code+"\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: "+
                    QByteArray::number(output.size())+"\r\n\r\n"+output);
                s->disconnectFromHost();
            });
        }
    });
    showTitle=false;
    const auto installed=[&]{return wait([&]{return edition.state()=="installed";});};
    const auto observed=[&]{return wait([&]{return edition.state()=="running";});};
    const auto close=[&]{alive=false;return installed();};
    const auto launch=[&]{return edition.playBedrock() && observed();};
    edition.refresh(1);
    if(!check(installed() && launch(),"explicit launch")) return 2;
    if(!check(wait([&]{return hearts>=2;}) && close() && wait([&]{return !tracker.pending();}) &&
              starts==2 && hearts==2 && ends==2 && exchanges==1 && valid,"private title, Java exclusion, closed process and identical retries")) return 3;
    duplicateProbe=false;
    const auto idleNoIo=[&]{
        wait([]{return false;},130);
        return !tracker.pending() && starts==2 && exchanges==1 && ends==2;
    };
    owned=false;
    if(!check(launch() && idleNoIo() && close(),"external process")) return 4;
    owned=true;account.reset();
    if(!check(launch() && idleNoIo() && close(),"offline")) return 5;
    account=owner;allowed=false;
    if(!check(launch() && idleNoIo() && close(),"initial opt-out")) return 6;
    allowed=true;release=false;
    if(!check(edition.playBedrock(),"delayed launch accepted")) return 7;
    account=other;binding.accessChanged();account=owner;binding.accessChanged();release=true;
    if(!check(observed() && idleNoIo() && close(),"account changed and restored before result")) return 8;
    release=false;
    if(!check(edition.playBedrock(),"cancel during activation setup")) return 18;
    edition.refresh(2);
    release=true;
    if(!check(wait([&]{return edition.state()=="installed";}) && idleNoIo(),"cancelled activation cannot report time")) return 19;
    edition.refresh(1);
    if(!check(installed(),"return to Bedrock after cancellation")) return 20;
    expectedTitle="Minecraft: Bedrock Edition";showTitle=true;
    if(!check(launch() && wait([&]{return starts==3;}),"public Bedrock title")) return 9;
    allowed=false;binding.accessChanged();allowed=true;binding.accessChanged();
    if(!check(wait([&]{return !tracker.pending();}) && ends==3 && close(),"opt-out terminates active lease")) return 10;
    if(!check(launch() && wait([&]{return starts==4;}),"second public lease")) return 11;
    showTitle=false;binding.accessChanged();
    if(!check(wait([&]{return !tracker.pending();}) && ends==4 && close(),"privacy withdrawal ends public lease")) return 12;
    expectedTitle.clear();
    if(!check(launch() && wait([&]{return starts==5;}),"active account switch setup")) return 13;
    account=other;binding.accessChanged();account=owner;binding.accessChanged();
    if(!check(wait([&]{return !tracker.pending();}) && ends==5 && close(),"account switch terminates without new owner")) return 14;
    expectedKey=javaKey;expectedTitle="Java";
    if(!check(tracker.begin(owner,javaKey,"Java") && launch(),"Java first")) return 15;
    if(!check(wait([&]{return starts==6;}) && close() && tracker.pending(),"Bedrock close doesn't touch Java")) return 16;
    tracker.end();
    if(!check(wait([&]{return !tracker.pending();}) && starts==6 && exchanges==5 && ends==6 && valid,"no deferred Bedrock takeover")) return 17;
    std::puts("Loopback: WPF key and title, same ID and sequence on retry, privacy/identity/exit and single Java-or-Bedrock lease.");
    return 0;
}
