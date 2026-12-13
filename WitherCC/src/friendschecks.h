#pragma once
#include <QCoreApplication>
#include <QEventLoop>
#include <QJSValue>
#include <QQuickWindow>
#include <QTimer>
#include <cstdio>
#include "launcherupdatecheck.h"

inline QObject *activeFriends(QQuickWindow *window) {
    auto *page=window->findChild<QObject *>("otherPage");
    auto *loader=page?page->findChild<QObject *>("previewSection"):nullptr;
    auto *item=loader?loader->property("item").value<QObject *>():nullptr;
    return item && item->objectName()==QStringLiteral("friendsCenter") ? item : nullptr;
}
inline int checkFriends(QQuickWindow *window,LauncherUpdateCheck &updates) {
    using Block=LauncherUpdateCheck::RestartBlock;
    const auto wait=[](int ms){ QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec(); };
    const auto call=[](QObject *o,const char *fn){return o && QMetaObject::invokeMethod(o,fn);};
    const auto one=[](QObject *o,const char *fn,const QString &arg){return o && QMetaObject::invokeMethod(o,fn,Q_ARG(QString,arg));};
    const auto two=[](QObject *o,const char *fn,const QString &a,const QString &b){return o && QMetaObject::invokeMethod(o,fn,Q_ARG(QString,a),Q_ARG(QString,b));};
    auto *data=window->findChild<QObject *>("friendsState");
    auto *profile=window->findChild<QObject *>("profileState");
    auto *view=window->findChild<QObject *>("otherPage");
    if (!data || !view || !profile || !window->setProperty("currentPage",QStringLiteral("friends"))) return 226;
    wait(60);
    auto *center=activeFriends(window);
    auto *dialog=center?center->findChild<QObject *>("friendsDialog"):nullptr;
    auto *field=dialog?dialog->findChild<QObject *>("friendsDialogField"):nullptr;
    auto *chat=center?center->findChild<QObject *>("friendsChatInput"):nullptr;
    if (!center || !dialog || !field || !chat) return 227;
    const auto size=[&](const char *name){return data->property(name).value<QJSValue>().property("length").toInt();};
    const auto countChat=[&](const char *person){return data->property("chats").value<QJSValue>().property(person).property("length").toInt();};
    const auto open=[&](const QString &mode,const QString &arg=QString{}){return two(center,"openAction",mode,arg);};
    auto *privacy=center->findChild<QObject *>("friendsPrivacy");
    if (!privacy) return 228;
    for (int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        window->resize(theme%2?800:1280,theme%2?530:790);
        if (!open("privacy") || !dialog->property("visible").toBool() || !call(dialog,"close") ||
            !data->property("activityVisible").toBool()) return 229;
    }
    if (!open("privacy") || !call(dialog,"submit") || data->property("activityVisible").toBool() ||
        !open("privacy") || !call(dialog,"submit") || !data->property("activityVisible").toBool()) return 230;
    data->setProperty("onlineOnly",true);
    if (size("filtered")!=1) return 231;
    data->setProperty("query",QStringLiteral("unmatched"));
    if (size("filtered") || !center->property("activeFriend").toString().isEmpty()) return 232;
    data->setProperty("query",QString{});
    data->setProperty("onlineOnly",false);
    if (size("filtered")!=2 || !open("lookup") || !field->setProperty("text",QStringLiteral("Cedar")) ||
        !call(dialog,"submit") || size("outgoing")!=1 || !one(data,"cancelRequest","cedar") ||
        size("outgoing")) return 233;
    if (!open("accept") || !field->setProperty("text",QStringLiteral("invalid")) || !call(dialog,"submit") ||
        dialog->property("error").toString().isEmpty() || !dialog->property("visible").toBool() ||
        !field->setProperty("text",QStringLiteral("wither-preview-cedar")) || !call(dialog,"submit") ||
        size("friends")!=3) return 234;
    if (!one(data,"acceptIncoming","nova") || size("friends")!=4 || size("incoming")) return 235;
    if (!open("create") || field->property("text").toString()!=QStringLiteral("WITHER-PREVIEW-ATLAS") || !call(dialog,"close")) return 236;
    if (!one(data,"select","atlas") || !view->setProperty("tab",2)) return 237;
    wait(50);
    if(updates.restartBlock()!=Block::None ||
       !chat->setProperty("text",QStringLiteral("unsent fixture")) || updates.restartBlock()!=Block::Draft ||
       !one(data,"select","lumen") || updates.restartBlock()!=Block::Draft ||
       !one(data,"select","atlas") || chat->property("text").toString()!="unsent fixture" ||
       !chat->setProperty("text",QString{}) || updates.restartBlock()!=Block::None) return 245;
    std::puts("PASS chat composer draft deferred update even after switching chats; text was preserved and clearing released guard.");
    if (!two(data,"setDraft","lumen","separate") || !chat->setProperty("text",QStringLiteral("для Atlas")) ||
        !call(center,"sendCurrent") || countChat("atlas")!=3 || countChat("lumen")!=1 ||
        !one(data,"showOlder","atlas") || !one(data,"showOlder","atlas") || countChat("atlas")!=4 ||
        !one(data,"select","lumen") || chat->property("text").toString()!=QStringLiteral("separate")) return 238;
    if (!open("pack","lumen") || !call(dialog,"submit") || countChat("lumen")!=2 ||
        data->property("chats").value<QJSValue>().property("lumen").property(1).property("pack").toString().isEmpty())
        return 242;
    if (!two(window,"showPreview","Lumen","public")) return 243;
    auto *publicDialog=window->findChild<QObject *>("profileDialog");
    if (!publicDialog || publicDialog->property("friendBackdrop").toString()!="assets/social/frost.jpg" ||
        !publicDialog->property("visible").toBool() || !call(publicDialog,"close")) return 244;
    if (!open("game","atlas") || !call(dialog,"submit") || size("sentGame")!=1 ||
        !open("join","fixture-game") || !call(dialog,"close") || size("gameInvites")!=1 ||
        !open("join","fixture-game") || !call(dialog,"submit") || size("gameInvites")) return 239;
    if (!open("remove","lumen") || !call(dialog,"close") || size("friends")!=4 ||
        !open("remove","lumen") || !call(dialog,"submit") || size("friends")!=3 || countChat("lumen")) return 240;
    profile->setProperty("account",QString{});
    wait(40);
    if (center->property("available").toBool() || !open("privacy") || dialog->property("visible").toBool()) return 241;
    return 0;
}
