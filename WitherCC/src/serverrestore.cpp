#include "vanillaservercontrol.h"
#include "packsharezip.h"
#include "packreadiness.h"
#include <QtConcurrentRun>
#include <QSaveFile>
#ifdef WITHER_RESTORE_CHECKS
#include <cstdlib>
#endif

namespace ServerRestore {
namespace {
const QRegularExpression stamp(R"(\A[0-9]{8}-[0-9]{6}-[0-9]{3}-[0-9a-f]{32}\z)");
const QRegularExpression digest(R"(\A[0-9a-f]{64}\z)");
const QRegularExpression profilePattern(R"(\Alocal-(?:vanilla-server|server-[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12})\z)");
bool historyName(const QString &name) {
    return name.startsWith("before-restore-") && stamp.match(name.mid(15)).hasMatch();
}
bool zipName(const QString &name) {
    return name.startsWith("backup-") && name.endsWith("-manual.zip") && stamp.match(name.mid(7,name.size()-18)).hasMatch();
}
QString homePath(const QString &root,const QString &id) {return QDir(root).filePath("server-backups/"+id);}
QString journal(const QString &root,const QString &id) {return QDir(root).filePath(".wither-restore-"+id+".json");}
bool exists(const QString &path) {
    const QFileInfo f(path);
    return f.exists() || PackFiles::redirected(f);
}
bool openFile(QFile &f) {
    const QFileInfo path(f);
    return path.isFile() && !PackFiles::redirected(path) && PackFiles::plainDirectoryTree(path.absolutePath()) &&
           f.open(QIODevice::ReadOnly) && PackShareZip::singleServerFile(f);
}
QByteArray readSmall(const QString &path,int max=4096) {
    QFile f(path);
    if(!openFile(f) || f.size()>max) return {};
    const auto data=f.read(max+1);
    return data.size()==f.size() && f.error()==QFileDevice::NoError?data:QByteArray{};
}
bool writeNew(const QString &path,const QByteArray &bytes) {
    const auto parent=QFileInfo(path).absolutePath();
    if(!PackFiles::plainDirectoryTree(parent) || exists(path)) return false;
    QFile temp(QDir(parent).filePath(".writing-"+QUuid::createUuid().toString(QUuid::Id128)));
    if(!temp.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return false;
    const auto cleanup=qScopeGuard([&]{temp.close();QFile::remove(temp.fileName());});
    if(temp.write(bytes)!=bytes.size() || !temp.flush()) return false;
#ifdef Q_OS_WIN
    if(!FlushFileBuffers(reinterpret_cast<HANDLE>(_get_osfhandle(temp.handle())))) return false;
#else
    if(::fsync(temp.handle())!=0) return false;
#endif
    temp.close();
    return PackFiles::publishNewLocalFile(temp.fileName(),path);
}
bool moveFolder(const QString &from,const QString &to) {
    if(!PackFiles::plainDirectoryTree(from) || exists(to) || !PackFiles::plainDirectoryTree(QFileInfo(to).absolutePath())) return false;
#ifdef Q_OS_WIN
    const auto source=PackFiles::win32FilePath(from), target=PackFiles::win32FilePath(to);
    return !source.empty() && !target.empty() && MoveFileExW(source.c_str(),target.c_str(),MOVEFILE_WRITE_THROUGH);
#else
    return QDir().rename(from,to);
#endif
}
bool lock(QLockFile &guard,const QString &path) {
    guard.setStaleLockTime(0);
    return !PackFiles::redirected(QFileInfo(path)) && guard.tryLock(0);
}
QString fileHash(const QString &source,const QString &dest,ContentTransfer &meter) {
    QFile file(source),copy(dest);
    const QFileInfo before(file);
    if(!openFile(file) || (!dest.isEmpty() && (!PackFiles::plainDirectoryTree(QFileInfo(dest).absolutePath()) ||
        !copy.open(QIODevice::WriteOnly|QIODevice::NewOnly)))) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 left=before.size();
    while(left>0) {
        if(meter.cancelled()) return {};
        const auto bytes=file.read(qMin<qint64>(left,256*1024));
        if(bytes.isEmpty() || (copy.isOpen() && copy.write(bytes)!=bytes.size())) return {};
        hash.addData(bytes);left-=bytes.size();meter.copied+=bytes.size();
    }
    const QFileInfo after(source);
    if((copy.isOpen() && !copy.flush()) || !file.atEnd() || file.error()!=QFile::NoError ||
       after.size()!=before.size() || after.lastModified()!=before.lastModified() ||
       PackFiles::redirected(after) || !PackShareZip::singleServerFile(file)) return {};
    return QString::fromLatin1(hash.result().toHex());
}
// Directories, case-sensitive relative names and file digests participate in the history fingerprint.
QString tree(const QString &source,ContentTransfer &meter,const QString &copy={}) {
    QMap<QString,bool> entries;
    QSet<QString> keys;
    qint64 total=0;
    auto scan=[&](auto &&self,const QString &sub,int depth)->bool {
        const auto dir=QDir(source).filePath(sub);
        if(depth>32 || !PackFiles::plainDirectoryTree(dir) || !QFileInfo(dir).isReadable()) return false;
        QDirIterator it(dir,QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System);
        while(it.hasNext()) {
            it.next();
            const auto info=it.fileInfo();
            const auto leaf=info.fileName(),rel=sub.isEmpty()?leaf:sub+"/"+leaf;
            if(meter.cancelled() || PackFiles::redirected(info) || !WorldZip::safeName(leaf) || rel.size()>800) return false;
            if(!depth && leaf==".wither-server.lock" && info.isFile()) continue;
            const auto key=WorldZip::portableKey(rel);
            if(keys.contains(key) || keys.size()>=WorldZip::EntryLimit) return false;
            keys.insert(key);entries.insert(rel,info.isDir());
            if(info.isDir()) {if(!self(self,rel,depth+1)) return false;}
            else if(!info.isFile() || info.size()<0 || info.size()>WorldZip::ByteLimit-total) return false;
            else total+=info.size();
        }
        return true;
    };
    if(!scan(scan,{},0) || !entries.contains("version.json") || entries.value("version.json")) return {};
    meter.expected=total;meter.copied=0;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for(auto i=entries.cbegin();i!=entries.cend();++i) {
        if(meter.cancelled()) return {};
        const auto dest=copy.isEmpty()?QString{}:QDir(copy).filePath(i.key());
        hash.addData(i.key().toUtf8()+'\0');
        if(i.value()) {
            if(!dest.isEmpty() && (!QDir().mkdir(dest) || !PackFiles::plainDirectoryTree(dest))) return {};
            hash.addData(QByteArray("D\n"));
        } else {
            const auto value=fileHash(QDir(source).filePath(i.key()),dest,meter);
            if(value.isEmpty()) return {};
            hash.addData("F"+value.toLatin1()+'\n');
        }
    }
    return QString::fromLatin1(hash.result().toHex());
}
QString unpack(const QString &archive,const QString &target,ContentTransfer &meter) {
    QFile file(archive);
    WorldZip::Layout layout;
    const auto bad=QStringLiteral("Некорректный архив сервера, путь или контрольная сумма ZIP.");
    if(!openFile(file) || !WorldZip::inspect(file,layout,meter,false)) return bad;
    const QStorageInfo disk(target);
    if(!disk.isReady() || disk.bytesAvailable()<layout.payloadBytes+64LL*1024*1024)
        return QStringLiteral("Недостаточно места для распаковки сервера.");
    // Older backups could include lock files with different casing. Verify
    // those entries like any other payload, but never recreate the locks.
    class Discard final : public QIODevice {
        qint64 readData(char *,qint64) override { return -1; }
        qint64 writeData(const char *,qint64 size) override { return size; }
    } discard;
    if(!discard.open(QIODevice::WriteOnly)) return bad;
    qint64 written=0;
    meter.expected=layout.payloadBytes;meter.copied=0;
    for(const auto &item:layout.entries) {
        if(meter.cancelled()) return bad;
        if(PackShareZip::serverRuntimeLock(item.path.section('/',-1),!item.path.contains('/'))) {
            if(item.directory || !WorldZip::extract(file,discard,item,meter,written)) return bad;
            continue;
        }
        const auto child=QDir(target).filePath(item.path);
        const auto dir=item.directory?child:QFileInfo(child).absolutePath();
        if(!QDir().mkpath(dir) || !PackFiles::plainDirectoryTree(dir)) return bad;
        if(item.directory) continue;
        QFile out(child);
        if(!out.open(QIODevice::WriteOnly|QIODevice::NewOnly) || !WorldZip::extractFile(file,out,item,meter,written)) return bad;
    }
    return written==layout.payloadBytes?QString{}:bad;
}
bool compatible(const QString &slot,const QString &stage,const QByteArray &meta,ContentTransfer &meter) {
    const auto local=[&](const QString &file){return QDir(slot).filePath(file);};
    const auto staged=[&](const QString &file){return QDir(stage).filePath(file);};
    if(meta.isEmpty() || readSmall(staged("version.json"),2*1024*1024)!=meta ||
       readSmall(local("version.json"),2*1024*1024)!=meta || !ServerRuntime::localConfiguration(stage)) return false;
    bool vanilla=true;
    for(const auto &name:QStringList{"wither-fabric-server.json","wither-quilt-server.json","wither-forge-server.json",
                                     "wither-neoforge-server.json","wither-paper-server.json","wither-folia-server.json"}) {
        if(!exists(local(name)) && !exists(staged(name))) continue;
        const auto data=readSmall(local(name),1024*1024);
        if(data.isEmpty() || data!=readSmall(staged(name),1024*1024)) return false;
        vanilla=false;
    }
    if(vanilla) {
        const auto jar=QJsonDocument::fromJson(meta).object()["downloads"].toObject()["server"].toObject();
        qint64 budget=256LL*1024*1024;
        if(PackReadiness::check(stage,"server.jar",jar["size"].toInteger(-1),jar["sha1"].toString(),budget,meter)!=PackReadiness::Match)
            return false;
    }
    // A restore must never grant or revoke consent on behalf of the current owner.
    if(exists(staged("eula.txt")) && !QFile::remove(staged("eula.txt"))) return false;
    return !exists(local("eula.txt")) || (QFileInfo(local("eula.txt")).size()<=8192 &&
        !fileHash(local("eula.txt"),staged("eula.txt"),meter).isEmpty());
}
}
bool pending(const QString &root,const QString &profile) {return exists(journal(root,profile));}
bool seal(const QString &home,const QString &profile,const QString &name,const QString &hash) {
    return digest.match(hash).hasMatch() && (zipName(name) || historyName(name)) &&
           writeNew(QDir(home).filePath(name+".sha256"),(hash+"  "+profile+"/"+name+"\n").toUtf8());
}
QString receipt(const QString &home,const QString &profile,const QString &name) {
    if(!zipName(name) && !historyName(name)) return {};
    const auto bytes=readSmall(QDir(home).filePath(name+".sha256"));
    const auto hash=QString::fromLatin1(bytes.left(64));
    if(!digest.match(hash).hasMatch() || bytes!=(hash+"  "+profile+"/"+name+"\n").toUtf8()) return {};
    return hash;
}
namespace {
bool reconcile(const QString &root,const QString &id) {
    const auto path=journal(root,id),home=homePath(root,id),slot=QDir(root).filePath(id);
    const auto data=QJsonDocument::fromJson(readSmall(path)).object();
    const auto prior=data["previous"].toString(),old=data["old"].toString(),next=data["new"].toString();
    const auto temp=data["temp"].toString();
    static const QRegularExpression safeTemp(R"(\A\.restore-[0-9A-Za-z]{6}\z)");
    if(data["profile"]!=id || !historyName(prior) || !digest.match(old).hasMatch() || !digest.match(next).hasMatch() ||
       !safeTemp.match(temp).hasMatch() || receipt(home,id,prior)!=old) return false;
    const auto previous=QDir(home).filePath(prior),stage=QDir(home).filePath(temp+"/content");
    ContentTransfer verify;
    const bool active=exists(slot),before=exists(previous),staged=exists(stage);
    if((!active && !before) || (active && before && staged)) return false;
    if(before && tree(previous,verify)!=old) return false;
    if(active) {
        if(tree(slot,verify)!=(before?next:old)) return false;
    } else if(!moveFolder(previous,slot)) return false;
    // Never recursively delete a path reconstructed from a journal. Quarantine interrupted staging.
    return QFile::remove(path);
}
QVariantMap restore(const QString &root,const QString &id,const QByteArray &meta,const QString &name,
                    const QString &expected,ContentTransfer &meter) {
    const auto fail=[&](QString message)->QVariantMap {
        if(meter.cancelled()) return {{"state","cancelled"},{"message",QStringLiteral("Восстановление отменено.")}};
        return {{"state","failed"},{"message",message}};
    };
    const auto mismatch=QStringLiteral("Источник восстановления изменился или не соответствует выбранному серверу.");
    const auto unavailable=QStringLiteral("Останови сервер и заверши другие операции с профилем.");
    const auto slot=QDir(root).filePath(id),home=homePath(root,id),source=QDir(home).filePath(name);
    if(!profilePattern.match(id).hasMatch() || (!historyName(name) && !zipName(name)) ||
       !PackFiles::plainDirectoryTree(home) || !PackFiles::plainDirectoryTree(slot)) return fail(mismatch);
    const auto launchPath=QDir(root).filePath(".wither-local-servers.lock"),slotPath=QDir(slot).filePath(".wither-server.lock");
    QLockFile launch(launchPath),local(slotPath);
    if(!lock(launch,launchPath) || !lock(local,slotPath) || pending(root,id)) return fail(unavailable);
    if(expected.isEmpty() || receipt(home,id,name)!=expected) return fail(mismatch);
    const auto old=tree(slot,meter);
    if(old.isEmpty()) return fail(QStringLiteral("Рабочую папку нельзя безопасно сохранить в истории."));
    QTemporaryDir tmp(QDir(home).filePath(".restore-XXXXXX"));
    const auto stage=tmp.filePath("content");
    if(!tmp.isValid() || !QDir().mkdir(stage) || !PackFiles::plainDirectoryTree(stage)) return fail(unavailable);
    if(historyName(name)) {
        if(tree(source,meter,stage)!=expected || tree(stage,meter)!=expected) return fail(mismatch);
    } else {
        const auto zip=tmp.filePath("source.zip");
        const auto size=QFileInfo(source).size();
        if(size<=0 || size>WorldZip::FileLimit || QStorageInfo(home).bytesAvailable()<size+64LL*1024*1024)
            return fail(QStringLiteral("Проверь размер ZIP и свободное место."));
        meter.expected=size;meter.copied=0;
        if(fileHash(source,zip,meter)!=expected) return fail(mismatch);
        const auto problem=unpack(zip,stage,meter);
        if(!problem.isEmpty()) return fail(problem);
        if(!QFile::remove(zip)) return fail(unavailable);
    }
    meter.verifying=true;
    if(!compatible(slot,stage,meta,meter)) return fail(mismatch);
    const auto next=tree(stage,meter);
    if(next.isEmpty() || tree(slot,meter)!=old || receipt(home,id,name)!=expected || !meter.beginCommit()) return fail(mismatch);
    const auto prev="before-restore-"+QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-zzz-")+
        QUuid::createUuid().toString(QUuid::Id128);
    const auto previous=QDir(home).filePath(prev),path=journal(root,id);
    const auto record=QJsonDocument(QJsonObject{{"profile",id},{"previous",prev},{"old",old},{"new",next},
                                               {"temp",QFileInfo(tmp.path()).fileName()}}).toJson(QJsonDocument::Compact);
    if(exists(previous) || !seal(home,id,prev,old) || !writeNew(path,record))
        return fail(QStringLiteral("Не удалось записать журнал восстановления."));
    local.unlock();
    const auto repair=QStringLiteral("Не удалось подтвердить замену. Журнал и предыдущие файлы сохранены. Перезапусти Wither.");
    if(!moveFolder(slot,previous)) return fail(reconcile(root,id)?unavailable:repair);
#ifdef WITHER_RESTORE_CHECKS
    if(qEnvironmentVariable("WITHER_TEST_RESTORE_EXIT")=="previous") std::_Exit(71);
    const bool injectFailure=qEnvironmentVariable("WITHER_TEST_RESTORE_EXIT")=="rollback";
#else
    constexpr bool injectFailure=false;
#endif
    if(injectFailure || !moveFolder(stage,slot))
        return fail(reconcile(root,id)?QStringLiteral("Замена не удалась. Прежняя папка возвращена."):repair);
#ifdef WITHER_RESTORE_CHECKS
    if(qEnvironmentVariable("WITHER_TEST_RESTORE_EXIT")=="active") std::_Exit(72);
#endif
    if(!QFile::remove(path)) return fail(repair);
    return {{"state","complete"},{"previous",prev},{"sha256",old},{"message",QStringLiteral("Сервер восстановлен. Прежние файлы сохранены в истории.")}};
}
}
}

using namespace ServerRestore;
void VanillaServerControl::recoverRestores() {
    if(root_.isEmpty() || !PackFiles::plainDirectoryTree(root_)) return;
    const auto records=QDir(root_).entryList({".wither-restore-*.json"},QDir::Files|QDir::System|QDir::Hidden);
    if(records.isEmpty()) return;
    const auto guard=QDir(root_).filePath(".wither-local-servers.lock");
    QLockFile launch(guard);
    if(!lock(launch,guard)) {notice_=tr("Восстановление сервера ещё не завершено.");return;}
    bool blocked=false;
    for(const auto &file:records) {
        const auto id=file.mid(16,file.size()-21);
        if(!profilePattern.match(id).hasMatch() || !reconcile(root_,id)) blocked=true;
    }
    notice_=blocked?tr("Не удалось проверить журнал восстановления. Файлы сохранены, проблемный профиль заблокирован."):
                    tr("Проверено прерванное восстановление сервера.");
    restore_.status={{"state",blocked?"blocked":"recovered"},{"message",notice_}};
}

void VanillaServerControl::setupRestore() {
    restore_.tick.setInterval(150);
    connect(&restore_.tick,&QTimer::timeout,this,&VanillaServerControl::restoreChanged);
    connect(&restore_.worker,&QFutureWatcher<QVariantMap>::finished,this,[this]{
        auto &r=restore_;
        r.tick.stop();
        r.status.insert(r.worker.result());
        const auto id=selected_;
        if(r.status.value("state")=="complete" || pending(root_,id)) {
            runtime_.resetView();
            backup_.last.clear();linkOffer_={};
            refreshProfiles();
            activate(readProfile(id));
            emit backupChanged();
        }
        notice_=r.status.value("message").toString();
        r.task.reset();
        emit restoreChanged();emit changed();
    });
}
QVariantMap VanillaServerControl::serverRestore() const {
    auto out=restore_.status;
    out["busy"]=bool(restore_.task);
    if(const auto &t=restore_.task) {
        out["phase"]=t->phase==ContentTransfer::Committing?"commit":t->verifying.load()?"verify":"prepare";
        out["expected"]=t->expected.load();out["copied"]=t->copied.load();
        out["cancelling"]=t->cancelled();
    }
    return out;
}
bool VanillaServerControl::cancelServerRestore() {
    if(!restore_.task || !restore_.task->cancel()) return false;
    emit restoreChanged();return true;
}
bool VanillaServerControl::startServerRestore(const QString &profile,const QString &name,const QString &sha256) {
    if(busy() || running() || launchLock_ || !installed() || profile!=selected_ || pending(root_,profile))
        return report(tr("Выбери остановленный сервер и заверши остальные операции."));
    if(!digest.match(sha256).hasMatch() || receipt(homePath(root_,profile),profile,name)!=sha256)
        return report(tr("Для этой копии отсутствует или изменилась сохранённая контрольная сумма."));
    auto &r=restore_;
    r.status={{"state","working"},{"profile",profile},{"name",name}};
    r.task=std::make_shared<ContentTransfer>();
    r.tick.start();
    r.worker.setFuture(QtConcurrent::run([root=root_,profile,meta=metadata_,name,sha256,task=r.task]{
        try {return restore(root,profile,meta,name,sha256,*task);}
        catch(...) {return QVariantMap{{"state","failed"},{"message",QStringLiteral("Восстановление прервано. Проверь журнал сервера.")}};}
    }));
    emit restoreChanged();emit changed();return true;
}
QVariantMap VanillaServerControl::serverRestoreHistory(const QString &profile) const {
    if(!installed() || profile!=selected_) return {{"ok",false},{"code","profile"}};
    const auto home=homePath(root_,profile);
    QVariantList items;
    if(!exists(home)) return {{"ok",true},{"items",items}};
    if(!PackFiles::plainDirectoryTree(home) || !QFileInfo(home).isReadable()) return {{"ok",false},{"code","unavailable"}};
    const auto rows=QDir(home).entryInfoList({"before-restore-*"},QDir::Dirs|QDir::NoDotAndDotDot,QDir::Name|QDir::Reversed);
    for(const auto &row:rows) {
        const auto name=row.fileName();
        if(!historyName(name) || PackFiles::redirected(row)) continue;
        const auto hash=receipt(home,profile,name);
        items.append(QVariantMap{{"name",name},{"sha256",hash},{"restorable",!hash.isEmpty()},
            {"created",QDateTime::fromString(name.mid(15,19)+"Z","yyyyMMdd-HHmmss-zzzt").toUTC()}});
    }
    return {{"ok",true},{"items",items}};
}
