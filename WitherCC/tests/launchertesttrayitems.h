#pragma once
#include <QString>
class QGuiApplication;
class QWindow;
class LauncherTray;
class VanillaServerControl;
class VanillaClientControl;
class MinecraftAuthController;
class WitherGameSession;
class WitherTime;
class LauncherUpdateCheck;
bool prepareTrayServers(const QString &root);
int testLauncherTrayItems(QGuiApplication &app,QWindow *window,LauncherTray &tray,
        VanillaServerControl &server,VanillaClientControl &client,MinecraftAuthController &auth,
        WitherGameSession &tracker,WitherTime &time,const QString &first,const QString &second,
        const QString &root,const QString &gameRoot,LauncherUpdateCheck &updates);
