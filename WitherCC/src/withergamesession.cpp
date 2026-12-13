#include "withergamesession.h"
#include <QMutex>
#include <QThread>
#include <QWaitCondition>
#include <QtConcurrentRun>

struct WitherGameSession::Run {
    QMutex gate;
    QWaitCondition event;
    QString owner;
    QUuid ticket=QUuid::createUuid();
    std::optional<MinecraftAuth::Identity> identity;
    bool playing=true;
    bool active() {
        QMutexLocker lock(&gate);
        return playing;
    }
    void wait(int duration) {
        QMutexLocker lock(&gate);
        if(playing) event.wait(&gate,static_cast<unsigned long>(duration));
    }
    void stop(bool revoke) {
        QMutexLocker lock(&gate);
        playing=false;
        if(revoke) identity.reset();
        event.wakeAll();
    }
};

WitherGameSession::WitherGameSession(WitherHttp::Api api,int intervalMs,int retryMs,QObject *parent)
    :QObject(parent),api_(std::move(api)),intervalMs_(qBound(10,intervalMs,120000)),retryMs_(qBound(0,retryMs,10000)) {
    connect(&done_,&QFutureWatcher<bool>::finished,this,[this]{
        const auto owner=run_->owner;
        run_.reset();
        emit settled(owner,done_.result());
    });
}
WitherGameSession::~WitherGameSession() {
    if(run_) run_->stop(true);
    done_.waitForFinished();
}
bool WitherGameSession::pending() const { return bool(run_); }
void WitherGameSession::end() { if(run_) run_->stop(false); }

void WitherGameSession::endOwned(const QUuid &ticket) {
    if(run_ && !ticket.isNull() && run_->ticket==ticket) run_->stop(false);
}

void WitherGameSession::update(const std::optional<MinecraftAuth::Identity> &identity,bool allowed) {
    if(!run_) return;
    if(!allowed || !identity || identity->id!=run_->owner) { run_->stop(true);return; }
    QMutexLocker lock(&run_->gate);
    // Never resurrect or reauthorize an already revoked run from a later sign-in.
    if(run_->identity) run_->identity=identity;
}

bool WitherGameSession::begin(const MinecraftAuth::Identity &identity,const QString &key,const QString &title,
                              std::optional<WitherHttp::Session> token) {
    return !beginOwned(identity,key,title,std::move(token)).isNull();
}

QUuid WitherGameSession::beginOwned(const MinecraftAuth::Identity &identity,const QString &key,const QString &title,
                                    std::optional<WitherHttp::Session> token) {
    if(run_ || identity.expires<=QDateTime::currentDateTimeUtc() || identity.minecraftBearer.isEmpty() ||
       !WitherHttp::Api::validPackKey(key)) return {};
    auto run=std::make_shared<Run>();
    run->owner=identity.id;
    run->identity=identity;
    run_=run;
    done_.setFuture(QtConcurrent::run([run,api=api_,interval=intervalMs_,retry=retryMs_,key,title,token=std::move(token)]() mutable {
        using Event=WitherHttp::GameEvent;
        ContentTransfer task;
        QUuid lastStart;
        auto authorized=[&](Event event,const QUuid &id,qint64 seq){
            if(event!=Event::End && !run->active()) return WitherHttp::Result{};
            for(int authAttempt=0;authAttempt<2;++authAttempt) {
                if(!token || token->expires<=QDateTime::currentDateTimeUtc().addSecs(5)) {
                    std::optional<MinecraftAuth::Identity> account;
                    { QMutexLocker lock(&run->gate); account=run->identity; }
                    if(!account || account->expires<=QDateTime::currentDateTimeUtc().addSecs(5)) return WitherHttp::Result{};
                    token=api.exchange(account->minecraftBearer,false,task);
                    if(!token) return WitherHttp::Result{};
                }
                if(event!=Event::End && !run->active()) return WitherHttp::Result{};
                if(event==Event::Start) lastStart=id;
                const auto result=api.gameEvent(event,id,seq,event==Event::Start?key:QString{},
                    event==Event::Start?title:QString{},token->token,task);
                if(result.status!=401) return result;
                token.reset();
            }
            return WitherHttp::Result{401,{},false};
        };
        auto send=[&](Event event,const QUuid &id,qint64 seq){
            auto result=authorized(event,id,seq);
            if(!result.ok && (result.status==0 || result.status==408 || result.status==429 || result.status>=500)) {
                if(event==Event::End) QThread::msleep(static_cast<unsigned long>(retry));
                else run->wait(retry);
                if(event==Event::End || run->active()) result=authorized(event,id,seq);
            }
            return result;
        };
        bool acknowledged=false;
        while(run->active()) {
            const auto id=QUuid::createUuid();
            qint64 seq=0;
            bool started=false, retired=false;
            while(run->active()) {
                const auto result=send(started?Event::Heartbeat:Event::Start,id,started?++seq:0);
                if(result.ok && result.body["ended"].toBool()) {
                    retired=true;
                    break;
                }
                if(result.ok) started=true;
                if(result.status==401 || result.status==403 ||
                   (!result.ok && result.status>=400 && result.status<500 && result.status!=408 && result.status!=429)) {
                    run->stop(false);
                    break;
                }
                run->wait(interval);
            }
            // A start may have reached the server even when its reply was lost.
            if(lastStart==id && !retired) acknowledged=send(Event::End,id,++seq).ok;
            else if(retired) acknowledged=true;
            if(run->active()) run->wait(interval);
        }
        return acknowledged;
    }));
    return run->ticket;
}
