#pragma once
#include "packcontentfiles.h"
#include <QSaveFile>
#include <QStringDecoder>
#include <QCryptographicHash>
#include <cmath>

namespace PackGameOptions {
constexpr int Limit=1024*1024;
struct Snapshot { bool valid=false; QByteArray bytes; QString revision; QHash<QString,QString> values; };
struct Rule { double min=0,max=0; bool integer=false, boolean=false; int minor=0; };
inline QHash<QString,Rule> rules(const QString &version,const QHash<QString,QString> &values) {
    QHash<QString,Rule> fields;
    const auto flag=[&](const QString &k,int min=0){fields[k]={0,0,false,true,min};};
    const auto num=[&](const QString &k,double lo,double hi,bool integer=false,int min=0){fields[k]={lo,hi,integer,false,min};};
    const auto parts=version.split('.');
    bool majorOk=false,minorOk=false;
    const auto major=parts.value(0).toInt(&majorOk), v=parts.value(1).toInt(&minorOk);
    const auto supports=[&](const QString &key,int minor){return values.contains(key) || (majorOk && minorOk && (major>1 || (major==1 && v>=minor)));};
    num("renderDistance",2,32,true); num("maxFps",10,260,true); num("guiScale",0,16,true);
    num("gamma",0,1); num("fov",-1,1); num("particles",0,2,true); num("mipmapLevels",0,4,true);
    if(supports("graphicsMode",16)) num("graphicsMode",0,2,true); else flag("fancyGraphics");
    num("simulationDistance",5,32,true,18); num("biomeBlendRadius",0,7,true,13);
    num("entityDistanceScaling",0.5,5,false,16);
    for(const auto *k:{"enableVsync","fullscreen","bobView","advancedItemTooltips"}) flag(k);
    flag(!values.contains("invertYMouse") && values.contains("invertY")?"invertY":"invertYMouse");
    flag("entityShadows",9); flag("showSubtitles",9); flag("directionalAudio",19);
    flag("autoJump",10); flag("rawMouseInput",13); flag("toggleCrouch",15); flag("toggleSprint",15);
    flag("hideLightningFlashes",19);
    if(values.contains("pauseOnLostFocus")) flag("pauseOnLostFocus");
    for(const auto *k:{"mouseSensitivity","chatOpacity","chatScale"}) num(k,0,1);
    for(const auto *suffix:{"master","music","record","weather","block","hostile","neutral","player","ambient","voice","ui"})
        num(QStringLiteral("soundCategory_")+QString::fromLatin1(suffix),0,1,false,QByteArray(suffix)=="ui"?21:0);
    for(auto it=fields.begin();it!=fields.end();)
        if(it.value().minor && !supports(it.key(),it.value().minor)) it=fields.erase(it); else ++it;
    return fields;
}

inline bool validKey(const QString &key) {
    if(key.isEmpty() || key.size()>200 || !PackFiles::plain(key) || key=="__proto__" || key=="constructor" || key=="prototype") return false;
    return std::none_of(key.cbegin(),key.cend(),[](QChar c){return c.isSpace() || c==':' || c=='=' || c=='#';});
}
inline qsizetype nextLineEnd(const QByteArray &text,qsizetype start) {
    auto end=start;
    while(end<text.size() && text[end]!='\r' && text[end]!='\n') ++end;
    return end;
}
inline qsizetype nextLine(const QByteArray &text,qsizetype end) {
    if(end>=text.size()) return text.size();
    return end+1+(text[end]=='\r' && end+1<text.size() && text[end+1]=='\n'?1:0);
}
inline QVariantMap rawEntries(const Snapshot &src) {
    QVariantMap fields;
    for(auto it=src.values.cbegin();it!=src.values.cend();++it)
        if(it.value().size()<=16384 && PackFiles::plain(it.value())) fields.insert(it.key(),it.value());
    return fields;
}
inline bool saveBackup(const QString &instance,const QByteArray &bytes) {
    const auto path=QDir(instance).filePath(".wither-options-backup");
    const QFileInfo dir(path);
    if(PackFiles::redirected(dir) || (!dir.exists() && !QDir(instance).mkdir(".wither-options-backup")) ||
       !PackFiles::plainDirectoryTree(path)) return false;
    const auto backup=QDir(path).filePath("Minecraft.bak");
    const QFileInfo info(backup);
    if(PackFiles::redirected(info) || (info.exists() && !info.isFile())) return false;
    QSaveFile out(backup);
    out.setDirectWriteFallback(false);
    return out.open(QIODevice::WriteOnly) && out.write(bytes)==bytes.size() && out.commit();
}

inline Snapshot read(const QString &instance) {
    if(!PackFiles::plainDirectoryTree(instance)) return {};
    const auto game=QDir(instance).filePath("game");
    const QFileInfo dir(game),info(QDir(game).filePath("options.txt"));
    if(PackFiles::redirected(dir) || (dir.exists() && !PackFiles::plainDirectoryTree(game)) ||
       PackFiles::redirected(info)) return {};
    if(!info.exists()) return {true,{},"missing",{}};
    QFile file(info.absoluteFilePath());
    if(!info.isFile() || info.size()>Limit || !file.open(QIODevice::ReadOnly)) return {};
    const auto bytes=file.read(Limit+1);
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString decoded=decoder.decode(bytes);
    if(bytes.size()>Limit || !file.atEnd() || decoder.hasError() || decoded.contains(QChar(0))) return {};
    Snapshot out{true,bytes,QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()),{}};
    for(qsizetype offset=bytes.startsWith("\xef\xbb\xbf")?3:0;offset<bytes.size();) {
        const auto end=nextLineEnd(bytes,offset);
        const auto line=QString::fromUtf8(bytes.sliced(offset,end-offset));
        const auto sep=line.indexOf(':');
        if(sep>0 && sep<=200 && validKey(line.left(sep))) out.values.insert(line.left(sep),line.mid(sep+1));
        offset=nextLine(bytes,end);
    }
    return out;
}

