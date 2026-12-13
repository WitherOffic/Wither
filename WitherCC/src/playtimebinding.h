#pragma once
#include "minecraftauthcontroller.h"
#include "vanillaclientcontrol.h"
#include "withergamesession.h"
#include <functional>
#include <utility>

// One live game with empty pending state whenever its process or account is gone.
// The same binding is used by the launcher and the isolated restart fixture.
class PlaytimeBinding final : public QObject {
public:
    struct Access {
        std::function<bool()> allowed;
        std::function<bool(const QString &)> mayShowTitle;
        std::function<std::optional<WitherHttp::Session>(const QString &)> token;
        std::function<void(const QString &)> refresh;
    };
    PlaytimeBinding(VanillaClientControl &game,MinecraftAuthController &auth,WitherGameSession &service,Access access)
        :game_(game),auth_(auth),service_(service),access_(std::move(access)) {
        connect(&game_,&VanillaClientControl::gameStarted,this,
            [this](const QString &owner,const QString &key,const QString &title){
                pending_=Pending{owner,key,title};
                track();
            });
        connect(&game_,&VanillaClientControl::gameEnded,this,[this]{pending_.reset();service_.endOwned(ticket_);});
        connect(&auth_,&MinecraftAuthController::changed,this,&PlaytimeBinding::accessChanged);
        connect(&service_,&WitherGameSession::settled,this,[this](const QString &owner,bool){
            // A lost end reply does not invalidate the account's last server snapshot.
            // Re-read the authoritative value as WPF does, without replaying local time.
            ticket_=QUuid{};
            access_.refresh(owner);
            track();
        });
    }
    void accessChanged() {
        service_.update(auth_.launchIdentity(),access_.allowed());
        track();
    }
private:
    struct Pending {QString owner,key,title;};
    VanillaClientControl &game_;
    MinecraftAuthController &auth_;
    WitherGameSession &service_;
    Access access_;
    std::optional<Pending> pending_;
    QUuid ticket_;
    void track() {
        if(!pending_) return;
        const auto account=auth_.launchIdentity();
        if(!account || pending_->owner!=account->id || !game_.liveGame()) {pending_.reset();return;}
        if(service_.pending() || !access_.allowed()) return;
        const auto next=std::exchange(pending_,std::nullopt);
        ticket_=service_.beginOwned(*account,next->key,access_.mayShowTitle(account->id)?next->title:QString{},access_.token(account->id));
    }
};
