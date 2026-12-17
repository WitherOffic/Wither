#pragma once
#include <QDir>
#include <QQmlEngine>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QThread>

inline int testLauncherUpdateArrow(QGuiApplication &app,QObject *root) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    auto *arrow=root->findChild<QObject *>("launcherHeaderUpdateArrow");
    auto *glyph=root->findChild<QObject *>("launcherHeaderUpdateGlyph");
    auto *engine=qmlEngine(root);
    if(!window || !arrow || !glyph || !engine) return 241;
    auto model=engine->newObject();
    model.setProperty("beginOnlineUpdate",engine->evaluate(
        "(function(rev){this.requested=rev;this.clicks=(this.clicks||0)+1;})"));
    const auto wait=[&](auto condition,int ms=2400){
        QElapsedTimer clock;clock.start();
        while(!condition() && clock.elapsed()<ms) {app.processEvents();QThread::msleep(8);}
        return condition();
    };
    const auto shown=[&]{return arrow->property("visible").toBool();};
    const auto enabled=[&]{return arrow->property("enabled").toBool();};
    const auto ink=[&]{return glyph->property("ink").value<QColor>();};
    const auto inject=[&](bool signedOffer,int state,int revision=1,bool supported=true,bool browser=false){
        model.setProperty("hasVerifiedOffer",signedOffer);
        model.setProperty("state",state);
        model.setProperty("availableVersion","0.1.99");
        model.setProperty("offerRevision",revision);
        model.setProperty("stagingSupported",supported);
        model.setProperty("opensReleasePage",browser);
        root->setProperty("launcherUpdateOfferSource",QVariant{});
        return root->setProperty("launcherUpdateOfferSource",QVariant::fromValue(model));
    };
    if(shown()) return 242;
    for(const int off:{0,1,3,5})
        if(!inject(false,off) || shown()) return 243;
    if(!inject(true,4) || !wait([&]{return shown() && enabled();})) return 244;
    const auto out=qEnvironmentVariable("WITHER_UPDATE_ARROW_SHOTS");
    for(int i=0;i<5;++i){
        root->setProperty("currentTheme",i);
        if(!wait([&]{return ink()==QColor(i==3?"#205941":"#a9dec4");})) return 245;
        if(!out.isEmpty() && !window->grabWindow().save(QDir(out).filePath("update-arrow-theme-"+QString::number(i)+".png"))) return 246;
    }
    for(int busy:{6,9,13})
        if(!inject(true,busy) || !wait([&]{return shown() && !enabled();}) ||
           !QMetaObject::invokeMethod(arrow,"clicked") || model.property("clicks").toInt()) return 247;
    if(!inject(true,4,42) || !wait(enabled) || !QMetaObject::invokeMethod(arrow,"clicked") ||
       model.property("clicks").toInt()!=1 || model.property("requested").toInt()!=42 ||
       root->property("currentPage").toString()!="library" ||
       root->findChild<QObject *>("launcherUpdateZip")) return 250;
    if(!inject(true,10) || !wait([&]{return !shown();})) return 248;
    if(!inject(true,4,1,false) || !wait([&]{return !shown();})) return 249;
    // Exercise the Mac presentation contract without opening a browser on the test host.
    if(!inject(true,4,43,false,true) || !wait([&]{return shown() && enabled();}) ||
       !QMetaObject::invokeMethod(arrow,"clicked") || model.property("clicks").toInt()!=2 ||
       model.property("requested").toInt()!=43) return 251;
    if(!inject(false,5) || !wait([&]{return !shown();})) return 249;
    std::puts("WPF green update arrow: signed offers only; five themes; one revision-bound click; no file chooser or route change; hidden when ready or unsupported.");
    return 0;
}
