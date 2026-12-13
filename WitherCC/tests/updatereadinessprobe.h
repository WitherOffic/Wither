#pragma once
// Private opt-in diagnostic. Never define WITHER_UPDATE_READINESS_LAB for a package.
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickWindow>
#include <QTimer>
#include <QUuid>

namespace UpdateReadinessLab {
inline int run(QGuiApplication &app,QQuickWindow *window,const QByteArray &challenge) {
    const auto nonce=QString::fromLatin1(challenge);
    if(QUuid(nonce).isNull() || QUuid(nonce).toString(QUuid::WithoutBraces)!=nonce ||
       !window || window->title()!=QStringLiteral("Wither") || !window->isVisible()) return 101;
    const auto mode=qgetenv("WITHER_READINESS_LAB_MODE");
    if(mode!="ready" && mode!="silent") return 102;
    bool reported=false;
    QObject::connect(window,&QQuickWindow::frameSwapped,&app,[&]{
        if(reported || !window->isVisible() || mode=="silent") return;
        reported=true;
        const auto line=QJsonDocument(QJsonObject{
            {"kind","wither-first-frame"},{"nonce",nonce},{"version",app.applicationVersion()},
            {"pid",QString::number(app.applicationPid())}
        }).toJson(QJsonDocument::Compact)+'\n';
        if(std::fwrite(line.constData(),1,size_t(line.size()),stdout)!=size_t(line.size()) ||
           std::fflush(stdout)!=0) {app.exit(103);return;}
        QTimer::singleShot(4000,&app,&QCoreApplication::quit);
    },Qt::QueuedConnection);
    QTimer::singleShot(12000,&app,[&]{app.exit(104);});
    window->requestUpdate();
    return app.exec();
}
}
