#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QHoverEvent>
#include <QJSValue>
#include <QColor>
#include <QFontInfo>
#include <QRawFont>
#include <QTemporaryDir>
#include "settingsbridge.h"
#include "footerapi.h"
#include "winlauncherchrome.h"
#include <QEventLoop>
#include <QElapsedTimer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <cmath>
#include <cstdio>

namespace InterfaceMotionUi {
inline QQuickItem *visual(QQuickItem *where,const QString &name) {
    if(where->objectName()==name && where->isVisible()) return where;
    for(auto *child : where->childItems()) if(auto *found=visual(child,name)) return found;
    return nullptr;
}
inline void wait(int ms) {
    QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit); loop.exec();
}
template<class Check>
inline bool settle(Check condition,int timeout=1200) {
    QElapsedTimer elapsed; elapsed.start();
    while(!condition() && elapsed.elapsed()<timeout) wait(12);
    return condition();
}
inline int sidebar(QQuickWindow *window) {
    auto *root=window->contentItem();
    auto *profile=visual(root,"workspaceNav-profile");
    auto *selected=visual(root,"workspaceNav-library");
    auto *menu=window->findChild<QObject *>("clientPackMenu");
    if(!profile || !selected || !menu || !selected->property("selected").toBool()) return 28;
    const auto type=profile->property("font").value<QFont>();
    const auto raw=QRawFont::fromFont(type);
#ifdef Q_OS_WIN
    const auto expectedFamily=QStringLiteral("Segoe UI");
#else
    const auto expectedFamily=QStringLiteral("Inter");
#endif
    if(QFontInfo(type).family()!=expectedFamily || !raw.isValid() ||
       !(type.styleStrategy() & QFont::NoSubpixelAntialias) ||
       !raw.supportsCharacter(QChar(u'Ё')) || !raw.supportsCharacter(QChar(u'й')) ||
       !raw.supportsCharacter(QChar(u'Щ'))) return 43;
    const auto sample=[&](QQuickItem *item,const char *key) {return item->findChild<QObject *>(key);};
    auto *hover=sample(profile,"sidebarHoverTint"),*press=sample(profile,"sidebarPressTint");
    auto *surface=sample(selected,"sidebarButtonSurface");
    if(!hover || !press || !surface) return 29;
    const auto alpha=[](QObject *o){return o->property("opacity").toReal();};
    const auto color=[](QObject *o){return o->property("color").value<QColor>();};
    const auto event=[&](QQuickItem *item,bool inside) {
        const auto center=item->mapToScene({item->width()/2,item->height()/2});
        const auto outside=center-QPointF(0,item->height()+4);
        const auto point=inside ? center : outside;
        QHoverEvent e(inside?QEvent::HoverEnter:QEvent::HoverLeave,point,
                      window->mapToGlobal(point.toPoint()),inside?outside:center);
        QCoreApplication::sendEvent(item,&e);
    };
    window->setProperty("guideMotion",true);
    for(int i=0;i<5;++i){
        window->setProperty("currentTheme",i);
        const auto values=window->property("theme").value<QJSValue>().toVariant().toList();
        if(values.size()<18) return 30;
        const auto tone=[&](int k){return QColor(values[k].toString());};
        const auto before=profile->mapRectToScene(profile->boundingRect());
        const auto stable=color(surface);
        for(int flip=0;flip<8;++flip){
            event(profile,true);
            if(!profile->property("hovered").toBool()) return 31;
            wait(13);
            event(profile,false);
            if(profile->property("hovered").toBool() || color(surface)!=stable) return 32;
            wait(8);
        }
        event(profile,true);
        if(!settle([&]{return std::abs(alpha(hover)-1)<=.01 && color(hover)==tone(12);})) return 33;
        if(!profile->setProperty("down",true)) return 34;
        if(!settle([&]{return alpha(hover)<=.01 && std::abs(alpha(press)-.23)<=.01 && color(press)==tone(16);})) {
            std::fprintf(stderr,"Sidebar press did not settle: theme=%d hover=%g press=%g.\n",i,alpha(hover),alpha(press));
            return 35;
        }
        profile->setProperty("down",false);
        event(profile,false);
        if(!settle([&]{return alpha(hover)<=.01 && alpha(press)<=.01;}) ||
           profile->mapRectToScene(profile->boundingRect())!=before) return 36;
        if(!QMetaObject::invokeMethod(menu,"open") || !menu->property("visible").toBool()) return 37;
        auto *action=menu->findChild<QObject *>("packMenuSettingsAction");
        auto *body=menu->property("background").value<QObject *>();
        if(!action || !body || color(body)!=tone(10)) return 38;
        auto *row=action->property("background").value<QObject *>();
        if(!row || !action->setProperty("highlighted",true) || color(row)!=tone(12) ||
           !action->setProperty("down",true) || color(row)!=tone(13)) return 39;
        action->setProperty("down",false);
        QMetaObject::invokeMethod(menu,"close"); wait(35);
    }
    window->setProperty("guideMotion",false);
    event(profile,true);
    if(std::abs(alpha(hover)-1)>.01) return 40;
    event(profile,false);
    if(alpha(hover)>.01) return 41;
    std::fprintf(stderr,"40 rapid native hover enter/leave pairs; stable sidebar geometry and theme-matched menu highlight/press in all five themes.\n");
    return 0;
}
inline int footer(QQuickWindow *window) {
    auto *running=window->findChild<QObject *>("footerRunningServers");
    auto *api=window->findChild<QObject *>("footerApi");
    auto *installs=window->findChild<QObject *>("libraryInstallFooter");
    auto *server=window->property("serverConsoleModel").value<QObject *>();
    if(!running || !api || !installs || !server ||
       running->property("text").toString()!=QStringLiteral("Запущено · 0") ||
       api->property("width").toDouble()!=47 || installs->property("height").toDouble()!=22) return 50;
    if(!QMetaObject::invokeMethod(server,"togglePreview") ||
       running->property("text").toString()!=QStringLiteral("Запущено · 1") ||
       !QMetaObject::invokeMethod(server,"togglePreview") ||
       running->property("text").toString()!=QStringLiteral("Запущено · 0")) return 51;
    QTemporaryDir diskFixture;
    if(!diskFixture.isValid())return 52;
    const auto notCreated=diskFixture.filePath("new-data-root/migration/fresh/data");
    SettingsBridge probe(true,false,WitherScope{notCreated,true});
    probe.refreshDisk();
    probe.refreshDisk(); // the second refresh must not stall or start a competing read
    if(!settle([&]{return probe.diskAvailable()>=0;}) ||
       QFileInfo::exists(diskFixture.filePath("new-data-root"))) return 53;
    const auto mid=[&](QObject *o) { auto *i=qobject_cast<QQuickItem *>(o); return i ? i->mapToScene({i->width()/2,i->height()/2}) : QPointF(-900,-900); };
    const auto centered=[&](QObject *shell,const char *label) {
        const auto d=mid(shell)-mid(window->findChild<QObject *>(label));
        return std::abs(d.x()) <= 1 && std::abs(d.y()) <= 1;
    };
    if(api->metaObject()->indexOfSignal("clicked()")>=0 || api->property("activeFocusOnTab").toBool() ||
       !centered(api,"footerApiContents") || !centered(installs,"footerInstallContents")) return 54;
    std::atomic_int scenario{1};
    FooterApi status(true,[&scenario](bool reserve,ContentTransfer &)->int {
        return scenario==1 && !reserve ? 47 : scenario==2 && reserve ? 101 : -1;
    });
    const auto previous=window->property("footerApiProvider");
    window->setProperty("footerApiProvider",QVariant::fromValue(static_cast<QObject *>(&status)));
    auto *apiText=window->findChild<QObject *>("footerApiText");
    auto *dot=window->findChild<QObject *>("footerApiDot");
    auto *hint=window->findChild<QObject *>("footerApiLatencyHint");
    int checks=0;
    for(int state=1;state<=3;++state) {
        scenario=state; status.setActive(true); status.refresh();
        for(int i=0;i<60 && status.state()!=state;++i) wait(15);
        for(int theme=0;theme<5;++theme) {
            window->setProperty("currentTheme",theme); wait(12);
            const char *colors[][2]={{"#A9DEC4","#205941"},{"#FFCE55","#8B5C00"},{"#F6BEC3","#8B2735"}};
            if(status.state()==state && apiText && dot && centered(api,"footerApiContents") &&
               dot->property("color").value<QColor>()==QColor(colors[state-1][theme==3]) &&
               api->property("width").toInt()==47 && apiText->property("text").toString()==QStringLiteral("API") && hint &&
               hint->property("text").toString().contains(state==1 ? QStringLiteral("47 мс") :
                    state==2 ? QStringLiteral("101 мс") : QStringLiteral("API недоступен"))) ++checks;
        }
    }
    status.setActive(false);
    window->setProperty("footerApiProvider",previous);
    if(checks!=15) { std::fprintf(stderr,"Footer health assertions: %d/15.\n",checks); return 55; }
    if(!WinLauncherChrome::test(window)) return 56;
    std::puts("Footer: centered contents, non-interactive API, three route states in five themes, free space and Windows caption hit testing.");
    return 0;
}
inline int run(QQuickWindow *window, const QString &shotFolder) {
    const auto find=[&](const char *name){return window->findChild<QObject *>(name);};
    const auto click=[&](const char *name) {
        auto *item=visual(window->contentItem(),QString::fromLatin1(name));
        if(!item || !item->isEnabled()) {
            std::fprintf(stderr,"Navigation control %s not found or disabled.\n",name);
            return false;
        }
        // Run the existing control action without depending on OS focus in an offscreen test.
        return QMetaObject::invokeMethod(item,"clicked");
    };
    auto *page=find("otherPage"), *motion=find("workspaceMotion"), *prefs=find("launcherSettingsState");
    if(!page || !motion || !prefs) return 1;
    const auto current=[&]{return window->property("currentPage").toString();};
    const auto moving=[&]{return motion->property("running").toBool();};
    const auto waitPage=[&](const char *name){
        for(int i=0;i<20 && current()!=QLatin1String(name);++i) wait(12);
        return current()==QLatin1String(name);
    };
    const auto setMotion=[&](int mode) {
        bool ok=false;
        return QMetaObject::invokeMethod(prefs,"setAppearance",Q_RETURN_ARG(bool,ok),
                                         Q_ARG(QString,QStringLiteral("motion")),Q_ARG(QVariant,QVariant(mode))) && ok;
    };
    const auto heading=[&]()->QObject* {
        auto *settings=find("launcherSettings");
        return settings ? settings->property("headingShift").value<QObject *>() : nullptr;
    };
    window->resize(1024,620);
    if(!setMotion(1)) return 2;
    wait(90);
    if(!click("workspaceNav-settings") || current()!="settings") return 3;
    wait(45);
    auto *shift=heading();
    if(!shift || shift->property("y").toReal()<=0 || !shift->property("running").toBool()) return 4;
    auto *fade=find("workspaceSectionFade");
    if(!fade || !fade->property("running").toBool()) return 51;
    wait(300);
    if(shift->property("y").toReal()!=0 || shift->property("running").toBool()) return 5;
    auto *scroll=page->property("scroll").value<QObject *>();
    if(!scroll) return 6;
    const auto top=[&]{return scroll->property("contentY").toReal()-scroll->property("originY").toReal();};
        const qreal extent=scroll->property("contentHeight").toReal()-scroll->property("height").toReal();
    if(extent<140) return 27;
    scroll->setProperty("contentY",scroll->property("originY").toReal()+130);
    wait(90);
    const auto remembered=top();
    if(remembered<100 || !click("workspaceNav-profile") || current()!="profile") return 7;
    wait(90);
    if(std::abs(top())>1 || !click("workspaceNav-settings")) return 8;
    wait(100);
    if(std::abs(top()-remembered)>1) {
        std::fprintf(stderr,"Scroll did not restore: expected %g, got %g.\n",remembered,top()); return 9;
    }

    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        wait(30);
        if(!click("serverModeButton") || !waitPage("server-catalogue") || !moving() ||
            motion->property("snapshotPixels").toDouble()<=0 || motion->property("snapshotPixels").toDouble()>1500000) return 10;
        wait(140);
        const double phase=motion->property("phase").toReal();
        if(!(phase>0 && phase<1)) return 11;
        if(!shotFolder.isEmpty() && !window->grabWindow().save(QDir(shotFolder).filePath(QString("Qt-Workspace-%1.png").arg(theme)))) return 12;
        if(!click("gameModeButton") || !waitPage("settings") || !moving() || !motion->property("reusedFrame").toBool() ||
            motion->property("direction").toInt()!=1) return 13;
        wait(75);
        if(std::abs(top()-remembered)>1) return 14;
        // Switching to a section mid-effect must immediately settle the workspace accent.
        if(!click("workspaceNav-profile") || current()!="profile" || moving()) return 15;
        if(!click("workspaceNav-settings") || current()!="settings") return 16;
        wait(85);
    }
    if(!QMetaObject::invokeMethod(window,"openServer",Q_ARG(int,7))) return 17;
    wait(70);
    if(current()!="servers" || page->property("tab").toInt()!=7 ||
       !click("gameModeButton") || !waitPage("settings") ||
       !click("serverModeButton") || !waitPage("servers") || page->property("tab").toInt()!=7) return 18;
    if(!setMotion(2) || moving() || window->property("interfaceMotion").toBool()) return 19;
    if(fade->property("running").toBool()) return 52;
    wait(65);
    if(!click("gameModeButton") || current()!="settings" || moving()) return 20;
    wait(75);
    if(!(shift=heading()) || shift->property("y").toReal()!=0 || shift->property("running").toBool()) return 21;
    const auto write=[&](const QString &field,const QVariant &value) {
        return QMetaObject::invokeMethod(prefs,"write",Q_ARG(QString,field),Q_ARG(QVariant,value));
    };
    if(!write("winter",false) || !click("serverModeButton") || current()!="settings" || moving()) return 22;
    auto *guard=find("leaveLauncherSettings");
    if(!guard || !guard->property("visible").toBool() || !prefs->property("dirty").toBool()) return 23;
    if(!QMetaObject::invokeMethod(find("settingsStay"),"clicked") || current()!="settings") return 24;
    if(!click("serverModeButton") || !guard->property("visible").toBool() ||
       !QMetaObject::invokeMethod(find("settingsDiscardLeave"),"clicked") || current()!="servers" ||
       page->property("tab").toInt()!=7 || moving() || prefs->property("dirty").toBool()) return 25;
    std::fprintf(stderr,"Each of five themes: workspace button action and reversal, cancellation on section click, independent scroll; settings guard, server tab return, reduced motion.\n");
    if(!click("gameModeButton")) return 42;
    wait(70);
    if(!click("workspaceNav-library")) return 42;
    wait(90);
    if(const int result=sidebar(window)) return result;
    return footer(window);
}
} 
