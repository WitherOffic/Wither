#pragma once
#include <QCoreApplication>
#include <QEventLoop>
#include <QJSValue>
#include <QQuickWindow>
#include <QTimer>
#include <cstdio>
#include "launcherupdatecheck.h"
#include "tests/interfacemotionui.h"
#include <QKeyEvent>
QT_BEGIN_NAMESPACE
Q_GUI_EXPORT void qt_handleMouseEvent(QWindow *,const QPointF &,const QPointF &,
    Qt::MouseButtons,Qt::MouseButton,QEvent::Type,Qt::KeyboardModifiers,int);
QT_END_NAMESPACE

inline QObject *activeFriends(QQuickWindow *window) {
    auto *page=window->findChild<QObject *>("otherPage");
    auto *loader=page?page->findChild<QObject *>("previewSection"):nullptr;
    auto *item=loader?loader->property("item").value<QObject *>():nullptr;
    return item && item->objectName()==QStringLiteral("friendsCenter") ? item : nullptr;
}
inline int checkAtlasFriendsUi(QQuickWindow *window, const QString &path) {
    auto *data=window->findChild<QObject *>("friendsState");
    auto *profile=window->findChild<QObject *>("profileState");
    auto *prefs=window->findChild<QObject *>("launcherSettingsState");
    auto *other=window->findChild<QObject *>("otherPage");
    if(!data || !profile || !prefs || !other || !data->property("fixtureMode").toBool()) return 246;
    using InterfaceMotionUi::visual; using InterfaceMotionUi::wait; using InterfaceMotionUi::settle;
    const auto item=[&](const char *id){return visual(window->contentItem(),QString::fromLatin1(id));};
    const auto pos=[&](QQuickItem *target) {
        if(!target || !target->isVisible() || target->width()<1 || target->height()<1) return QPointF(-1,-1);
        const auto point=target->mapToScene(target->boundingRect().center());
        if(!QRectF(QPointF(),QSizeF(window->size())).contains(point)) return QPointF(-1,-1);
        for(auto *p=target->parentItem();p;p=p->parentItem())
            if(p->clip() && !p->contains(p->mapFromScene(point))) return QPointF(-1,-1);
        return point;
    };
    const auto click=[&](const char *id) {
        auto *target=item(id);
        const auto point=pos(target);
        if(point.x()<0 || !target->isEnabled()) return false;
        const auto global=QPointF(window->mapToGlobal(point.toPoint()));
        static int stamp=10000; stamp+=260;
        qt_handleMouseEvent(window,point,global,Qt::NoButton,Qt::NoButton,QEvent::MouseMove,Qt::NoModifier,++stamp);
        qt_handleMouseEvent(window,point,global,Qt::LeftButton,Qt::LeftButton,QEvent::MouseButtonPress,Qt::NoModifier,++stamp);
        qt_handleMouseEvent(window,point,global,Qt::NoButton,Qt::LeftButton,QEvent::MouseButtonRelease,Qt::NoModifier,++stamp);
        return true;
    };
    const auto key=[&](int code,Qt::KeyboardModifiers modifiers,const QString &text={}) {
        QKeyEvent a(QEvent::KeyPress,code,modifiers,text), b(QEvent::KeyRelease,code,modifiers,text);
        QCoreApplication::sendEvent(window,&a); QCoreApplication::sendEvent(window,&b); wait(65);
    };
    const auto shot=[&](const QString &name){
        const auto frame=window->grabWindow();
        return !frame.isNull() && frame.save(QDir(path).filePath(name+".png"));
    };
    const auto count=[&] {
        return data->property("chats").value<QJSValue>().property("atlas").property("length").toInt();
    };
    for(const auto &[theme,english]:std::initializer_list<std::pair<int,bool>>{{0,false},{3,true}}) {
        prefs->setProperty("initial",QVariantMap{{"winter",false},{"motion",2},{"cadence",0},{"theme",theme},{"language",english?1:0}});
        window->setProperty("currentTheme",theme);
        for(const auto size:{QSize(800,530),QSize(950,640),QSize(1200,800)}) {
            window->resize(size);
            if(!window->setProperty("currentPage","library")) return 247;
            wait(210);
            if(!click("workspaceNav-friends") ||
               !settle([&]{return window->property("currentPage")=="friends" && activeFriends(window);})) return 248;
            wait(180);
            auto *center=activeFriends(window);
            if(!center || center->property("liveChatOpen").toBool() ||
               center->property("english").toBool()!=english || !data->property("fixtureMode").toBool()) return 249;
            if(!click("FriendsMessagesTab") || !settle([&]{return other->property("tab").toInt()==2;})) return 250;
            wait(200);
            for(const auto *id:{"friendsChatInput","FriendsChatEmoji","FriendsChatAttach","FriendsSendMessage"}) {
                auto *x=item(id); const auto p=pos(x);
                if(p.x()<0) {
                    const auto box=x?x->mapRectToScene(x->boundingRect()):QRectF{};
                    std::fprintf(stderr,"Atlas Friends composer %s outside at %dx%d %s: %.0f,%.0f %.0fx%.0f\n",id,
                        size.width(),size.height(),english?"en":"ru",box.x(),box.y(),box.width(),box.height()); return 251;
                }
            }
            const auto prior=count();
            auto *compose=item("friendsChatInput");
            if(!compose || !click("friendsChatInput")) return 252;
            key(Qt::Key_A,Qt::NoModifier,QStringLiteral("A"));
            key(Qt::Key_Return,Qt::ShiftModifier);
            key(Qt::Key_B,Qt::NoModifier,QStringLiteral("B"));
            if(compose->property("text").toString()!=QStringLiteral("A\nB") || !center->property("hasUnsentInput").toBool() || count()!=prior) return 253;
            if(size.width()==950 && (!shot(english?"friends-chat-en-light-950":"friends-chat-ru-dark-950"))) return 254;
            key(Qt::Key_A,Qt::ControlModifier); key(Qt::Key_Backspace,Qt::NoModifier);
            if(!compose->property("text").toString().isEmpty() || count()!=prior) return 255;
            if(size.width()==950) {
                if(!click("FriendsChatEmoji") || !settle([&]{auto *picker=center->findChild<QObject *>("FriendsChatEmojiPicker"); return picker && picker->property("visible").toBool();})) return 256;
                key(Qt::Key_Escape,Qt::NoModifier);
                if(!click("FriendsChatAttach") || !settle([&]{
                    auto *dialog=center->findChild<QObject *>("friendsDialog");return dialog && dialog->property("visible").toBool();
                })) return 257;
                key(Qt::Key_Escape,Qt::NoModifier);
                if(count()!=prior) return 258;
            }
            std::fprintf(stderr,"Atlas Friends Qt click, multiline draft, no sends %dx%d %s theme=%d\n",
                        size.width(),size.height(),english?"en":"ru",window->property("currentTheme").toInt());
        }
    }
    profile->setProperty("account",QString{});
    window->resize(950,640); wait(200);
    if(auto *center=activeFriends(window); !center || center->property("available").toBool() ||
       !item("FriendsExportZip") || !item("FriendsImportZip") || !shot("friends-signed-out-950")) return 259;
    return 0;
}

inline int checkFriends(QQuickWindow *window,LauncherUpdateCheck &updates) {
    if(const auto path=qEnvironmentVariable("WITHER_ATLAS_FRIENDS_CHECK_DIR");!path.isEmpty()) return checkAtlasFriendsUi(window,path);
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
