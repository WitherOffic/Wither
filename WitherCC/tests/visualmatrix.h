#pragma once
#include "interfacemotionui.h"
#include "workspacerift.h"

namespace VisualMatrix {
inline bool settleCatalogueArtwork(QQuickWindow *window) {
    using InterfaceMotionUi::wait;
    QImage previous;
    int stableFrames=0;
    for(int sample=0;sample<60;++sample) {
        auto *art=InterfaceMotionUi::visual(window->contentItem(),QStringLiteral("serverCatalogueArtwork"));
        if(art && art->property("status").toInt()==1 && art->width()>=32 && art->height()>=32) {
            // The provider composits at the requested size. Do not compare a retained
            // texture from the previous theme/width while the new image is loading.
            const QRectF layout=art->mapRectToScene(QRectF(0,0,art->width(),art->height()));
            const QImage frame=window->grabWindow();
            const auto dpr=frame.devicePixelRatio();
            const QRect bounds=QRectF(layout.x()*dpr,layout.y()*dpr,layout.width()*dpr,layout.height()*dpr)
                .toAlignedRect().intersected(frame.rect()).adjusted(20,12,-20,-20);
            const auto current=bounds.isValid()?frame.copy(bounds):QImage{};
            if(!current.isNull() && current==previous) {
                if(++stableFrames==2) return true;
            } else stableFrames=0;
            previous=current;
        } else {
            stableFrames=0;
            previous={};
        }
        wait(30);
    }
    return false;
}

inline int capture(QQuickWindow *window,const QString &output,bool catalogueOnly=false) {
    using InterfaceMotionUi::wait;
    const auto find=[&](const char *key){return window->findChild<QObject *>(key);};
    QDir dir(output);
    if(!dir.mkpath(".")) return 156;
    const bool scaled=qAbs(window->devicePixelRatio()-1.25)<.001;
    if(!scaled && window->devicePixelRatio()!=1) return 157;
    auto *motion=find("workspaceMotion");
    auto *pass=motion?motion->findChild<QObject *>("workspaceAnimation"):nullptr;
    auto *renderer=motion?motion->findChild<WorkspaceRiftPaint *>():nullptr;
    if(!motion || !pass || !renderer || !find("profileState") || !find("serverFixture") ||
       !find("serverEntry") || !find("serverEntry")->setProperty("calendarMonthOverride",12) ||
       !find("launcherSettingsState") || !find("diagnosticsState") || !find("libraryPage")) return 158;
    const QStringList themes{"Twilight","Glacier","Pine","Tide","Obsidian"};
    window->setProperty("visualVersion",QStringLiteral("версия 0.30.138"));
    window->setProperty("diskLabel",QStringLiteral("Свободно 257,92 GB"));
    window->setProperty("winter",false);
    find("profileState")->setProperty("account",QString{});
    find("diagnosticsState")->setProperty("emptyFixture",true);
    find("serverFixture")->setProperty("name",QStringLiteral("Status contrast fixture"));
    find("serverFixture")->setProperty("coverId",QStringLiteral("mountains"));
    find("serverFixture")->setProperty("coverName",QStringLiteral("Горный закат"));
    find("serverFixture")->setProperty("previewLoader",QStringLiteral("Vanilla 1.21.1"));
    find("libraryPage")->setProperty("selectedKey",QStringLiteral("267aa26e-0057-43cb-bce1-56e7bc6c429b"));
    for(int theme=0;theme<themes.size();++theme) {
        window->setProperty("currentTheme",theme);
        const QVariantMap prefs{{"winter",false},{"motion",2},{"cadence",0},{"theme",theme}};
        find("launcherSettingsState")->setProperty("initial",prefs);
        for(QSize size:{QSize(1180,730),QSize(800,530),QSize(1280,790)}) {
            if(scaled && size.width()!=1280) continue;
            window->setProperty("guideMotion",false);
            window->resize(size);
            const auto save=[&](const QString &key){
                const auto name=QString("%1-%2x%3-%4%5.png").arg(themes[theme]).arg(size.width()).arg(size.height())
                    .arg(key,scaled?"-120dpi":"");
                return window->grabWindow().save(dir.filePath(name));
            };
            for(const auto *page:{"server-catalogue","settings","profile","achievements","friends","journals","screenshots","library"}) {
                const auto pageKey=QString::fromLatin1(page);
                const bool catalogue=pageKey==QStringLiteral("server-catalogue");
                if(catalogueOnly && !catalogue) break;
                window->setProperty("currentPage",pageKey);
                wait(100);
                if(catalogue && !settleCatalogueArtwork(window)) {
                    std::fprintf(stderr,"Catalogue artwork did not settle: theme=%d size=%dx%d scale=%g\n",
                                 theme,size.width(),size.height(),double(window->devicePixelRatio()));
                    return 164;
                }
                if(!save(page)) return 159;
            }
            if(catalogueOnly) {
                window->setProperty("currentPage",QStringLiteral("library"));
                wait(60);
                continue;
            }
            if(size.width()!=1180) continue;
            window->setProperty("guideMotion",true);
            wait(70);
            for(int target:{0,1}) {
                if(!QMetaObject::invokeMethod(window,"switchWorkspace",Q_ARG(bool,target==0))) return 160;
                for(int i=0;i<40 && !motion->property("running").toBool();++i) wait(6);
                if(!pass->property("running").toBool() || !pass->setProperty("paused",true) ||
                   !renderer->snapshotPixels()) return 161;
                for(int step:{25,50,75}) {
                    renderer->setPhase(step/100.);
                    wait(45);
                    if(renderer->phase()!=step/100. || !save(QString("portal-%1-%2").arg(target).arg(step))) return 162;
                }
                if(!QMetaObject::invokeMethod(motion,"settle")) return 163;
                wait(60);
            }
        }
    }
    return 0;
}
}
