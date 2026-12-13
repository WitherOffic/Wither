#pragma once
#include <QtEndian>
#include <cstring>
#include <QEventLoop>
#include <QThreadPool>

namespace StatusChecks {
using namespace LocalStatus;

static QByteArray number(quint32 n) {
    QByteArray result;
    do {
        result.append(char((n&127)|(n>=128?128:0)));
        n>>=7;
    } while(n);
    return result;
}
static QByteArray frame(const QByteArray &json) {
    const auto body=number(0)+number(json.size())+json;
    return number(body.size())+body;
}
struct Scenario {
    std::atomic<qint64> pid{123};
    std::atomic_int connected{0},sent{0},probes{0};
    std::atomic_bool reading{false},hold{false};
    int listener=0,established=0;
    QByteArray packet,request;
    quint16 port=25575;
};
class Script final:public Connection {
    std::shared_ptr<Scenario> s;
    qsizetype pos=0;
public:
    explicit Script(std::shared_ptr<Scenario> scenario):s(std::move(scenario)) {}
    qint64 owner(quint16 server,quint16 client) override {
        ++s->probes;
        if(server!=s->port || (client && client!=45000)) return -1;
        for(int i=0;i<200 && s->pid==0;++i) QThread::msleep(5);
        const auto mode=client?s->established:s->listener;
        return mode==0?s->pid.load():mode;
    }
    quint16 connectLocal(quint16 server,int ms) override {
        ++s->connected;
        return server==s->port && ms>0 && ms<=3000?45000:0;
    }
    bool sendRequest(const QByteArray &data,int ms) override {
        s->request=data;
        ++s->sent;
        return ms>0 && ms<=3000;
    }
    QByteArray receive(int ms) override {
        s->reading=true;
        for(int i=0;i<200 && s->hold;++i) QThread::msleep(5);
        if(ms<=0 || pos==s->packet.size()) return {};
        const auto part=s->packet.mid(pos,pos<4?1:13);
        pos+=part.size();
        return part;
    }
};
static Source source(std::shared_ptr<Scenario> s) {return [s]{return std::make_unique<Script>(s);};}

#define STATUS_CHECK(expr) do { if(!(expr)) {std::fprintf(stderr,"status line %d: %s\n",__LINE__,#expr);return 1;} } while(false)

static int run() {
    // MIB_TCPROW_OWNER_PID and IPv4-mapped MIB_TCP6ROW_OWNER_PID.
    for(const bool ipv6:{false,true}) {
        const int stride=ipv6?56:24;
        QByteArray data(4+stride,'\0');
        qToLittleEndian<quint32>(1,data.data());
        auto *row=data.data()+4;
        const auto addr=QByteArray::fromHex(ipv6?"00000000000000000000ffff7f000001":"7f000001");
        std::memcpy(row+(ipv6?0:4),addr.constData(),addr.size());
        qToBigEndian<quint16>(25575,row+(ipv6?20:8));
        qToLittleEndian<quint32>(2,row+(ipv6?48:0));
        qToLittleEndian<quint32>(123,row+stride-4);
        STATUS_CHECK(ownerInTable(data,ipv6,25575,0)==123 && ownerInTable(data,ipv6,25576,0)==0);
        std::memcpy(row+(ipv6?24:12),addr.constData(),addr.size());
        qToBigEndian<quint16>(45000,row+(ipv6?44:16));
        qToLittleEndian<quint32>(5,row+(ipv6?48:0));
        STATUS_CHECK(ownerInTable(data,ipv6,25575,45000)==123 && ownerInTable(data,ipv6,25575,45001)==0);
        row[ipv6?39:15]=2;
        STATUS_CHECK(ownerInTable(data,ipv6,25575,45000)==0 && ownerInTable(data.chopped(1),ipv6,25575,45000)==-1);
    }
    const auto good=frame(QByteArray("{\"players\":{\"online\":3,\"max\":40,\"sample\":[{\"name\":\"secret\"}]},\"description\":\"")+
        QByteArray(210,'a')+"\"}");
    std::atomic_bool cancelled{false};
    auto s=std::make_shared<Scenario>();
    auto ask=[&]{return query({25575,true},123,source(s),cancelled);};
    STATUS_CHECK(query({25575,false},123,source(s),cancelled)["kind"]=="disabled" && !s->probes);
    s->listener=222;
    STATUS_CHECK(ask()["kind"]=="different-process" && !s->connected);
    s->listener=-1;
    STATUS_CHECK(ask()["kind"]=="unknown-owner" && !s->connected);
    s->listener=0;
    s->established=222;
    STATUS_CHECK(ask()["kind"]=="different-process" && !s->sent);
    s->established=0;
    s->packet=good;
    const auto ok=ask();
    STATUS_CHECK(ok["kind"]=="minecraft" && ok["online"]==3 && ok["capacity"]==40 &&
        ok.contains("responseMs") && ok.size()==5);
    STATUS_CHECK(s->request==QByteArray::fromHex("1300ffffffff0f093132372e302e302e3163e7010100"));
    s->packet=frame(R"({"players":{"online":0,"max":-1}})");
    const auto empty=ask();
    STATUS_CHECK(empty["online"]==0 && !empty.contains("capacity"));
    s->packet=frame(R"({"players":{"online":"7","max":1.5}})");
    const auto unknown=ask();
    STATUS_CHECK(!unknown.contains("online") && !unknown.contains("capacity"));
    for(const auto &packet:QList<QByteArray>{good.chopped(1),number(524289),QByteArray::fromHex("ffffffff7f"),
        QByteArray::fromHex("020103"),frame("{}"),frame("bad json"),frame("{\"version\":"+QByteArray(33,'[')+"0"+QByteArray(33,']')+"}")}) {
        s->packet=packet;
        STATUS_CHECK(ask()["kind"]=="tcp-only");
    }
    cancelled=true;
    STATUS_CHECK(ask().isEmpty());

    QTemporaryDir tmp;
    STATUS_CHECK(tmp.isValid());
    const auto root=tmp.filePath("server"),home=tmp.filePath("jdk");
    const auto props=root+"/server.properties";
    const auto writeProps=[&](QByteArray lines) {
        return (!QFile::exists(props) || QFile::remove(props)) && put(props,"server-ip=127.0.0.1\n"+lines);
    };
#ifdef Q_OS_WIN
    const auto bin=home+"/bin/java.exe";
#else
    const auto bin=home+"/bin/java";
#endif
    STATUS_CHECK(QDir().mkpath(root) && QDir().mkpath(home+"/bin") && put(root+"/status.jar","stub") &&
        put(home+"/release","JAVA_VERSION=\"21.0.1\"\n") && QFile::copy(QCoreApplication::applicationFilePath(),bin));
    ServerRuntime runtime;
    auto start=[&]{return runtime.start(root,{{"EulaApproved",true},{"Entry","status.jar"},{"Java",21}}, {},{home});};
    for(const auto &lines:{"server-port=0","server-port=65536","server-port=1\nserver-port=2","enable-status=maybe"}) {
        STATUS_CHECK(writeProps(lines) && !start());
    }
    for(int mode=0;mode<5;++mode) {
        auto actual=std::make_shared<Scenario>();
        actual->pid=0;
        actual->packet=good;
        actual->hold=mode==3;
        if(mode==2) actual->established=-1;
        STATUS_CHECK(runtime.setStatusSource(source(actual)));
        STATUS_CHECK(writeProps(mode==1?"enable-status=false\n":"server-port=25575\n"));
        QEventLoop loop;
        bool ready=false;
        int code=-1;
        QVariantMap observed;
        QObject::connect(&runtime,&ServerRuntime::line,&loop,[actual](const QString &line,bool){
            if(line.startsWith("pid=")) actual->pid=line.mid(4).toLongLong();
        });
        QObject::connect(&runtime,&ServerRuntime::localStatusChanged,&loop,[&]{
            if(runtime.localStatus().isEmpty()) return;
            observed=runtime.localStatus();
            runtime.stop(2000);
        });
        QObject::connect(&runtime,&ServerRuntime::finished,&loop,[&](int result,bool,bool wasReady,QString){
            ready=wasReady;code=result;loop.quit();
        });
        QTimer stop;
        if(mode==3) {
            QObject::connect(&stop,&QTimer::timeout,&loop,[&]{
                if(actual->reading) {runtime.stop(2000);actual->hold=false;stop.stop();}
            });
            stop.start(5);
        }
        STATUS_CHECK(start());
        if(mode==4) STATUS_CHECK(writeProps("server-port=25576\n"));
        loop.exec();
        QThreadPool::globalInstance()->waitForDone(3000);
        QCoreApplication::processEvents();
        STATUS_CHECK(!code && runtime.localStatus().isEmpty() && ready==(mode==0) &&
            !read(runtime.journalPath()).contains("secret"));
        if(mode==0) STATUS_CHECK(observed["online"]==3 && observed["port"]==25575 && actual->sent==1);
        if(mode==1) STATUS_CHECK(observed["kind"]=="disabled" && observed["port"]==25565 && !actual->probes);
        if(mode==2) STATUS_CHECK(observed["kind"]=="unknown-owner" && !actual->sent);
        if(mode==3) STATUS_CHECK(observed.isEmpty() && actual->reading);
        if(mode==4) STATUS_CHECK(observed["kind"]=="config-changed" && !actual->probes);
    }
    return 0;
}
#undef STATUS_CHECK
}
