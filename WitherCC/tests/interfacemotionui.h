#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QHoverEvent>
#include <QJSValue>
#include <QQmlEngine>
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
#include <algorithm>
#include <cmath>
#include <memory>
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
// A fixture-only click matrix. Use the actual scene coordinates, including
// the parent flickable's clip, rather than invoking a button's clicked signal.
template<class MouseClick,class CheckPack,class Finish>
inline int packCards(QQuickWindow *window,QQuickItem *library,const QString &id,
                     const QString &name,MouseClick click,CheckPack pack,Finish finish) {
    auto *prefs=window->findChild<QObject *>("launcherSettingsState");
    auto *editor=window->findChild<QObject *>("packDialog");
    auto *actions=window->findChild<QObject *>("packActions");
    auto *preview=window->findChild<QObject *>("launcherPreviewDialog");
    auto *search=window->findChild<QObject *>("librarySearch");
    if(!prefs || !editor || !actions || !preview || !search || !library) return 270;
    auto *engine=qmlEngine(editor);
    if(!engine) return 270;
    auto stalePagination=std::make_shared<int>(0);
    QObject::connect(engine,&QQmlEngine::warnings,window,[stalePagination](const QList<QQmlError> &warnings){
        for(const auto &warning:warnings)
            if(warning.url().fileName()=="PackContent.qml" && warning.description().contains("currentScope"))
                ++*stalePagination;
    });
    const auto find=[&](const char *name){return visual(library,QString::fromLatin1(name));};
    const auto isPending=[&](QObject *o){return o->property("visible").toBool();};
    const auto method=[](QObject *o,const char *name){return QMetaObject::invokeMethod(o,name);};
    const auto close=[&](QObject *o){return method(o,"close") && settle([&]{return !isPending(o);},750);};
    const auto windowRect=[&]{return QRectF(QPointF(),QSizeF(window->size()));};
    const auto scene=[](const QQuickItem *o){return o->mapRectToScene(o->boundingRect());};
    const auto staged=[&]{return pack(id).value("stage").toInt();};
    const auto showCard=[&] {
        method(library,"forceLayout");
        method(library,"positionViewAtEnd");
        for(int i=0;i<8;++i) {
            wait(25);
            const auto card=find("libraryPackCardSurface");
            if(!card || card->property("text").toString()!=name) continue;
            const auto control=find("libraryPackCardPrimary");
            if(control && scene(library).intersected(windowRect()).contains(scene(control).center())) return true;
            const qreal shift=scene(card).center().y()-scene(library).center().y();
            library->setProperty("contentY",library->property("contentY").toReal()+shift);
        }
        return false;
    };
    window->setProperty("previewAutoTick",false);
    prefs->setProperty("initial",QVariantMap{{"motion",1},{"winter",false},{"language",0}});
    search->setProperty("text",name);
    wait(150);
    if(!showCard()) return 271;
    bool started=false;
    const auto primary=find("libraryPackCardPrimary");
    if(primary) started=click(primary);
    if(!started || !settle([&]{return staged()!=0;},300) || isPending(editor) || isPending(preview)) return 272;
    // Stop a preparation with the card's own Cancel button. No files are read
    // or written: the fixture is Advanced by the caller, not by download.
    if(!settle([&]{return find("libraryCancelInstall")!=nullptr;}) || !click(find("libraryCancelInstall")) ||
       staged()==0 || !finish() || !pack(id).value("prepared").toBool()) return 273;
    int checked=0;
    for(const QSize size:{QSize(800,530),QSize(1180,720)}) {
        window->resize(size);
        for(int theme=0;theme<5;++theme) {
            const bool english=theme%2;
            window->setProperty("currentTheme",theme);
            prefs->setProperty("initial",QVariantMap{{"motion",1},{"winter",false},{"language",int(english)}});
            for(int mode=0;mode<3;++mode) {
                if(!library->setProperty("atlasMode",mode) || !showCard()) return 274;
                QQuickItem *const tile=find("libraryPackCardSurface");
                const auto play=find("libraryPackCardPrimary");
                const auto gear=find("atlasPackSettings");
                const auto trash=find("atlasPackTrash");
                if(!tile || !play || !gear || !trash) return 275;
                auto *title=find("libraryPackCardTitle");
                auto *hint=tile->property("fullTitleHint").value<QObject *>();
                if(!title || !hint || title->property("text").toString()!=name || hint->property("text").toString()!=name ||
                   title->property("lineCount").toInt()>2) return 276;
                const auto tileRect=scene(tile).adjusted(-.65,-.65,.65,.65);
                const auto p=scene(play),g=scene(gear),t=scene(trash);
                const auto expected=english ? QStringLiteral("Play") : QStringLiteral("Играть");
                const bool valid=tileRect.contains(p) && tileRect.contains(g) && tileRect.contains(t) &&
                    !p.intersects(g) && !p.intersects(t) && !g.intersects(t) &&
                    g.width()>=31.5 && t.width()>=31.5 && p.height()>=31.5 &&
                    play->property("label").toString()==expected &&
                    (mode!=0 || play->property("circle").toBool());
                if(!valid) {
                    std::fprintf(stderr,"Card geometry/action label %dx%d theme=%d mode=%d tile=[%.1f,%.1f,%.1f,%.1f] actions=[%.1f,%.1f,%.1f].\n",
                        size.width(),size.height(),theme,mode,tileRect.x(),tileRect.y(),tileRect.width(),tileRect.height(),
                        p.width(),g.width(),t.width());
                    return 277;
                }
                if(!click(play) || !settle([&]{return isPending(preview);},500) ||
                   preview->property("title").toString()!=expected || isPending(editor) || isPending(actions) ||
                   !close(preview)) return 278;
                if(!click(gear) || !settle([&]{return isPending(editor);},500) ||
                   editor->property("packId").toString()!=id ||
                   editor->property("mode").toString()!="settings" || isPending(actions) || !close(editor)) return 279;
                if(!click(trash) || !settle([&]{return isPending(actions);},500) ||
                   actions->property("packId").toString()!=id || actions->property("mode").toString()!="remove" ||
                   isPending(editor) || pack(id).value("id").toString()!=id || !close(actions)) return 280;
                ++checked;
            }
        }
    }
    if(*stalePagination!=0) {
        std::fprintf(stderr,"Modrinth callbacks escaped the settings dialog: %d.\n",*stalePagination);
        return 281;
    }
    std::fprintf(stdout,"Card actions: %d layouts, %d mouse clicks; RU/EN, long title, install/cancel, Play preview, settings and delete confirmation on the intended card. No game launch or deletion.\n",checked,checked*3+2);
    return 0;
}
// Exercise the real viewport with dense fixture data, including actual Qt
// mouse dispatch and the outgoing-scene snapshot. No download or game starts.
template<class MouseClick>
inline int denseWorkspace(QQuickWindow *window, QObject *library, MouseClick click, const QString &evidence) {
    auto *motion=window->findChild<QObject *>("workspaceMotion");
    auto *prefs=window->findChild<QObject *>("launcherSettingsState");
    auto *creation=window->findChild<QObject *>("packEntry");
    auto *root=window->contentItem();
    if(!motion || !prefs || !creation || !library) return 201;
    const auto current=[&]{return window->property("currentPage").toString();};
    const auto pending=[&]{return motion->property("pending").toBool();};
    const auto active=[&]{return motion->property("running").toBool();};
    const auto pixels=[&]{return motion->property("snapshotPixels").toLongLong();};
    const auto ticket=[&]{return motion->property("ticket").toInt();};
    const auto method=[](QObject *o,const char *name){return QMetaObject::invokeMethod(o,name);};
    const auto label=[&](const char *name){return visual(root,QString::fromLatin1(name));};
    const auto motionEnabled=[&](int mode){
        bool ok=false;
        return QMetaObject::invokeMethod(prefs,"setAppearance",Q_RETURN_ARG(bool,ok),
            Q_ARG(QString,QStringLiteral("motion")),Q_ARG(QVariant,QVariant(mode))) && ok;
    };
    const auto pageIs=[&](const char *name){return current()==QLatin1String(name) && !pending();};
    const auto waitPage=[&](const char *name){return settle([&]{return pageIs(name);});};
    const auto clean=[&]{return !active() && !pending() && pixels()==0;};
    const auto capture=[&](const QString &name){
        if(evidence.isEmpty()) return true;
        const auto image=window->grabWindow();
        return !image.isNull() && image.save(QDir(evidence).filePath(name+".png"));
    };
    if(!evidence.isEmpty() && !QDir().mkpath(evidence)) return 202;
    if(!motionEnabled(1) || current()!="library") return 202;
    window->setProperty("winter",false);
    const auto offset=[&] {
        return library->property("contentY").toReal()-library->property("originY").toReal();
    };
    QList<qint64> forward,reverse;
    int pairs=0, duplicate=0, interrupted=0;
    for(const QSize size:{QSize(800,530),QSize(1180,720)}) {
        window->resize(size);
        for(int theme=0;theme<5;++theme) {
            window->setProperty("currentTheme",theme);
            prefs->setProperty("initial",QVariantMap{{"motion",1},{"winter",false},{"language",theme%2}});
            wait(65);
            // Qt versions estimate the last GridView row differently while
            // delegates are being recycled. Test a deep, explicit pixel anchor
            // here; the separate dense-library test exercises both endpoints.
            if(!method(library,"forceLayout")) return 204;
            const auto targetOffset=double(2400+theme*480);
            library->setProperty("contentY",library->property("originY").toReal()+targetOffset);
            if(!settle([&]{return std::abs(offset()-targetOffset)<4;},600)) {
                std::fprintf(stderr,"Could not position QA library: requested=%g actual=%g size=%dx%d theme=%d.\n",
                    targetOffset,offset(),size.width(),size.height(),theme);
                return 205;
            }
            wait(70);
            const auto savedOffset=offset();
            const auto y=library->property("contentY").toReal();
            const auto origin=library->property("originY").toReal();
            if(size.width()==1180 && theme==0 && !capture("01-library-256")) return 206;
            QElapsedTimer latency; latency.start();
            if(!click("serverModeButton") || !pending()) return 207;
            const auto savedTicket=ticket();
            // The input is delivered without an intervening render frame.
            if(!click("serverModeButton") || !pending() || ticket()!=savedTicket) return 208;
            ++duplicate;
            if(!waitPage("server-catalogue") || !active() || pixels()<=0 || pixels()>1500000 ||
               motion->property("originX").toReal()>=225 || !label("serverCatalogueSearch")) return 209;
            forward.append(latency.elapsed());
            if(!settle([&]{const auto phase=motion->property("phase").toReal();return phase>.12 && phase<.95;},1000)) return 210;
            if(size.width()==1180 && theme==0 && !capture("02-library-to-servers")) return 211;
            latency.restart();
            if(!click("gameModeButton") || !waitPage("library") || !active() ||
               !motion->property("reusedFrame").toBool()) return 212;
            reverse.append(latency.elapsed());
            if(!settle([&]{return std::abs(offset()-savedOffset)<=4;},350)) {
                std::fprintf(stderr,"Library viewport not restored: y=%g -> %g; origin=%g -> %g; theme=%d.\n",
                    y,library->property("contentY").toReal(),origin,library->property("originY").toReal(),theme);
                return 213;
            }
            if(!settle(clean,1500)) return 214;
            ++pairs;
            // Clicking the active tab before the capture is ready cancels a
            // pending swap. No deferred callback may send the user to servers.
            if(!click("serverModeButton") || !pending() || !click("gameModeButton") || !clean()) return 215;
            wait(220);
            if(current()!="library" || !clean()) return 216;
            ++interrupted;
        }
    }
    // Real navigation and a control on the destination after the effect.
    if(!click("serverModeButton") || !waitPage("server-catalogue") || !settle(clean,1500) ||
       !capture("03-my-servers")) return 217;
    if(!click("OpenCatalogueServer") || !waitPage("servers") ||
       !settle([&]{return label("serverDetailHeader")!=nullptr;})) return 218;
    // The catalogue and detail routes use different sidebar geometry.
    // Wait for that layout to settle before the next coordinate-based click.
    wait(120);
    const bool gameClicked=click("gameModeButton");
    if(!gameClicked || !waitPage("library") || !settle(clean,1500)) {
        std::fprintf(stderr,"Return from server detail: mouse=%d page=%s pending=%d active=%d pixels=%lld.\n",
            gameClicked,qUtf8Printable(current()),pending(),active(),static_cast<long long>(pixels()));
        return 219;
    }
    if(!method(library,"positionViewAtBeginning")) return 220;
    wait(150);
    if(!click("NewInstance") || !settle([&]{return creation->property("visible").toBool();},500)) {
        std::fprintf(stderr,"Create pack button was not reachable after returning to the top of the library.\n");
        return 221;
    }
    if(!method(creation,"close") || !settle([&]{return !creation->property("visible").toBool();},500)) return 222;
    wait(170);
    if(!motionEnabled(2) || !click("serverModeButton") || !pageIs("servers") || !clean() ||
       !click("gameModeButton") || !pageIs("library") || !clean()) return 223;
    const auto minMax=[](const QList<qint64> &samples) {
        const auto mm=std::minmax_element(samples.cbegin(),samples.cend());
        return qMakePair(*mm.first,*mm.second);
    };
    const auto f=minMax(forward), r=minMax(reverse);
    std::fprintf(stdout,"Dense workspace: %d animation pairs, %d duplicates coalesced, %d pending swaps canceled; create pack and open server controls reachable; reduced motion immediate. "
        "UI dispatch to page change (includes test polling): forward %lld-%lld ms, reverse %lld-%lld ms.\n",
        pairs,duplicate,interrupted,static_cast<long long>(f.first),static_cast<long long>(f.second),
        static_cast<long long>(r.first),static_cast<long long>(r.second));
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
    for(const QSize size:{QSize(800,530),QSize(1024,620),QSize(1440,820)}) {
        window->resize(size);
        wait(90);
        const auto bounds=[&](const char *name) {
            const auto *item=visual(window->contentItem(),QString::fromLatin1(name));
            return item ? item->mapRectToScene(item->boundingRect()) : QRectF{};
        };
        const auto badge=bounds("launcherVersionBadge"), game=bounds("gameModeButton"), server=bounds("serverModeButton");
        const auto gameText=bounds("gameModeButtonCaption"), serverText=bounds("serverModeButtonCaption");
        const auto settings=bounds("workspaceNav-settings"), profile=bounds("railProfileShortcut");
        if(badge.isEmpty() || badge.left()<window->width()*.65 || badge.right()>window->width() || badge.bottom()>48 ||
           game.isEmpty() || server.isEmpty() || game.left()<0 || server.right()>225 ||
           game.intersects(server) || gameText.isEmpty() || serverText.isEmpty() ||
           !game.contains(gameText) || !server.contains(serverText) ||
           settings.isEmpty() || profile.isEmpty() || settings.top()<profile.bottom() ||
           settings.bottom()>=window->height()-30) {
            std::fprintf(stderr,"Navigation layout did not fit at %dx%d.\n",size.width(),size.height());
            return 57;
        }
    }
    // The short rail still contains every route, including the last one. Check
    // scene bounds rather than isVisible(), which is true for clipped delegates.
    for(const QSize size:{QSize(800,530),QSize(950,640),QSize(1024,620),QSize(1200,640),QSize(950,680)}) {
        window->resize(size);
        wait(90);
        auto *rail=visual(window->contentItem(),QStringLiteral("workspaceNavigation"));
        const auto railViewport=rail ? rail->mapRectToScene(rail->boundingRect()) : QRectF{};
        if(railViewport.isEmpty()) return 58;
        qreal previousBottom=railViewport.top();
        for(const char *route : {"library","friends","journals","screenshots","profile","achievements"}) {
            const auto name=QStringLiteral("workspaceNav-")+QString::fromLatin1(route);
            auto *row=visual(window->contentItem(),name);
            const auto bounds=row ? row->mapRectToScene(row->boundingRect()) : QRectF{};
            if(!row || !row->isEnabled() || bounds.height()<27 || bounds.top()<previousBottom-.5 ||
               !railViewport.adjusted(-.5,-.5,.5,.5).contains(bounds)) {
                std::fprintf(stderr,"Non-scrolling rail %dx%d: %s (%g..%g) not inside %g..%g.\n",
                             size.width(),size.height(),route,bounds.top(),bounds.bottom(),railViewport.top(),railViewport.bottom());
                return 58;
            }
            previousBottom=bounds.bottom();
        }
    }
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
            motion->property("snapshotPixels").toDouble()<=0 || motion->property("snapshotPixels").toDouble()>1500000 ||
            motion->property("originX").toDouble()>=225 || motion->property("originY").toDouble()<=0) return 10;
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