inline QString revisionOf(const QByteArray &bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
}
struct BackupPoint { QByteArray bytes; QString revision,date; };
inline BackupPoint optionsBackup(const QString &instance) {
    if(!PackFiles::plainDirectoryTree(instance)) return {};
    const auto path=QDir(instance).filePath(".wither-options-backup");
    if(!PackFiles::plainDirectoryTree(path)) return {};
    QFileInfo info(QDir(path).filePath("Minecraft.bak"));
    if(!info.isFile() || PackFiles::redirected(info) || info.size()>Limit) return {};
    QFile file(info.absoluteFilePath());
    if(!file.open(QIODevice::ReadOnly)) return {};
    const auto bytes=file.read(Limit+1);
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString decoded=decoder.decode(bytes);
    if(bytes.size()>Limit || !file.atEnd() || decoder.hasError() || decoded.contains(QChar(0))) return {};
    return {bytes,revisionOf(bytes),QLocale().toString(info.lastModified(),QLocale::ShortFormat)};
}
inline QVariantMap backupInfo(const QString &instance,const Snapshot &current) {
    const auto copy=optionsBackup(instance);
    return {{"available",!copy.revision.isEmpty() && copy.revision!=current.revision},
        {"revision",copy.revision},{"date",copy.date}};
}
struct RestoredOptions { QString error,rescue; };
inline RestoredOptions restore(const QString &instance,const QString &currentRevision,const QString &backupRevision) {
    const auto conflict=QStringLiteral("Настройки или резервная копия изменились. Открой окно заново.");
    const auto failure=QStringLiteral("Не удалось восстановить options.txt. Текущие настройки не изменены.");
    const auto point=optionsBackup(instance);
    const auto current=read(instance);
    if(!current.valid || point.revision.isEmpty() || current.revision!=currentRevision ||
       point.revision!=backupRevision || point.revision==current.revision) return {conflict,{}};
    const auto game=QDir(instance).filePath("game");
    if(!PackFiles::plainDirectoryTree(game)) return {failure,{}};
    QSaveFile out(QDir(game).filePath("options.txt"));
    out.setDirectWriteFallback(false);
    if(!out.open(QIODevice::WriteOnly) || out.write(point.bytes)!=point.bytes.size()) return {failure,{}};
    QString rescue;
    if(current.revision!="missing") {
        const auto backupDir=QDir(instance).filePath(".wither-options-backup");
        if(!PackFiles::plainDirectoryTree(backupDir)) return {failure,{}};
        QTemporaryFile safe(QDir(backupDir).filePath("before-restore-XXXXXX.bak"));
        if(!safe.open() || safe.write(current.bytes)!=current.bytes.size() || !safe.flush())
            return {QStringLiteral("Не удалось сохранить текущий файл для страховки. Откат отменён."),{}};
        safe.close();
        rescue=QFileInfo(safe.fileName()).fileName();
        safe.setAutoRemove(false);
    }
    const auto still=read(instance);
    if(!still.valid || still.revision!=currentRevision || optionsBackup(instance).revision!=backupRevision)
        return {conflict,{}};
    if(!out.commit()) return {failure,{}};
    return {{},rescue.isEmpty()?QString{}:QStringLiteral(".wither-options-backup/")+rescue};
}

