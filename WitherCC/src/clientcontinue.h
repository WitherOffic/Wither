#pragma once
#include "packfiles.h"
#include "worldzip.h"
#include <QDateTime>
#include <QDirIterator>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariantMap>
#include <QSaveFile>

namespace ClientContinue {
struct Target {
    QString kind,id,name;
    QDateTime seen;
};
inline bool worldName(const QString &id) {
    if(id.trimmed().isEmpty() || id.startsWith('-') || id.size()>120 || !WorldZip::safeName(id)) return false;
    for(const auto c:id) if(c.category()==QChar::Other_Format || c.category()==QChar::Other_Control) return false;
    return true;
}
inline bool worldExists(const QString &game,const QString &id) {
    if(!worldName(id)) return false;
    const QFileInfo f(QDir(game).filePath("saves/"+id+"/level.dat"));
    return PackFiles::plainDirectoryTree(f.absolutePath()) && f.isFile() && f.size()>0 && !PackFiles::redirected(f);
}
inline QString server(const QString &value,int logPort=0) {
    static const QRegularExpression allowed(QStringLiteral("\\A[A-Za-z0-9.\\[\\]:-]{1,280}\\z"));
    static const QRegularExpression label(QStringLiteral("\\A[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?\\z"));
    static const QRegularExpression digits(QStringLiteral("\\A[0-9]{1,5}\\z"));
    if(!allowed.match(value).hasMatch() || logPort<0 || logPort>65535) return {};
    QString host=value, portText;
    const bool bracketed=value.startsWith('[');
    if(bracketed) {
        const auto end=value.indexOf(']');
        if(end<2) return {};
        host=value.mid(1,end-1);
        const auto rest=value.mid(end+1);
        if(!rest.isEmpty()) {
            if(!rest.startsWith(':') || rest.size()<2) return {};
            portText=rest.mid(1);
        }
    } else if(value.count(':')==1) {
        host=value.section(':',0,0); portText=value.section(':',1,1);
        if(portText.isEmpty()) return {};
    }
    const int port=portText.isEmpty()?logPort:portText.toInt();
    if((!portText.isEmpty() && (!digits.match(portText).hasMatch() || !port || (logPort && logPort!=port))) || port>65535) return {};
    QHostAddress ip;
    if(ip.setAddress(host)) {
        const bool v6=ip.protocol()==QAbstractSocket::IPv6Protocol;
        if(bracketed && !v6) return {};
        host=v6?QStringLiteral("[")+ip.toString()+"]":ip.toString();
    } else {
        if(bracketed || host.size()>253) return {};
        const auto parts=host.split('.');
        for(const auto &part:parts) if(!label.match(part).hasMatch()) return {};
        host=host.toLower();
    }
    return port?host+":"+QString::number(port):host;
}
inline bool loopback(const QString &address) {
    if(address.startsWith("localhost:") || address=="localhost") return true;
    const auto host=address.startsWith('[')?address.section(']',0,0).mid(1):address.section(':',0,0);
    const QHostAddress ip(host);
    return !ip.isNull() && ip.isLoopback();
}
inline bool validLog(const QString &relative) {
    static const QRegularExpression pattern(QStringLiteral("\\A[.]wither-quickplay/[0-9a-f]{32}[.]json\\z"));
    return pattern.match(relative).hasMatch();
}
inline QJsonDocument document(const QString &path,qint64 maximum) {
    const QFileInfo f(path); QFile file(path);
    if(!f.isFile() || PackFiles::redirected(f) || !PackFiles::plainDirectoryTree(f.absolutePath()) ||
       f.size()<2 || f.size()>maximum || !file.open(QIODevice::ReadOnly)) return {};
    const auto data=file.read(maximum+1);
    return data.size()<=maximum?QJsonDocument::fromJson(data):QJsonDocument{};
}
inline QString sanitized(const QString &text,const QString &fallback) {
    QString value;
    for(const auto c:text.left(100))
        if(c.category()!=QChar::Other_Control && c.category()!=QChar::Other_Format) value+=c;
    value=value.trimmed();
    return value.isEmpty()?fallback:value;
}
inline Target loadVisit(const QString &instance,const QString &game,const QVariantMap &pack,const QString &account) {
    if(account.isEmpty()) return {};
    const auto row=document(QDir(instance).filePath("continue-recent.json"),32768).object();
    if(row["account"].toString()!=account || row["game"].toString()!=pack["game"].toString() ||
       row["loader"].toString()!=pack["loader"].toString() || row["build"].toString()!=pack["build"].toString()) return {};
    Target result{row["kind"].toString(),row["id"].toString(),sanitized(row["name"].toString(),QStringLiteral("Minecraft")),{}};
    if(result.kind=="world" && worldExists(game,result.id)) return result;
    if(result.kind=="server" && !result.id.isEmpty() && server(result.id)==result.id) return result;
    return {};
}
inline void saveVisit(const QString &instance,const QVariantMap &pack,const QString &account,const Target &target) {
    if(account.isEmpty() || target.kind.isEmpty() || !PackFiles::plainDirectoryTree(instance)) return;
    const auto path=QDir(instance).filePath("continue-recent.json");
    if(PackFiles::redirected(QFileInfo(path))) return;
    QSaveFile file(path); file.setDirectWriteFallback(false);
    const auto data=QJsonDocument(QJsonObject{{"account",account},{"game",pack["game"].toString()},
        {"loader",pack["loader"].toString()},{"build",pack["build"].toString()},
        {"kind",target.kind},{"id",target.id},{"name",target.name}}).toJson(QJsonDocument::Compact);
    if(file.open(QIODevice::WriteOnly) && file.write(data)==data.size()) file.commit();
}
inline Target readLog(const QString &game,const QString &relative,const QDateTime &started,const QDateTime &ended) {
    if(!validLog(relative) || !started.isValid() || ended<started) return {};
    const auto path=QDir(game).filePath(relative);
    const auto stamp=QFileInfo(path).lastModified();
    if(!stamp.isValid() || stamp<started.addSecs(-1) || stamp>ended.addSecs(5)) return {};
    const auto doc=document(path,32768);
    const auto rows=doc.isArray()?doc.array():doc.isObject()?QJsonArray{doc.object()}:QJsonArray{};
    if(rows.size()>32) return {};
    Target best;
    for(const auto &raw:rows) {
        const auto row=raw.toObject();
        auto seen=stamp;
        if(row.contains("lastPlayedTime")) {
            seen=QDateTime::fromString(row["lastPlayedTime"].toString(),Qt::ISODate);
            if(!seen.isValid() || seen<started.addSecs(-1) || seen>ended.addSecs(5)) continue;
        }
        auto id=row["id"].toString();
        if(id.isEmpty()) id=row["identifier"].toString();
        const auto name=row["name"].toString();
        const auto type=row["type"].toString().toLower();
        Target target;
        if(type=="singleplayer" && worldExists(game,id)) target={"world",id,sanitized(name,id),seen};
        else if(type=="multiplayer") {
            const auto v=row["port"];
            auto port=v.isUndefined() || v.isNull() ? 0 : v.toInt(-2);
            if(v.isDouble() && port==0) continue;
            if(port==-1) port=0;
            const auto address=server(id,port);
            if(!address.isEmpty()) target={"server",address,sanitized(name,QStringLiteral("Minecraft")),seen};
        }
        if(!target.kind.isEmpty() && (!best.seen.isValid() || best.seen<seen)) best=std::move(target);
    }
    return best;
}
inline Target inferWorld(const QString &game,const QDateTime &started,const QDateTime &ended) {
    const auto dir=QDir(game).filePath("saves");
    if(!started.isValid() || ended<started || !PackFiles::plainDirectoryTree(dir)) return {};
    QDirIterator entries(dir,QDir::Dirs|QDir::NoDotAndDotDot);
    Target best;
    int count=0;
    while(entries.hasNext() && count++<256) {
        entries.next(); const auto id=entries.fileInfo().fileName();
        if(!worldExists(game,id)) continue;
        const auto seen=QFileInfo(QDir(dir).filePath(id+"/level.dat")).lastModified();
        if(seen>=started && seen<=ended.addSecs(5) && (!best.seen.isValid() || seen>best.seen))
            best={"world",id,sanitized(id,QStringLiteral("Minecraft")),seen};
    }
    return best;
}
}
