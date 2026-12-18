#include "installedmodfixture.h"
static QByteArray nestedJar(const QByteArray &manifest,const QByteArray &nested,const QByteArray &member="META-INF/jars/provider_alias.jar") {
    using namespace PackShareZip;
    QByteArray bytes, directory;
    const auto add=[&](const QByteArray &name,const QByteArray &data) {
        const Item e{name,quint32(bytes.size()),quint32(data.size()),quint32(crc32(0,
             reinterpret_cast<const Bytef *>(data.constData()),data.size()))};
        bytes+=local(e)+data;
        directory+=central(e);
    };
    add("fabric.mod.json",manifest);
    add(member,nested);
    const auto pos=bytes.size();
    bytes+=directory;
    put32(bytes,0x06054b50); put16(bytes,0); put16(bytes,0);
    put16(bytes,2); put16(bytes,2); put32(bytes,directory.size());put32(bytes,pos);put16(bytes,0);
    return bytes;
}
static QByteArray outer(const QByteArray &id,const QByteArray &version,const QByteArray &nested) {
    return nestedJar("{\"schemaVersion\":1,\"id\":\""+id+"\",\"version\":\""+version+
      "\",\"jars\":[{\"file\":\"META-INF/jars/provider_alias.jar\"}]}",nested);
}
static int nestedChecks() {
    const auto provider=[](const QByteArray &version,bool alias) {
        return jar("{\"schemaVersion\":1,\"id\":\"provider_mod\",\"version\":\""+version+"\""+
                   (alias?",\"provides\":[\"provider_alias\"]":"")+"}");
    };
    for(int mode=0;mode<7;++mode) {
        Fixture f;
        CHECK(QFile::remove(f.mods+"/renamed.jar") && QFile::remove(f.mods+"/base.jar") && QFile::remove(f.mods+"/side.jar.disabled"));
        f.installed={}; f.updates={}; f.remote.clear();
        const auto old=outer("selected_mod","1.0.0",provider("1.0.0",true));
        const auto consumer=outer("local_mod","1.0.0",jar(R"({"schemaVersion":1,"id":"local_module","version":"1.0.0","depends":{"provider_alias":"<2.0.0"}})"));
        auto child=provider(mode==1?"2.0.0":"1.1.0",mode!=6);
        if(mode==2) child=jar(R"({"schemaVersion":1,"id":"selected_mod","version":"1.0.0"})");
        if(mode==3) child="bogus archive";
        if(mode==4) child=QByteArray(8*1024*1024+1,'x');
        if(mode==5) for(int x=0;x<5;++x) child=outer("level_"+QByteArray::number(x),"1.0.0",child);
        const auto next=outer("selected_mod","1.0.1",child);
        CHECK(put(f.mods+"/selected.jar",old) && put(f.mods+"/local-only.jar",consumer));
        f.installed[hash(old)]=release(A,a,"selected.jar",{},old);
        f.updates[hash(old)]=release(A,aa,"selected.jar",{},next);
        f.remote.insert(url(A,aa,"selected.jar"),next);
        CHECK(f.plan({A}));
        const auto r=f.run();
        if(mode==0) CHECK(r.ok() && readFile(r.backupPath+"/originals/selected.jar")==old && readFile(f.mods+"/selected.jar")==next);
        else {
            CHECK(r.code=="unidentified" && r.file==((mode==1 || mode==6)?"local-only.jar":"selected.jar") && f.clean());
            CHECK(readFile(f.mods+"/selected.jar")==old);
        }
        CHECK(readFile(f.mods+"/local-only.jar")==consumer);
    }
    std::puts("PASS 7/7 staged nested Fabric: allow, incompatible, duplicate ancestor, malformed, oversized, too deep, undeclared alias");
    return 0;
}
int main(int argc,char **argv) {
 QCoreApplication app(argc,argv);
 CHECK(nestedChecks()==0);
 const auto old=jar(R"({"schemaVersion":1,"id":"provider_mod","version":"1.0.0"})");
 const auto fresh=jar(R"({"schemaVersion":1,"id":"provider_mod","version":"2.0.0"})");
 for(int mode=0;mode<5;++mode){
   Fixture f;
   CHECK(QFile::remove(f.mods+"/renamed.jar") && QFile::remove(f.mods+"/base.jar") && QFile::remove(f.mods+"/side.jar.disabled"));
   f.installed={};f.updates={};f.remote.clear();
   const auto unrelated=mode==1?QByteArray("opaque"):mode==2?jar(R"({"schemaVersion":1,"id":"local_mod","version":"1.0.0","jars":[{"file":"META-INF/jars/nested.jar"}]})"):mode==3?jar(R"({"schemaVersion":1,"id":"local_mod","version":"1.0.0","depends":{"provider_mod":"<2.0.0"}})"):jar(R"({"schemaVersion":1,"id":"local_mod","version":"1.0.0"})");
   CHECK(put(f.mods+"/selected.jar",old) && put(f.mods+"/local-only.jar",unrelated));
   f.installed[hash(old)]=release(A,a,"selected.jar",{},old);
   f.updates[hash(old)]=release(A,aa,"selected.jar",{},fresh);
   f.remote.insert(url(A,aa,"selected.jar"),fresh);
   if(mode==1 || mode==2) {
     CHECK(!f.plan({A}) && f.selection["error"]=="unidentified" && f.selection["detail"]=="local-only.jar" && !f.downloads);
   } else {
     CHECK(f.plan({A}));
     if(mode==4) CHECK(f.task.cancel());
     const auto r=f.run();
     if(mode==0){
       if(!r.ok()) std::fprintf(stderr,"%s: %s\n",qPrintable(r.code),qPrintable(r.file));
       CHECK(r.ok() && r.updated==1 && readFile(r.backupPath+"/originals/selected.jar")==old && readFile(f.mods+"/selected.jar")==fresh);
       f.installed[hash(fresh)]=release(A,aa,"selected.jar",{},fresh);
       ContentTransfer verify; RollbackTicket t;
       const auto rr=reviewRollback(f.scope,r.backupPath,f.metadata,verify,t);
       if(!t) std::fprintf(stderr,"rollback review: %s\n",qPrintable(rr["error"].toString()));
       CHECK(t && rr["verified"].toBool());
       ContentTransfer rollbackMeter;
       CHECK(PackModUpdate::rollback(t,f.scope,rollbackMeter,f.editable).ok());
     } else if(mode==3) CHECK(r.code=="unidentified" && r.file=="local-only.jar" && f.downloads==1 && f.clean());
     else CHECK(r.code=="cancelled" && !f.downloads && f.clean());
   }
   CHECK(readFile(f.mods+"/local-only.jar")==unrelated && readFile(f.mods+"/selected.jar")==old);
 }
 std::puts("PASS 5/5 actual update transaction: update+backup+rollback, opaque, nested, conflict, cancel");
}
