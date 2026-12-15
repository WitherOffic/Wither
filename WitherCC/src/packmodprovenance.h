#pragma once
#include "packmodjournal_p.h"
#include "packfiles.h"
#include <QDateTime>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <limits>
#include "worldzip.h"

namespace PackModProvenance {
inline constexpr qsizetype Limit=128*1024;
inline QString shelf(const QString &instance) { return instance+QStringLiteral("/.withercc-mod-history"); }
inline bool stageName(const QString &name) {
    static const QRegularExpression allowed(R"(\A\.withercc-mod-backup-[a-zA-Z0-9]{6}\z)");
    return allowed.match(name).hasMatch();
}
inline QByteArray read(const QString &path) {
    QFile f(path);
    if(!PackFiles::plainDirectoryTree(QFileInfo(path).absolutePath()) ||
       !PackModInstall::Journal::openRegular(f,path,false) || f.size()<1 || f.size()>Limit)
        return {};
    return f.read(Limit+1);
}
inline bool preserve(const QString &instance,const QString &pack,const QString &stage,qint64 recorded,const QJsonArray &rows) {
    const auto body=PackModInstall::Journal::updateRecord(stage,pack,rows);
    if(body.isEmpty() || !stageName(stage) || recorded<=0 || !PackFiles::plainDirectoryTree(instance)) return false;
    const auto dir=shelf(instance);
    if(PackFiles::redirected(QFileInfo(dir))) return false;
    if(!QDir(dir).exists() && !QDir(instance).mkdir(QFileInfo(dir).fileName())) return false;
    if(!PackFiles::plainDirectoryTree(dir)) return false;
    const auto bytes=QJsonDocument(QJsonObject{{"recorded",recorded},{"receipt",QString::fromUtf8(body)}}).toJson(QJsonDocument::Compact);
    const auto key=QString::fromLatin1(QCryptographicHash::hash(body,QCryptographicHash::Sha256).toHex());
    const auto path=QDir(dir).filePath(key+".json");
    const QFileInfo target(path);
    if(bytes.size()>Limit || PackFiles::redirected(target)) return false;
    if(target.exists()) return read(path)==bytes;
    QSaveFile out(path);
    out.setDirectWriteFallback(false);
    return out.open(QIODevice::WriteOnly) && out.write(bytes)==bytes.size() && out.commit();
}
struct Event {qint64 time=0; QByteArray record; QJsonArray rows;};
inline QVector<Event> history(const QString &instance,const QString &pack) {
    QVector<Event> result;
    QSet<QByteArray> seen;
    auto accept=[&](const QByteArray &raw,qint64 time,const QString &expectedStage) {
        const auto doc=QJsonDocument::fromJson(raw).object();
        const auto stage=doc.value("stage").toString();
        const auto rows=doc.value("entries").toArray();
        if(raw.isEmpty() || time<=0 || !stageName(stage) || (!expectedStage.isEmpty() && stage!=expectedStage) ||
           raw!=PackModInstall::Journal::updateRecord(stage,pack,rows) || seen.contains(raw)) return;
        seen.insert(raw);
        result.append({time,raw,rows});
    };
    if(PackFiles::plainDirectoryTree(shelf(instance))) {
        QDirIterator entries(shelf(instance),{"*.json"},QDir::Files|QDir::Hidden);
        for(int i=0;i<4096 && entries.hasNext();++i) {
            const auto body=QJsonDocument::fromJson(read(entries.next())).object();
            accept(body.value("receipt").toString().toUtf8(),body.value("recorded").toInteger(),{});
        }
    }
    QDirIterator updates(instance,{".withercc-mod-backup-*"},QDir::Dirs|QDir::Hidden|QDir::NoDotAndDotDot);
    for(int i=0;i<512 && updates.hasNext();++i) {
        const auto folder=updates.next();
        if(!PackFiles::plainDirectoryTree(folder) || QFileInfo(folder+"/commit.json").exists() ||
           QFileInfo(folder+"/rolled-back.json").exists()) continue;
        for(const auto *mark:{"backup.json","cleanup.json"}) {
            const auto path=QDir(folder).filePath(mark);
            const auto bytes=read(path);
            if(!bytes.isEmpty()) accept(bytes,QFileInfo(path).lastModified().toMSecsSinceEpoch(),QFileInfo(folder).fileName());
        }
    }
    std::sort(result.begin(),result.end(),[](const auto &a,const auto &b){
        return a.time!=b.time?a.time<b.time:a.record<b.record;
    });
    return result;
}

struct Payload {
    QString relative;
    QByteArray sha512;
    qint64 bytes=-1;
};
inline QFileInfo locate(const QString &instance,const QString &path,bool intentional) {
    const auto game=QDir(instance).filePath("game");
    const auto archive=QDir(instance).filePath("removed-content");
    QStringList options{QDir(game).filePath(path)};
    if(intentional && path.startsWith("mods/") && path.endsWith(".jar",Qt::CaseInsensitive))
        options<<QDir(game).filePath(path+".disabled")<<QDir(archive).filePath(path)<<QDir(archive).filePath(path+".disabled");
    for(const auto &candidate:options) {
        const QFileInfo f(candidate);
        // Existing but unsafe active content must not be hidden by an archived copy.
        if(PackFiles::redirected(f) || f.exists()) return f;
    }
    return QFileInfo(options.first());
}
class Coverage {
    QMultiHash<QString,QPair<int,QJsonObject>> index;
    static QString normalized(QString path) {
        if(path.endsWith(".jar.disabled",Qt::CaseInsensitive)) path.chop(9);
        return WorldZip::portableKey(path);
    }
public:
    Coverage(const QString &instance,const QString &pack) {
        if(pack.isEmpty()) return;
        const auto events=history(instance,pack);
        for(int i=0;i<events.size();++i) for(const auto &value:events.at(i).rows) {
            const auto row=value.toObject();
            const auto key=normalized("mods/"+row.value("old").toString())+'|'+row.value("oldSha512").toString();
            index.insert(key,{i,row});
        }
    }
    Payload payload(Payload data) const {
        if(!data.relative.startsWith("mods/") || data.relative.count('/')!=1) return data;
        QString project;
        int previous=-1;
        for(int step=0;step<index.size();++step) {
            const auto list=index.values(normalized(data.relative)+'|'+QString::fromLatin1(data.sha512));
            int nearest=std::numeric_limits<int>::max();
            QJsonObject update;
            for(const auto &entry:list) {
                if(entry.first<=previous || entry.first>=nearest ||
                   (!project.isEmpty() && entry.second.value("project").toString()!=project)) continue;
                nearest=entry.first;
                update=entry.second;
            }
            if(update.isEmpty()) break;
            previous=nearest;
            project=update.value("project").toString();
            data.relative="mods/"+update.value("new").toString();
            if(data.relative.endsWith(".jar.disabled",Qt::CaseInsensitive)) data.relative.chop(9);
            data.sha512=update.value("newSha512").toString().toLatin1();
            data.bytes=update.value("newBytes").toInteger(-1);
        }
        return data;
    }
};

}
