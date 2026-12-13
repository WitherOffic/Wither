#include "discordpresence.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUuid>
#include <QtEndian>

namespace {
constexpr int frameLimit=65536;
QString safeLabel(const QString &name) {
    QString out;
    int bytes=0;
    for(const auto scalar:name.trimmed().toUcs4()) {
        const auto cat=QChar::category(scalar);
        if(cat==QChar::Other_Control || cat==QChar::Other_Format || cat==QChar::Other_Surrogate) continue;
        const auto c=char32_t(scalar);
        const auto part=QString::fromUcs4(&c,1);
        const auto added=part.toUtf8().size();
        if(bytes+added>120) break;
        bytes+=int(added);out+=part;
    }
    out=out.trimmed();
    return out.size()>=2 ? out : QString{};
}
QString publishedToken(const QJsonObject &published) {
    static const QRegularExpression id(R"(\A[A-Za-z0-9]{8}\z)");
    static const QRegularExpression hash(R"(\A[a-fA-F0-9]{128}\z)");
    const auto project=published.value("project").toString();
    const auto release=published.value("release").toString();
    const auto sha=published.value("sha512").toString();
    if(!id.match(project).hasMatch() || !id.match(release).hasMatch() || !hash.match(sha).hasMatch()) return {};
    return "pack/"+project+"/"+release+"/"+sha.toLower();
}
}

QStringList WitherDiscord::nativeEndpoints() {
    QStringList out;
#ifdef Q_OS_WIN
    for(int i=0;i<10;++i) out.append(QStringLiteral("discord-ipc-%1").arg(i));
#elif defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    QStringList dirs{qEnvironmentVariable("XDG_RUNTIME_DIR"),qEnvironmentVariable("TMPDIR"),
        qEnvironmentVariable("TMP"),qEnvironmentVariable("TEMP"),QStringLiteral("/tmp")};
    dirs.removeDuplicates();
    for(const auto &root:dirs) if(QDir::isAbsolutePath(root))
        for(int i=0;i<10;++i) out.append(QDir(root).filePath(QStringLiteral("discord-ipc-%1").arg(i)));
#endif
    return out;
}

QJsonObject WitherDiscord::activity(int mode,bool links,bool english,qint64 started,const Snapshot &snapshot) {
    if(mode!=1 && mode!=2) return {};
    static const QRegularExpression nickname(R"(\A[A-Za-z0-9_]{3,16}\z)");
    auto button=[](const QString &label,const QString &token){
        return QJsonObject{{"label",label},{"url",QString::fromLatin1(landing)+token}};
    };
    const auto &game=snapshot.game;
    QJsonObject result{{"type",0},{"details",game ?
        (english?QStringLiteral("Playing Minecraft via Wither"):QStringLiteral("Играет в Minecraft через Wither")) :
        (english?QStringLiteral("In the Wither launcher"):QStringLiteral("В лаунчере Wither"))}};
    const auto time=game ? game->started : started;
    if(time>0) result["timestamps"]=QJsonObject{{"start",double(time)}};
    QJsonArray buttons;
    if(links && nickname.match(snapshot.verifiedNickname).hasMatch())
        buttons.append(button(english?"Add on Wither":QStringLiteral("Добавить в друзья"),"friend/"+snapshot.verifiedNickname));
    if(game && mode==2) {
        const auto label=safeLabel(game->name);
        if(!label.isEmpty()) result["state"]=label;
        const auto token=links ? publishedToken(game->published) : QString{};
        if(!token.isEmpty())
            buttons.append(button(english?"Download modpack":QStringLiteral("Скачать сборку"),token));
    }
    if(!buttons.isEmpty()) result["buttons"]=buttons;
    return result;
}

QByteArray WitherDiscord::frame(quint32 opcode,const QByteArray &body) {
    if(body.size()>frameLimit) return {};
    QByteArray data(8,Qt::Uninitialized);
    qToLittleEndian(opcode,data.data());
    qToLittleEndian(quint32(body.size()),data.data()+4);
    data+=body;
    return data;
}

DiscordPresence::DiscordPresence(QStringList endpoints,Snapshot snapshot,QObject *parent)
    :QObject(parent),endpoints_(std::move(endpoints)),snapshot_(std::move(snapshot)),
     started_(QDateTime::currentSecsSinceEpoch()) {
    // Limit both the transport and parser to one maximum WPF frame.
    pipe_.setReadBufferSize(frameLimit+8);
    retry_.setSingleShot(true);
    deadline_.setSingleShot(true);
    renew_.setInterval(25000);
    connect(&retry_,&QTimer::timeout,this,&DiscordPresence::connectNext);
    connect(&deadline_,&QTimer::timeout,this,&DiscordPresence::fail);
    connect(&renew_,&QTimer::timeout,this,[this]{
        if(phase_==Phase::Ready && !awaiting_ && !desired_.isEmpty()) sendActivity(desired_);
    });
    connect(&pipe_,&QLocalSocket::connected,this,[this] {
        if(phase_!=Phase::Connecting || stopped_ || desired_.isEmpty()){closePipe();return;}
        phase_=Phase::Handshake;
        deadline_.start(2000);
        const QJsonObject hello{{"v",1},{"client_id",QString::fromLatin1(WitherDiscord::appId)}};
        send(0,QJsonDocument(hello).toJson(QJsonDocument::Compact));
    });
    connect(&pipe_,&QLocalSocket::readyRead,this,&DiscordPresence::read);
    connect(&pipe_,&QLocalSocket::disconnected,this,&DiscordPresence::fail);
    connect(&pipe_,&QLocalSocket::errorOccurred,this,[this](auto){fail();});
    connect(QCoreApplication::instance(),&QCoreApplication::aboutToQuit,this,&DiscordPresence::shutdown);
}
DiscordPresence::~DiscordPresence() {shutdown();}

