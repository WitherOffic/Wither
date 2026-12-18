#pragma once
#include <QEventLoop>
#include <QFile>
#include <QDir>
#include <cstdio>
#include <QImage>
#include <QUrl>
#include <QGuiApplication>
#include <QJSValue>
#include <QQuickWindow>
#include <QQuickItem>
#include <QTimer>
#include "tests/interfacemotionui.h"
QT_BEGIN_NAMESPACE
Q_GUI_EXPORT void qt_handleMouseEvent(QWindow *,const QPointF &,const QPointF &,
    Qt::MouseButtons,Qt::MouseButton,QEvent::Type,Qt::KeyboardModifiers,int);
QT_END_NAMESPACE

inline int checkAtlasProfileUi(QQuickWindow *window, const QString &path) {
    using InterfaceMotionUi::visual; using InterfaceMotionUi::wait; using InterfaceMotionUi::settle;
    auto *prefs=window->findChild<QObject *>("launcherSettingsState");
    auto *state=window->findChild<QObject *>("profileState");
    if(!prefs || !state || !state->property("fixtureMode").toBool()) return 331;
    const auto item=[&](const char *id){return visual(window->contentItem(),QString::fromLatin1(id));};
    const auto click=[&](const char *id) {
        auto *target=item(id);
        if(!target || !target->isVisible() || !target->isEnabled()) return false;
        const auto pt=target->mapToScene(target->boundingRect().center());
        if(!QRectF(QPointF(),QSizeF(window->size())).contains(pt)) return false;
        for(auto *p=target->parentItem();p;p=p->parentItem())
            if(p->clip() && !p->contains(p->mapFromScene(pt))) return false;
        const auto global=QPointF(window->mapToGlobal(pt.toPoint()));
        static int stamp=10000; stamp+=300;
        qt_handleMouseEvent(window,pt,global,Qt::NoButton,Qt::NoButton,QEvent::MouseMove,Qt::NoModifier,++stamp);
        qt_handleMouseEvent(window,pt,global,Qt::LeftButton,Qt::LeftButton,QEvent::MouseButtonPress,Qt::NoModifier,++stamp);
        qt_handleMouseEvent(window,pt,global,Qt::NoButton,Qt::LeftButton,QEvent::MouseButtonRelease,Qt::NoModifier,++stamp);
        return true;
    };
    for(const int theme:{0,3}) {
        const bool en=theme==3;
        prefs->setProperty("initial",QVariantMap{{"winter",false},{"motion",2},{"cadence",0},{"theme",theme},{"language",en?1:0}});
        window->setProperty("currentTheme",theme);
        for(const auto size:{QSize(800,530),QSize(950,640),QSize(1200,800)}) {
            window->resize(size);
            if(!window->setProperty("currentPage","library")) return 332;
            wait(240);
            if(!click("workspaceNav-profile") || !settle([&]{return window->property("currentPage")=="profile" && item("ownProfileSkin");})) return 333;
            wait(240);
            auto *skin=item("ownProfileSkin");
            auto *hero=item("profileHero"); auto *plate=item("profileIdentityPlate");
            if(!skin || skin->property("status").toInt()!=1 || !hero || !plate ||
               !hero->boundingRect().contains(plate->mapRectToItem(hero,plate->boundingRect()))) return 334;
            auto *title=item("ProfileStatus");
            if(!title || (title->property("text").toString()=="My profile")!=en) return 335;
            if(size.width()==950 && !window->grabWindow().save(QDir(path).filePath(en?"profile-en-light.png":"profile-ru-dark.png"))) return 336;
            if(!click("profileOpenAchievements") || !settle([&]{return window->property("currentPage")=="achievements" && item("WitherHourSegments");})) return 337;
            wait(160);
            auto *grid=item("WitherHourSegments");
            auto *rate=item("WitherHourlyXp");
            if(!grid || !rate || !rate->property("text").toString().startsWith("+100 XP") ||
               grid->property("columns").toInt()!=10 || !state->property("fixtureMode").toBool()) return 338;
            if(size.width()==950 && !window->grabWindow().save(QDir(path).filePath(en?"achievements-en-light.png":"achievements-ru-dark.png"))) return 339;
        }
    }
    return 0;
}

