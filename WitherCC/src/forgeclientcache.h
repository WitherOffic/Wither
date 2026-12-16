#pragma once
#include "packfiles.h"
#include "modernclientrecipes.h"
#include "contenttransfer.h"
#include <QSaveFile>
#include <QHash>

namespace ForgeClientCache {
struct Pin { qint64 size=0; QByteArray sha256; };
// Exact official Maven installer bytes. Forge SHA-256 was computed after
// verifying published SHA-1 against HTTPS downloads; NeoForge publishes SHA-256.
inline Pin pin(const QString &game,const QString &build,const QString &family) {
    if(const auto *recipe=ModernClientRecipes::find(family,game,build))
        return {recipe->installerSize,recipe->installerSha256};
    static const QHash<QString,Pin> forge{
        {"47.3.0",{6021040,"6018abce95cc058768e365865fd7cf3bd31b5c553231daf885dc385fcd6d875a"}},
        {"47.4.0",{6056587,"f3f57465e2cbdc328193f77ba7f0c94cb64405f31ed556753d9275e8bdc06e2c"}},
        {"47.4.6",{6077386,"6e8f645d75fe712e24e5c7eec0ede65735302b31e0954b309e81a639c8d84105"}},
        {"47.4.13",{8806153,"cce3c47e532ab19442435ad8c817ef4c9a76ea1cde9802fcdeb9bff9e39e8289"}}
    };
    static const QHash<QString,Pin> neo{
        {"21.1.65",{6798454,"efba58b027f484c221285dd24e51117e2971246d2f3791cbad15fd7f4670e48e"}},
        {"21.1.133",{6886674,"a0808c0194b9f49aebb23d540f766ab9f6eb48063a186cbeb6e9f8056cfa48a4"}},
        {"21.1.168",{6922427,"3595f064166a43fea03177241884178b500bc0da6109b4733e844d5c84b9c7cc"}},
        {"21.1.209",{6953285,"5252312784636b20421a43a75b11c39a65c7e75f9702c12f7dfc2d80eee15c40"}}
    };
    if(family=="Forge" && game=="1.7.10" && build=="10.13.4.1614-1.7.10")
        return {3699647,"a5d60757d8b305939233a942d5097fa78816d116ef9082c03066fe669e010c7f"};
    if(family=="Forge" && game=="1.12.2" && build=="14.23.5.2860")
        return {4681950,"ea7c33ba95e3993a98d0e9e38168c0759ec323a18675a71d938e1f3f70e6e8e7"};
    if(family=="Forge" && game=="1.12.2" && build=="14.23.5.2859")
        return {4681890,"dbba1cd1bf34a4b82148bac50a6150f63ffcb2d5dc7d88a0508c27fdcff15b76"};
    // Official 40.2.21 installer, published SHA-1 5507eebfe3ca62545419e7aa8ee7b5dc559f0e26.
    if(family=="Forge" && game=="1.18.2" && build=="40.2.21")
        return {5019922,"099f3aa2740b4976dd8e5359f566671149dac87796dbc8fb60ad5f94da19ee9a"};
    if(family=="Forge" && game=="1.18.2" && build=="40.3.9")
        return {5063498,"3c2e2e9b5d82054376179d778f31c06b94ad7c502b860d0c7e8cfb4639bcd002"};
    if(family=="Forge" && game=="1.20.1") return forge.value(build);
    if(family=="NeoForge" && game=="1.21.1") return neo.value(build);
    return {};
}
inline bool verifies(const QByteArray &bytes,const Pin &recipe) {
    return recipe.size>0 && recipe.size<=16*1024*1024 && bytes.size()==recipe.size &&
           QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()==recipe.sha256;
}
inline QString archivePath(const QString &root,const QString &family) {
    return QDir(root).filePath(family=="NeoForge" ? ".withercc-neoforge-metadata-v1.jar" : ".withercc-forge-metadata-v1.jar");
}
// Cheap UI hint only. The launch worker re-verifies exact bytes before using them.
inline bool present(const QString &path,const Pin &recipe) {
    const QFileInfo f(path);
    return recipe.size>0 && f.isFile() && f.size()==recipe.size && !PackFiles::redirected(f) &&
           PackFiles::plainDirectoryTree(f.absolutePath());
}
inline QByteArray readVerified(const QString &path,const Pin &recipe,ContentTransfer &task) {
    QFile f(path);
    if(task.cancelled() || !present(path,recipe) || !f.open(QIODevice::ReadOnly)) return {};
    QByteArray bytes;
    bytes.reserve(recipe.size);
    while(!f.atEnd() && bytes.size()<=recipe.size) {
        if(task.cancelled()) return {};
        const auto part=f.read(256*1024);
        if(part.isEmpty()) return {};
        bytes+=part;
    }
    return !task.cancelled() && verifies(bytes,recipe) ? bytes : QByteArray{};
}
inline bool cache(const QString &path,const QByteArray &bytes,const Pin &recipe,ContentTransfer &task) {
    const QFileInfo f(path);
    if(task.cancelled() || !verifies(bytes,recipe) || PackFiles::redirected(f) || (f.exists() && !f.isFile()) ||
       !PackFiles::plainDirectoryTree(f.absolutePath())) return false;
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && file.write(bytes)==bytes.size() && !task.cancelled() &&
           !PackFiles::redirected(QFileInfo(path)) && PackFiles::plainDirectoryTree(f.absolutePath()) && file.commit();
}
template<typename Fetch>
QByteArray obtain(const QString &path,const Pin &recipe,ContentTransfer &task,bool allowNetwork,Fetch &&fetch) {
    auto bytes=readVerified(path,recipe,task);
    if(!bytes.isEmpty() || !allowNetwork || recipe.size<=0 || task.cancelled()) return bytes;
    const QFileInfo f(path);
    if(PackFiles::redirected(f) || (f.exists() && !f.isFile()) || !PackFiles::plainDirectoryTree(f.absolutePath())) return {};
    bytes=fetch();
    return cache(path,bytes,recipe,task)?bytes:QByteArray{};
}
// Copy verified previous bytes into a fresh staging cache, or fetch the exact
// same pinned installer if the prior copy is absent or damaged.
template<typename Fetch>
QByteArray prepare(const QString &path,const QString &previous,const Pin &recipe,ContentTransfer &task,Fetch &&fetch) {
    return obtain(path,recipe,task,true,[&]() -> QByteArray {
        const auto old=previous.isEmpty()?QByteArray{}:readVerified(previous,recipe,task);
        if(!old.isEmpty() || task.cancelled()) return old;
        return fetch();
    });
}
}
