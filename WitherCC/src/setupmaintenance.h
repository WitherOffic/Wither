#pragma once
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "launchertray.h"
#include "packfiles.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTimer>
#include <QUuid>
#include <cstdio>

namespace SetupMaintenance {
struct Ticket {QString nonce,plan,pack; qint64 expires=0;};
inline bool digest(const QString &value) {
    static const QRegularExpression hex(QStringLiteral(R"(\A[0-9A-F]{64}\z)"));
    return hex.match(value).hasMatch();
}
inline bool scopedFile(QFile &f,qint64 maximum) {
    return QFileInfo(f.fileName()).isFile() && !PackFiles::redirected(QFileInfo(f.fileName())) &&
           f.open(QIODevice::ReadOnly) && f.size()>0 && f.size()<=maximum;
}
inline std::optional<Ticket> consume(const QString &scope,const QString &requested) {
    // v1 is deliberately limited to a separately created temporary setup copy.
    // No endpoint runs by default or on an ordinary installed/profile path.
    if(QUuid(requested).isNull() || QUuid(requested).toString(QUuid::WithoutBraces)!=requested ||
       QFileInfo(QCoreApplication::applicationFilePath()).fileName().compare(QStringLiteral("Wither-UI.exe"),Qt::CaseInsensitive)!=0)
        return {};
    QDir package(QCoreApplication::applicationDirPath());
    if(package.dirName()!="bin" || !package.cdUp() || package.dirName()!="app") return {};
    QDir trial(package);
    if(!trial.cdUp() || !trial.dirName().startsWith("Wither-Qt-setup-") || !PackFiles::plainDirectoryTree(trial.path())) return {};
    const auto temp=QFileInfo(QDir::tempPath()).canonicalFilePath();
    if(temp.isEmpty() || QFileInfo(trial.absolutePath()).canonicalPath().compare(temp,Qt::CaseInsensitive)!=0 ||
       QFileInfo(scope).canonicalFilePath().compare(QFileInfo(trial.filePath("Data")).canonicalFilePath(),Qt::CaseInsensitive)!=0) return {};
    QFile receipt(package.filePath(".wither-qt-trial.json")), auth(QDir(scope).filePath("setup-session.json"));
    if(!scopedFile(receipt,512) || !scopedFile(auth,1024)) return {};
    const auto owner=QJsonDocument::fromJson(receipt.readAll()).object().value("Owner").toString();
    const auto claims=QJsonDocument::fromJson(auth.readAll()).object();
    const auto nonce=claims.value("nonce").toString(),plan=claims.value("plan").toString();
    const auto pack=claims.value("pack").toString();
    const auto expiry=claims.value("expires").toInteger();
    const auto now=QDateTime::currentMSecsSinceEpoch();
    if(owner.isEmpty() || owner!=claims.value("owner").toString() || nonce!=requested || !digest(plan) || !digest(pack) ||
       expiry<now || expiry>now+180000) return {};
    QFile image(QCoreApplication::applicationFilePath());
    QCryptographicHash sha(QCryptographicHash::Sha256);
    if(!image.open(QIODevice::ReadOnly) || !sha.addData(&image) || sha.result().toHex().toUpper()!=pack.toLatin1()) return {};
    const auto in=GetStdHandle(STD_INPUT_HANDLE),out=GetStdHandle(STD_OUTPUT_HANDLE);
    if(!in || !out || in==INVALID_HANDLE_VALUE || out==INVALID_HANDLE_VALUE ||
       GetFileType(in)!=FILE_TYPE_PIPE || GetFileType(out)!=FILE_TYPE_PIPE) return {};
    auth.close();
    if(!auth.rename(QDir(scope).filePath("setup-session-used-"+nonce+".json"))) return {};
    return Ticket{nonce,plan,pack,expiry};
}

inline int run(QGuiApplication &app,QQuickWindow *window,const Ticket &ticket,std::function<bool()> pending) {
    if(!window || window->title()!=QStringLiteral("Wither") || !window->isVisible()) return 171;
    auto *settings=window->findChild<QObject *>("launcherSettingsState");
    if(!settings) return 172;
    LauncherTray closePath(window,LauncherTray::Mode::TestUnavailable,[]{},[]{return false;});
    window->setProperty("trayBridge",QVariant::fromValue(&closePath));
    const auto output=[&](QString kind){
        const auto line=QJsonDocument(QJsonObject{{"kind",kind},{"nonce",ticket.nonce},{"plan",ticket.plan},
            {"pack",ticket.pack},{"pid",QString::number(QCoreApplication::applicationPid())}}).toJson(QJsonDocument::Compact)+'\n';
        return std::fwrite(line.constData(),1,size_t(line.size()),stdout)==size_t(line.size()) && std::fflush(stdout)==0;
    };
    bool painted=false,spent=false;
    const auto frame=QObject::connect(window,&QQuickWindow::frameSwapped,&app,[&]{
        if(!painted && window->isVisible()) {painted=true;if(!output("frame")) app.exit(173);}
    },Qt::QueuedConnection);
    const auto expected=QByteArray("close ")+ticket.nonce.toLatin1()+' '+ticket.plan.toLatin1()+'\n';
    const auto in=GetStdHandle(STD_INPUT_HANDLE);
    QTimer monitor;
    QObject::connect(&monitor,&QTimer::timeout,&app,[&]{
        if(QDateTime::currentMSecsSinceEpoch()>ticket.expires) {app.exit(174);return;}
        DWORD bytes=0;
        if(!PeekNamedPipe(in,nullptr,0,nullptr,&bytes,nullptr)) {app.exit(175);return;}
        if(!bytes || !painted) return;
        if(bytes>128) {monitor.stop();output("denied");return;}
        if(bytes<size_t(expected.size())) return;
        char line[128];DWORD count=0;
        if(!ReadFile(in,line,bytes,&count,nullptr) || count!=bytes || spent ||
           QByteArrayView(line,qsizetype(count))!=expected) {spent=true;output("denied");return;}
        spent=true;
        const QString block=settings->property("dirty").toBool()?QStringLiteral("draft"):
           (pending() || closePath.hasDialog())?QStringLiteral("busy"):QString{};
        if(!block.isEmpty()) {output(block);return;}
        if(!closePath.exitFromTray() || window->isVisible()) {output("blocked");return;}
        if(!output("closed")) {app.exit(173);return;}
        app.quit();
    });
    monitor.start(25);
    QTimer::singleShot(45000,&app,[&]{app.exit(176);});
    window->requestUpdate();
    const int result=app.exec();
    QObject::disconnect(frame);
    window->setProperty("trayBridge",QVariant{});
    return result;
}
}
#endif