void DiscordPresence::configure(int mode,bool links,bool english,bool localProfile) {
    if(stopped_) return;
    mode_=(mode==1 || mode==2)?mode:0;links_=links;english_=english;localProfile_=localProfile;
    refresh();
}
void DiscordPresence::refresh() {
    if(stopped_) return;
    const auto next=WitherDiscord::activity(mode_,links_,english_,started_,mode_ && !localProfile_ && snapshot_?snapshot_():WitherDiscord::Snapshot{});
    if(desired_==next) return;
    const bool becomingActive=desired_.isEmpty() && !next.isEmpty();
    desired_=next;
    if(desired_.isEmpty()) {
        retry_.stop();
        if(phase_==Phase::Ready) sendActivity({}); // Supersede an in-flight reply. Wait for this clear, not the old ACK.
        else closePipe();
    } else if(phase_==Phase::Ready) {
        // A privacy change takes effect immediately, even when Discord has not acknowledged an older state.
        sendActivity(desired_);
    } else if(phase_==Phase::Idle && !retry_.isActive()) {
        if(becomingActive) next_=0;
        schedule(0);
    }
}
void DiscordPresence::schedule(int delay) {
    if(!stopped_ && !desired_.isEmpty() && !endpoints_.isEmpty()) retry_.start(delay);
}
void DiscordPresence::connectNext() {
    if(stopped_ || desired_.isEmpty() || phase_!=Phase::Idle || endpoints_.isEmpty()) return;
    if(next_>=endpoints_.size()) next_=0;
    phase_=Phase::Connecting;
    deadline_.start(150);
    pipe_.connectToServer(endpoints_.at(next_++),QIODevice::ReadWrite);
}
void DiscordPresence::closePipe() {
    if(closing_) return;
    closing_=true;
    phase_=Phase::Idle; deadline_.stop();renew_.stop();incoming_.clear();
    awaiting_=false;nonce_.clear();lastSent_={};
    pipe_.abort();
    closing_=false;
}
void DiscordPresence::fail() {
    if(phase_==Phase::Idle || closing_) return;
    const bool tried=phase_==Phase::Connecting || phase_==Phase::Handshake;
    closePipe();
    if(tried && next_<endpoints_.size()) schedule(15);
    else { next_=0;schedule(8000); }
}
bool DiscordPresence::send(quint32 opcode,const QByteArray &bytes) {
    const auto data=WitherDiscord::frame(opcode,bytes);
    if(data.isEmpty() || pipe_.bytesToWrite()>frameLimit || pipe_.write(data)!=data.size()) {fail(); return false;}
    pipe_.flush();
    return true;
}
void DiscordPresence::sendActivity(const QJsonObject &activity) {
    if(phase_!=Phase::Ready) return;
    nonce_=QUuid::createUuid().toString(QUuid::Id128);
    awaiting_=true;
    lastSent_=activity;
    deadline_.start(2000);
    const QJsonObject args{{"pid",QCoreApplication::applicationPid()},
                           {"activity",activity.isEmpty()?QJsonValue(QJsonValue::Null):QJsonValue(activity)}};
    send(1,QJsonDocument(QJsonObject{{"cmd","SET_ACTIVITY"},{"args",args},{"nonce",nonce_}}).toJson(QJsonDocument::Compact));
}
void DiscordPresence::push() {
    if(phase_==Phase::Ready && !awaiting_ && lastSent_!=desired_) sendActivity(desired_);
}
void DiscordPresence::read() {
    int frames=0;
    while(!closing_ && phase_!=Phase::Idle && (pipe_.bytesAvailable()>0 || incoming_.size()>=8)) {
        const auto room=qsizetype(frameLimit+8)-incoming_.size();
        if(room>0 && pipe_.bytesAvailable()>0) incoming_+=pipe_.read(room);
        if(incoming_.size()<8) return;
        const auto opcode=qFromLittleEndian<quint32>(incoming_.constData());
        const auto size=qFromLittleEndian<quint32>(incoming_.constData()+4);
        if(size>frameLimit || ++frames>64) {fail();return;}
        if(incoming_.size()<qsizetype(size)+8) return;
        const auto payload=incoming_.mid(8,size);
        incoming_.remove(0,8+size);
        if(opcode==3) {if(!send(4,payload)) return;continue;}
        if(opcode!=1) {fail();return;}
        QJsonParseError err;
        const auto doc=QJsonDocument::fromJson(payload,&err);
        if(err.error!=QJsonParseError::NoError || !doc.isObject()) {fail();return;}
        const auto row=doc.object();
        if(phase_==Phase::Handshake) {
            if(row.value("evt")!="READY") {fail();return;}
            if(desired_.isEmpty()){closePipe();return;}
            phase_=Phase::Ready;
            deadline_.stop();renew_.start();
            push();
        } else if(phase_==Phase::Ready && awaiting_ && row.value("nonce").toString()==nonce_) {
            if(row.value("evt")=="ERROR" || row.value("cmd")!="SET_ACTIVITY") {fail();return;}
            deadline_.stop();awaiting_=false;
            if(desired_.isEmpty()) {closePipe();return;}
            push();
        }
    }
}
void DiscordPresence::shutdown() {
    if(stopped_) return;
    stopped_=true; retry_.stop();renew_.stop();
    desired_={};
    if(phase_==Phase::Ready) {
        sendActivity({});
        pipe_.flush(); // Bounded local write, not a blocking Discord acknowledgement.
        if(pipe_.bytesToWrite()) pipe_.waitForBytesWritten(120);
    }
    closePipe();
}
