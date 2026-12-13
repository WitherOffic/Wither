#pragma once
// Private build only. This receives commands from its own inherited input pipe
// in a marked disposable directory, not from a broadcast or public service.
#include <QCryptographicHash>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickWindow>
#include <QTimer>
#include <QUuid>
#include <windows.h>

namespace SetupCloseLab {
inline int run(QGuiApplication &app,QQuickWindow *window,const QString &profile) {
    const auto nonce=qEnvironmentVariable("WITHER_SETUP_CLOSE_NONCE");
    const auto state=qgetenv("WITHER_SETUP_CLOSE_STATE");
    const auto expected=qgetenv("WITHER_SETUP_CLOSE_PACK");
    constexpr auto markerName=".wither-qt-trial.json";
    if(QUuid(nonce).isNull() || QUuid(nonce).toString(QUuid::WithoutBraces)!=nonce ||
       (state!="idle" && state!="busy" && state!="draft" && state!="silent" && state!="frame") ||
       (expected!="C26FA981C092B1B51318E79A26B13CA771277155EB7C36678AC3E59DBF885426" &&
        expected!="9FDFE1EB4A4B0A0499119DB19761E53FD30F5F53C1706A087E7CCCA397717779") ||
       !window || window->title()!=QStringLiteral("Wither") || !window->isVisible()) return 151;
    QDir slot(QCoreApplication::applicationDirPath());
    if(QFileInfo(QCoreApplication::applicationFilePath()).fileName()!="Wither-SetupCloseLab.exe" ||
       slot.dirName()!="bin") return 152;
    QFile standard(slot.filePath("Wither-UI.exe"));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if(!standard.open(QIODevice::ReadOnly) || !hash.addData(&standard) || hash.result().toHex().toUpper()!=expected)
        return 153;
    standard.close();
    if(!slot.cdUp() || slot.dirName()!="app" || !QFileInfo(slot.filePath(markerName)).isFile()) return 154;
    QDir root(slot);
    if(!root.cdUp() || !root.dirName().startsWith("Wither-Qt-setup-") ||
       QFileInfo(profile).canonicalFilePath()!=QFileInfo(root.filePath("Data")).canonicalFilePath() ||
       !PackFiles::plainDirectoryTree(root.path())) return 155;
    QFile cap(QDir(profile).filePath("withersetup-close-capability"));
    if(PackFiles::redirected(QFileInfo(cap)) || !cap.open(QIODevice::ReadOnly) || cap.read(64)!=nonce.toLatin1()) return 156;
    cap.close();

    auto *settings=window->findChild<QObject *>("launcherSettingsState");
    if(!settings) return 157;
    if(state=="draft" && (!QMetaObject::invokeMethod(settings,"write",
        Q_ARG(QString,QStringLiteral("tray")),Q_ARG(QVariant,QVariant(false))) ||
        !settings->property("dirty").toBool())) return 158;
    if(state=="busy") window->setProperty("trayFinishingWork",true);

    const auto send=[&](QString kind){
        const auto line=QJsonDocument(QJsonObject{{"kind",kind},{"nonce",nonce},{"pack",QString::fromLatin1(expected)},
            {"pid",QString::number(QCoreApplication::applicationPid())}}).toJson(QJsonDocument::Compact)+'\n';
        return std::fwrite(line.constData(),1,size_t(line.size()),stdout)==size_t(line.size()) && std::fflush(stdout)==0;
    };
    bool painted=false;
    QObject::connect(window,&QQuickWindow::frameSwapped,&app,[&]{
        if(!painted && window->isVisible()) {
            painted=true;if(!send("frame")) app.exit(159);
        }
    },Qt::QueuedConnection);

    const auto in=GetStdHandle(STD_INPUT_HANDLE);
    if(!in || in==INVALID_HANDLE_VALUE || GetFileType(in)!=FILE_TYPE_PIPE) return 160;
    const auto tagged=nonce.toLatin1()+'\n';
    const QByteArray close=QByteArray("close ")+tagged, release=QByteArray("release ")+tagged;
    QTimer monitor;
    QObject::connect(&monitor,&QTimer::timeout,&app,[&]{
        DWORD bytes=0;
        if(!PeekNamedPipe(in,nullptr,0,nullptr,&bytes,nullptr)) {app.exit(161);return;}
        if(!bytes || !painted) return;
        if(bytes>128) {app.exit(162);return;}
        char b[128];DWORD count=0;
        if(!ReadFile(in,b,bytes,&count,nullptr) || count!=bytes) {app.exit(163);return;}
        const QByteArray command(b,int(count));
        if(command==release) {app.exit(166);return;} // Harness teardown is never a successful update exit.
        if(command!=close) {app.exit(164);return;}
        if(state=="silent" || state=="frame") return;
        if(settings->property("dirty").toBool()) {
            if(!send("draft")) app.exit(159);
        } else if(window->property("trayFinishingWork").toBool()) {
            if(!send("busy")) app.exit(159);
        } else {
            if(!window->close() || window->isVisible()) {if(!send("blocked")) app.exit(159);return;}
            if(!send("closed")) {app.exit(159);return;}
            app.quit();
        }
    });
    monitor.start(25);
    QTimer::singleShot(40000,&app,[&]{app.exit(165);});
    window->requestUpdate();
    return app.exec();
}
}
