#include "vanillaservercontrol.h"
#include "packsharezip.h"
#include <QBuffer>
#include <QtConcurrentRun>

namespace {
using namespace ServerBackup;
using enum PlayerAdmin::Command;
QString backupFolder(const QString &root,const QString &profile) {
    return QDir(root).filePath("server-backups/"+profile);
}
QString newName() {
    return "backup-"+QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-zzz-")+
           QUuid::createUuid().toString(QUuid::Id128)+"-manual.zip";
}
bool correctRoot(const QString &source,const QByteArray &metadata) {
    if(!PackFiles::plainDirectoryTree(source) || metadata.isEmpty()) return false;
    QFile file(QDir(source).filePath("version.json"));
    const QFileInfo path(file);
    return path.isFile() && !PackFiles::redirected(path) && file.open(QIODevice::ReadOnly) && PackShareZip::singleServerFile(file) &&
           file.read(metadata.size()+1)==metadata;
}
Result archive(const QString &source,const QString &home,const QByteArray &metadata,ContentTransfer &meter) {
    const auto fail=[](const QString &message){Result r;r.error=message;return r;};
    if(!correctRoot(source,metadata)) return fail(QStringLiteral("Метаданные выбранного сервера изменились."));
    if(!PackFiles::plainDirectoryTree(home)) return fail(QStringLiteral("Папка резервных копий недоступна."));
    Result r;
    r.stage=std::make_shared<QTemporaryDir>(QDir(home).filePath(".pending-XXXXXX"));
    if(!r.stage->isValid()) return fail(QStringLiteral("Не удалось создать временную папку копии."));
    const auto zip=r.stage->filePath("server.zip");
    const auto error=PackShareZip::writeArchive(source,QUrl::fromLocalFile(zip),{},meter,PackShareZip::Layout::Server);
    if(!error.isEmpty()) return fail(error);
    const auto invalid=QStringLiteral("Проверка ZIP сервера не пройдена.");
    meter.verifying=true;
    meter.copied=0;
    QFile f(zip);
    WorldZip::Layout layout;
    if(PackFiles::redirected(QFileInfo(f)) || !f.open(QIODevice::ReadOnly) || !PackShareZip::singleServerFile(f) ||
       !WorldZip::inspect(f,layout,meter,false) || !WorldZip::verifyWorldPayload(f,layout,meter)) return fail(invalid);
    bool matched=false;
    for(const auto &entry:layout.entries) if(entry.path=="version.json") {
        QBuffer buf;
        qint64 written=0;
        if(entry.directory || entry.size!=metadata.size() || !buf.open(QIODevice::WriteOnly) ||
           !WorldZip::extract(f,buf,entry,meter,written) || buf.data()!=metadata) return fail(invalid);
        matched=true;
    }
    if(!matched || !f.seek(0)) return fail(invalid);
    QCryptographicHash sha(QCryptographicHash::Sha256);
    r.size=f.size();
    meter.expected=r.size;meter.copied=0;
    while(!f.atEnd()) {
        const auto block=f.read(256*1024);
        if(meter.cancelled() || block.isEmpty()) return fail(invalid);
        sha.addData(block);
        meter.copied+=block.size();
    }
    if(meter.copied!=r.size || f.error()!=QFile::NoError) return fail(invalid);
    r.hash=QString::fromLatin1(sha.result().toHex());
    r.modified=QFileInfo(f).lastModified();
    return r;
}
}

