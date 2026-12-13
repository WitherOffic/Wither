#pragma once
#include <QCoreApplication>
#include <QEventLoop>
#include <QJSValue>
#include <QQuickWindow>
#include <QTimer>
#include <cstdio>

inline int checkPackUpdates(QQuickWindow *window) {
    auto *updates=window->findChild<QObject *>("packUpdates");
    auto *editor=window->findChild<QObject *>("packDialog");
    const auto call = [](QObject *o,const char *name) { return o && QMetaObject::invokeMethod(o,name); };
    const auto direct = [](QObject* o,const char *fn,const QString &arg) { return o&&QMetaObject::invokeMethod(o,fn,Q_ARG(QString,arg)); };
    const auto wait=[](int ms){ QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec(); };
    if (!updates || !editor) return 181;
    const auto vanilla=QStringLiteral("1585d14c-6351-4f13-a919-5abe61a9ee87");
    const auto fabric=QStringLiteral("267aa26e-0057-43cb-bce1-56e7bc6c429b");
    const auto phase=[&]{return updates->property("phase").toString();};
    const auto command=[&](const char *name){return call(updates,name);};
    const auto scan=[&](const char *type){return direct(updates,"beginScan",QString::fromUtf8(type));};
    const auto length=[&](const char *prop){return updates->property(prop).value<QJSValue>().property("length").toInt();};
    const auto row=[&](const QString &id){
        const auto rows=updates->property("rows").value<QJSValue>();
        for(int i=0;i<rows.property("length").toInt();i++) if(rows.property(i).property("id").toString()==id) return rows.property(i);
        return QJSValue{};
    };
    if (!direct(updates,"showFor",vanilla) || phase()!="pick" || !command("submit") || phase()!="check" ||
        updates->property("published").toBool() || !scan("pack") || phase()!="check") return 182;
    command("close");
    editor->setProperty("packId",fabric);
    editor->setProperty("mode",QStringLiteral("settings"));
    editor->setProperty("section",1);
    if (!call(editor,"open")) return 183;
    wait(60);
    auto *panel=editor->findChild<QObject *>("packContentPanel");
    if (!direct(panel,"toggle","sodium") || !call(editor,"close")) return 184;
    if (!direct(updates,"showFor",fabric) || !command("submit") || phase()!="check") return 185;
    editor->setProperty("running",true);
    if (!scan("mods") || phase()!="check") return 186;
    editor->setProperty("running",false);
    if (!scan("mods") || phase()!="scan" || !command("cancelScan") || phase()!="check" ||
        !command("finishScan") || phase()!="check") return 187;
    if (!scan("mods") || !command("finishScan") || phase()!="mods" ||
        length("eligible")!=2 || updates->property("manualCount").toInt()!=1) return 188;
    if (!QMetaObject::invokeMethod(updates,"selectOne",Q_ARG(QString,QStringLiteral("jade")),Q_ARG(bool,true)) ||
        length("selectedRows")) return 189;
    if (!command("selectAll") || length("selectedRows")!=2 || !command("selectAll") || length("selectedRows") ||
        !QMetaObject::invokeMethod(updates,"selectOne",Q_ARG(QString,QStringLiteral("sodium")),Q_ARG(bool,true))) return 190;
    if (!command("submit") || phase()!="confirmMods" || !command("back") || phase()!="mods" ||
        row("sodium").property("version").toString()!="0.6.10") return 191;
    if (!command("submit") || !command("submit") || phase()!="result" ||
        row("sodium").property("version").toString()!="0.6.13" || row("sodium").property("enabled").toBool() ||
        !row("sodium").property("file").toString().endsWith(".disabled") ||
        row("iris").property("version").toString()!="1.8.8") return 192;
    if (!scan("mods") || !command("finishScan") || length("eligible")!=1) return 193;
    if (!scan("pack") || !command("finishScan") || phase()!="pack" ||
        !command("back") || updates->property("currentRelease").toString()!="1.0") return 194;
    if (!scan("pack") || !command("finishScan") || !command("submit") || phase()!="result" ||
        updates->property("currentRelease").toString()!="1.1") return 195;
    if (!scan("pack") || !command("finishScan") || phase()!="clean") return 196;
    if (!direct(updates,"showHistory",fabric) || phase()!="history" || updates->property("olderRelease").toString()!="1.0") return 197;
    updates->setProperty("phase",QStringLiteral("rollback"));
    if (!command("submit") || updates->property("currentRelease").toString()!="1.0") return 198;
    std::fprintf(stderr,"Pack picker, blocked/aborted checks, releases with notes, rollback, manual rows, selection and per-file disabled state. Fixture only.\n");
    return 0;
}
