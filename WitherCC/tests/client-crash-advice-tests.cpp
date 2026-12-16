#include "../src/clientjournal.h"
#include <QTemporaryDir>
using ClientCrashAdvice::Kind;
int main() {
    using ClientCrashAdvice::classify;
    if(classify("java.lang.OutOfMemoryError: Java heap space")!=Kind::Heap) return 1;
    if(classify("# Native memory allocation (malloc) failed")!=Kind::NativeMemory) return 2;
    if(classify("java.lang.module.ResolutionException: Modules a and b export package x")!=Kind::Modules) return 3;
    if(classify("[main/ERROR] Missing or unsupported mandatory dependencies:")!=Kind::Dependencies) return 4;
    if(classify("java.lang.IllegalStateException: GLFW error 65542")!=Kind::Graphics) return 5;
    if(classify("[Render thread/INFO]: [CHAT] java.lang.OutOfMemoryError: Java heap space")!=Kind::None) return 6;
    if(classify("[main/DEBUG]: GLFW error dispatch initialized")!=Kind::None) return 7;
    if(classify("[main/WARN]: resolutionexception; export package probe")!=Kind::None) return 8;
    if(ClientCrashAdvice::marker(Kind::Modules)!="Wither crash diagnosis: 3") return 9;
    if(ClientCrashAdvice::advice(Kind::None).size()!=0) return 10;
    QTemporaryDir root;
    QDir directory(root.path());
    if(!root.isValid() || !directory.mkdir("wither-journals")) return 11;
    const auto journals=QDir(directory.filePath("wither-journals"));
    ClientJournal fake;
    if(!fake.open(journals,"password")) return 12;
    fake.append(0,"Wither crash diagnosis: 1\n");
    fake.exit(1,true);
    fake.close();
    if(!ClientCrashAdvice::adviceFromJournal(fake.path()).isEmpty()) return 13;
    ClientJournal valid;
    if(!valid.open(journals,"password")) return 14;
    valid.append(1,"java.lang.OutOfMemoryError: Java heap space password\n");
    valid.exit(1,true);
    valid.close();
    QFile stored(valid.path());
    if(ClientCrashAdvice::adviceFromJournal(valid.path()).isEmpty() || !stored.open(QIODevice::ReadOnly) ||
       stored.readAll().contains("password")) return 15;
    ClientJournal ok;
    if(!ok.open(journals,"password")) return 16;
    ok.append(1,"java.lang.OutOfMemoryError: Java heap space\n");
    ok.exit(0,false);
    ok.close();
    if(!ClientCrashAdvice::adviceFromJournal(ok.path()).isEmpty()) return 17;
    return 0;
}