#include "../src/withergamesession.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QProcess>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <cstdio>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    if(app.arguments().contains("--game-child")) {
        QTimer::singleShot(5000,&app,&QCoreApplication::quit);
        return app.exec();
    }
    QTcpServer server;
    if(!server.listen(QHostAddress::LocalHost)) return 1;
    const auto origin=QUrl(QString("http://127.0.0.1:%1").arg(server.serverPort()));
    const auto expires=QDateTime::currentDateTimeUtc().addSecs(3600);
    MinecraftAuth::Identity owner{"Player","1234567890ab4def8123456789ab0123","","mc-fixture",expires};
    WitherGameSession tracker(WitherHttp::Api(origin),100,20);
    const QString key="local:514b32c90f894606a194cb0fef9d15b1";
    if(WitherHttp::Api::validPackKey("same display name") ||
       tracker.begin(owner,"local:wrong","Bad key")) return 9;
    QProcess child;
    QUuid firstTicket;
    QByteArray firstId,secondId,startPayload,heartPayload,endPayload;
    int phase=0,starts=0,hearts=0,ends=0,exchanges=0;
    bool valid=true;
    const auto fail=[&](int code){ std::fprintf(stderr,"failed at step %d (scenario %d, start %d, heartbeat %d, end %d, exchange %d)\n",
                                code,phase,starts,hearts,ends,exchanges); app.exit(code); };
    QObject::connect(&child,&QProcess::started,&app,[&]{
        const auto ticket=tracker.beginOwned(owner,key,QStringLiteral("  My\n pack  "));
        if(ticket.isNull() || (phase!=0 && ticket==firstTicket)) {fail(2);return;}
        if(phase==0) firstTicket=ticket;
        else tracker.endOwned(firstTicket);
        tracker.endOwned(QUuid{});
        if(tracker.begin(owner,key,"Duplicate")) fail(3);
    });
    QObject::connect(&child,&QProcess::finished,&app,[&](int,QProcess::ExitStatus){tracker.end();});
    QObject::connect(&server,&QTcpServer::newConnection,&app,[&]{
        while(auto *s=server.nextPendingConnection()) {
            QObject::connect(s,&QTcpSocket::disconnected,s,&QObject::deleteLater);
            QObject::connect(s,&QTcpSocket::readyRead,s,[&,s]{
                const auto data=s->property("request").toByteArray()+s->readAll();
                s->setProperty("request",data);
                const auto split=data.indexOf("\r\n\r\n");
                if(split<0 || s->property("handled").toBool()) return;
                const auto head=data.left(split).toLower();
                const auto payload=data.mid(split+4);
                for(const auto &row:head.split('\n')) {
                    if(row.startsWith("content-length:") && payload.size()<row.mid(15).trimmed().toInt()) return;
                }
                s->setProperty("handled",true);
                const auto path=head.split(' ').value(1);
                const auto body=QJsonDocument::fromJson(payload).object();
                QByteArray code="200 OK",output="{}";
                int delay=0;
                if(path=="/v1/auth/minecraft") {
                    ++exchanges;
                    valid &= head.startsWith("post ") && head.contains("\r\nauthorization: bearer mc-fixture") && body.isEmpty() && payload=="{}";
                    output=R"({"token":"game-session-fixture","expires_at":4102444800})";
                } else {
                    valid &= head.startsWith("post ") && head.contains("\r\nauthorization: bearer game-session-fixture");
                    const auto id=body["session_id"].toString();
                    auto &expected=phase==0 ? firstId : secondId;
                    if(expected.isEmpty()) expected=id.toLatin1();
                    valid &= !QUuid(id).isNull() && id.toLatin1()==expected &&
                        (phase==0 || secondId!=firstId) && !body.contains("seconds");
                    if(path=="/v1/sessions/start") {
                        ++starts;
                        valid &= body["pack_key"].toString()==key && body["pack_title"].toString()=="My pack" && !body.contains("seq");
                        if(phase==0 && starts==1) {
                            startPayload=payload;
                            code="503 Service Unavailable";
                        } else if(phase==0) valid &= starts==2 && payload==startPayload;
                        else {
                            delay=75;
                            auto other=owner;other.id="ab34567890ab4def8123456789ab0123";other.minecraftBearer="wrong-owner";
                            tracker.update(other,true);
                        }
                    } else if(path=="/v1/sessions/heartbeat") {
                        ++hearts;
                        const int seq=body["seq"].toInt(-1);
                        valid &= phase==0 && !body.contains("pack_key") && seq==(hearts<=2?1:2);
                        if(hearts==1) {heartPayload=payload;code="503 Service Unavailable";}
                        if(hearts==2) valid &= payload==heartPayload;
                        if(hearts==3) child.kill();
                    } else if(path=="/v1/sessions/end") {
                        ++ends;
                        valid &= body["seq"].toInt(-1)==(phase==0?3:1) && !body.contains("pack_title");
                        if(phase==0 && ends==1) {endPayload=payload;code="503 Service Unavailable";}
                        if(phase==0 && ends==2) {
                            valid &= payload==endPayload;
                            code="410 Gone";output=R"({"ended":true})";
                        }
                        if(phase==1) child.kill();
                    } else valid=false;
                }
                if(!valid) {fail(4);code="400 Bad Request";}
                QTimer::singleShot(delay,s,[s,code,output]{
                    s->write("HTTP/1.1 "+code+"\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: "+
                        QByteArray::number(output.size())+"\r\n\r\n"+output);
                    s->disconnectFromHost();
                });
            });
        }
    });
    QObject::connect(&tracker,&WitherGameSession::settled,&app,[&](const QString &account,bool ended){
        if(!valid || !ended || tracker.pending() || account!=owner.id) {fail(5); return;}
        if(phase==0) {
            if(starts!=2 || hearts!=3 || ends!=2 || exchanges!=1) {fail(6);return;}
            phase=1;
            QTimer::singleShot(30,&app,[&]{child.start(app.applicationFilePath(),{"--game-child"});});
        } else {
            if(starts!=3 || hearts!=3 || ends!=3 || exchanges!=2) {fail(7);return;}
            app.quit();
        }
    });
    QTimer::singleShot(8000,&app,[&]{fail(8);});
    child.start(app.applicationFilePath(),{"--game-child"});
    const auto result=app.exec();
    if(child.state()!=QProcess::NotRunning) {child.kill();child.waitForFinished(2000);}
    if(result==0) std::puts("Process lifecycle, same-payload retries, retired lease and account change verified on loopback.");
    return result;
}
