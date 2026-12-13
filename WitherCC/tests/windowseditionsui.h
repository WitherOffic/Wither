#pragma once
#include "../src/windowseditions.h"
#include <QGuiApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QQmlComponent>
#include <QQmlContext>
#include <QScopeGuard>
#include <QQuickWindow>
#include <QQuickItem>
#include <QFont>
#include <QFontMetricsF>
#include <cmath>
#include <functional>
#include <QThread>
#include <QTimer>
#include <QDir>
#include <QFile>
#include <QSysInfo>
#include <QTemporaryDir>
#include <atomic>

inline WindowsEditions::Result windowsEditionsFixture(int edition) {
    if (edition==1) {
        QThread::msleep(110);
        return WindowsEditions::parseBedrock("INSTALLED 1.21.123.0 Microsoft.MinecraftUWP_8wekyb3d8bbwe!App",true);
    }
    return {"incomplete",{}};
}
inline const auto bedrockFixtureAlive=std::make_shared<std::atomic_bool>(false);
inline WindowsEditions::Result windowsEditionLaunchFixture(const std::atomic_bool &cancel) {
    *bedrockFixtureAlive=true;
    return WindowsEditions::playBedrock([]{return windowsEditionsFixture(1);},
        [](const QString &id) {return WindowsEditions::Activation{id.endsWith("!App")?quint32(73):0,{},42};},
        [](quint32 pid,const std::atomic_bool &stopped){return pid==73 && !stopped;},cancel,
        [](quint32 pid,quint64 origin)->WindowsEditions::Lifetime {
            if(pid!=73 || origin!=42) return {};
            return []{return bedrockFixtureAlive->load();};
        });
}
inline bool testHorizonBrowserConsent(QObject *library) {
    auto *context=qmlContext(library);
    if(!context) return false;
    QQmlComponent fixture(context->engine());
    fixture.setData(R"QML(
import QtQml
QtObject {
    property string state: "installed"
    property string version: "v0.2.97"
    property string detail: ""
    property bool horizonInstallAvailable: true
    property int horizonProgress: -1
    property string horizonDeviceCode: ""
    property url horizonDeviceUrl: ""
    property int browserOpens: 0
    signal changed()
    function intercept(destination: url) { ++browserOpens }
    function refresh(edition) { }
    function signInHorizon() { state="horizonSigningIn"; changed(); return true }
    function cancelHorizon() { horizonDeviceCode=""; horizonDeviceUrl=""; state="installed"; changed() }
}
)QML",QUrl("qrc:/HorizonBrowserFixture.qml"));
    std::unique_ptr<QObject> model(fixture.create(context));
    if(!model) return false;
    const auto previous=library->property("windowsEditionStatus");
    if(!library->setProperty("windowsEditionStatus",QVariant::fromValue(model.get()))) return false;
    QDesktopServices::setUrlHandler("https",model.get(),"intercept");
    const auto restore=qScopeGuard([&]{
        QDesktopServices::unsetUrlHandler("https");
        library->setProperty("windowsEditionStatus",previous);
    });
    const auto openCount=[&]{return model->property("browserOpens").toInt();};
    const auto challenge=[&](const QUrl &url) {
        model->setProperty("horizonDeviceCode","LABCODE2");
        model->setProperty("horizonDeviceUrl",url);
        return QMetaObject::invokeMethod(model.get(),"changed");
    };
    const auto tap=[&](const char *name) {
        auto *button=library->findChild<QObject *>(name);
        return button && button->property("visible").toBool() && QMetaObject::invokeMethod(button,"clicked");
    };
    const auto signIn=[&]{return tap("libraryHorizonAccount");};
    const auto cancel=[&]{return tap("libraryHorizonCancel");};
    const QUrl ms("https://www.microsoft.com/link");
    const auto before=QGuiApplication::clipboard()->text();
    if(!challenge(ms) || openCount()!=0 || !QMetaObject::invokeMethod(model.get(),"cancelHorizon")) return false;
    if(!signIn() || !cancel() || !challenge(ms) || openCount()!=0 ||
       !QMetaObject::invokeMethod(model.get(),"cancelHorizon")) return false;
    if(!signIn() || !library->setProperty("edition",0) || !challenge(ms) ||
       !library->setProperty("edition",2) || !challenge(ms) || openCount()!=0 ||
       !QMetaObject::invokeMethod(model.get(),"cancelHorizon")) return false;
    if(!signIn() || !challenge(QUrl("https://www.microsoft.com/link?code=LAB")) || openCount()!=0 ||
       !QMetaObject::invokeMethod(model.get(),"cancelHorizon")) return false;
    if(!signIn() || !challenge(ms) || openCount()!=1 || !challenge(ms) || openCount()!=1 ||
       QGuiApplication::clipboard()->text()!=before || !tap("libraryHorizonOpenMicrosoft") || openCount()!=2) return false;
    return cancel() && signIn() && challenge(ms) && openCount()==3 && cancel();
}
inline int testWindowsEditions(QGuiApplication &app,QObject *root) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    auto *library=root->findChild<QObject *>("libraryPage");
    if (!window || !library) return 221;
    // Native photos of the unchanged Wither layout with two disposable colour samples.
    // The branch is available only through the existing explicit Windows-edition fixture.
    const auto seasonalShots=qEnvironmentVariable("WITHER_SEASONAL_SAMPLE_SHOTS");
    if(!seasonalShots.isEmpty()) {
        window->resize(1360,878);
        library->setProperty("edition",0);
        root->setProperty("winterMonth",11);
        const auto colors=[](const QStringList &items){
            QVariantList palette; for(const auto &item:items) palette.append(item); return palette;
        };
        const auto frost=colors({"#111C31","#0C1828","#13233B","#192B45","#0E1B30","#334B6C","#5E80AA","#405B82","#223750","#AD0B1426","#172842","#253752","#2C4364","#37547A","#EDF7FF","#B3C9E0","#A9DFFF","#182D50","#C9EAFF"});
        const auto amber=colors({"#24141E","#1D1019","#2A1823","#33212A","#22151E","#59404A","#A47869","#725059","#3B2630","#AD170D15","#30212B","#412B35","#543442","#6D454C","#FFF2E7","#DFC3B4","#FFC888","#4A2630","#FFE1A8"});
        const auto save=[window,seasonalShots](const QString &name){
            const auto image=window->grabWindow();
            return !image.isNull() && image.save(QDir(seasonalShots).filePath(name));
        };
        QTimer::singleShot(650,&app,[&,frost,amber,save]{
            if(!save("Wither-Original.png")) {app.exit(236);return;}
            root->setProperty("seasonalPreviewPalette",frost);
            if(qEnvironmentVariableIsSet("WITHER_SEASONAL_SAMPLE_AURORA")) {
                root->setProperty("seasonalPreviewAurora",QUrl::fromLocalFile(QDir(seasonalShots).filePath("Aurora-veil.svg")));
                root->setProperty("seasonalPreviewFrost",QUrl::fromLocalFile(QDir(seasonalShots).filePath("Frost-corner.svg")));
                QTimer::singleShot(900,&app,[&,save]{
                    auto *art=root->findChild<QObject *>("seasonalChromeGlow");
                    auto *badge=root->findChild<QObject *>("seasonalChromeBadge");
                    if(!art || art->property("status").toInt()!=1 || !badge || !badge->property("visible").toBool()) {
                        app.exit(241);return;
                    }
                    if(!save("Wither-Severnoe-Siyanie-Java.png")) {app.exit(242);return;}
                    library->setProperty("edition",2);
                    QTimer::singleShot(900,&app,[&,save]{app.exit(save("Wither-Severnoe-Siyanie-Horizon.png")?0:243);});
                });
                return;
            }
            QTimer::singleShot(350,&app,[&,amber,save]{
                if(!save("Wither-Severnaya-Noch.png")) {app.exit(237);return;}
                root->setProperty("seasonalPreviewPalette",amber);
                QTimer::singleShot(350,&app,[&,save]{app.exit(save("Wither-Prazdnichny-Ochag.png")?0:238);});
            });
        });
        QTimer::singleShot(5000,&app,[&]{app.exit(239);});
        return app.exec();
    }
    window->resize(1180,800);
    library->setProperty("edition",1);
    int step=0,theme=0;
    QTemporaryDir horizonLab;
    const auto horizonSentinel=horizonLab.filePath("tools/0.2.108/keep.txt");
    const auto shots=qEnvironmentVariable("WITHER_EDITION_SHOTS");
    QTimer poll; poll.setInterval(180);
    QObject::connect(&poll,&QTimer::timeout,&app,[&]{
        const auto value=library->property("editionState").toString();
        const auto version=library->property("checkedEditionVersion").toString();
        if (value=="checking" || value=="launching") return;
        const auto fail=[&](int rc){std::fprintf(stderr,"Edition UI step %d state %s version %s\n",step,qUtf8Printable(value),qUtf8Printable(version));app.exit(rc);};
        auto *action=library->findChild<QObject *>("clientPrimaryPackAction");
        if (!action) return;
        const std::function<QQuickItem*(QQuickItem*,const QString &)> findVisibleItem=
            [&](QQuickItem *item,const QString &name)->QQuickItem* {
                if(!item || !item->isVisible()) return nullptr;
                if(item->objectName()==name) return item;
                for(auto *child:item->childItems()) if(auto *found=findVisibleItem(child,name)) return found;
                return nullptr;
            };
        const auto captionCentered=[&](const QString &object) {
            auto *button=findVisibleItem(window->contentItem(),object);
            auto *label=findVisibleItem(button,object+"Caption");
            if(!button || !label || button->width()<1 || label->width()<1) {
                std::fprintf(stderr,"center fixture unresolved: %s (%d %d)\n",qUtf8Printable(object),!!button,!!label);
                return false;
            }
            const auto center=label->mapToItem(button,QPointF(label->width()/2,label->height()/2));
            const auto font=label->property("font").value<QFont>();
            std::fprintf(stderr,"center %s: %.2f %.2f / %.2f %.2f font %s %d\n",qUtf8Printable(object),
                center.x(),center.y(),button->width()/2,button->height()/2,qUtf8Printable(font.family()),int(font.weight()));
            return std::abs(center.x()-button->width()/2)<1 && std::abs(center.y()-button->height()/2)<1 &&
                font.family().contains("Manrope",Qt::CaseInsensitive) && font.weight()==QFont::ExtraBold &&
                !label->property("truncated").toBool() &&
                label->width()+1 >= QFontMetricsF(font).horizontalAdvance(label->property("text").toString());
        };
        if (step==0) {
            if(!captionCentered("serverModeButton") || !captionCentered("gameModeButton")) {fail(233);return;}
            if(value!="installed" || version!="1.21.123.0" || action->property("text").toString()!=QStringLiteral("Запустить") ||
               !action->property("enabled").toBool() || !QMetaObject::invokeMethod(action,"clicked") ||
               library->property("editionState").toString()!="launching" || action->property("enabled").toBool()) {fail(222);return;}
        } else if (step==1) {
            auto *recheck=root->findChild<QObject *>("libraryBedrockRecheck");
            if(value!="running" || version!="1.21.123.0" || action->property("enabled").toBool() ||
               !recheck || !recheck->property("visible").toBool()) {fail(223);return;}
            if(!shots.isEmpty() && !window->grabWindow().save(QDir(shots).filePath("Bedrock-running.png"))) {fail(227);return;}
            *bedrockFixtureAlive=false;
        } else if (step==2) {
            if(value=="running") return;
            if(value!="installed" || !action->property("enabled").toBool() ||
               action->property("text").toString()!=QStringLiteral("Запустить")) {fail(228);return;}
            if(!shots.isEmpty() && !window->grabWindow().save(QDir(shots).filePath("Bedrock-closed.png"))) {fail(229);return;}
            library->setProperty("edition",2);
        } else if (step==3) {
            if(value!="incomplete" || !version.isEmpty()) {fail(224);return;}
            if(!captionCentered("libraryViewEditionSource")) {fail(240);return;}
            if (shots.isEmpty()) {
                if(QSysInfo::kernelType()!="winnt" || QSysInfo::currentCpuArchitecture()!="x86_64") {app.exit(0);return;}
                auto *status=library->property("windowsEditionStatus").value<WindowsEditionStatus *>();
                if(!status) status=root->property("windowsEditionStatus").value<WindowsEditionStatus *>();
                QFile sentinel(horizonSentinel);
                if(!status || !horizonLab.isValid() || !QDir().mkpath(QFileInfo(horizonSentinel).absolutePath()) ||
                   !sentinel.open(QIODevice::WriteOnly|QIODevice::NewOnly) || sentinel.write("leave intact")!=12) {fail(230);return;}
                sentinel.close();
                status->configureHorizon(horizonLab.path());
                auto *cancel=library->findChild<QObject *>("libraryHorizonCancel");
                if(!cancel || cancel->property("visible").toBool() ||
                   action->property("text").toString()!=QStringLiteral("Установить Horizon") ||
                   !action->property("enabled").toBool() || !QMetaObject::invokeMethod(action,"clicked") ||
                   library->property("editionState").toString()!="installing" ||
                   action->property("enabled").toBool() || !cancel->property("visible").toBool()) {fail(231);return;}
                const auto row=status->installationOperation();
                if(row.value("key").toString()!="edition:horizon" || !row.value("active").toBool() ||
                   !QMetaObject::invokeMethod(root,"refreshInstallationRows",Q_ARG(bool,true)) ||
                   root->property("activeInstallCount").toInt()!=1) {fail(234);return;}
                ++step;
                return;
            }
            root->setProperty("currentTheme",0);
        } else if (step==4 && shots.isEmpty()) {
            if(value=="installing") return;
            if(!QMetaObject::invokeMethod(root,"refreshInstallationRows",Q_ARG(bool,true)) ||
               root->property("activeInstallCount").toInt()!=0) {fail(235);return;}
            QFile sentinel(horizonSentinel);
            auto *cancel=library->findChild<QObject *>("libraryHorizonCancel");
            if(value!="installFailed" || !action->property("enabled").toBool() ||
               action->property("text").toString()!=QStringLiteral("Установить Horizon") ||
               !cancel || cancel->property("visible").toBool() ||
               !sentinel.open(QIODevice::ReadOnly) || sentinel.readAll()!="leave intact" ||
               QDir(horizonLab.path()).exists("launcher")) {fail(232);return;}
            std::puts("PASS Horizon primary button, installing/cancel presentation, fail-closed existing content, retry");
            if(!testHorizonBrowserConsent(library)) {fail(244);return;}
            std::puts("PASS Horizon explicit browser consent, one-shot open, safe URL, cancellation, navigation, repeat, clipboard untouched");
            app.exit(0);return;
        } else {
            const auto shot=window->grabWindow();
            if(shot.isNull() || !shot.save(QDir(shots).filePath("Horizon-theme-"+QString::number(theme)+".png"))) {fail(225);return;}
            if(++theme==5) {app.exit(0);return;}
            root->setProperty("currentTheme",theme);
        }
        ++step;
    });
    QTimer::singleShot(10000,&app,[&]{app.exit(226);});
    poll.start();
    return app.exec();
}
