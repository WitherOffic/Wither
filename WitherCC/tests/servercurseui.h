#pragma once
#include "servercursefixture.h"
#include <QQuickWindow>
#include <QQuickItem>
#include <QGuiApplication>
#include <QTimer>

inline int testServerCurseForge(QGuiApplication &app,QObject *root,VanillaServerControl &server,const QDir &fixture) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    const auto id=server.selectedProfile();
    if(!window || id.isEmpty() || server.loader()!="Fabric" ||
       !QMetaObject::invokeMethod(root,"openServer",Q_ARG(int,2)) || !fixture.mkdir("Already downloaded")) return 201;
    window->setWidth(1180);window->setHeight(810);
    const QDir folder(fixture.filePath("Already downloaded"));
    const auto files=ServerCurseFixture::Sources{};
    if(!files.write(folder,false)) return 202;
    const auto installed=fixture.filePath(id+"/mods/forest.jar");
    const auto dependency=fixture.filePath(id+"/mods/forest-api.jar");
    int step=0;
    int theme=0;
    const auto shots=qEnvironmentVariable("WITHER_CURSE_SHOTS");
    QTimer poll;
    const auto click=[](QObject *o){return o && o->property("enabled").toBool() && QMetaObject::invokeMethod(o,"clicked");};
    QObject::connect(&poll,&QTimer::timeout,&app,[&]{
        const auto fail=[&](int rc){
            std::fprintf(stderr,"CurseForge UI step=%d code=%d error='%s' notice='%s'\n",step,rc,
                qUtf8Printable(server.curseForge()["error"].toString()),qUtf8Printable(server.notice()));app.exit(rc);
        };
        auto *surface=root->findChild<QObject *>("serverAddonsPage");
        if(!surface) return;
        auto *dlg=surface->property("curseForgeDialog").value<QObject *>();
        auto *confirm=surface->property("addonImportDialog").value<QObject *>();
        if(!dlg || !confirm) {fail(203);return;}
        const auto state=server.curseForge();
        const auto verify=[&] {
            bool accepted=false;
            return QMetaObject::invokeMethod(dlg,"verifyFolder",Q_RETURN_ARG(bool,accepted),
                Q_ARG(QUrl,QUrl::fromLocalFile(folder.path()))) && accepted;
        };
        const auto find=[](auto self,QQuickItem *item,const QString &name)->QQuickItem * {
            if(!item) return nullptr;
            if(item->objectName()==name) return item;
            for(auto *child:item->childItems()) if(auto *match=self(self,child,name)) return match;
            return nullptr;
        };
        const auto open=[&]{return click(find(find,qobject_cast<QQuickItem *>(surface),"ServerAddonSource2"));};
        if(step==0) {
            if(!open()){fail(204);return;}
            if(state["available"].toBool() || server.queryCurseForge(id,"search","fixture",0,0)){fail(216);return;}
            if(!QMetaObject::invokeMethod(dlg,"reject")){fail(217);return;}
            server.setCurseForgeTestSource(files.reader());
        } else if(step==1) {
            if(dlg->property("visible").toBool()) return;
            if(!open()) {fail(205);return;}
        } else if(step==2) {
            if(!dlg->property("visible").toBool()) return;
            auto *q=dlg->findChild<QObject *>("ServerCurseForgeQuery");
            if(!q || !q->setProperty("text",QStringLiteral("лес & мох")) ||
               !click(dlg->findChild<QObject *>("ServerCurseForgeSearch"))){fail(206);return;}
        } else if(step==3) {
            if(!state["phase"].toString().isEmpty()) return;
            auto *list=dlg->findChild<QObject *>("ServerCurseForgeProjects");
            if(state["projects"].toList().size()!=1 || !list || !list->setProperty("currentIndex",0) ||
               !click(dlg->findChild<QObject *>("ServerCurseForgeReleases"))){fail(207);return;}
        } else if(step==4) {
            if(!state["phase"].toString().isEmpty()) return;
            auto *choice=dlg->findChild<QObject *>("ServerCurseForgeReleaseChoice");
            if(state["releases"].toList().size()!=1 || !choice || !choice->setProperty("currentIndex",0) ||
               !click(dlg->findChild<QObject *>("ServerCurseForgePlan"))){fail(208);return;}
        } else if(step==5) {
            if(!state["phase"].toString().isEmpty()) return;
            if(state["plan"].toList().size()!=2 || server.prepareCurseForge("other",QUrl::fromLocalFile(folder.path()))) {fail(209);return;}
            if(!shots.isEmpty() && theme<6) {
                if(theme>0 && !window->grabWindow().save(QDir(shots).filePath("CurseForge-"+QString::number(theme-1)+".png"))) {fail(210);return;}
                if(theme<5) root->setProperty("currentTheme",theme);
                ++theme;return;
            }
            if(!verify()){fail(211);return;}
        } else if(step==6) {
            if(server.busy()) return;
            if(!server.notice().contains(QStringLiteral("Не хватает обязательных файлов")) || QFileInfo::exists(installed) ||
               !files.put(folder.filePath(files.name(false)),files.jar(false)) || !verify()){fail(212);return;}
        } else if(step==7) {
            if(server.busy() || !confirm->property("visible").toBool()) return;
            if(server.addonImport()["provider"]!="CurseForge" || QFileInfo::exists(installed) ||
               !click(confirm->findChild<QObject *>("ServerAddonImportConfirm"))) {fail(213);return;}
        } else if(step==8) {
            if(server.busy()) return;
            QFile main(installed),lib(dependency);
            if(server.running() || !main.open(QIODevice::ReadOnly) || !lib.open(QIODevice::ReadOnly) ||
               main.readAll()!=files.jar(true) || lib.readAll()!=files.jar(false) ||
               !QFileInfo::exists(folder.filePath(files.name(true))) || QFileInfo::exists(fixture.filePath(id+"/eula.txt"))) {fail(214);return;}
            std::puts("Server CurseForge UI: no-key fallback; scoped release and dependencies; missing file refused; both original JARs copied only after approval. No server start.");
            app.exit(0);
        }
        ++step;
    });
    poll.start(140);
    QTimer::singleShot(18000,&app,[&]{std::fprintf(stderr,"CurseForge UI timeout at %d\n",step);app.exit(215);});
    return app.exec();
}