QVariantMap VanillaServerControl::serverBackups(const QString &profile) const {
    if(!installed() || profile!=selected_ || profile.isEmpty()) return {{"ok",false},{"code","profile"}};
    const QDir home(backupFolder(root_,profile));
    QVariantList items;
    const QVariantMap unavailable{{"ok",false},{"code","unavailable"}};
    if(!PackFiles::plainDirectoryTree(root_)) return unavailable;
    for(const auto &folder:{QDir(root_).filePath("server-backups"),home.absolutePath()}) {
        const QFileInfo entry(folder);
        if(PackFiles::redirected(entry)) return unavailable;
        if(!entry.exists()) return {{"ok",true},{"items",items}};
        if(!entry.isDir() || !entry.isReadable()) return unavailable;
    }
    static const QRegularExpression manual(R"(\Abackup-([0-9]{8}-[0-9]{6}-[0-9]{3})-[a-f0-9]{32}-manual\.zip\z)");
    QDirIterator entries(home.path(),{"backup-*.zip"},QDir::Files);
    int seen=0;
    while(entries.hasNext()) {
        if(++seen>4096) return {{"ok",false},{"code","limit"}};
        entries.next();
        const auto info=entries.fileInfo();
        const auto match=manual.match(info.fileName());
        if(!match.hasMatch() || PackFiles::redirected(info) || info.size()<=0) continue;
        const auto date=QDateTime::fromString(match.captured(1)+"Z","yyyyMMdd-HHmmss-zzzt");
        if(!date.isValid()) continue;
        const auto hash=ServerRestore::receipt(home.path(),profile,info.fileName());
        items.append(QVariantMap{{"name",info.fileName()},{"created",date.toUTC()},{"bytes",info.size()},
                                 {"sha256",hash},{"restorable",!hash.isEmpty()}});
    }
    std::sort(items.begin(),items.end(),[](const auto &a,const auto &b){
        return a.toMap().value("name").toString()>b.toMap().value("name").toString();
    });
    return {{"ok",true},{"items",items}};
}
QVariantMap VanillaServerControl::serverBackup() const {
    const auto &b=backup_;
    auto out=b.last;
    out["busy"]=bool(b.task);
    out["liveAvailable"]=bool(b.capture) && supportsPlayers() && !runtime_.playerRun().isEmpty();
    if(b.task) {
        out["phase"]=b.task->verifying.load()?QStringLiteral("verify"):b.phase;
        out["expected"]=b.task->expected.load();
        out["copied"]=b.task->copied.load();
        out["cancelling"]=b.task->cancelled();
    }
    return out;
}
bool VanillaServerControl::setSnapshotSource(ServerBackup::Capture source) {
    if(busy() || running()) return false;
    backup_.capture=std::move(source);
    emit backupChanged();
    return true;
}
void VanillaServerControl::setupBackup() {
    auto &b=backup_;
    b.tick.setInterval(100);
    connect(&b.tick,&QTimer::timeout,this,&VanillaServerControl::backupTick);
    connect(&b.worker,&QFutureWatcher<ServerBackup::Result>::finished,this,&VanillaServerControl::backupWorkerDone);
    connect(&runtime_,&ServerRuntime::playerLine,this,&VanillaServerControl::backupReply);
    connect(&runtime_,&ServerRuntime::readyChanged,this,&VanillaServerControl::backupChanged);
    connect(&runtime_,&ServerRuntime::finished,this,[this]{
        if(backup_.task && !backup_.run.isEmpty()) backupTick();
    });
}
bool VanillaServerControl::startServerBackup(const QString &profile,const QString &run) {
    auto &b=backup_;
    if(busy() || players_.poll.isActive()) return report(tr("Дождись завершения текущей операции."));
    if(!installed() || profile!=selected_ || profile.isEmpty() || running()!=!run.isEmpty() ||
       run!=runtime_.playerRun() || !correctRoot(dir_,metadata_))
        return report(tr("Сервер или запуск изменился. Выбери профиль заново."));
    if(!run.isEmpty() && (!supportsPlayers() || !b.capture))
        return report(tr("Безопасный снимок работающего сервера недоступен. Останови сервер для создания копии."));
    if(run.isEmpty()) {
        const auto path=QDir(dir_).filePath(".wither-server.lock");
        auto lock=std::make_unique<QLockFile>(path);
        lock->setStaleLockTime(0);
        if(PackFiles::redirected(QFileInfo(path)) || !lock->tryLock(0))
            return report(tr("Сервер запущен или его папка заблокирована."));
        if(ServerRestore::pending(root_,profile)) return report(tr("Восстановление сервера не завершено."));
        b.lock=std::move(lock);
    }
    const auto base=QDir(root_).filePath("server-backups"),home=backupFolder(root_,profile);
    for(const auto &folder:{base,home}) {
        if(PackFiles::redirected(QFileInfo(folder)) || !QDir().mkpath(folder) || !PackFiles::plainDirectoryTree(folder)) {
            b.lock.reset();return report(tr("Не удалось открыть папку резервных копий."));
        }
    }
    b.profile=profile;b.run=run;b.name=newName();b.failure.clear();b.restore=false;b.attempts=0;
    b.task=std::make_shared<ContentTransfer>();
    b.last={{"profile",profile},{"run",run},{"state","working"}};
    b.tick.start();
    if(run.isEmpty()) archiveBackup();
    else {
        if(!sendBackupCommand(SaveOff,"disable")) {
            finishBackup("failed",tr("Не удалось передать save-off текущему процессу."));return false;
        }
        b.restore=true;
    }
    emit playerAccessChanged();emit backupChanged();emit changed();
    return true;
}
bool VanillaServerControl::cancelServerBackup() {
    if(!backup_.task || !backup_.task->cancel()) return false;
    emit backupChanged();
    return true;
}
bool VanillaServerControl::sendBackupCommand(PlayerAdmin::Command cmd,const QString &phase) {
    auto &b=backup_;
    if(b.profile!=selected_ || b.run.isEmpty() || !runtime_.writePlayerCommand(b.run,dir_,cmd,{})) return false;
    b.phase=phase;b.clock.start();
    return true;
}
void VanillaServerControl::resumeSaving(const QString &problem) {
    auto &b=backup_;
    if(!problem.isEmpty()) b.failure=problem;
    if(++b.attempts<=2) {
        if(!sendBackupCommand(SaveOn,"resume")) {b.phase="retry";b.clock.start();}
        return;
    }
    finishBackup("resume-error",tr("Не удалось подтвердить автосохранение. Проверь консоль и при необходимости выполни save-on."));
}
void VanillaServerControl::backupTick() {
    auto &b=backup_;
    if(!b.task) return;
    if(!b.run.isEmpty() && (runtime_.playerRun()!=b.run || selected_!=b.profile)) {
        b.task->cancel();
        if(b.phase!="capture" && b.phase!="archive")
            finishBackup("interrupted",tr("Сервер завершил работу. Копия не создана."));
        return;
    }
    if(b.phase=="disable" && b.clock.elapsed()>=8000) resumeSaving(tr("Сервер не подтвердил save-off."));
    else if(b.phase=="flush" && (b.task->cancelled() || b.clock.elapsed()>=45000))
        resumeSaving(tr("Сохранение мира не подтверждено."));
    else if((b.phase=="retry" && b.clock.elapsed()>=250) || (b.phase=="resume" && b.clock.elapsed()>=8000)) resumeSaving();
    emit backupChanged();
}
void VanillaServerControl::backupReply(const QString &line,bool afterWrite) {
    auto &b=backup_;
    if(!b.task || b.run.isEmpty() || !afterWrite || b.run!=runtime_.playerRun() || b.profile!=selected_) return;
    static const QRegularExpression frame(R"(\A\[[0-9]{2}:[0-9]{2}:[0-9]{2}\] \[Server thread/(INFO|WARN|ERROR)\]: (.+)\z)");
    const auto match=frame.match(line);
    if(!match.hasMatch()) return;
    const auto message=match.captured(2);
    if(b.phase=="flush" && (message.startsWith("Failed to save") || message.startsWith("Couldn't save"))) {
        resumeSaving(tr("Minecraft сообщил об ошибке сохранения."));return;
    }
    if(match.captured(1)!="INFO") return;
    if(b.phase=="disable") {
        if(message=="Saving is already turned off") {
            b.restore=false;
            finishBackup("already-disabled",tr("Автосохранение было отключено до запроса. Настройка оставлена без изменений."));
        } else if(message=="Automatic saving is now disabled" || message=="Turned off world auto-saving") {
            if(b.task->cancelled() || !sendBackupCommand(Flush,"flush")) resumeSaving(tr("Сохранение мира прервано."));
        }
    } else if(b.phase=="flush" && (message=="Saved the game" || message=="Saved the world")) {
        if(b.task->cancelled()) {resumeSaving();return;}
        b.phase="capture";
        b.worker.setFuture(QtConcurrent::run([capture=b.capture,source=dir_,task=b.task]{
            ServerBackup::Result result;
            try {result.snapshot=capture(source,*task);}
            catch(...) {result.error=QStringLiteral("Ошибка создания снимка.");}
            const auto &root=result.snapshot.root;
            const auto view=QFileInfo(root).canonicalFilePath()+"/";
            const auto live=QFileInfo(source).canonicalFilePath()+"/";
            if(!result.snapshot.lease || !QDir::isAbsolutePath(root) || !PackFiles::plainDirectoryTree(root) ||
               view.startsWith(live,Qt::CaseInsensitive) || live.startsWith(view,Qt::CaseInsensitive))
                result.error=QStringLiteral("Изолированный снимок сервера недоступен.");
            return result;
        }));
    } else if(b.phase=="resume" && (message=="Automatic saving is now enabled" ||
              message=="Turned on world auto-saving" || message=="Saving is already turned on")) {
        b.restore=false;
        if(b.task->cancelled()) finishBackup("cancelled",tr("Копирование отменено. Автосохранение включено."));
        else if(!b.failure.isEmpty()) finishBackup("failed",b.failure);
        else archiveBackup();
    }
}
void VanillaServerControl::archiveBackup() {
    auto &b=backup_;
    b.phase="archive";
    const auto source=b.run.isEmpty()?dir_:b.snapshot.root;
    b.worker.setFuture(QtConcurrent::run([source,home=backupFolder(root_,b.profile),metadata=metadata_,task=b.task]{
        try {return archive(source,home,metadata,*task);}
        catch(...) {return ServerBackup::Result{QStringLiteral("Ошибка создания ZIP сервера.")};}
    }));
}
void VanillaServerControl::backupWorkerDone() {
    auto &b=backup_;
    auto result=b.worker.future().takeResult();
    if(!b.task) return;
    if(b.profile!=selected_ || runtime_.playerRun()!=b.run || (b.run.isEmpty() && running())) {
        finishBackup("interrupted",tr("Запуск изменился. Копия не создана."));return;
    }
    if(b.phase=="capture") {
        b.snapshot=std::move(result.snapshot);
        resumeSaving(result.error);
        return;
    }
    if(b.task->cancelled()) {finishBackup("cancelled",tr("Копирование отменено."));return;}
    if(!result.error.isEmpty()) {finishBackup("failed",result.error);return;}
    const auto home=backupFolder(root_,b.profile);
    const auto dest=QDir(home).filePath(b.name);
    const QFileInfo tmp(result.stage->filePath("server.zip"));
    if(!correctRoot(dir_,metadata_) || !PackFiles::plainDirectoryTree(tmp.absolutePath()) ||
       PackFiles::redirected(tmp) || !tmp.isFile() || result.size!=tmp.size() || result.modified!=tmp.lastModified() ||
       !b.task->beginCommit() || !ServerRestore::seal(home,b.profile,b.name,result.hash) ||
       !PackFiles::publishNewLocalFile(tmp.absoluteFilePath(),dest)) {
        finishBackup("failed",tr("Не удалось завершить копирование. Предыдущие копии не изменены."));return;
    }
    b.last["path"]=dest;b.last["sha256"]=result.hash;b.last["bytes"]=result.size;
    finishBackup("complete",tr("Резервная копия сервера создана и проверена."));
}
void VanillaServerControl::finishBackup(const QString &code,const QString &message) {
    auto &b=backup_;
    b.tick.stop();
    b.last["state"]=code;b.last["message"]=message;
    b.restore=false;
    b.snapshot={};b.lock.reset();b.task.reset();
    notice_=message;
    emit playerAccessChanged();emit backupChanged();emit changed();
}
