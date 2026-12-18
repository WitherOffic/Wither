#include "pendingpackerase.h"
#include <QTimer>
#include <QEventLoop>
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QProcess>
#include <cstdlib>
#include <thread>
#include <cstdio>
static const auto rw=FILE_SHARE_READ|FILE_SHARE_WRITE;
static HANDLE lock(const QString &p,DWORD share){return CreateFileW(QDir::toNativeSeparators(p).toStdWString().c_str(),GENERIC_READ,share,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);}
static bool put(QString p,QByteArray bytes){QFile f(p);return QDir().mkpath(QFileInfo(p).absolutePath())&&f.open(QIODevice::WriteOnly)&&f.write(bytes)==bytes.size();}
static QByteArray get(QString p){QFile f(p);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};}
#define CHECK(x) if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);return 1;}
int main(int argc,char **argv){
 QCoreApplication app(argc,argv);
 if(argc==3 && QByteArray(argv[1])=="--crash-stage"){
  const auto pending=QString::fromLocal8Bit(argv[2]);
  QElapsedTimer retry;
  if(!StagedPackErase::exactEntry(pending,pending+"/item-0/game/removed.txt",false,retry).complete)return 8;
  std::_Exit(86);
 }
 QTemporaryDir t(QDir(QDir::tempPath()).filePath("wither-erase-test-XXXXXX"));
 CHECK(t.isValid());
 auto root=t.path(), stage=t.filePath(".wither-delete-new"), game=stage+"/item-0/game",
      receipt=stage+"/delete-receipt.json", old=t.filePath(".wither-delete-old/item-0/game/native.dll"),
      reimport=t.filePath("SkypixelByWither/game/native.dll"), file=game+"/native.dll";
 const auto interrupted=t.filePath(".wither-delete-interrupted");
 CHECK(put(interrupted+"/delete-receipt.json","interrupted receipt") &&
       put(interrupted+"/item-0/game/removed.txt","previous item") &&
       put(interrupted+"/item-0/game/survivor.txt","previous pending"));
 QProcess child;
 child.start(QCoreApplication::applicationFilePath(),QStringList{"--crash-stage",interrupted});
 CHECK(child.waitForFinished(8000) && child.exitCode()==86 &&
       !QFileInfo::exists(interrupted+"/item-0/game/removed.txt"));
 CHECK(put(receipt,"new receipt")&&put(old,"old stage")&&put(reimport,"reimport")&&put(file,"original"));
 CHECK(put(game+"/sub/item","different staged leaf"));
 auto guarded=[&]{return get(interrupted+"/delete-receipt.json")=="interrupted receipt"&&get(interrupted+"/item-0/game/survivor.txt")=="previous pending"&&get(receipt)=="new receipt"&&get(old)=="old stage"&&get(reimport)=="reimport";};
 {
  QElapsedTimer retry;
  CHECK(!StagedPackErase::exactEntry(stage,reimport,false,retry).complete && guarded());
  CHECK(!StagedPackErase::exactEntry(stage,stage+"/item-0/game",true,retry).complete && guarded());
 }
 {
  auto h=lock(file,rw);
  CHECK(h!=INVALID_HANDLE_VALUE);
  std::jthread release([&]{std::this_thread::sleep_for(std::chrono::milliseconds(240));CloseHandle(h);});
  QElapsedTimer retry;
  auto r=StagedPackErase::exactEntry(stage,file,false,retry);
  release.join();
  CHECK(r.complete && r.changed && retry.elapsed()>=170 && !QFileInfo::exists(file) && guarded());
  CHECK(StagedPackErase::exactEntry(stage,game+"/sub/item",false,retry).complete);
  CHECK(StagedPackErase::exactEntry(stage,game+"/sub",true,retry).complete);
  CHECK(StagedPackErase::exactEntry(stage,game,true,retry).complete);
  puts("PASS transient error 32 retried; every exact authorized leaf and now-empty directory disappeared");
 }
 CHECK(put(file,"locked later"));
 {
  auto h=lock(file,rw);
  CHECK(h!=INVALID_HANDLE_VALUE);
  QElapsedTimer retry;
  auto r=StagedPackErase::exactEntry(stage,file,false,retry);
  CHECK(r.systemError==32 && !r.complete && !r.changed && retry.elapsed()>=1100 && retry.elapsed()<2500 && get(file)=="locked later" && guarded());
  CloseHandle(h);
  puts("PASS persistent sharing error returns Windows 32 within budget without changing anything");
 }
 {
  CHECK(SetFileAttributesW(QDir::toNativeSeparators(file).toStdWString().c_str(),FILE_ATTRIBUTE_READONLY));
  QElapsedTimer retry;
  auto r=StagedPackErase::exactEntry(stage,file,false,retry);
  CHECK(r.systemError==5 && !r.complete && !r.changed && !retry.isValid() && get(file)=="locked later" && guarded());
  CHECK(SetFileAttributesW(QDir::toNativeSeparators(file).toStdWString().c_str(),FILE_ATTRIBUTE_NORMAL));
  puts("PASS permanent access-denied error 5 does not retry and leaves exact bytes and receipt");
 }
 {
  auto h=lock(file,rw|FILE_SHARE_DELETE);
  CHECK(h!=INVALID_HANDLE_VALUE);
  QElapsedTimer retry;
  auto r=StagedPackErase::exactEntry(stage,file,false,retry);
  CHECK(!r.complete && r.changed && guarded());
  CloseHandle(h);
  CHECK(!QFileInfo::exists(file));
  puts("PASS an authorized deletion still pending handle close is not reported as complete");
 }
 CHECK(guarded());
 for(bool replace:{false,true}) {
   const auto dir=t.filePath(replace?".wither-delete-replace":".wither-delete-auto");
   const auto leaf=dir+"/item-0/pending.dll", note=dir+"/delete-receipt.json";
   CHECK(put(leaf,"authorized") && put(note,"new valid receipt"));
   StagedPackErase::Pending pending;
   pending.stage=dir; pending.receipt=note; pending.receiptBytes="new valid receipt";
   for(const auto &p:{leaf,QFileInfo(leaf).absolutePath(),note,dir}){
     const bool d=QFileInfo(p).isDir(); const auto id=StagedPackErase::capture(p,d);
     CHECK(id.has_value());pending.entries.append({p,d,*id});
   }
   auto h=lock(leaf,rw); CHECK(h!=INVALID_HANDLE_VALUE);
   ContentTransfer initial;
   auto r=pending.run(initial);
   CHECK(r.systemError==32 && !r.complete && pending.next==0 && get(leaf)=="authorized");
   pending.autoEligible=true; CHECK(pending.autoDelay()==1500);
   if(replace){
     CloseHandle(h);
     CHECK(QFile::rename(leaf,dir+"/saved-original") && put(leaf,"replacement"));
     ContentTransfer meter;
     const auto refused=pending.run(meter);
     CHECK(!refused.complete && !refused.changed && refused.systemError==0 &&
           get(leaf)=="replacement" && get(dir+"/saved-original")=="authorized" && get(note)=="new valid receipt");
   } else {
     std::jthread release([&]{std::this_thread::sleep_for(std::chrono::milliseconds(180));CloseHandle(h);});
     QEventLoop loop;
     QTimer::singleShot(pending.autoDelay(),&loop,[&]{
       ++pending.autoAttempts;
       ContentTransfer meter; r=pending.run(meter); loop.quit();
     });
     loop.exec(); release.join();
     CHECK(r.complete && !QFileInfo::exists(dir) && !QFileInfo::exists(note) && guarded());
   }
 }
 puts("PASS automatic timer completes exact locked removal after initial budget; same-name replacement refused");
 puts("PASS interrupted other process leaves old receipt/residue; same-name reimport and foreign entries preserved");
 return 0;
}