inline int checkProgress(QQuickWindow *window) {
    if(const auto path=qEnvironmentVariable("WITHER_ATLAS_PROFILE_CHECK_DIR");!path.isEmpty()) return checkAtlasProfileUi(window,path);
    const auto wait=[](int ms){ QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec(); };
    auto *state=window->findChild<QObject *>("progressState");
    auto *account=window->findChild<QObject *>("profileState");
    auto *view=window->findChild<QObject *>("otherPage");
    if (!state || !account || !view || !window->setProperty("currentPage",QStringLiteral("achievements"))) return 90;
    wait(40);
    auto *section=view->findChild<QObject *>("previewSection");
    auto *page=section?section->property("item").value<QObject *>():nullptr;
    auto *chain=page?page->findChild<QObject *>("WitherHourSegments"):nullptr;
    if (!page || !chain || page->objectName()!="progressPage") return 91;
    const auto result=[&](const char *name,int input) {
        QVariant out;
        QMetaObject::invokeMethod(state,name,Q_RETURN_ARG(QVariant,out),Q_ARG(int,input));
        return out.canConvert<QVariantMap>() ? out.toMap() : out.value<QJSValue>().toVariant().toMap();
    };
    const auto tiers=page->property("tiers").value<QJSValue>();
    if (tiers.property("length").toInt()!=20) return 92;
    for (int i=0;i<20;++i) {
        const auto boundary=tiers.property(i).toInt()*3600;
        auto past=result("track",boundary);
        auto before=result("track",boundary-1);
        if (before.isEmpty() || past.isEmpty() || before.value("earned").toInt()!=i ||
            past.value("earned").toInt()!=i+1 || past.value("fraction").toDouble()!=(i==19?1.0:0.0)) return 93;
    }
    if (result("track",75*3600).value("fraction").toDouble()!=0.5) return 94;
    int total=0;
    for (int level=1;level<=100;++level) {
        if (!QFile::exists(QStringLiteral(":/qt/qml/Wither/assets/ranks/%1.png").arg(level)) ||
            result("rankAt",total).value("level").toInt()!=level) return 95;
        total+=2500+325*(level-1);
    }
    if (state->property("rank").value<QJSValue>().property("level").toInt()!=12 ||
        state->property("packStats").value<QJSValue>().property("used").toInt()!=2 ||
        state->property("packStats").value<QJSValue>().property("longest").toInt()!=100800) return 96;
    const auto count=[&]{return page->property("visibleAwards").value<QJSValue>().property("length").toInt();};
    if (count()!=23 || !page->setProperty("filter",1) || count()!=2 ||
        !page->setProperty("filter",2) || count()!=21 ||
        !page->setProperty("group",QStringLiteral("Rank")) || count()!=4) return 97;
    // Keep every milestone ordered and legible; narrow native windows can wrap.
    const auto tiersFit=[&] {
        auto *grid=qobject_cast<QQuickItem *>(chain);
        if(!grid || grid->width()<500 || grid->width()>window->width()) return false;
        const auto *parent=grid->parentItem();
        const int columns=grid->property("columns").toInt();
        const int expected=page->property("width").toDouble()>=1110 ? 20 : 10;
        if(!parent || columns!=expected || qAbs(grid->height()-(columns==20?25:54))>.1) return false;
        const auto pitch=(grid->width()+3)/columns;
        int seen=0;
        for(auto *cell:grid->childItems()) {
            if(!cell->objectName().startsWith("WitherHours-")) continue;
            if(cell->height()!=25 || qAbs(cell->y()-(seen/columns)*29)>1 || qAbs(cell->x()-(seen%columns)*pitch)>1 ||
               qAbs(cell->width()+3-pitch)>1 || cell->x()+cell->width()>grid->width()+.5) return false;
            ++seen;
        }
        return seen==20;
    };
    auto *footer=window->findChild<QQuickItem *>("footerOpenAchievements");
    auto *footerRank=window->findChild<QQuickItem *>("profileFooterRank");
    if (!footer || !footerRank) return 106;
    const auto footerMatches=[&](int level) {
        const auto src=footerRank->property("source").toUrl().path();
        const auto expected=QStringLiteral("assets/ranks/%1.png").arg(level);
        const auto pos=footerRank->mapToItem(footer, QPointF(0,0));
        const auto dpr=footerRank->property("scaleFactor").toDouble();
        if (dpr <= 0) return false;
        const int edge=qRound(25*dpr);
        const auto wpfSize=edge/dpr;
        const auto sampled=footerRank->property("sourceSize").toSize();
        const bool ok=footer->isVisible() && footerRank->isVisible() && footerRank->property("level").toInt()==level &&
            footerRank->property("status").toInt()==1 && (src==expected || src.endsWith("/"+expected)) &&
            !footerRank->property("smooth").toBool() && !footerRank->property("mipmap").toBool() &&
            std::max(sampled.width(),sampled.height())==edge &&
            qAbs(footerRank->width()-wpfSize)<.1 && qAbs(footerRank->height()-wpfSize)<.1 &&
            pos.x()>=0 && pos.x()+footerRank->width()<footer->width() &&
            qAbs(pos.y()+footerRank->height()/2-footer->height()/2)<1;
        if(!ok) std::fprintf(stderr,"Footer rank expected=%d actual=%d visible=%d/%d status=%d source=%s badge=%.1fx%.1f pos=(%.1f,%.1f) button=%.1fx%.1f dpr=%.2f\n",
            level,footerRank->property("level").toInt(),footer->isVisible(),footerRank->isVisible(),
            footerRank->property("status").toInt(),qPrintable(src),footerRank->width(),footerRank->height(),
            pos.x(),pos.y(),footer->width(),footer->height(),dpr);
        return ok;
    };
    const auto shots=qEnvironmentVariable("WITHER_FOOTER_RANK_SHOTS");
    for(int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        window->resize(theme%2?800:1280,theme%2?530:790);
        wait(120);
        if(!tiersFit() || count()!=4) return 98;
        if(!footerMatches(12)) return 107;
        if(!shots.isEmpty() && !window->grabWindow().save(QDir(shots).filePath(QStringLiteral("footer-rank-theme-%1.png").arg(theme)))) return 108;
    }
    window->resize(1500,790);
    wait(120);
    if(!tiersFit()) return 104;
    auto *popup=window->findChild<QObject *>("profileDialog");
    const auto show=[&](const QString &player) {
        return QMetaObject::invokeMethod(window,"showPreview",Q_ARG(QString,player),Q_ARG(QString,QStringLiteral("public")));
    };
    if (!popup || !show("Atlas") || popup->property("earned").value<QJSValue>().property("length").toInt()!=5 ||
        !QMetaObject::invokeMethod(popup,"close") || !show("Lumen") ||
        popup->property("earned").value<QJSValue>().property("length").toInt()!=0 ||
        !QMetaObject::invokeMethod(popup,"close")) return 100;
    if (!window->setProperty("currentPage",QStringLiteral("profile"))) return 101;
    wait(40);
    auto *profile=section->property("item").value<QObject *>();
    auto *badge=profile?profile->findChild<QObject *>("profileOpenAchievements"):nullptr;
    if (!badge || !QMetaObject::invokeMethod(badge,"clicked") ||
        window->property("currentPage").toString()!="achievements") return 102;
    window->setProperty("currentPage",QStringLiteral("library"));
    if (!state->setProperty("demoXp",0) || !footerMatches(1) ||
        !state->setProperty("demoXp",total) || !footerMatches(100)) return 109;
    if(!QMetaObject::invokeMethod(footer,"clicked") || window->property("currentPage").toString()!="achievements") return 103;
    account->setProperty("account",QString{});
    account->setProperty("offline",true);
    wait(30);
    if (footer->isVisible() || !footerRank->property("source").toUrl().isEmpty() ||
        state->property("available").toBool() || state->property("hours").value<QJSValue>().property("earned").toInt()!=0) return 99;
    return 0;
}
