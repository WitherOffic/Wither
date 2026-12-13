#pragma once
#include "bedrockcrediteligibility.h"
#include "withergamesession.h"

// Only the explicit activation callback (never the status refresh) can claim a lease.
// A retail process witness and the same eligible account are required for its lifetime.
class BedrockPlaytimeBinding final : public QObject {
public:
    struct Access {
        std::function<std::optional<MinecraftAuth::Identity>()> identity;
        std::function<bool()> allowed;
        std::function<bool()> showTitle;
    };
    BedrockPlaytimeBinding(WindowsEditionStatus &edition,WitherGameSession &service,Access access)
        :service_(service),access_(std::move(access)) {
        tick_.setInterval(100);
        connect(&tick_,&QTimer::timeout,this,[this]{accessChanged();});
        connect(&edition,&WindowsEditionStatus::bedrockLaunchRequested,this,[this]{
            if(!ticket_.isNull()) return;
            const auto account=access_.identity();
            proof_.emplace(account ? account->id : QString{},!account,access_.allowed());
            tick_.start();
        });
        connect(&edition,&WindowsEditionStatus::bedrockLaunchObserved,this,[this](const auto &run){
            if(!ticket_.isNull() || !proof_) return;
            const auto account=access_.identity();
            proof_->identity(account ? account->id : QString{},!account,access_.allowed());
            titlePublished_=access_.showTitle();
            if(account && proof_->claim(run))
                ticket_=service_.beginOwned(*account,QStringLiteral("wither:bedrock"),
                    titlePublished_ ? QStringLiteral("Minecraft: Bedrock Edition") : QString{});
            if(ticket_.isNull()) {
                proof_.reset();
                tick_.stop();
            }
        });
        connect(&service_,&WitherGameSession::settled,this,[this]{
            if(ticket_.isNull()) return;
            ticket_=QUuid{};
            proof_.reset();
            tick_.stop();
        });
    }
    void accessChanged() {
        if(!proof_) return;
        const auto account=access_.identity();
        const auto allowed=access_.allowed();
        proof_->identity(account ? account->id : QString{},!account,allowed);
        if(ticket_.isNull()) return;
        service_.update(account,allowed);
        if(!proof_->active() || (titlePublished_ && !access_.showTitle())) service_.endOwned(ticket_);
    }
private:
    WitherGameSession &service_;
    Access access_;
    QTimer tick_;
    std::optional<BedrockCreditEligibility> proof_;
    QUuid ticket_;
    bool titlePublished_=false;
};