inline QVariantMap display(const Snapshot &snapshot,const QString &version) {
    if(!snapshot.valid) return {{"available",false}};
    QVariantMap fields;
    const auto allowed=rules(version,snapshot.values);
    for(auto it=allowed.cbegin();it!=allowed.cend();++it) if(snapshot.values.contains(it.key())) {
        const auto value=snapshot.values.value(it.key()).trimmed();
        if(it.value().boolean) {
            if(value=="true" || value=="false") fields.insert(it.key(),value=="true");
        } else fields.insert(it.key(),value);
    }
    return {{"available",true},{"revision",snapshot.revision},{"values",fields},{"rawValues",rawEntries(snapshot)}};
}
inline QString normalize(const QString &input,const Rule &rule) {
    if(rule.boolean) return input=="true" || input=="false"?input:QString{};
    const auto raw=QString(input).trimmed().replace(',','.');
    static const QRegularExpression allowed(QStringLiteral("\\A[+-]?(?:[0-9]+(?:\\.[0-9]*)?|\\.[0-9]+)\\z"));
    if(raw.size()>16 || !allowed.match(raw).hasMatch()) return {};
    bool parsed=false;
    const auto value=raw.toDouble(&parsed);
    if(!parsed || !std::isfinite(value) || value<rule.min || value>rule.max || (rule.integer && std::floor(value)!=value)) return {};
    return rule.integer?QString::number(qint64(value)):QString::number(value,'f',12).remove(QRegularExpression("\\.?0+$"));
}

