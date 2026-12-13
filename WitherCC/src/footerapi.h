#pragma once
#include "witherhttp.h"
#include <QObject>
#include <QFutureWatcher>
#include <QtConcurrentRun>

class FooterApi final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int state READ state NOTIFY changed)
    Q_PROPERTY(int latency READ latency NOTIFY changed)
    Q_PROPERTY(bool monitoring READ monitoring CONSTANT)
public:
    enum State { Checking, Primary, Reserve, Offline };
    using Probe = std::function<int(bool,ContentTransfer &)>;
    explicit FooterApi(bool monitor, Probe probe = WitherHttp::healthLatency)
        : monitor_(monitor),probe_(std::move(probe)) {}
    ~FooterApi() override { if(task_) task_->cancel(); }
    int state() const { return state_; }
    int latency() const { return latency_; }
    bool monitoring() const { return monitor_; }
    Q_INVOKABLE void setActive(bool active) {
        active_=active;
        if(!active_ && task_) task_->cancel();
        else if(active_) refresh();
    }
    Q_INVOKABLE void refresh() {
        if(!monitor_ || !active_ || task_) return;
        task_=std::make_shared<ContentTransfer>();
        auto *watcher=new QFutureWatcher<Sample>(this);
        connect(watcher,&QFutureWatcher<Sample>::finished,this,[this,watcher]{
            const auto result=watcher->result();
            const bool cancelled=task_->cancelled();
            task_.reset();
            watcher->deleteLater();
            if(cancelled) { if(active_) refresh(); return; }
            if(state_==result.state && latency_==result.latency) return;
            state_=result.state;
            latency_=result.latency;
            emit changed();
        });
        watcher->setFuture(QtConcurrent::run([task=task_,probe=probe_]()->Sample {
            const int primary=probe(false,*task);
            if(primary>0) return {Primary,primary};
            if(task->cancelled()) return {Checking,-1};
            const int reserve=probe(true,*task);
            return reserve>0 ? Sample{Reserve,reserve} : Sample{Offline,-1};
        }));
    }
signals:
    void changed();
private:
    struct Sample { State state; int latency; };
    const bool monitor_;
    const Probe probe_;
    bool active_=false;
    State state_=Checking;
    int latency_=-1;
    std::shared_ptr<ContentTransfer> task_;
};
