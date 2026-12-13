#pragma once
#include "../src/packsharezip.h"
namespace RestoreChecks {
const QString id="local-vanilla-server";
inline int child(const QStringList &args) {
    if(args.size()!=5 || readFile(QDir(args.at(2)).filePath("restore-test.marker"))!="restore test") return 3;
    VanillaServerControl ctl(args.at(2),nullptr,{},{});
    if(!ctl.startServerRestore(id,args.at(3),args.at(4))) return 4;
    if(!waitFor([&]{return !ctl.busy();})) return 5;
    return 6; // The requested test-only exit point should have stopped this child.
}
#define RESTORE_CHECK(expr) do { if(!(expr)) {qWarning()<<"restore failed"<<__LINE__<<#expr<<ctl.notice()<<ctl.serverRestore();return 1;} } while(false)
// A regular stored ZIP from the legacy format, including old lock files.
inline QByteArray legacyZip(const QMap<QByteArray,QByteArray> &files) {
    QByteArray zip,central;
    for(auto it=files.cbegin();it!=files.cend();++it) {
        const auto &bytes=it.value();
        const auto crc=crc32(0,reinterpret_cast<const Bytef *>(bytes.constData()),uInt(bytes.size()));
        const PackShareZip::Item entry{it.key(),quint32(zip.size()),quint32(bytes.size()),quint32(crc)};
        zip+=PackShareZip::local(entry)+bytes;
        central+=PackShareZip::central(entry);
    }
    const auto offset=zip.size();
    zip+=central;
    PackShareZip::put32(zip,0x06054b50);
    PackShareZip::put16(zip,0);PackShareZip::put16(zip,0);
    PackShareZip::put16(zip,quint16(files.size()));PackShareZip::put16(zip,quint16(files.size()));
    PackShareZip::put32(zip,quint32(central.size()));PackShareZip::put32(zip,quint32(offset));
    PackShareZip::put16(zip,0);
    return zip;
}
inline int run(const QTemporaryDir &tmp) {
    const auto root=tmp.path(),src=tmp.filePath(id)+"/",home=tmp.filePath("server-backups/"+id)+"/";
    const auto journal=tmp.filePath(".wither-restore-"+id+".json");
    const auto level=src+"world/level.dat",config=src+"server.properties";
    const QByteArray jar="test jar",props="server-ip=127.0.0.1\nenable-status=false\n";
    const auto sha=QString::fromLatin1(QCryptographicHash::hash(jar,QCryptographicHash::Sha1).toHex());
    const auto meta=QJsonDocument(QJsonObject{{"id","1.20.1"},{"javaVersion",QJsonObject{{"majorVersion",17}}},
        {"downloads",QJsonObject{{"server",QJsonObject{{"size",jar.size()},{"sha1",sha}}}}}}).toJson();
    if(!QDir().mkpath(src+"world/empty") || !writeFile(src+"version.json",meta) || !writeFile(config,props) ||
       !writeFile(src+"world/empty/SESSION.LOCK","old runtime lock") ||
       !writeFile(src+"server.jar",jar) || !writeFile(level,"saved") || !writeFile(src+"eula.txt","eula=true\n") ||
       !writeFile(tmp.filePath("restore-test.marker"),"restore test") || !writeFile(src+"backup.fixture","ok")) return 2;
    VanillaServerControl ctl(root,nullptr,{},{});
    auto backup=[&]{return ctl.startServerBackup(id,{}) && waitFor([&]{return !ctl.busy();}) &&
        ctl.serverBackup()["state"]=="complete";};
    auto done=[&](QString result){return waitFor([&]{return !ctl.busy();}) && ctl.serverRestore()["state"]==result;};
    auto history=[&]{return ctl.serverRestoreHistory(id)["items"].toList();};
    RESTORE_CHECK(backup() && history().isEmpty());
    const auto row=ctl.serverBackups(id)["items"].toList().first().toMap();
    const auto name=row["name"].toString(),hash=row["sha256"].toString();
    const auto zip=home+name;
    const auto original=readFile(zip),receipt=readFile(zip+".sha256");
    auto restore=[&]{return ctl.startServerRestore(id,name,hash);};
    RESTORE_CHECK(row["restorable"].toBool() && hash==ctl.serverBackup()["sha256"] && hash.size()==64);
    RESTORE_CHECK(ctl.start(false) && waitFor([&]{return ctl.ready();}) && !restore() &&
                  ctl.stop() && waitFor([&]{return !ctl.running();}));
    RESTORE_CHECK(writeFile(level,"current") && writeFile(src+"current.txt","keep") && QFile::remove(src+"eula.txt"));
    RESTORE_CHECK(!ctl.startServerRestore("another",name,hash) && !ctl.startServerRestore(id,"../"+name,hash) &&
                  !ctl.startServerRestore(id,name,QString(64,'0')));
    RESTORE_CHECK(writeFile(zip+".sha256","invalid") && !restore() &&
                  !ctl.serverBackups(id)["items"].toList().first().toMap()["restorable"].toBool() &&
                  writeFile(zip+".sha256",receipt));
    QLockFile lock(src+".wither-server.lock");
    RESTORE_CHECK(lock.tryLock(0) && restore() && done("failed") && readFile(level)=="current");
    lock.unlock();
    RESTORE_CHECK(restore() && !restore() && !ctl.startServerBackup(id,{}) && !ctl.start(false) && !ctl.selectProfile(id) &&
                  ctl.cancelServerRestore() && done("cancelled") && readFile(level)=="current" && history().isEmpty());
    RESTORE_CHECK(writeFile(zip,original+"tampered") && restore() && done("failed") && readFile(level)=="current");
    // Even a matching local checksum must not let a traversal entry through the ZIP parser.
    auto unsafe=original;
    unsafe.replace("world/level.dat","../escape12.dat");
    const auto unsafeHash=QString::fromLatin1(QCryptographicHash::hash(unsafe,QCryptographicHash::Sha256).toHex());
    RESTORE_CHECK(unsafe!=original && unsafe.size()==original.size() && writeFile(zip,unsafe) &&
        writeFile(zip+".sha256",(unsafeHash+"  "+id+"/"+name+"\n").toUtf8()) &&
        ctl.startServerRestore(id,name,unsafeHash) && done("failed") && !QFileInfo::exists(home+"escape12.dat"));
    RESTORE_CHECK(writeFile(zip,original) && writeFile(zip+".sha256",receipt));
    RESTORE_CHECK(writeFile(src+"server.jar","broken") && backup());
    const auto bad=ctl.serverBackup();
    RESTORE_CHECK(writeFile(src+"server.jar",jar) &&
        ctl.startServerRestore(id,QFileInfo(bad["path"].toString()).fileName(),bad["sha256"].toString()) && done("failed"));
    RESTORE_CHECK(writeFile(config,"server-ip=0.0.0.0\n") && backup());
    const auto net=ctl.serverBackup();
    RESTORE_CHECK(writeFile(config,props) &&
        ctl.startServerRestore(id,QFileInfo(net["path"].toString()).fileName(),net["sha256"].toString()) && done("failed"));
    RESTORE_CHECK(history().isEmpty() && readFile(level)=="current" && readFile(config)==props);
    qputenv("WITHER_TEST_RESTORE_EXIT","rollback");
    RESTORE_CHECK(restore() && done("failed") && readFile(level)=="current" && !QFileInfo::exists(journal));
    qunsetenv("WITHER_TEST_RESTORE_EXIT");
    RESTORE_CHECK(restore() && done("complete") && readFile(level)=="saved" && !ctl.accepted() &&
                  !QFileInfo::exists(src+"eula.txt") && !QFileInfo::exists(src+"current.txt") &&
                  QDir(src+"world/empty").exists() && !QFileInfo::exists(src+"world/empty/SESSION.LOCK") && readFile(zip)==original && history().size()==1);
    const auto prior=history().first().toMap();
    const auto previous=prior["name"].toString(),priorHash=prior["sha256"].toString();
    auto rollback=[&]{return ctl.startServerRestore(id,previous,priorHash);};
    RESTORE_CHECK(prior["restorable"].toBool() && readFile(home+previous+"/current.txt")=="keep" &&
                  writeFile(home+previous+"/current.txt","altered") && rollback() && done("failed") && readFile(level)=="saved");
    RESTORE_CHECK(writeFile(home+previous+"/current.txt","keep") && writeFile(src+"eula.txt","eula=false\n") &&
                  rollback() && done("complete") && readFile(level)=="current" && readFile(src+"current.txt")=="keep" &&
                  readFile(src+"eula.txt")=="eula=false\n" && history().size()==2);
    auto crash=[&](QString point,int exit){
        QProcess child;
        auto env=QProcessEnvironment::systemEnvironment();
        env.insert("WITHER_TEST_RESTORE_EXIT",point);
        child.setProcessEnvironment(env);
        child.start(QCoreApplication::applicationFilePath(),{"--restore-child",root,name,hash});
        if(!child.waitForFinished(12000) || child.exitCode()!=exit) {
            qWarning()<<"child"<<child.exitCode()<<child.readAllStandardError();return false;
        }
        return QFileInfo::exists(journal);
    };
    RESTORE_CHECK(crash("previous",71) && !QFileInfo::exists(level));
    {
        VanillaServerControl recovered(root,nullptr,{},{});
        RESTORE_CHECK(recovered.installed() && recovered.serverRestore()["state"]=="recovered" &&
                      readFile(level)=="current" && !QFileInfo::exists(journal));
    }
    RESTORE_CHECK(crash("active",72) && readFile(level)=="saved");
    {
        VanillaServerControl recovered(root,nullptr,{},{});
        RESTORE_CHECK(recovered.installed() && recovered.serverRestore()["state"]=="recovered" &&
                      readFile(level)=="saved" && !QFileInfo::exists(journal) && history().size()==3);
    }
    const auto legacyName=QStringLiteral("backup-20000101-000000-000-12345678901234567890123456789012-manual.zip");
    const auto legacy=legacyZip({{"version.json",meta},{"server.properties",props},{"server.jar",jar},
        {"world/level.dat","saved"},{"world/SESSION.LOCK","old Minecraft lock"},
        {".WITHER-SERVER.LOCK","old launcher lock"}});
    const auto legacyHash=QString::fromLatin1(QCryptographicHash::hash(legacy,QCryptographicHash::Sha256).toHex());
    RESTORE_CHECK(writeFile(home+legacyName,legacy) && ServerRestore::seal(home,id,legacyName,legacyHash) &&
                  ctl.startServerRestore(id,legacyName,legacyHash) && done("complete") && readFile(level)=="saved" &&
                  !QFileInfo::exists(src+"world/SESSION.LOCK") && !QFileInfo::exists(src+".WITHER-SERVER.LOCK"));
    RESTORE_CHECK(writeFile(journal,"{\"previous\":\"../outside\"}"));
    VanillaServerControl blocked(root,nullptr,{},{});
    RESTORE_CHECK(!blocked.installed() && blocked.serverRestore()["state"]=="blocked" && !restore() &&
                  !ctl.start(false) && !ctl.startServerBackup(id,{}) && QFileInfo::exists(journal) &&
                  readFile(level)=="saved" && readFile(zip)==original);
    return 0;
}
#undef RESTORE_CHECK
}
