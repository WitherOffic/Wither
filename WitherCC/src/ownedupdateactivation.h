#pragma once
#include "launcherupdatecheck.h"
#include "witherrecovery.h"
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QTimer>
#include <QtConcurrentRun>

// One-shot lifetime controller. Runs in the Qt application event loop, not in QML.
class OwnedUpdateActivation final : public QObject {
public:
    using Close = std::function<bool()>;
    using Finish = std::function<void(bool)>;
    OwnedUpdateActivation(QGuiApplication &app,QQuickWindow *window,LauncherUpdateCheck &updates,
                          WitherRecovery::Ownership owner,Close close,Finish finish={})
        :app_(app),window_(window),updates_(updates),owner_(std::move(owner)),
         close_(std::move(close)),finish_(std::move(finish)) {
        timer_.setInterval(200);
        connect(&timer_,&QTimer::timeout,this,[this]{tick();});
        timer_.start();
    }
private:
    void stop(bool ok) {
        timer_.stop();
        if(finish_) finish_(ok);
        else if(ok) app_.exit(0);
    }
    void tick() {
        using Result=LauncherUpdateCheck::HandoffResult;
        using Block=LauncherUpdateCheck::RestartBlock;
        if(!window_ || !close_) {stop(false);return;}
        if(pending_) return;
        if(!ticket_.nonce.isEmpty()) {
            if(armed_.elapsed()>50000){stop(false);return;}
            if(updates_.restartBlock()!=Block::None || !WitherRecovery::workerArmed(owner_,ticket_)) return;
            const auto prior=app_.quitOnLastWindowClosed();
            app_.setQuitOnLastWindowClosed(false);
            if(!close_() || window_->isVisible()) {app_.setQuitOnLastWindowClosed(prior);return;}
            const bool confirmed=WitherRecovery::confirmWindowClosed(owner_,ticket_);
            if(!confirmed){window_->show();app_.setQuitOnLastWindowClosed(prior);}
            stop(confirmed);
            return;
        }
        if(updates_.state()!=10 || updates_.offerRevision()==seen_ || updates_.restartBlock()!=Block::None) return;
        const auto revision=updates_.offerRevision();
        auto handoff=updates_.takeOnlineHandoff(revision);
        if(handoff.result==Result::Blocked) return;
        seen_=revision;
        if(handoff.result==Result::NotAuthorized) return; // Local verification never authorizes close.
        if(handoff.result!=Result::Ready || !handoff.download || !handoff.lease ||
           handoff.signedManifest.isEmpty() || !handoff.archive.isLocalFile()) {stop(false);return;}
        pending_=true;
        auto *task=new QFutureWatcher<WitherRecovery::CloseTicket>(this);
        connect(task,&QFutureWatcher<WitherRecovery::CloseTicket>::finished,this,[this,task]{
            pending_=false;
            ticket_=task->result();
            task->deleteLater();
            if(ticket_.nonce.isEmpty()) {stop(false);return;}
            armed_.start();
        });
        task->setFuture(QtConcurrent::run([owner=owner_,bound=std::move(handoff)]{
            const auto stage=LauncherRollbackLab::treeDigest(LauncherUpdateStage::runtimePath(*bound.lease));
            if(stage.size()!=32 || !LauncherUpdateStage::intact(*bound.lease)) return WitherRecovery::CloseTicket{};
            return WitherRecovery::requestWorker(owner,bound.signedManifest,bound.archive,stage);
        }));
    }
    QGuiApplication &app_;
    QPointer<QQuickWindow> window_;
    LauncherUpdateCheck &updates_;
    WitherRecovery::Ownership owner_;
    Close close_;
    Finish finish_;
    QTimer timer_;
    QElapsedTimer armed_;
    WitherRecovery::CloseTicket ticket_;
    quint32 seen_=0;
    bool pending_=false;
};

