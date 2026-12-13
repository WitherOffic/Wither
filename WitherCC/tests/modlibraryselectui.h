#pragma once
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <QJSValue>
#include <cstdio>

namespace ModLibrarySelectUi {
inline int run(QObject *root,Library &library,const QString &profile,const QString &sourcePack,
               const std::atomic_int &downloadCalls) {
    const auto call=[](QObject *o,const char *method){return o && QMetaObject::invokeMethod(o,method);};
    const auto wait=[](const auto &condition,int ms=30000) {
        QElapsedTimer clock;
        clock.start();
        while(!condition() && clock.elapsed()<ms) {
            QEventLoop loop;
            QTimer::singleShot(40,&loop,&QEventLoop::quit);
            loop.exec();
        }
        return condition();
    };
    const auto fail=[](int code,const QString &reason) {
        std::fprintf(stderr,"Cached Mod UI %d: %s\n",code,qUtf8Printable(reason));
        return code;
    };
    const auto imported=library.previewPack(sourcePack);
    const auto game=imported.value("game").toString(),loader=imported.value("loader").toString(),build=imported.value("build").toString();
    const auto id=library.addPreviewPack("Library selection test",game,loader,build,{},false);
    auto *dialog=root->findChild<QObject *>("packDialog");
    if(id.isEmpty() || !dialog) return 480;
    root->setProperty("currentPage",QStringLiteral("library"));
    dialog->setProperty("packId",id);
    dialog->setProperty("packName",QStringLiteral("Library selection test"));
    dialog->setProperty("minecraft",game);
    dialog->setProperty("loader",loader);
    dialog->setProperty("mode",QStringLiteral("settings"));
    dialog->setProperty("section",1);
    if(!call(dialog,"open")) return 481;
    QObject *panel=nullptr;
    if(!wait([&]{
        for(auto *o:root->findChildren<QObject *>("packContentPanel"))
            if(o->property("visible").toBool() && o->property("packId").toString()==id && o->property("kind").toInt()==1) {
                panel=o; return true;
            }
        return false;
    },3000)) return 482;
    auto *open=panel->findChild<QObject *>("packContentModrinthSearchAction");
    auto *search=panel->findChild<QObject *>("packContentModrinthSearch");
    auto *review=panel->findChild<QObject *>("packContentModrinthModReview");
    if(!search || !review || !call(open,"clicked")) return 483;
    auto *source=search->findChild<QObject *>("packContentModSourceLibrary");
    auto *results=search->findChild<QObject *>("packContentModrinthSearchResults");
    if(!results || !call(source,"clicked") || !search->property("cacheMode").toBool()) return 484;
    if(!wait([&]{return !search->property("pending").toBool();})) return 485;
    const auto rows=search->property("results").value<QJSValue>().toVariant().toList();
    int selected=-1;
    QString file,hash;
    for(int i=0;i<rows.size();++i) {
        const auto row=rows.at(i).toMap();
        if(!row.value("title").toString().startsWith("ferritecore",Qt::CaseInsensitive)) continue;
        selected=i; file=row.value("title").toString(); hash=row.value("digestHex").toString(); break;
    }
    if(selected<0 || !results->setProperty("currentIndex",selected))
        return fail(486,search->property("errorNotice").toString()+QString(" rows=%1").arg(rows.size()));
    auto *check=search->findChild<QObject *>("packContentModrinthSearchProject");
    if(!check || !wait([&]{return check->property("enabled").toBool();}) || !call(check,"clicked"))
        return fail(487,search->property("projectError").toString());
    auto *install=review->findChild<QObject *>("packContentInstallReviewedMod");
    if(!install || !wait([&]{return !search->property("reviewPending").toBool();}) || !install->property("enabled").toBool())
        return fail(488,search->property("reviewError").toString());
    bool complete=false,ok=false;
    QString message;
    QObject watcher;
    QObject::connect(&library,&Library::contentImportFinished,&watcher,[&](QString key,int kind,bool success,QString note){
        if(key==id && kind==1) { complete=true;ok=success;message=note; }
    });
    if(!call(install,"clicked") || !wait([&]{return complete;}) || !ok || downloadCalls.load()!=0)
        return fail(489,message+QString(" requests=%1").arg(downloadCalls.load()));
    const auto path=[&](const QString &pack){return QDir(profile).filePath("instances/"+pack+"/game/mods/"+file);};
    QFile installed(path(id)),original(path(sourcePack));
    QCryptographicHash sha(QCryptographicHash::Sha512);
    if(!installed.open(QIODevice::ReadOnly) || !original.open(QIODevice::ReadOnly) ||
       installed.size()!=original.size() || !sha.addData(&installed) || sha.result().toHex()!=hash.toLatin1())
        return 490;
    sha.reset();
    if(!sha.addData(&original) || sha.result().toHex()!=hash.toLatin1()) return 490;
    std::fprintf(stderr,"Cached mod picker: %lld compatible entries, installed %s with 0 JAR downloads; source unchanged.\n",
        static_cast<long long>(rows.size()),qUtf8Printable(file));
    return 0;
}
}
