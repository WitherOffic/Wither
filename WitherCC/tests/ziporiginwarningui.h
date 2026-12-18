#pragma once
#include "pack-import-matrix.h"
#include "ownedpackcatalog.h"
#include "vanillaclientcontrol.h"
#include "library.h"
#include <QEventLoop>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <atomic>
#include <QEvent>

QT_BEGIN_NAMESPACE
Q_GUI_EXPORT void qt_handleMouseEvent(QWindow *,const QPointF &,const QPointF &,
    Qt::MouseButtons,Qt::MouseButton,QEvent::Type,Qt::KeyboardModifiers,int);
QT_END_NAMESPACE

inline int testZipOriginWarning(QQuickWindow *window, Library &library, VanillaClientControl &client,
                                const QString &root) {
    if(!window || !QDir().mkpath(root)) return 871;
    auto attemptedDownload=std::make_shared<std::atomic_int>(0);
    library.setModrinthImportSource([attemptedDownload](const QUrl &,qint64,QIODevice &,ContentTransfer &){
        ++*attemptedDownload;return false;
    });
    const auto wait=[](int ms){QEventLoop loop;QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec();};
    const auto until=[&](const auto &test){QElapsedTimer clock;clock.start();while(!test() && clock.elapsed()<7500)wait(35);return test();};
    const auto visible=[](QObject *o){return o && o->property("visible").toBool();};
    const auto click=[&](QObject *o){
        auto *item=qobject_cast<QQuickItem *>(o);
        if(!item || !item->isVisible() || !item->isEnabled() || item->width()<=0 || item->height()<=0) return false;
        const auto pos=item->mapToScene(item->boundingRect().center());
        const auto screen=QPointF(window->mapToGlobal(pos.toPoint()));
        static int tick=12000;
        qt_handleMouseEvent(window,pos,screen,Qt::LeftButton,Qt::LeftButton,QEvent::MouseButtonPress,Qt::NoModifier,++tick);
        qt_handleMouseEvent(window,pos,screen,Qt::NoButton,Qt::LeftButton,QEvent::MouseButtonRelease,Qt::NoModifier,++tick);
        return true;
    };
    const auto archive=[&](const QString &name) {
        const auto location=QDir(root).filePath(name+".zip");
        // A manifest inside a manually supplied archive cannot designate its own origin as trusted.
        const auto json=QJsonDocument(QJsonObject{{"id","fixture-fabric"},{"inheritsFrom","1.20.1"},{"mainClass","never.execute.in.test"},
            {"ArchiveOrigin","verified-catalogue"},{"Provider","Modrinth"},
            {"libraries",QJsonArray{QJsonObject{{"name","net.fabricmc:fabric-loader:0.16.14"}}}}}).toJson();
        if(!JarFixture::put(location,ImportMatrix::zip({{"wrapper/.minecraft/versions/fixture-fabric/fixture-fabric.json",json},
            {"wrapper/.minecraft/mods/synthetic.jar","contents deliberately not executable"}},false)))return QString{};
        QString id;
        bool finished=false;
        const auto connection=QObject::connect(&library,&Library::sharedImportFinished,&client,[&](const QString &value,const QString &){
            finished=true;id=value;
        });
        if(library.importLocalArchive(QUrl::fromLocalFile(location),name,false)) until([&]{return finished;});
        QObject::disconnect(connection);
        return id;
    };
    const auto a=archive("Manual ZIP A"), b=archive("Manual ZIP B");
    if(a.isEmpty() || b.isEmpty() || a==b || library.archiveLaunchWarningRevision(a).isEmpty() ||
       library.archiveLaunchWarningRevision(b).isEmpty()) return 872;
    // Exercise the older owned catalog representation of an upstream pinned pack. No HTTP or Java.
    const auto upstreamScope=QDir(root).filePath("official-fixture");
    if(!QDir().mkpath(upstreamScope)) return 873;
    const auto knownId=QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto officialPath=QDir(upstreamScope).filePath("pack-catalog.json");
    const auto oldManual=QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto metadata=QJsonObject{{"Project","DemoProj"},{"Version","DemoVers"},{"Sha512",QString(128,'a')}};
    OwnedPackCatalog official(officialPath);
    Library old;
    QJsonArray emptyCatalogue;
    if(!official.load(emptyCatalogue)) return 873;
    if(!official.save(QJsonArray{QJsonObject{{"Id",knownId},{"Name","Pinned upstream fixture"},{"Minecraft","1.20.1"},
                    {"Loader","Fabric"},{"ArchiveFormat","Modrinth"},{"ManifestSource",metadata}},
                QJsonObject{{"Id",oldManual},{"Name","Legacy local manifest claims provider"},{"Minecraft","1.20.1"},
                    {"Loader","Fabric"},{"ArchiveFormat","Modrinth"},{"Provider","Modrinth"}}}) ||
       !old.setOwnedPath(officialPath) || !old.archiveLaunchWarningRevision(knownId).isEmpty() ||
       old.archiveLaunchWarningRevision(oldManual).isEmpty()) return 873;
    auto *modal=window->findChild<QObject *>("archiveLaunchWarning");
    auto *cancel=window->findChild<QObject *>("archiveLaunchCancel");
    auto *proceed=window->findChild<QObject *>("archiveLaunchAnyway");
    auto *risk=window->findChild<QObject *>("archiveLaunchRiskText");
    auto *settings=window->findChild<QObject *>("launcherSettingsState");
    if(!modal || !cancel || !proceed || !risk || !settings) return 874;
    client.setOfflineProfile([]{return QStringLiteral("ZipSmokeTester");});
    client.selectOfflineMode(true);
    int warnings=0, started=0;
    QString token;
    QObject::connect(&client,&VanillaClientControl::archiveLaunchWarningRequested,&library,[&](const QString &value,const QString &){
        token=value;++warnings;
    });
    QObject::connect(&client,&VanillaClientControl::gameStarted,&library,[&]{++started;});
    if(!client.play(a,false) || warnings!=1 || !until([&]{return visible(modal);}) ||
       !risk->property("text").toString().contains(QStringLiteral("на свой страх и риск")) ||
       cancel->property("text").toString()!=QStringLiteral("Отмена") ||
       proceed->property("text").toString()!=QStringLiteral("Всё равно запустить") ||
       client.busy() || !client.runningId().isEmpty()) return 875;
    const auto cancelled=token;
    if(!until([&]{return modal->property("opened").toBool() && cancel->property("activeFocus").toBool();}) ||
       !click(cancel) || !until([&]{return !visible(modal);}) ||
       client.answerArchiveLaunchWarning(cancelled,true) || library.archiveLaunchWarningRevision(a).isEmpty() ||
       started!=0 || client.busy()) return 876;
    if(!settings->setProperty("initial",QVariantMap{{"language",1}}) ||
       !until([&]{return window->property("footerEnglish").toBool();})) return 877;
    // Repeat targets must not retarget the original dialog or create another grant.
    if(!client.play(a,false) || !until([&]{return visible(modal);}) ||
       !client.play(b,false) || warnings!=2 ||
       !risk->property("text").toString().contains(QStringLiteral("at your own risk")) ||
       cancel->property("text").toString()!=QStringLiteral("Cancel") ||
       proceed->property("text").toString()!=QStringLiteral("Launch anyway")) return 878;
    const auto used=token;
    const auto beforeNotice=client.notice();
    if(!until([&]{return modal->property("opened").toBool() && cancel->property("activeFocus").toBool();}) ||
       !click(proceed) || !until([&]{return !visible(modal);}) ||
       !library.archiveLaunchWarningRevision(a).isEmpty() || library.archiveLaunchWarningRevision(b).isEmpty() ||
       client.answerArchiveLaunchWarning(used,true) || started || client.busy() ||
       client.notice().isEmpty() || client.notice()==beforeNotice) return 879;
    Library reloaded;
    if(!reloaded.setOwnedPath(QDir(root).filePath("pack-catalog.json")) ||
       !reloaded.archiveLaunchWarningRevision(a).isEmpty() || reloaded.archiveLaunchWarningRevision(b).isEmpty()) return 880;
    if(!client.play(b,false) || warnings!=3 || !until([&]{return visible(modal);})) return 881;
    const auto stale=token;
    client.setOfflineProfile([]{return QStringLiteral("DifferentProfile");});
    if(client.answerArchiveLaunchWarning(stale,true) || library.archiveLaunchWarningRevision(b).isEmpty() ||
       started || client.busy() || !QMetaObject::invokeMethod(modal,"close")) return 882;
    if(attemptedDownload->load()!=0) return 883;
    std::puts("PASS real harmless ZIP imports: archive-supplied trust ignored; pinned catalog exempt, legacy manual warned.");
    std::puts("PASS RU and EN dialogs, Cancel no game, Continue once for the original entry, persistence, profile change rejects.");
    return 0;
}