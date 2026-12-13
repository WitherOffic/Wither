#pragma once
#include "../src/launchertray.h"
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QThread>

inline int testLauncherTray(QGuiApplication &app,QObject *object,const QString &scope,const QString &mode) {
    auto *window=qobject_cast<QWindow *>(object);
    if(!window) return 192;
    const auto wait=[&](auto condition,int ms=2200) {
        QElapsedTimer clock;clock.start();
        while(!condition() && clock.elapsed()<ms) {app.processEvents();QThread::msleep(8);}
        return condition();
    };
    int hints=0;
    LauncherTray tray(window,mode=="register"?LauncherTray::Mode::Native:
        mode=="fallback"?LauncherTray::Mode::TestUnavailable:LauncherTray::Mode::TestAvailable,[&]{++hints;},[]{return false;});
    window->setProperty("trayBridge",QVariant::fromValue(&tray));
    if(mode=="register") {
        if(!tray.available()) return 193;
        if(!tray.hideToTray(true,false) || window->isVisible()) return 194;
        tray.restore();
        if(!wait([&]{return window->isVisible();})) return 195;
        if(!tray.exitFromTray()) return 196;
        std::puts("Windows Shell accepted native icon and tooltip; window hid, restored and closed.");
        return 0;
    }
    if(mode=="fallback") {
        if(tray.available() || !window->close() || window->isVisible() || hints) return 197;
        std::puts("Without a tray, normal close still exits and does not leave an invisible process.");
        return 0;
    }
    if(!wait([&]{return window->isVisible();}) || window->close() || window->isVisible() || hints!=1) return 198;
    LauncherWake wake;
    int raises=0;
    if(!wake.listenFor(scope,[&]{++raises;tray.restore();})) return 199;
    auto foreign=QDir(scope).filePath("another-profile");
    if(!QDir().mkpath(foreign) || LauncherWake::notify(foreign) || window->isVisible() || raises) return 200;
    QLockFile realLock(QDir(scope).filePath(".wither-launcher-window.lock"));
    realLock.setStaleLockTime(0);
    if(!realLock.tryLock(0)) return 208;
    QProcess duplicate;
    duplicate.start(app.applicationFilePath(),{QStringLiteral("--portable-data"),scope});
    if(!wait([&]{return duplicate.state()==QProcess::NotRunning && window->isVisible() && raises==1;},4600) ||
       duplicate.exitStatus()!=QProcess::NormalExit || duplicate.exitCode()!=32) return 201;
    window->showMaximized();
    if(!wait([&]{return window->visibility()==QWindow::Maximized;}) ||
       window->close() || window->isVisible() || hints!=1) return 202;
    tray.restore();
    if(!wait([&]{return window->visibility()==QWindow::Maximized;})) return 203;
    // A minimized window can still carry its intended maximized presentation.
    const auto minimizedMaximized=Qt::WindowStates(Qt::WindowMinimized|Qt::WindowMaximized);
    window->setWindowStates(minimizedMaximized);
    if(!wait([&]{return window->visibility()==QWindow::Minimized &&
                       window->windowStates().testFlag(Qt::WindowMaximized);})) return 209;
    tray.restore();
    if(!wait([&]{return window->visibility()==QWindow::Maximized;})) return 210;
    window->setWindowStates(minimizedMaximized);
    if(!wait([&]{return window->visibility()==QWindow::Minimized;}) ||
       !tray.hideToTray(false,false) || window->isVisible()) return 211;
    tray.restore();
    if(!wait([&]{return window->visibility()==QWindow::Maximized;})) return 212;
    // Emit only the UI signal, with a fixture account and no network inbox.
    auto *notice=window->findChild<QObject *>("witherMessageNotice");
    auto *profile=window->findChild<QObject *>("profileState");
    if(!notice || !profile || !profile->property("online").toBool() ||
       window->close() || window->isVisible()) return 213;
    if(!QMetaObject::invokeMethod(notice,"openInbox",Q_ARG(QString,QString{})) ||
       !wait([&]{return window->visibility()==QWindow::Maximized;})) return 214;
    if(window->close() || window->isVisible()) return 215;
    tray.restore();
    if(!wait([&]{return window->visibility()==QWindow::Maximized;})) return 216;
    window->setProperty("trayFinishingWork",true);
    if(tray.exitFromTray() || !window->isVisible()) return 204;
    auto *blocked=window->findChild<QObject *>("trayExitBlocked");
    if(!blocked || !wait([&]{return blocked->property("visible").toBool();}) ||
       tray.hideToTray(false,false) || window->close() || !window->isVisible() || !QMetaObject::invokeMethod(blocked,"close") ||
       !wait([&]{return !blocked->property("visible").toBool();})) return 205;
    window->setProperty("trayFinishingWork",false);
    auto *settings=window->findChild<QObject *>("launcherSettingsState");
    window->setProperty("currentPage",QStringLiteral("settings"));
    if(!settings || !QMetaObject::invokeMethod(settings,"write",Q_ARG(QString,QStringLiteral("tray")),Q_ARG(QVariant,QVariant(false))) ||
       !settings->property("dirty").toBool() || tray.exitFromTray() || !window->isVisible()) return 206;
    auto *confirmation=window->findChild<QObject *>("leaveLauncherSettings");
    auto *discard=window->findChild<QObject *>("settingsDiscardLeave");
    if(!confirmation || !wait([&]{return confirmation->property("visible").toBool();}) ||
       !discard || !QMetaObject::invokeMethod(discard,"clicked") ||
       !wait([&]{return !window->isVisible();})) return 207;
    std::puts("Tray: close hides, one hint, same-profile restore only, maximized state restored, work and dirty draft protected, explicit exit closes.");
    return 0;
}
