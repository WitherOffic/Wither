#include "../src/ownedrealpackqa.h"
int main() {
    using OwnedRealPackQa::menuFrame;
    if(menuFrame("\"Render thread\" #1\n\tat net.minecraft.class_442.method_25394(class_442.java:243)\n","1.20.1","Fabric").isEmpty()) return 1;
    if(menuFrame("\"Render thread\" #1\n\tat euw.a(SourceFile:243)\n","1.20.1","Vanilla").isEmpty()) return 2;
    if(menuFrame("\"Render thread\" #1\n\tat net.minecraft.client.gui.screens.TitleScreen.m_88315_(TitleScreen.java:268)\n","1.20.1","Forge").isEmpty()) return 3;
    if(menuFrame("\"Render thread\" #1\n\tat fof.a(SourceFile:241)\n","1.21.1","Vanilla").isEmpty()) return 4;
    if(!menuFrame("\"Render thread\" #1\n Sound engine started\n Atlas created\n","1.20.1","Fabric").isEmpty()) return 5;
    if(!menuFrame("\"Worker-Main-1\" #1\n\tat net.minecraft.class_442.method_25394(class_442.java:243)\n","1.20.1","Fabric").isEmpty()) return 6;
    if(!menuFrame("\"Render thread\" #1\n\tat euw.a(SourceFile:88)\n","1.20.1","Vanilla").isEmpty()) return 7;
    if(!menuFrame("\"Render thread\" #1\n\tat fof.a(SourceFile:241)\n","1.20.1","Vanilla").isEmpty()) return 8;
    if(!menuFrame("\"Render thread\" #1\n\tat net.minecraft.class_442.method_25394(class_442.java:243)\n","1.20.1","Vanilla").isEmpty()) return 9;
    if(!menuFrame("\"Render thread\" #1\n\tat net.minecraft.client.gui.screens.TitleScreen.init(TitleScreen.java:243)\n","1.21.1","NeoForge").isEmpty()) return 10;
    return 0;
}