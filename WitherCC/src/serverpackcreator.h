#pragma once
#include "packfiles.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <optional>

namespace ServerPackCreator {
struct Profile { QString game, loader, build, error; };
inline std::optional<Profile> inspect(const QString &root) {
    if(!QDir::isAbsolutePath(root) || !PackFiles::plainDirectoryTree(root)) return {};
    const QDir base(root);
    const auto exists=[&](const QString &name){
        const QFileInfo f(base.filePath(name));
        return f.isFile() && !PackFiles::redirected(f);
    };
    const auto read=[&](const QString &name,qint64 limit){
        QFile f(base.filePath(name));
        if(!exists(name) || !f.open(QIODevice::ReadOnly) || f.size()>limit) return QByteArray{};
        const auto bytes=f.read(limit+1);
        return bytes.size()<=limit?bytes:QByteArray{};
    };
    const auto manifest=QJsonDocument::fromJson(read("manifest.json",16*1024*1024)).object();
    const bool declared=!manifest["serverPackCreatorVersion"].toString().isEmpty() && manifest["files"].isArray();
    const bool vars=exists("variables.txt");
    const bool starter=exists("start.sh") || exists("start.bat") || exists("start.ps1") || exists("start.fish");
    if(!declared && !(vars && starter)) return {};
    const auto bad=[](const QString &s){return Profile{{},{},{},s};};
    const auto profile=[&](QString g,QString l,QString b){
        static const QRegularExpression version(R"(\A[0-9A-Za-z][0-9A-Za-z._+-]{0,80}\z)");
        for(const auto &candidate:QStringList{"Forge","NeoForge","Fabric","Quilt"})
            if(candidate.compare(l,Qt::CaseInsensitive)==0 && version.match(g).hasMatch() && version.match(b).hasMatch())
                return Profile{g,candidate,b,{}};
        return bad(QStringLiteral("Invalid Minecraft or loader version in ServerPackCreator metadata."));
    };
    Profile json;
    if(declared) {
        json=profile(manifest["minecraftVersion"].toString(),manifest["modloader"].toString(),manifest["modloaderVersion"].toString());
        if(!json.error.isEmpty() || !vars) return json;
    }
    const auto bytes=read("variables.txt",256*1024);
    if(bytes.isEmpty()) return bad(QStringLiteral("Invalid ServerPackCreator variables.txt."));
    QHash<QString,QString> values;
    for(const auto &line:QString::fromUtf8(bytes).split('\n')) {
        const auto eq=line.indexOf('=');if(eq<0) continue;
        const auto key=line.left(eq).trimmed().toUpper();
        if(key!="MINECRAFT_VERSION" && key!="MODLOADER" && key!="MODLOADER_VERSION") continue;
        if(values.contains(key)) return bad(QStringLiteral("Duplicate ServerPackCreator setting."));
        auto v=line.mid(eq+1).trimmed();
        if(v.size()>1 && ((v.startsWith('"')&&v.endsWith('"')) || (v.startsWith('\'')&&v.endsWith('\''))))
            v=v.mid(1,v.size()-2);
        values.insert(key,v);
    }
    if(!declared && values.size()<2) return {};
    const auto p=profile(values.value("MINECRAFT_VERSION"),values.value("MODLOADER"),values.value("MODLOADER_VERSION"));
    if(declared && p.error.isEmpty() && (p.game!=json.game || p.loader!=json.loader || p.build!=json.build))
        return bad(QStringLiteral("ServerPackCreator manifest and variables.txt disagree."));
    return p;
}
}