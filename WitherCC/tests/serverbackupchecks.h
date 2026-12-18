#pragma once
#include "../src/worldzip.h"
#include <QBuffer>

namespace BackupChecks {
inline int child() {
    auto info=[](const char *line) {
        std::printf("[12:13:14] [Server thread/INFO]: %s\n",line);
        std::fflush(stdout);
    };
    info("Done (0.1s)! For help, type \"help\"");
    char buffer[128];
    while(std::fgets(buffer,sizeof(buffer),stdin)) {
        const auto cmd=QByteArray(buffer).trimmed(),scenario=readFile("backup.fixture");
        QFile trace("stdin.fixture");
        if(!trace.open(QIODevice::WriteOnly|QIODevice::Append) || trace.write(cmd+'\n')!=cmd.size()+1) return 7;
        trace.close();
        if(cmd=="stop") return 0;
        if(cmd=="save-off") {
            if(scenario=="off") info("Saving is already turned off");
            else if(scenario!="no-off") info("Automatic saving is now disabled");
        } else if(cmd=="save-all flush") {
            info("<Alex> Saved the game");
            if(scenario=="exit") return 1;
            if(scenario=="fail") info("Failed to save level");
            else info("Saved the game");
        } else if(cmd=="save-on") {
            if(scenario=="retry" && readFile("stdin.fixture").count("save-on")==1) continue;
            info("Automatic saving is now enabled");
        } else return 8;
    }
    return 9;
}
#define BACKUP_CHECK(expr) do {if(!(expr)) {qWarning()<<"backup failed"<<__LINE__<<#expr<<ctl.notice()<<ctl.serverBackup();return 1;}}while(false)
inline bool verify(const QVariantMap &state,const QByteArray &level) {
    const auto path=state.value("path").toString();
    QFile zip(path);
    if(!zip.open(QIODevice::ReadOnly) || zip.size()!=state.value("bytes").toLongLong() ||
       QCryptographicHash::hash(zip.readAll(),QCryptographicHash::Sha256).toHex()!=state.value("sha256").toByteArray()) return false;
    ContentTransfer t;
    WorldZip::Layout layout;
    if(!WorldZip::inspect(zip,layout,t,false)) return false;
    QMap<QString,QByteArray> files;
    qint64 written=0;
    for(const auto &entry:layout.entries) if(!entry.directory) {
        QBuffer buf;
        if(!buf.open(QIODevice::WriteOnly) || !WorldZip::extract(zip,buf,entry,t,written)) return false;
        files.insert(entry.path,buf.data());
    }
    return files["world/level.dat"]==level && files["world/region/r.0.0.mca"]=="region" &&
        files.contains("version.json") && files.contains("server.properties") &&
        !files.contains(".wither-server.lock") && !files.contains("world/session.lock") &&
        !files.contains("world/region/SESSION.LOCK") &&
        !files.contains("wither-share.json") && !files.contains("wither-files.json");
}
inline int run(const QTemporaryDir &tmp) {
    const QString id="local-vanilla-server",src=tmp.filePath(id)+"/",out=tmp.filePath("server-backups/"+id);
    const QByteArray jar="test jar",props="server-ip=127.0.0.1\nenable-status=false\n";
    const auto sha=QString::fromLatin1(QCryptographicHash::hash(jar,QCryptographicHash::Sha1).toHex());
    const auto meta=QJsonDocument(QJsonObject{{"id","1.20.1"},{"javaVersion",QJsonObject{{"majorVersion",17}}},
        {"downloads",QJsonObject{{"server",QJsonObject{{"size",jar.size()},{"sha1",sha}}}}}}).toJson();
    auto populate=[&](const QString &base,const QByteArray &level){
        return QDir().mkpath(base+"world/region") && writeFile(base+"world/level.dat",level) &&
            writeFile(base+"world/region/r.0.0.mca","region") && writeFile(base+"world/session.lock","lock") &&
            writeFile(base+"world/region/SESSION.LOCK","lock") &&
            writeFile(base+"server.jar",jar) && writeFile(base+"version.json",meta) && writeFile(base+"server.properties",props);
    };
    if(!populate(src,"original") || !writeFile(src+"backup.fixture","ok") || !writeFile(src+"eula.txt","eula=true\n")) return 2;
    VanillaServerControl ctl(tmp.path(),nullptr,{},{});
    auto state=[&]{return ctl.serverBackup();};
    auto session=[&]{return ctl.playerAccess()["run"].toString();};
    auto run=[&]{return ctl.startServerBackup(id,session());};
    auto wait=[&](QString result){return waitFor([&]{return !ctl.busy();},12000) && state()["state"]==result;};
    auto start=[&]{return ctl.start(false) && waitFor([&]{return ctl.ready();});};
    auto stop=[&]{return ctl.stop() && waitFor([&]{return !ctl.running();});};
    auto archives=[&]{return QDir(out).entryList({"*.zip"},QDir::Files);};
    auto trace=[&]{return readFile(src+"stdin.fixture");};
    auto scenario=[&](QByteArray response){
        return writeFile(src+"backup.fixture",response) && writeFile(src+"stdin.fixture","");
    };
    QLockFile lock(src+".wither-server.lock");
    BACKUP_CHECK(ctl.serverBackups(id)["ok"]==true && ctl.serverBackups(id)["items"].toList().isEmpty() &&
                 ctl.serverBackups("wrong")["ok"]==false);
    BACKUP_CHECK(lock.tryLock(0) && !run());
    lock.unlock();
    BACKUP_CHECK(!ctl.startServerBackup("another",{}) && !ctl.startServerBackup(id,"stale") && run());
    BACKUP_CHECK(!run() && !ctl.start(false) && !ctl.selectProfile(id) && wait("complete") && verify(state(),"original"));
    const auto prior=state();
    const auto target=QDir::toNativeSeparators(tmp.filePath("outside.txt")).toStdWString();
    const auto alias=QDir::toNativeSeparators(src+"world/alias.dat").toStdWString();
    BACKUP_CHECK(writeFile(tmp.filePath("outside.txt"),"private") && CreateHardLinkW(alias.c_str(),target.c_str(),nullptr));
    BACKUP_CHECK(run() && wait("failed") && QFile::remove(src+"world/alias.dat") &&
                 readFile(tmp.filePath("outside.txt"))=="private" && verify(prior,"original"));
    BACKUP_CHECK(archives().size()==1 && run() && ctl.cancelServerBackup() && wait("cancelled") && archives().size()==1);
    BACKUP_CHECK(start() && !state()["liveAvailable"].toBool() && !run() && !ctl.startServerBackup(id,{}) &&
                 !QFileInfo::exists(src+"stdin.fixture") && stop());
    std::atomic_int captures=0;
    BACKUP_CHECK(ctl.setSnapshotSource([&](const QString &directory,ContentTransfer &task)->ServerBackup::Snapshot {
        ++captures;
        const auto scenario=readFile(directory+"/backup.fixture");
        if(scenario=="error") throw 1;
        if(scenario=="cancel") {
            for(int i=0;!task.cancelled() && i<300;++i) QThread::msleep(5);
            return {};
        }
        auto lease=std::make_shared<QTemporaryDir>();
        if(scenario=="alias") return {directory,lease};
        if(!lease->isValid() || !populate(lease->path()+"/","snapshot")) return {};
        if(scenario=="bad-meta") writeFile(lease->filePath("version.json"),"{}");
        return {lease->path(),lease};
    }));
    BACKUP_CHECK(scenario("ok") && start() && state()["liveAvailable"].toBool());
    const auto runId=session();
    const QByteArray full="save-off\nsave-all flush\nsave-on\n";
    BACKUP_CHECK(!ctl.startServerBackup(id,"old") && run() && !ctl.stop() && !run() &&
                 ctl.saveRunningWorld(id,runId)["code"]=="busy" && wait("complete"));
    BACKUP_CHECK(trace()==full && captures==1 && verify(state(),"snapshot") && verify(prior,"original") && archives().size()==2);
    BACKUP_CHECK(scenario("off") && run() && wait("already-disabled") && trace()=="save-off\n" && captures==1);
    const bool flushFailed=scenario("fail") && run() && wait("failed");
    if(!flushFailed || trace()!=full || captures!=1)
        qWarning() << "flush failure trace:" << trace() << "expected:" << full << "captures:" << captures.load();
    BACKUP_CHECK(flushFailed && trace()==full && captures==1);
    for(const auto &value:{"error","alias","bad-meta"}) {
        BACKUP_CHECK(scenario(value) && run() && wait("failed") && trace()==full && archives().size()==2);
    }
    BACKUP_CHECK(scenario("cancel") && run() && waitFor([&]{return state()["phase"]=="capture";}) &&
                 ctl.cancelServerBackup() && wait("cancelled") && trace()==full && archives().size()==2);
    BACKUP_CHECK(scenario("no-off") && run() && wait("failed") && trace()=="save-off\nsave-on\n");
    BACKUP_CHECK(scenario("retry") && run() && wait("complete") && trace()==full+"save-on\n" && verify(state(),"snapshot"));
    BACKUP_CHECK(scenario("exit") && run() && wait("interrupted") && !ctl.running() && archives().size()==3);
    BACKUP_CHECK(start() && !ctl.startServerBackup(id,runId) && stop() && verify(prior,"original"));
    VanillaServerControl reopened(tmp.path(),nullptr,{},{});
    const auto listed=reopened.serverBackups(id);
    BACKUP_CHECK(listed["ok"]==true && listed["items"].toList().size()==3 &&
        listed["items"].toList().last().toMap()["name"]==QFileInfo(prior["path"].toString()).fileName());
    BACKUP_CHECK(readFile(src+"world/level.dat")=="original" && readFile(src+"server.properties")==props &&
                 QDir(out).entryList(QDir::Dirs|QDir::Hidden|QDir::NoDotAndDotDot).isEmpty());
    return 0;
}
#undef BACKUP_CHECK
}
