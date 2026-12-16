#pragma once
#include "interfacemotionui.h"
#include "library.h"
namespace CreationSelectorUi {
inline int run(QQuickWindow *window) {
    using namespace InterfaceMotionUi;
    auto find=[&](const char *name){return window->findChild<QObject *>(name);};
    auto activate=[&](const char *name,int i){ auto *o=find(name); return o && QMetaObject::invokeMethod(o,"activated",Q_ARG(int,i)); };
    if(!QMetaObject::invokeMethod(window,"openServerSettings")) return 1;
    auto *entry=find("serverEntryDialog");
    if(!entry || !QMetaObject::invokeMethod(entry,"showMode",Q_ARG(QString,QStringLiteral("create")))) return 2;
    wait(180);
    if(!find("serverCreateMinecraft") || !entry->property("exactSelection").toBool()) return 3;
    if(!activate("serverCreateLoader",4)) return 4; // Fabric in offline test order
    wait(60);
    auto *build=find("serverCreateBuild");
    if(!build || !build->property("enabled").toBool() || entry->property("exactSelection").toBool() ||
       !activate("serverCreateBuild",0) || entry->property("buildVersion").toString().isEmpty() ||
       !entry->property("exactSelection").toBool()) return 5;
    if(!activate("serverCreateMinecraft",1) || !entry->property("buildVersion").toString().isEmpty() ||
       entry->property("exactSelection").toBool()) return 6;
    if(!QMetaObject::invokeMethod(entry,"close")) return 7;
    auto *pack=find("packEntry");
    if(!pack || !QMetaObject::invokeMethod(pack,"showEntry") || !QMetaObject::invokeMethod(pack,"chooseCreate")) return 8;
    wait(110);
    if(!activate("packEntryGame",0) || !activate("packEntryLoader",1)) return 9;
    wait(60);
    if(pack->property("selectedLoader").toString()!="Fabric" || !activate("packEntryGame",0) ||
       !activate("packEntryBuild",0) || pack->property("selectedBuild").toString().isEmpty()) return 10;
    auto *game=find("packEntryGame");
    auto *popup=game?game->property("popup").value<QObject *>():nullptr;
    if(!popup || !QMetaObject::invokeMethod(popup,"open")) return 11;
    wait(95);
    auto *background=popup->property("background").value<QObject *>();
    if(!popup->property("visible").toBool() || !background || background->property("radius").toDouble()!=12) return 12;
    QMetaObject::invokeMethod(popup,"close");
    auto *panel=qobject_cast<QQuickItem *>(pack->property("contentItem").value<QObject *>());
    auto *preset=panel?visual(panel,QStringLiteral("packEntryRamPreset4")):nullptr;
    if(!preset || !preset->isEnabled() || !QMetaObject::invokeMethod(preset,"clicked") ||
       pack->property("selectedRamMiB").toInt()!=16384) {
        std::fprintf(stderr,"RAM card enabled=%d selected=%d.\n",preset && preset->isEnabled(),pack->property("selectedRamMiB").toInt());
        return 13;
    }
    pack->setProperty("packName",QStringLiteral("Fixture RAM"));
    auto *submit=find("packEntrySubmit");
    if(!submit || !submit->property("enabled").toBool() || !QMetaObject::invokeMethod(submit,"clicked")) return 14;
    wait(90);
    auto *libraryPage=find("libraryPage");
    auto *library=qobject_cast<Library *>(window->property("libraryModel").value<QObject *>());
    const auto selected=library && libraryPage ? library->previewPack(libraryPage->property("selectedKey").toString()) : QVariantMap{};
    if(selected.value("name").toString()!="Fixture RAM" || selected.value("memory").toInt()!=16384) {
        std::fprintf(stderr,"Selected memory %d.\n",selected.value("memory").toInt()); return 15;
    }
    std::puts("Creation forms: exact server & game builds, stale build rejected, rounded selector popup.");
    return 0;
}
}