inline std::optional<QStringList> resourceIds(const Snapshot &src) {
    if(!src.values.contains("resourcePacks")) return QStringList{};
    const auto doc=QJsonDocument::fromJson(src.values.value("resourcePacks").toUtf8());
    if(!doc.isArray() || doc.array().size()>4096) return std::nullopt;
    QStringList ids;
    for(const auto &item:doc.array()) {
        if(!item.isString() || item.toString().size()>1024) return std::nullopt;
        ids.append(item.toString());
    }
    return ids;
}
inline QStringList installedResources(const QString &instance) {
    const auto dir=PackContentFiles::folder(instance,2,false);
    if(dir.isEmpty()) return {};
    QStringList names;
    QDirIterator entries(dir,QDir::Files|QDir::Dirs|QDir::NoDotAndDotDot);
    for(int count=0;count<4096 && entries.hasNext();++count) {
        const auto info=entries.nextFileInfo();
        const auto leaf=info.fileName();
        if(!WorldZip::safeName(leaf) || PackFiles::redirected(info)) continue;
        if(info.isDir()?PackContentFiles::marker(info,"pack.mcmeta"):(info.isFile() && leaf.endsWith(".zip",Qt::CaseInsensitive)))
            names.append(leaf);
    }
    std::sort(names.begin(),names.end());
    return names;
}
inline QString bareResource(const QString &id) {return id.startsWith("file/")?id.mid(5):id;}
inline bool builtInResource(const QString &id) {
    return id=="vanilla" || id=="programmer_art" || id=="high_contrast";
}
inline bool localResource(const QString &id,const QStringList &names) {
    if(builtInResource(id)) return false;
    return names.contains(bareResource(id));
}
inline QStringList activeResources(const QStringList &ids,const QStringList &names) {
    QStringList result;
    for(const auto &id:ids) if(localResource(id,names) && !result.contains(bareResource(id))) result.append(bareResource(id));
    return result;
}
inline QString fileRevision(const QStringList &names) {
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(QJsonArray::fromStringList(names))
        .toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
}
inline QVariantMap resources(const Snapshot &src,const QString &instance) {
    const auto active=resourceIds(src);
    const auto installed=installedResources(instance);
    return {{"supported",active.has_value()},{"installed",installed},
        {"active",active?activeResources(*active,installed):QStringList{}},{"fileRevision",fileRevision(installed)}};
}
inline std::optional<QByteArray> resourceValue(const Snapshot &src,const QString &version,const QStringList &installed,const QStringList &selected) {
    const auto original=resourceIds(src);
    if(!original || selected.size()>4096) return std::nullopt;
    QSet<QString> seen;
    const auto versions=version.split('.');
    bool ok1=false,ok2=false;
    const auto major=versions.value(0).toInt(&ok1), minor=versions.value(1).toInt(&ok2);
    const bool prefix=ok1 && ok2 && (major>1 || (major==1 && minor>=16));
    QHash<QString,QString> oldIds;
    for(const auto &id:*original) if(localResource(id,installed) && !oldIds.contains(bareResource(id))) oldIds.insert(bareResource(id),id);
    QStringList queue;
    for(const auto &name:selected) {
        if(!installed.contains(name) || (!prefix && builtInResource(name)) || seen.contains(name)) return std::nullopt;
        seen.insert(name);
        queue.append(oldIds.value(name,prefix?"file/"+name:name));
    }
    QStringList result;
    qsizetype i=0;
    for(const auto &id:*original) {
        if(!localResource(id,installed)) result.append(id);
        else if(i<queue.size()) result.append(queue[i++]);
    }
    while(i<queue.size()) result.append(queue[i++]);
    if(result==*original) return QByteArray{};
    return QJsonDocument(QJsonArray::fromStringList(result)).toJson(QJsonDocument::Compact);
}

