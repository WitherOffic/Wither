#include "packrestore.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <thread>
#include <cstdio>
static bool put(QString p,QByteArray bytes){
 QFile f(p);return QDir().mkpath(QFileInfo(p).absolutePath())&&f.open(QIODevice::WriteOnly)&&f.write(bytes)==bytes.size();
}
static QByteArray get(QString p){QFile f(p);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};}
#define CHECK(x) if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);return 1;}
int main(int argc,char **argv){
 QCoreApplication app(argc,argv);
 QTemporaryDir tmp(QString::fromLocal8Bit(argv[1])+"/seal-XXXXXX");
 CHECK(tmp.isValid());
 QString id="04af5ff0-0d33-4bbb-bdf8-a430846b1d81";
 auto game=tmp.filePath("instances/"+id+"/game");
 auto options=game+"/options.txt", world=game+"/saves/demo/region/r.0.0.mca";
 QByteArray chunk(8*1024*1024,'x');
 CHECK(put(options,"original settings")&&put(world,chunk));
 CHECK(put(game+"/logs/private.log","secret")&&put(game+"/launcher_accounts.json","private"));
 for(int i=0;i<2000;++i) CHECK(put(game+"/config/nested/"+QString::number(i)+".toml",QByteArray(512,'a'+i%26)));
 auto elapsed=[](QElapsedTimer &timer){return (long long)timer.elapsed();};
 QElapsedTimer clock; clock.start();
#ifdef WITHER_PIN_QA
 { PackShareZip::BackupWindowsRead probe; CHECK(probe.begin(game)==PackShareZip::BackupWindowsRead::Ready); }
#endif
 ContentTransfer make;
 auto error=PackBackup::create(tmp.path(),id,QJsonObject{{"Id",id},{"Name","Synthetic"}},make);
 if(!error.isEmpty()) fprintf(stderr,"backup: %s\n",qPrintable(error));
 CHECK(error.isEmpty());
 auto backups=PackBackup::list(tmp.path(),id); CHECK(backups.size()==1);
 auto key=backups[0].toMap().value("key").toString();
 auto point=QDir(PackBackup::location(tmp.path(),id)).filePath(key);
 auto seal=PackBackup::seal(point,id,key);
 CHECK(!seal.isEmpty()); ContentTransfer verify;
 CHECK(PackBackup::verify(tmp.path(),id,key,verify).isEmpty());
 printf("OK production backup sealed and verified in %lld ms\n",elapsed(clock));
 ContentTransfer cancelling; bool stopped=false;
 std::jthread watch([&]{for(int j=0;j<8000;++j){if(cancelling.copied.load()>0){stopped=cancelling.cancel();return;}std::this_thread::sleep_for(std::chrono::milliseconds(1));}});
 const auto cancelled=PackBackup::create(tmp.path(),id,QJsonObject{{"Id",id}},cancelling); watch.join();
 CHECK(stopped && cancelled==PackBackup::cancelled() && PackBackup::list(tmp.path(),id).size()==1);
 CHECK(QDir(PackBackup::location(tmp.path(),id)).entryList({".withercc-backup-*"},QDir::Dirs|QDir::Hidden).isEmpty());
 CHECK(put(options,"changed") && put(game+"/new-sentinel","keep"));
 ContentTransfer cancelRestore; CHECK(cancelRestore.cancel());
 auto bailout=PackRestore::run(tmp.path(),id,key,cancelRestore);
 CHECK(bailout.error==PackBackup::cancelled() && get(options)=="changed" && get(game+"/new-sentinel")=="keep");
 ContentTransfer moving; bool abortClone=false;
 std::jthread stopRestore([&]{for(int j=0;j<8000;++j){
     if(moving.expected.load()>=chunk.size() && moving.copied.load()>0 && moving.copied.load()<moving.expected.load()){
       abortClone=moving.cancel();return;
     }
     std::this_thread::sleep_for(std::chrono::milliseconds(1));
 }});
 auto interrupted=PackRestore::run(tmp.path(),id,key,moving);
 stopRestore.join();
 CHECK(abortClone && interrupted.error==PackBackup::cancelled() && get(options)=="changed" && get(game+"/new-sentinel")=="keep");
 CHECK(QDir(QFileInfo(game).absolutePath()).entryList({".withercc-restore-stage-*","before-restore-*"},QDir::Dirs|QDir::Hidden).isEmpty());
 ContentTransfer restore; clock.restart();
 auto restored=PackRestore::run(tmp.path(),id,key,restore);
 if(!restored.error.isEmpty())fprintf(stderr,"restore: %s\n",qPrintable(restored.error));
 CHECK(restored.error.isEmpty()&&!restored.rescue.isEmpty());
 CHECK(get(options)=="original settings"&&get(world)==chunk&&get(restored.rescue+"/options.txt")=="changed"&&get(restored.rescue+"/new-sentinel")=="keep");
 CHECK(!QFileInfo::exists(game+"/logs/private.log")&&!QFileInfo::exists(game+"/launcher_accounts.json")&&!QFileInfo::exists(game+"/new-sentinel"));
 for(int i=0;i<2000;++i) CHECK(get(game+"/config/nested/"+QString::number(i)+".toml")==QByteArray(512,'a'+i%26));
 printf("OK real PackRestore staged/verified/committed in %lld ms, all bytes restored; previous game rescued; backup midstream/restore mid-extraction/precommit cancellation unchanged\n",elapsed(clock));
 return 0;
}
