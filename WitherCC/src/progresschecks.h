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

inline int checkProgress(QQuickWindow *window) {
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
    // GameWorkspace.Achievements.cs uses a single 27 DIP UniformGrid at every width.
    const auto tiersFit=[&] {
        auto *grid=qobject_cast<QQuickItem *>(chain);
        if(!grid || grid->height()!=27 || grid->width()<500 || grid->width()>window->width() ||
           grid->property("columns").toInt()!=20) return false;
        int seen=0;
        for(auto *cell:grid->childItems()) {
            if(!cell->objectName().startsWith("WitherHours-")) continue;
            const auto pitch=(grid->width()+2)/20;
            if(cell->height()!=27 || cell->y()!=0 || qAbs(cell->x()-seen*pitch)>1 ||
               qAbs(cell->width()+2-pitch)>1 || cell->x()+cell->width()>grid->width()+.5) return false;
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
    window->resize(1024,620);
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
