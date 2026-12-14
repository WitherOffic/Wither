#include "seasonaltheme.h"
#include <QCoreApplication>
#include <cstdio>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    using namespace SeasonalClock;
    int total=0, failures=0;
    const auto check=[&](bool pass,const char *label) {
        ++total;
        if (!pass) { ++failures; std::fprintf(stderr,"%s\n",label); }
    };
    constexpr auto cutoff=cutoffUtcMs;
    check(headerUtcMs("Sun, 31 Jan 2027 16:59:59 GMT","","no-store",false)==cutoff,"exact winter cutoff UTC");
    check(headerUtcMs("Sun, 31 Jan 2027 16:59:59 GMT","","no-cache",false)<0,"no-store required");
    check(headerUtcMs("Sun, 31 Jan 2027 16:59:58 GMT","3600","no-store",false)<0,"cached age refused");
    check(headerUtcMs("Sun, 31 Jan 2027 16:59:58 GMT","0","no-store",true)<0,"explicit cached response refused");
    check(headerUtcMs("Sun, 31 Jan 2027 16:59:58 PST","","no-store",false)<0,"non-canonical date refused");

    Lease offline;
    check(!offline.current(1000) && !offline.observe(-1,1000,1050),"offline startup is disabled");
    check(!offline.observe(cutoff-1000,1000,1000+requestBudgetMs+1),"slow reply cannot unlock");
    const auto *events=&calendar();
    for (const auto &event : *events) {
        Lease start;
        check(start.observe(event.begins-3000,1000,1100) && start.current(4099)!=&event &&
              start.current(4100)==&event,"no early unlock, exact monotonic start can unlock");
        check(start.nextChange(2100)==(start.current(2100) ? 901 : 2000),"timer tracks prior end or upcoming start");
        Lease end;
        check(end.observe(event.ends-10000,1000,1100) && end.current(10000)==&event &&
              !end.current(10001),"server cutoffs cannot be extended by rounding or network");
        check(!end.observe(event.ends-9000,11000,11100) && end.current(11100)!=&event,"stale response cannot reopen");
    }
    const auto &winter=events->front();
    const auto &spring=(*events)[1];
    check(QByteArray(winter.key)=="winter-2026" && QByteArray(winter.id)=="winter" &&
          QByteArray(spring.key)=="spring-2027" && QByteArray(spring.id)=="spring","stable UI identities");
    Lease lost;
    check(lost.observe(winter.begins+10000,1000,1200) && lost.current(1200+leaseMs-1)==&winter &&
          !lost.current(1200+leaseMs),"lost network and long suspend expire lease");
    check(!lost.current(800),"backward monotonic sample fails closed");
    check(!lost.observe(winter.begins+10000,80000,80100),"stale response cannot refresh expired lease");
    check(lost.observe(winter.begins+90000,80101,80200) && lost.current(80200)==&winter,"fresh response after reconnect restores unexpired season");
    Lease feb, late, atCutoff, before;
    check(feb.observe(localMidnight(2027,2,15),100,150) && !feb.current(150),"February remains unscheduled");
    check(late.observe(localMidnight(2027,12,15),100,150) && !late.current(150),"no implicit future year unlock");
    check(atCutoff.observe(cutoff,100,150) && !atCutoff.current(150),"exact cutoff is excluded");
    check(before.observe(localMidnight(2026,11,15),100,150) && !before.current(150),"no retroactive unlock");
    check(monotonicMs()>=0,"platform supports suspend-aware monotonic time");
    std::printf("Seasonal clock: %d/%d checks passed\n",total-failures,total);
    return failures ? 1 : 0;
}
