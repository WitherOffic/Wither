#pragma once
#include "../src/vanillaprepare.h"

class QGuiApplication;
class MinecraftAuthController;
class WitherTime;
class WitherTimeFixture;
class VanillaClientControl;
class WitherGameSession;
class Library;
namespace WitherHoursFixture {
VanillaPrepare::Source source();
bool prepare(const QString &root,const QString &java);
int run(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,WitherTime &service,
        WitherTimeFixture &fixture,VanillaClientControl &client,WitherGameSession &tracker,
        Library &library,const QString &pack,const QString &data);
}
