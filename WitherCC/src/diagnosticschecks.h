#pragma once
#include "journalreport.h"
#include <QEventLoop>
#include <QClipboard>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQuickItem>
#include <QFile>
#include <QJSValue>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>

inline QObject *diagnosticsPage(QQuickWindow *window) {
    auto *view=window->findChild<QObject *>("otherPage");
    auto *section=view?view->findChild<QObject *>("previewSection"):nullptr;
    return section?section->property("item").value<QObject *>():nullptr;
}
inline int checkDiagnostics(QQuickWindow *window, const JournalReport &exporter) {
    const auto wait=[](int ms){ QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec(); };
    const auto call=[](QObject *o,const char *fn){return o && QMetaObject::invokeMethod(o,fn);};
    const auto str=[](QObject *o,const char *fn,const QString &arg){return o && QMetaObject::invokeMethod(o,fn,Q_ARG(QString,arg));};
    const auto num=[](QObject *o,const char *fn,int arg){return o && QMetaObject::invokeMethod(o,fn,Q_ARG(int,arg));};
    const auto size=[](QObject *o,const char *key){return o->property(key).value<QJSValue>().property("length").toInt();};
    auto *model=window->findChild<QObject *>("diagnosticsState");
    if (!model || !window->setProperty("currentPage",QStringLiteral("journals"))) return 104;
    wait(45);
    auto *journals=diagnosticsPage(window);
    if (!journals || journals->objectName()!="journalPage" || size(journals,"entries")!=2) return 105;
    if (!str(journals,"chooseEntry","vanilla") || !journals->setProperty("important",true) ||
        !journals->property("visibleText").toString().contains("[ERROR]") ||
        journals->property("visibleText").toString().contains("[INFO]")) return 106;
    if (!journals->setProperty("query",QStringLiteral("no match")) ||
        !journals->property("visibleText").toString().isEmpty() ||
        !journals->setProperty("query",QString{}) || !journals->setProperty("important",false) ||
        !num(journals,"chooseChannel",1) || !journals->property("visibleText").toString().contains(QString::fromUtf8("Сервер запущен")) ||
        !num(journals,"chooseChannel",2) || size(journals,"entries")!=1) return 107;
    auto *columns=journals->findChild<QObject *>("journalColumns");
    if (!columns) return 119;
    for (int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        window->resize(theme%2?800:1280,790);
        wait(70);
        // GameWorkspace.xaml retains both columns. VisualPolish.cs stacks only the header actions.
        auto *header=journals->findChild<QObject *>("journalDetailHeader");
        auto *actions=journals->findChild<QObject *>("journalDetailActions");
        if(!header || !actions || columns->property("columns").toInt()!=2 || size(journals,"entries")!=1) return 119;
        const auto width=header->property("width").toDouble();
        const bool stacked=width<465;
        if(width<300 || stacked!=bool(theme%2) || header->property("columns").toInt()!=(stacked?1:2) ||
           actions->property("x").toDouble()+actions->property("width").toDouble()>width+1 ||
           (stacked && actions->property("y").toDouble()<20)) return 119;
    }
    const auto raw=journals->property("visibleText").toString();
    const auto clean=journals->property("cleanText").toString();
    if (!raw.contains("192.0.2.44") || clean.contains("192.0.2.44") || clean.contains("fixture.invalid") || !clean.contains("[19:40:00]") ||
        clean.contains("PREVIEW-EXAMPLE") || clean.contains("C:\\Wither-Fixture") ||
        clean.count(QString::fromUtf8("[скрыто]"))!=4) return 108;
    if (exporter.clean(QStringLiteral("[2001:db8::44]:25565 [19:40:00]")).contains("2001:db8")) return 108;
    const auto filtered=exporter.clean(QStringLiteral(
        "{\"refresh_token\":\"sample-one\"}\n--accessToken sample-two\nBearer sample-three\nCookie: sample-four\n[19:40:00] ok"));
    if(filtered.contains("sample-") || filtered.count("[скрыто]")!=4 || !filtered.endsWith("[19:40:00] ok")) return 108;
    if (QGuiApplication::platformName()=="offscreen") {
        auto *body=journals->findChild<QQuickItem *>("journalText");
        if (!body) return 120;
        body->forceActiveFocus();
        QKeyEvent copyKey(QEvent::KeyPress,Qt::Key_C,Qt::ControlModifier);
        QCoreApplication::sendEvent(window,&copyKey);
        if (QGuiApplication::clipboard()->text()!=clean) return 120;
    }
    auto *preview=journals->findChild<QObject *>("journalReportDialog");
    if (!call(journals,"prepareReport") || !preview || !preview->property("visible").toBool() ||
        journals->property("pendingReport").toString()!=clean || !call(preview,"close")) return 109;
    QTemporaryDir tmp;
    if (!tmp.isValid()) return 110;
    const auto target=QUrl::fromLocalFile(tmp.filePath("report.txt"));
    auto ambiguous=target;
    ambiguous.setFragment("preview");
    if(exporter.saveReport(ambiguous,raw) || QFileInfo::exists(target.toLocalFile()) ||
       exporter.saveReport(QUrl::fromLocalFile(tmp.filePath("NUL.txt")),"sample")) return 110;
    if (!exporter.saveReport(target,raw) || exporter.saveReport(QUrl("https://fixture.invalid/report.txt"),raw) ||
        exporter.saveReport(QUrl::fromLocalFile(tmp.filePath("report.js")),raw)) return 110;
    QFile output(target.toLocalFile());
    if (!output.open(QIODevice::ReadOnly) || output.readAll()!=clean.toUtf8()) return 111;
    auto *prefs=journals->findChild<QObject *>("journalPreferences");
    auto *detail=prefs?prefs->findChild<QObject *>("journalDetail"):nullptr;
    if (!prefs || !detail || !call(journals,"openPreferences") || !detail->setProperty("currentIndex",2) ||
        !call(prefs,"close") || model->property("detail").toInt()!=1 ||
        !call(journals,"openPreferences") || !detail->setProperty("currentIndex",2) ||
        !call(journals,"savePreferences") || model->property("detail").toInt()!=2) return 112;
    model->setProperty("pagingFixture",true);
    if (!window->setProperty("currentPage",QStringLiteral("screenshots"))) return 113;
    wait(40);
    auto *gallery=diagnosticsPage(window);
    if (!gallery || gallery->objectName()!="screenshotsPage" || size(gallery,"matches")!=18 ||
        size(gallery,"visibleShots")!=16 || !num(gallery,"pageBy",1) ||
        size(gallery,"visibleShots")!=2 || !str(gallery,"choosePack","Fabric 1.21.1") ||
        gallery->property("page").toInt()!=0 || size(gallery,"matches")!=2) return 114;
    auto *viewer=gallery->findChild<QObject *>("screenshotViewer");
    auto *trash=gallery->findChild<QObject *>("screenshotDelete");
    if (!viewer || !trash || !str(gallery,"openShot","missing") || viewer->property("visible").toBool() ||
        !str(gallery,"openShot","pines") || !viewer->property("visible").toBool() ||
        !call(viewer,"close") || !str(gallery,"askDelete","pines") || !trash->property("visible").toBool() ||
        !call(trash,"close") || size(gallery,"matches")!=2 ||
        !str(gallery,"askDelete","pines") || !call(gallery,"deletePreviewShot") ||
        size(gallery,"matches")!=1 || size(model,"recycled")!=1) return 115;
    auto *share=gallery->findChild<QObject *>("screenshotShare");
    auto *friends=window->findChild<QObject *>("friendsState");
    const auto chatSize=[&]{return friends->property("chats").value<QJSValue>().property("atlas").property("length").toInt();};
    if (!share || !friends || !str(gallery,"askShare","dunes") || !share->property("visible").toBool() ||
        !call(share,"close") || chatSize()!=2 || !str(gallery,"askShare","dunes") ||
        !call(gallery,"sharePreview") || chatSize()!=3 ||
        friends->property("chats").value<QJSValue>().property("atlas").property(2).property("screenshot").toString().isEmpty()) return 118;
    model->setProperty("emptyFixture",true);
    if (size(gallery,"matches")!=0 || !window->setProperty("currentPage",QStringLiteral("journals"))) return 116;
    wait(40);
    journals=diagnosticsPage(window);
    if (!journals || size(journals,"entries")!=0 || !journals->property("cleanText").toString().isEmpty()) return 117;
    return 0;
}
