#include "installedmodfixture.h"
#include "library.h"
#include <QEventLoop>
#include <QJSValue>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>

int checkModMaintenance(QQuickWindow *window,Library &library) {
    auto f=std::make_shared<Fixture>();
    auto *editor=window->findChild<QObject *>("packDialog");
    QObject *dialog=nullptr;
    if(!editor) return 241;
    OwnedPackCatalog catalog(f->root.filePath("catalog.json"));
    QJsonArray rows;
    if(!catalog.load(rows) || !catalog.save(QJsonArray{QJsonObject{
        {"Id",pack},{"Name","Mod maintenance fixture"},{"Minecraft","1.21.1"},{"Loader","Fabric"}}}) ||
       !library.setOwnedPath(catalog.path())) return 242;
    library.enableModUpdates([](const QString &){return true;},[f](const QString &route,const QJsonObject &body,ContentTransfer &meter){
        return f->metadata(route,body,meter);
    });
    const auto world=f->instance+"/game/world-marker.txt";
    if(!put(world,"untouched-world")) return 243;

    const auto call=[](QObject *o,const char *name){return o && QMetaObject::invokeMethod(o,name);};
    const auto click=[&](QObject *o){return o && o->property("visible").toBool() &&
        o->property("enabled").toBool() && call(o,"clicked");};
    const auto wait=[](int ms){QEventLoop loop;QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec();};
    const auto ready=[&](QString step) {
        for(int i=0;i<200 && (dialog->property("busy").toBool() || dialog->property("step").toString()!=step);++i) wait(15);
        if(dialog->property("busy").toBool() || dialog->property("step").toString()!=step){
            std::fprintf(stderr,"Expected step %s, got %s: %s\n",qPrintable(step),
                qPrintable(dialog->property("step").toString()),qPrintable(dialog->property("notice").toString()));
            return false;
        }
        return true;
    };
    window->resize(800,530);
    editor->setProperty("packId",pack);
    editor->setProperty("loader","Fabric");
    editor->setProperty("mode","settings");
    editor->setProperty("section",1);
    if(!call(editor,"open")) return 244;
    wait(200);
    auto *panel=editor->findChild<QObject *>("packContentPanel");
    if(!panel) return 245;
    dialog=panel->findChild<QObject *>("packModMaintenanceDialog");
    if(!dialog) return 251;
    auto *remove=panel->findChild<QObject *>("packContentSafeModRemoval");
    auto *backups=panel->findChild<QObject *>("packContentModRemovalBackups");
    auto *action=dialog->findChild<QObject *>("packModMaintenanceAction");
    auto *engine=qmlEngine(dialog);
    if(!panel || !engine || !remove || !backups || !action || panel->property("total").toInt()!=3) return 245;
    const auto selectedLanguage=[&](bool english) {
        return editor->setProperty("detailsEnglish",english);
    };
    const auto captionFits=[&](QObject *control) {
        auto *item=qobject_cast<QQuickItem *>(control);
        if(!item || !item->isVisible()) return false;
        const auto bounds=item->mapRectToScene(item->boundingRect());
        const auto caption=control->findChild<QObject *>("witherPlainButtonCaption");
        if(!caption) return false;
        const double measured=caption->property("contentWidth").toDouble();
        const double measuredHeight=caption->property("contentHeight").toDouble();
        return QRectF(0,0,window->width(),window->height()).contains(bounds) &&
            !caption->property("truncated").toBool() &&
            measured <= caption->property("width").toDouble()+1.0 &&
            measuredHeight <= caption->property("height").toDouble()+1.0;
    };
    if(!selectedLanguage(true) || remove->property("text").toString()!="Remove with dependency check" ||
       backups->property("text").toString()!="Mod backups" || !selectedLanguage(false) ||
       remove->property("text").toString()!=QStringLiteral("Удалить моды с проверкой")) return 265;
    auto select=[&](QStringList selection){
        return dialog->setProperty("picked",QVariant::fromValue(engine->toScriptValue(selection)));
    };
    // Never mutate live files before both dependency review and explicit confirmation.
    if(library.requestModUpdate(pack,"removeMods",{"base.jar"}) || !click(remove) ||
       !select({"base.jar"}) || !click(action) || !ready("removeReview") ||
       action->property("enabled").toBool() || !f->originals() || !call(dialog,"close")) return 246;
    wait(160);
    if(!click(remove) || !select({"renamed.jar","base.jar"}) || !click(action) || !ready("removeReview") ||
       !f->originals() || library.requestModUpdate(pack,"removeMods",{"base.jar"}) ||
       !click(action) || !ready("removed") || panel->property("total").toInt()!=1 ||
       QFileInfo::exists(f->mods+"/base.jar") || QFileInfo::exists(f->mods+"/renamed.jar") ||
       readFile(f->mods+"/side.jar.disabled")!=data(c) || readFile(world)!="untouched-world") return 247;
    if(!selectedLanguage(true) || dialog->property("title").toString()!="Remove mods" ||
       !selectedLanguage(false) || !call(dialog,"close")) return 248;
    wait(160);
    if(!click(backups) || !ready("copies")) return 249;
    auto value=dialog->property("copies");
    auto copies=value.typeId()==qMetaTypeId<QJSValue>()?value.value<QJSValue>():engine->toScriptValue(value);
    const auto key=copies.property(0).property("key").toString();
    const auto visibleCopy=[](auto &self,QQuickItem *item)->QQuickItem * {
        if(!item || !item->isVisible()) return nullptr;
        if(item->objectName()==QStringLiteral("packModMaintenanceCopy")) return item;
        for(auto *child:item->childItems()) if(auto *found=self(self,child)) return found;
        return nullptr;
    };
    if(copies.property("length").toInt()!=1 || key.isEmpty() ||
       !click(visibleCopy(visibleCopy,window->contentItem())) || !ready("restoreReview") ||
       QFileInfo::exists(f->mods+"/base.jar") || !click(action) || !ready("restored") ||
       !f->originals() || panel->property("total").toInt()!=3 || readFile(world)!="untouched-world" ||
       !QFileInfo::exists(f->instance+"/"+key+"/removed.json") || f->downloads!=0) return 250;
    if(!call(dialog,"close") || !call(editor,"close")) return 252;
    wait(220);
    if(!f->plan({A,B,C})) return 253;
    const auto old=f->run();
    if(!old.ok()) return 254;
    for(const auto &row:f->updates) {
        const auto candidate=row.toObject();
        f->installed[hash(data(candidate.value("id").toString()))]=candidate;
    }
    const auto updates=window->findChild<QObject *>("packUpdates");
    const auto showHistory=[&]{
        return updates && QMetaObject::invokeMethod(updates,"showHistory",Q_ARG(QString,pack));
    };
    const auto phase=[&](const QString &expected) {
        QElapsedTimer clock;
        clock.start();
        while(clock.elapsed()<20000) {
            if(updates->property("liveJob").toString().isEmpty() && updates->property("phase").toString()==expected)
                return true;
            wait(25);
        }
        std::fprintf(stderr,"Cleanup UI expected %s, got %s: %s\n",qPrintable(expected),
            qPrintable(updates->property("phase").toString()),qPrintable(updates->property("notice").toString()));
        return false;
    };
    const auto report=[&]{
        const auto value=updates->property("cleanupPreview");
        return value.typeId()==qMetaTypeId<QJSValue>()?value.value<QJSValue>().toVariant().toMap():value.toMap();
    };
    const auto age=[&](int days) {
        QFile receipt(old.backupPath+"/backup.json");
        return receipt.open(QIODevice::ReadWrite) &&
            receipt.setFileTime(QDateTime::currentDateTimeUtc().addDays(-days),QFileDevice::FileModificationTime);
    };
    if(!showHistory() || !phase("modBackups")) return 255;
    const auto preview=updates->findChild<QObject *>("packUpdateReviewCleanup");
    const auto confirm=updates->findChild<QObject *>("packUpdateCleanupConfirm");
    if(!click(preview) || !phase("cleanupPreview") || report().value("verified").toBool() ||
       confirm->property("enabled").toBool() || !QFileInfo::exists(old.backupPath) ||
       library.requestModUpdate(pack,"cleanupBackups",{})) return 256;
    if(!call(updates,"close")) return 257;
    wait(160);

    ContentTransfer before;
    RollbackTicket undo;
    auto planned=reviewRollback(f->scope,old.backupPath,f->metadata,before,undo);
    ContentTransfer reverse;
    const auto keep=rollback(undo,f->scope,reverse,f->editable);
    if(!planned.value("verified").toBool() || !keep.ok() || !age(90) || !showHistory() || !phase("modBackups")) return 258;
    if(library.requestModUpdate(pack,"cleanupBackups",{}) || !click(preview) || !phase("cleanupPreview") ||
       report().value("count").toInt()!=1 || report().value("rows").toList().size()!=2 ||
       report().value("bytes").toLongLong()<=0 || !QFileInfo::exists(old.backupPath) || !f->originals()) return 259;
    const auto prev=report().value("rows").toList();
    if(!prev.first().toMap().value("remove").toBool() || prev.last().toMap().value("remove").toBool() ||
       prev.first().toMap().contains("backupPath") || prev.first().toMap().contains("receiptId")) return 260;
    const auto button=qobject_cast<QQuickItem *>(confirm);
    if(!button || !button->isVisible()) return 261;
    const auto bounds=button->mapRectToScene(button->boundingRect());
    if(!QRectF(0,0,window->width(),window->height()).contains(bounds) || !call(updates,"back") ||
       library.requestModUpdate(pack,"cleanupBackups",{}) || !QFileInfo::exists(old.backupPath)) return 262;
    if(!selectedLanguage(true) || preview->property("text").toString()!="Check old backups" ||
       !click(preview) || !phase("cleanupPreview") ||
       confirm->property("text").toString()!="Delete old backups" ||
       updates->property("label").toString()!="Clean up old backups") return 266;
    for(const auto dims:{QSize(800,530),QSize(950,640)}) {
        window->resize(dims);
        wait(80);
        if(!captionFits(confirm)) return 267;
    }
    window->resize(800,530);
    if(!age(1) || !click(confirm) || !phase("modBackups") ||
       !QFileInfo::exists(old.backupPath) || !f->originals()) return 263;
    if(!age(90) || !click(preview) || !phase("cleanupPreview") || !click(confirm) || !phase("result") ||
       QFileInfo::exists(old.backupPath) || !f->originals() ||
       !QFileInfo::exists(keep.backupPath+"/backup.json") || readFile(world)!="untouched-world" ||
       !updates->property("notice").toString().startsWith("Backups deleted: 1.") ||
       !QFileInfo::exists(f->instance+"/"+key+"/removed.json") || f->downloads!=3) return 264;

    std::puts("OK live Qt controls: dependency veto, reviewed selection only, backup restore and explicit old update backup cleanup; RU/EN and button sizing; live mods, world and recent rollback preserved");
    return 0;
}
