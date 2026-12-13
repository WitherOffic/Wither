#pragma once
#include "windowseditions.h"

// Stand-alone policy: no API, filesystem or ledger access.
// Captured at the button press. A different profile or loss of eligibility is terminal.
class BedrockCreditEligibility {
public:
    BedrockCreditEligibility(QString owner,bool offline,bool optedIn)
        :owner_(std::move(owner)),ok_(!owner_.isEmpty() && !offline && optedIn) {}
    void identity(const QString &owner,bool offline,bool optedIn) {
        ok_=ok_ && owner==owner_ && !offline && optedIn;
    }
    bool claim(const WindowsEditions::Result &run) {
        if(!ok_ || claimed_ || run.state!="running" || !run.fromThisLaunch ||
           !run.lifetime || !run.lifetime()) return false;
        claimed_=true;
        lifetime_=run.lifetime;
        return true;
    }
    bool active() const { return ok_ && claimed_ && lifetime_ && lifetime_(); }
private:
    QString owner_;
    WindowsEditions::Lifetime lifetime_;
    bool ok_=false,claimed_=false;
};
