#include "../src/macappabi.h"
int main() {
    using namespace MacAppAbi;
    if(useArm("x86_64",true,true,true) || !translatedIntel("x86_64",true,true) ||
       !useArm("arm64",true,true,false) || useArm("x86_64",true,false,false)) return 1;
    if(javaArchFlag(true,"x86_64",true)!="-x86_64" || javaArchFlag(true,"arm64",false)!="-arm64" ||
       !javaArchFlag(true,"x86_64",false).isEmpty() || !javaArchFlag(false,"x86_64",true).isEmpty()) return 2;
    if(splitRuntimeKey("v","b","Modrinth","osx","x86_64",true)!="v|b|osx|x86_64" ||
       splitRuntimeKey("v","b","Modrinth","osx","arm64",false)!="v|b" ||
       splitRuntimeKey("v","b","Modrinth","osx","x86_64",false)!="v|b" ||
       splitRuntimeKey("v","b","Wither","osx","arm64",false)!="v|b|osx|arm64") return 3;
}