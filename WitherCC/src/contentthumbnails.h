#pragma once
#include "modmetadata.h"
#include <QBuffer>
#include <QImageReader>

namespace ContentThumbnails {
constexpr quint32 MaxPng=2*1024*1024;
inline bool iconPath(const QString &name) {
    if(name.size()<=4 || name.size()>200 || !name.endsWith(".png",Qt::CaseInsensitive) || name.contains('\\')) return false;
    for(const auto &part:name.split('/')) {
        if(part.isEmpty() || part=="." || part==".." || part.contains(':') || part.contains('*') || part.contains('?')) return false;
        for(auto c:part) if(c.category()==QChar::Other_Control || c.category()==QChar::Other_Format) return false;
    }
    return true;
}
inline QString image(const QByteArray &raw) {
    if(raw.size()<24 || raw.size()>MaxPng || !raw.startsWith(QByteArray::fromHex("89504e470d0a1a0a")) ||
       raw.mid(12,4)!="IHDR") return {};
    const auto x=qFromBigEndian<quint32>(raw.constData()+16),y=qFromBigEndian<quint32>(raw.constData()+20);
    if(!x || x>2048 || !y || y>2048) return {};
    QBuffer input;
    input.setData(raw);
    if(!input.open(QIODevice::ReadOnly)) return {};
    QImageReader reader(&input,"png");
    reader.setAutoDetectImageFormat(false);
    reader.setScaledSize(QSize(int(x),int(y)).scaled(48,48,Qt::KeepAspectRatio).expandedTo(QSize(1,1)));
    const auto decoded=reader.read();
    if(decoded.isNull() || decoded.width()>48 || decoded.height()>48) return {};
    QByteArray png;
    QBuffer output(&png);
    if(!output.open(QIODevice::WriteOnly) || !decoded.save(&output,"PNG") || png.size()>32*1024) return {};
    return QStringLiteral("data:image/png;base64,")+QString::fromLatin1(png.toBase64());
}
inline QStringList fromMetadata(const QByteArray &raw,int kind) {
    if(kind>=2) {
        const auto text=QString::fromUtf8(raw);
        for(const auto &line:ModMetadata::tomlLines(text)) {
            const auto eq=line.indexOf('=');
            if(eq>=0 && line.first(eq).trimmed()=="logoFile") return {ModMetadata::tomlString(line.mid(eq+1).trimmed())};
        }
        return {};
    }
    auto doc=QJsonDocument::fromJson(raw).object();
    if(kind==1) doc=doc.value("quilt_loader").toObject().value("metadata").toObject();
    const auto icon=doc.value("icon");
    if(icon.isString()) return {icon.toString()};
    QList<QPair<int,QString>> sizes;
    const auto object=icon.toObject();
    for(auto it=object.constBegin();it!=object.constEnd();++it) {
        bool ok=false;
        const auto size=it.key().toInt(&ok);
        if(ok && size>0 && size<=2048 && it.value().isString()) sizes.append({qAbs(size-48),it.value().toString()});
    }
    std::sort(sizes.begin(),sizes.end());
    QStringList names;
    for(int i=0;i<qMin<qsizetype>(4,sizes.size());++i) names.append(sizes[i].second);
    return names;
}
inline QString read(const QFileInfo &info,int kind,const std::atomic_bool &obsolete) {
    if(obsolete.load() || PackFiles::redirected(info) || !PackFiles::plainDirectoryTree(info.absolutePath())) return {};
    const QStringList defaults=kind==1?QStringList{"icon.png","logo.png","pack.png"}:
        kind==2?QStringList{"pack.png"}:kind==3?QStringList{"pack.png","icon.png","shaders/pack.png","shaders/icon.png"}:QStringList{"icon.png"};
    if(info.isDir()) {
        for(const auto &name:defaults) {
            if(obsolete.load()) return {};
            const QFileInfo target(QDir(info.absoluteFilePath()).filePath(name));
            if(!target.isFile() || PackFiles::redirected(target) || !PackFiles::plainDirectoryTree(target.absolutePath()) ||
               target.size()<24 || target.size()>MaxPng) continue;
            QFile input(target.absoluteFilePath());
            if(!input.open(QIODevice::ReadOnly) || input.size()!=target.size()) continue;
            const auto raw=input.read(MaxPng+1);
            const QFileInfo now(target.absoluteFilePath());
            if(!now.isFile() || PackFiles::redirected(now) || now.size()!=target.size() ||
               now.lastModified()!=target.lastModified()) continue;
            const auto decoded=image(raw);
            if(!decoded.isEmpty()) return decoded;
        }
        return {};
    }
    if(!info.isFile() || info.size()<22 || info.size()>192LL*1024*1024 || kind==4) return {};
    QFile file(info.absoluteFilePath());
    if(!file.open(QIODevice::ReadOnly) || file.size()!=info.size()) return {};
    QStringList candidates;
    if(kind==1) {
        const std::array<QByteArray,4> names{"fabric.mod.json","quilt.mod.json","META-INF/neoforge.mods.toml","META-INF/mods.toml"};
        std::array<std::optional<ModMetadata::Member>,4> members;
        const auto start=ModMetadata::readMembers(file,names,members);
        if(start<0) return {};
        for(int i=0;i<4 && !obsolete.load();++i)
            if(members[i]) candidates.append(fromMetadata(ModMetadata::payload(file,names[i],*members[i],start),i));
    }
    candidates.append(defaults);
    candidates.removeDuplicates();
    std::array<QByteArray,12> names;
    int count=0;
    for(const auto &name:candidates) if(iconPath(name) && count<int(names.size())) names[count++]=name.toUtf8();
    std::array<std::optional<ModMetadata::Member>,12> members;
    const auto start=ModMetadata::readMembers(file,names,members);
    if(start<0) return {};
    for(int i=0;i<count && !obsolete.load();++i) {
        if(!members[i]) continue;
        const auto decoded=image(ModMetadata::payload(file,names[i],*members[i],start,MaxPng));
        if(decoded.isEmpty()) continue;
        const QFileInfo now(info.absoluteFilePath());
        if(!now.isFile() || PackFiles::redirected(now) || now.size()!=info.size() || now.lastModified()!=info.lastModified())
            return {};
        return decoded;
    }
    return {};
}
}