inline QString save(const QString &instance,const QString &version,const QString &rev,const QVariantMap &changes,
                    const QStringList *selected=nullptr,const QString &filesRev={},bool advanced=false) {
    const auto invalid=QStringLiteral("Настройки не сохранены: проверь введённые значения.");
    const auto changed=QStringLiteral("options.txt изменился после открытия. Открой настройки заново, чтобы не потерять чужие изменения.");
    const auto failure=QStringLiteral("Не удалось безопасно сохранить options.txt.");
    const auto src=read(instance);
    if(!src.valid) return failure;
    if(src.revision!=rev) return changed;
    if((!selected && changes.isEmpty()) || changes.size()>64) return invalid;
    const auto allowed=rules(version,src.values);
    QMap<QByteArray,QByteArray> remaining;
    for(auto it=changes.cbegin();it!=changes.cend();++it) {
        const auto rule=allowed.constFind(it.key());
        const auto raw=it.value().toString();
        if(advanced) {
            if(!src.values.contains(it.key()) || !validKey(it.key()) || raw.size()>16384 ||
               !PackFiles::plain(raw) || QString::fromUtf8(raw.toUtf8())!=raw) return invalid;
            if(src.values.value(it.key())!=raw) remaining.insert(it.key().toUtf8(),raw.toUtf8());
        } else {
            if(rule==allowed.cend()) return invalid;
            const auto normalized=normalize(raw,*rule);
            if(normalized.isEmpty()) return invalid;
            if(src.values.value(it.key()).trimmed()!=normalized) remaining.insert(it.key().toUtf8(),normalized.toUtf8());
        }
    }
    if(selected) {
        const auto installed=installedResources(instance);
        if(fileRevision(installed)!=filesRev)
            return QStringLiteral("Список файлов ресурспаков изменился. Открой настройки заново.");
        const auto value=resourceValue(src,version,installed,*selected);
        if(!value) return QStringLiteral("Не удалось сохранить список ресурспаков. Проверь файлы и запись в options.txt.");
        if(!value->isEmpty()) remaining.insert("resourcePacks",*value);
    }
    if(remaining.isEmpty()) return {};
    auto bytes=src.bytes;
    QByteArray result;
    if(bytes.startsWith("\xef\xbb\xbf")) {result.append(bytes.first(3));bytes.remove(0,3);}
    const auto first=nextLineEnd(bytes,0);
    const auto newline=first<bytes.size()?bytes.mid(first,nextLine(bytes,first)-first):QByteArray("\n");
    QHash<QByteArray,qsizetype> lastOffset;
    for(qsizetype offset=0;offset<bytes.size();) {
        const auto end=nextLineEnd(bytes,offset);
        const auto line=QByteArrayView(bytes).sliced(offset,end-offset);
        const auto colon=line.indexOf(':');
        if(colon>0 && colon<=800) {
            const auto key=line.first(colon).toByteArray();
            if(remaining.contains(key)) lastOffset.insert(key,offset);
        }
        offset=nextLine(bytes,end);
    }
    for(qsizetype offset=0;offset<bytes.size();) {
        const auto end=nextLineEnd(bytes,offset);
        const auto next=nextLine(bytes,end);
        const auto line=QByteArrayView(bytes).sliced(offset,end-offset);
        const auto colon=line.indexOf(':');
        const auto key=colon>0 && colon<=800?line.first(colon).toByteArray():QByteArray{};
        if(lastOffset.value(key,-1)==offset) {
            result+=key+":"+remaining.take(key)+bytes.mid(end,next-end);
        } else result.append(bytes.constData()+offset,next-offset);
        offset=next;
    }
    for(auto it=remaining.cbegin();it!=remaining.cend();++it) {
        if(!result.isEmpty() && result!="\xef\xbb\xbf" && !result.endsWith('\n') && !result.endsWith('\r')) result+=newline;
        result+=it.key()+":"+it.value()+newline;
    }
    const auto game=QDir(instance).filePath("game");
    if(result.size()>Limit || (!QFileInfo(game).exists() && !QDir(instance).mkdir("game")) ||
       !PackFiles::plainDirectoryTree(game)) return failure;
    QSaveFile file(QDir(game).filePath("options.txt"));
    file.setDirectWriteFallback(false);
    if(!file.open(QIODevice::WriteOnly) || file.write(result)!=result.size()) return failure;
    const auto live=read(instance);
    if(!live.valid || live.revision!=rev) return changed;
    if(selected && fileRevision(installedResources(instance))!=filesRev)
        return QStringLiteral("Список файлов ресурспаков изменился. Открой настройки заново.");
    if(src.revision!="missing" && !saveBackup(instance,src.bytes))
        return QStringLiteral("Не удалось сохранить резервную копию. options.txt оставлен без изменений.");
    const auto afterBackup=read(instance);
    if(!afterBackup.valid || afterBackup.revision!=rev) return changed;
    return file.commit()?QString{}:failure;
}
}
