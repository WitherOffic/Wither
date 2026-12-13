#pragma once
#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QJSValue>
#include <QQuickWindow>
#include <QTimer>

inline int checkWorkshop(QQuickWindow *window) {
    const auto wait=[](int ms){ QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec(); };
    const auto call=[](QObject *o,const char *fn){return o && QMetaObject::invokeMethod(o,fn);};
    const auto one=[](QObject *o,const char *fn,const QString &arg){return o && QMetaObject::invokeMethod(o,fn,Q_ARG(QString,arg));};
    auto *dialog=window->findChild<QObject *>("profileDialog");
    auto *account=window->findChild<QObject *>("profileState");
    auto *other=window->findChild<QObject *>("otherPage");
    auto *store=dialog?dialog->findChild<QObject *>("workshopStore"):nullptr;
    auto *purchase=dialog?dialog->findChild<QObject *>("workshopPurchase"):nullptr;
    if (!account || !dialog || !purchase || !store || !other) return 246;
    const auto rows=dialog->property("catalog").value<QJSValue>();
    if (rows.property("length").toInt()!=111) return 247;
    for (int i=0;i<111;++i) {
        const auto row=rows.property(i);
        if (!QFile::exists(":/qt/qml/Wither/"+row.property("art").toString())) return 248;
    }
    const auto balance=[&]{return store->property("coins").toInt();};
    const auto background=[&]{return dialog->property("equippedBackground").toString();};
    const auto candidate=QStringLiteral("pinewood-hollow-background");
    if (!window->setProperty("currentPage",QStringLiteral("profile")) ||
        !dialog->setProperty("mode",QStringLiteral("workshop")) || !call(dialog,"open")) return 249;
    wait(60);
    for (int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        window->resize(theme%2?800:1280,theme%2?530:790);
        if (!one(dialog,"tryOffer",candidate) || !dialog->property("previewBackground").toString().contains(candidate) ||
            !one(dialog,"tryOffer",candidate) || !dialog->property("previewId").toString().isEmpty() ||
            !background().isEmpty() || balance()!=260) return 250;
    }
    if (!one(dialog,"requestBuy","aurora-citadel-background") || purchase->property("visible").toBool() ||
        !one(dialog,"equipOffer",candidate) || !background().isEmpty()) return 251;
    if (!one(dialog,"requestBuy",candidate) || !purchase->property("visible").toBool() ||
        !call(purchase,"close") || balance()!=260) return 252;
    if (!one(dialog,"requestBuy",candidate) || !call(dialog,"confirmBuy") || balance()!=200 ||
        !background().isEmpty() || !one(dialog,"requestBuy",candidate) ||
        purchase->property("visible").toBool()) return 253;
    if (!QMetaObject::invokeMethod(dialog,"switchCollection",Q_ARG(bool,true)) ||
        dialog->property("filtered").value<QJSValue>().property("length").toInt()!=2 ||
        !one(dialog,"equipOffer",candidate) || !background().contains(candidate) ||
        other->property("backgroundOverride").toString()!=background()) return 254;
    if (!one(dialog,"equipOffer","farmer-hat-frame") || dialog->property("equippedFrame").toString().isEmpty() ||
        !QMetaObject::invokeMethod(dialog,"unequip",Q_ARG(int,2)) || !background().isEmpty() ||
        dialog->property("equippedFrame").toString().isEmpty()) return 255;
    const auto name=account->property("account").toString();
    if (!account->setProperty("account",QStringLiteral("Another Fixture")) || balance()!=260 ||
        !dialog->property("equippedFrame").toString().isEmpty() ||
        !account->setProperty("account",name) || balance()!=200 || !call(dialog,"close")) return 245;
    auto *captions=dialog->findChild<QObject *>("workshopPurchaseSummary");
    if (!captions || !QMetaObject::invokeMethod(window,"showPreview",Q_ARG(QString,QStringLiteral("Lumen")),Q_ARG(QString,QStringLiteral("public"))) ||
        !dialog->property("visible").toBool() ||
        !dialog->property("friendData").value<QJSValue>().property("privateProfile").toBool() ||
        !call(dialog,"close")) return 246;
    return 0;
}
