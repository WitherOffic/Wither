#pragma once
#include "packfiles.h"
#include "launchermemory.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QSaveFile>
#include <optional>

namespace ServerResources {
inline constexpr auto filename="wither-launch-resources.json";
struct Values {
    int java=0,min=0,max=2048,threads=0;
    QJsonObject json() const {return {{"Java",java},{"MinRam",min},{"MaxRam",max},{"Threads",threads}};}
    bool operator==(const Values &) const =default;
};
inline constexpr bool withinMemoryLimit(int min,int max,int limit) {
    return min>=0 && max>=0 && min<=limit && max<=limit && (!max || min<=max);
}
static_assert(withinMemoryLimit(512,12288,LauncherMemory::safeLimitForBytes(16ull*1024*LauncherMemory::MiB)));
static_assert(!withinMemoryLimit(512,12289,LauncherMemory::safeLimitForBytes(16ull*1024*LauncherMemory::MiB)));
static_assert(!withinMemoryLimit(13000,0,LauncherMemory::safeLimitForBytes(16ull*1024*LauncherMemory::MiB)));
static_assert(withinMemoryLimit(0,0,LauncherMemory::safeLimitForBytes(8ull*1024*LauncherMemory::MiB)));
inline std::optional<Values> parse(const QJsonObject &o,int required) {
    if(o.size()!=4 || required<8 || required>100) return std::nullopt;
    const Values s{o["Java"].toInt(-1),o["MinRam"].toInt(-1),o["MaxRam"].toInt(-1),o["Threads"].toInt(-1)};
    const auto mem=[](int v){return v==0 || (v>=32 && v<=32768);};
    if((s.java!=0 && s.java!=required) || !mem(s.min) || !mem(s.max) || (s.max && s.min>s.max) ||
       s.threads<0 || s.threads>1024) return std::nullopt;
    return s;
}
struct Stored {
    Values values;
    QString revision;
    bool ok=false;
};
inline Stored read(const QString &dir,int required) {
    if(!PackFiles::plainDirectoryTree(dir)) return {};
    const QFileInfo info(QDir(dir).filePath(filename));
    if(PackFiles::redirected(info)) return {};
    if(!info.exists()) return {{},"default",true};
    QFile f(info.absoluteFilePath());
    if(!info.isFile() || !f.open(QIODevice::ReadOnly) || f.size()>2048) return {};
    const auto raw=f.read(2049);
    const auto root=QJsonDocument::fromJson(raw).object();
    const auto values=parse(root,required);
    if(raw.size()>2048 || !f.atEnd() || f.error()!=QFileDevice::NoError || !values) return {};
    return {*values,QString::fromLatin1(QCryptographicHash::hash(raw,QCryptographicHash::Sha256).toHex()),true};
}
inline bool save(const QString &dir,int required,const QString &revision,const Values &values) {
    const auto current=read(dir,required);
    if(!current.ok || current.revision!=revision || !parse(values.json(),required)) return false;
    if(current.values==values) return true;
    const auto path=QDir(dir).filePath(filename);
    QSaveFile f(path);
    f.setDirectWriteFallback(false);
    const auto raw=QJsonDocument(values.json()).toJson(QJsonDocument::Compact);
    return f.open(QIODevice::WriteOnly) && f.write(raw)==raw.size() &&
           read(dir,required).revision==revision && f.commit();
}
inline QStringList jvm(int min,int max,int threads) {
    QStringList args;
    if(min) args<<QString("-Xms%1M").arg(min);
    if(max) args<<QString("-Xmx%1M").arg(max);
    if(threads) args<<QString("-XX:ActiveProcessorCount=%1").arg(threads);
    return args;
}
}