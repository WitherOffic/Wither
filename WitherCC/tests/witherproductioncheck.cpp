#include "witherproductionread.h"
#include <QGuiApplication>
int main(int argc,char **argv) {
    QGuiApplication app(argc,argv);
    const auto args=app.arguments().mid(1);
    if(args.size()!=1 && !(args.size()==2 && args.at(1)=="--authorized-social-writes")) {
        std::puts("Pass the authorized signed-in Minecraft nickname; writes require the separately authorized social flag.");
        return 2;
    }
    return testWitherProduction(WitherScope::legacyRoot(),args.first(),args.size()==2);
}
