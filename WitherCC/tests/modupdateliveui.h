#pragma once
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <QQuickItem>
#include <QQuickWindow>
#include <cstdio>

namespace ModUpdateLiveUi {
inline int run(QObject *root,const QString &profile,const QString &id) {
    auto *updates=root->findChild<QObject *>("packUpdates");
    if(!updates) return 510;
    const auto click=[&](const char *name) {
        auto *o=updates->findChild<QObject *>(name);
        return o && o->property("enabled").toBool() && QMetaObject::invokeMethod(o,"clicked");
    };
    const auto wait=[&](const QString &phase) {
        QElapsedTimer clock;
        clock.start();
        while(clock.elapsed()<40000) {
            if(updates->property("liveJob").toString().isEmpty()) return updates->property("phase").toString()==phase;
            QEventLoop loop;
            QTimer::singleShot(40,&loop,&QEventLoop::quit);
            loop.exec();
        }
        return false;
    };
    const auto fail=[&](int code) {
        std::fprintf(stderr,"Live update step %d: %s (%s)\n",code,qUtf8Printable(updates->property("phase").toString()),
            qUtf8Printable(updates->property("notice").toString()));
        return code;
    };
    const QDir game(QDir(profile).filePath("instances/"+id+"/game"));
    const auto old=game.filePath("mods/ferritecore-6.0.0-fabric.jar"), fresh=game.filePath("mods/ferritecore-6.0.1-fabric.jar");
    const auto data=[](const QString &path,bool hash) {
        QFile f(path);
        if(!f.open(QIODevice::ReadOnly)) return QByteArray{};
        if(!hash) return f.read(2048);
        QCryptographicHash sha(QCryptographicHash::Sha512);
        return sha.addData(&f)?sha.result().toHex():QByteArray{};
    };
    const auto oldHash=data(old,true);
    const auto marker=game.filePath("config/wither-check.txt");
    const auto config=data(marker,false);
    if(oldHash!="9f563d8ceb2ec838e5da23257d369a26be0323e2f7777df8bb6e2ac4610dd0020827411f7e82e1f151d0fd9236014a8f02801ab4c1a5857ad3fd90345f6cfa9c" ||
       config!="keep original settings") return 511;
    auto *page=root->findChild<QObject *>("libraryPage");
    auto *window=qobject_cast<QQuickWindow *>(root);
    if(!page || !window || !root->setProperty("currentPage",QStringLiteral("library")) ||
       !QMetaObject::invokeMethod(page,"choosePack",Q_ARG(QString,id))) return fail(512);
    {
        QEventLoop frame;
        QTimer::singleShot(100,&frame,&QEventLoop::quit);
        frame.exec();
    }
    const auto find=[](auto self,QQuickItem *item,const QString &name)->QQuickItem * {
        if(item->objectName()==name) return item;
        for(auto *child:item->childItems()) if(auto *match=self(self,child,name)) return match;
        return nullptr;
    };
    auto *entry=find(find,window->contentItem(),QStringLiteral("libraryOpenUpdates"));
    if(!entry || !entry->property("enabled").toBool() || !QMetaObject::invokeMethod(entry,"clicked") ||
       !updates->property("visible").toBool() || !click("packUpdateSubmit") ||
       !click("packUpdateCheckMods") || !wait("mods")) return fail(512);
    if(data(old,true)!=oldHash || QFileInfo::exists(fresh) ||
       !QMetaObject::invokeMethod(updates,"selectOne",Q_ARG(QString,QStringLiteral("uXXizFIs")),Q_ARG(bool,true)) ||
       !click("packUpdateSubmit") || !wait("confirmMods")) return fail(513);
    if(data(old,true)!=oldHash || QFileInfo::exists(fresh) ||
       !click("packUpdateSubmit") || !wait("result")) return fail(514);
    if(QFileInfo::exists(old) ||
       data(fresh,true)!="9b7dc686bfa7937815d88c7bbc6908857cd6646b05e7a96ddbdcada328a385bd4ba056532cd1d7df9d2d7f4265fd48bd49ff683f217f6d4e817177b87f6bc457" ||
       data(marker,false)!=config) return fail(515);
    if(!QMetaObject::invokeMethod(updates,"showHistory",Q_ARG(QString,id)) || !wait("modBackups"))
        return fail(516);
    const auto visible=updates->property("backupRows");
    const auto backups=visible.canConvert<QVariantList>()?visible.toList():visible.value<QJSValue>().toVariant().toList();
    const auto key=backups.value(0).toMap().value("key").toString();
    if(key.isEmpty() || !QMetaObject::invokeMethod(updates,"chooseModBackup",Q_ARG(QString,key)) ||
       !wait("confirmModRollback") || !click("packUpdateSubmit") || !wait("result")) {
        const auto direct=PackModUpdate::backups({profile,id,"1.20.1","fabric"}).value("rows").toList();
        std::fprintf(stderr,"Backup rows: QML %lld, disk %lld, QML type %s.\n",static_cast<long long>(backups.size()),
            static_cast<long long>(direct.size()),visible.typeName());
        return fail(517);
    }
    if(data(old,true)!=oldHash || QFileInfo::exists(fresh) || data(marker,false)!=config) return fail(518);
    std::fprintf(stderr,"Real UI: FerriteCore 6.0.0 -> 6.0.1 -> 6.0.0, SHA-512 verified, config intact.\n");
    return 0;
}
}
