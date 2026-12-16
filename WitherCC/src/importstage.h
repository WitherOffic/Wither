#pragma once
#include "packfiles.h"
#include <QTemporaryDir>
#include <QThreadPool>
#include <memory>
#ifndef Q_OS_WIN
#include <sys/stat.h>
#endif

namespace ImportStage {
inline constexpr qsizetype maxStageEntries=250000;
inline const QString receiptSuffix=QStringLiteral(".wither-stage.json");
inline const QString lockSuffix=QStringLiteral(".wither-stage.lock");
inline const QString parkedSuffix=QStringLiteral(".wither-stage-reap");

inline const QStringList &allowedPrefixes() {
    static const QStringList prefixes{".withercc-import-", ".vanilla-", ".wither-server-archive-", ".wither-invite-", ".wither-receive-"
#ifdef Q_OS_WIN
        , ".forge-", ".forge-installer-", ".forge-client-"
#endif
    };
    return prefixes;
}
inline bool knownLeaf(const QString &name,const QStringList &prefixes) {
    for(const auto &prefix:prefixes) if(allowedPrefixes().contains(prefix) && name.startsWith(prefix)) {
        const auto token=name.mid(prefix.size());
        if(token.size()!=6) continue;
        for(const auto c:token)
            if(!((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9'))) return false;
        return true;
    }
    return false;
}
inline bool plainParent(const QString &parent) {
    if(!QDir::isAbsolutePath(parent) || parent.startsWith("//") || QDir::cleanPath(parent)!=parent ||
       !PackFiles::plainDirectoryTree(parent)) return false;
    const auto canonical=QFileInfo(parent).canonicalFilePath();
#ifdef Q_OS_WIN
    return canonical.compare(parent,Qt::CaseInsensitive)==0;
#else
    return canonical==parent;
#endif
}
inline QString identity(const QString &path) {
    const QFileInfo f(path);
    if(!f.isDir() || PackFiles::redirected(f)) return {};
#ifdef Q_OS_WIN
    const auto native=QDir::toNativeSeparators(path).toStdWString();
    const HANDLE handle=CreateFileW(native.c_str(),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(handle==INVALID_HANDLE_VALUE) return {};
    BY_HANDLE_FILE_INFORMATION info{};
    const auto ok=GetFileInformationByHandle(handle,&info);
    CloseHandle(handle);
    if(!ok || !(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) ||
       (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) || (!info.nFileIndexHigh && !info.nFileIndexLow)) return {};
    return QStringLiteral("win:%1:%2:%3:%4:%5").arg(info.dwVolumeSerialNumber).arg(info.nFileIndexHigh)
        .arg(info.nFileIndexLow).arg(info.ftCreationTime.dwHighDateTime).arg(info.ftCreationTime.dwLowDateTime);
#else
    struct stat item{};
    const auto native=QFile::encodeName(path);
    if(lstat(native.constData(),&item)!=0 || !S_ISDIR(item.st_mode) || !item.st_ino) return {};
    return QStringLiteral("posix:%1:%2").arg(qulonglong(item.st_dev)).arg(qulonglong(item.st_ino));
#endif
}
inline bool cleanTree(const QString &folder) {
    if(!PackFiles::plainDirectoryTree(folder)) return false;
    const auto prefix=folder+"/";
    QDirIterator entries(folder,QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System,QDirIterator::Subdirectories);
    qsizetype count=0;
    while(entries.hasNext()) {
        entries.next();
        const auto item=entries.fileInfo();
        if(++count>maxStageEntries || !item.absoluteFilePath().startsWith(prefix) ||
           PackFiles::redirected(item) || (!item.isFile() && !item.isDir())) return false;
    }
    return true;
}
inline bool cleanOne(const QString &parent,const QString &name,const QString &id) {
    if(id.isEmpty() || !plainParent(parent)) return false;
    const QDir base(parent);
    const auto original=base.filePath(name), parked=base.filePath(name+parkedSuffix);
    const QFileInfo from(original), moved(parked);
    if(PackFiles::redirected(from) || PackFiles::redirected(moved) || (from.exists() && moved.exists())) return false;
    if(!from.exists() && !moved.exists()) return true; // Already committed or already cleaned; neither name is the published path.
    if(from.exists()) {
        if(identity(original)!=id || !cleanTree(original)) return false;
#ifdef Q_OS_WIN
        const auto source=QDir::toNativeSeparators(original).toStdWString(), target=QDir::toNativeSeparators(parked).toStdWString();
        if(!MoveFileExW(source.c_str(),target.c_str(),0)) return false;
#else
        if(!QDir(parent).rename(name,name+parkedSuffix)) return false;
#endif
    }
    // A restart during cleaning can continue at this same quarantined name.
    return identity(parked)==id && cleanTree(parked) && QDir(parked).removeRecursively();
}
inline int recover(const QString &parent,const QStringList &prefixes) {
    if(!plainParent(parent) || prefixes.isEmpty()) return 0;
    const QDir base(parent);
    QDirIterator receipts(parent,{"*"+receiptSuffix},QDir::Files|QDir::Hidden|QDir::System|QDir::NoSymLinks);
    int seen=0,cleaned=0;
    while(receipts.hasNext() && seen<128) {
        receipts.next();
        const auto entry=receipts.fileInfo();
        const auto name=entry.fileName().chopped(receiptSuffix.size());
        if(!knownLeaf(name,prefixes)) continue;
        ++seen;
        const auto lockPath=base.filePath(name+lockSuffix);
        if(PackFiles::redirected(entry) || PackFiles::redirected(QFileInfo(lockPath))) continue;
        QLockFile lock(lockPath);
        lock.setStaleLockTime(0); // Never age out a live importer.
        if(!lock.tryLock(0)) continue;
        const QFileInfo check(entry.absoluteFilePath());
        QFile file(check.absoluteFilePath());
        if(!check.isFile() || PackFiles::redirected(check) || check.size()<=0 || check.size()>1024 ||
           !file.open(QIODevice::ReadOnly)) continue;
        QJsonParseError error{};
        const auto data=QJsonDocument::fromJson(file.read(1025),&error).object();
        file.close();
        if(error.error!=QJsonParseError::NoError || data.size()!=3 || data["format"]!=1 || data["name"]!=name ||
           !data["identity"].isString()) continue;
        if(cleanOne(parent,name,data["identity"].toString()) && QFile::remove(check.absoluteFilePath())) ++cleaned;
    }
    return cleaned;
}

inline void recoverAsync(const QString &parent,const QStringList &prefixes) {
    if(prefixes.isEmpty() || !plainParent(parent)) return;
    QThreadPool::globalInstance()->start([parent,prefixes]{ recover(parent,prefixes); });
}

class Directory final {
    QTemporaryDir temporary_;
    QString parent_, name_, identity_, receiptPath_;
    std::unique_ptr<QLockFile> lock_;
    bool valid_=false;
public:
    explicit Directory(const QString &pathTemplate):temporary_(pathTemplate) {
        if(!temporary_.isValid()) return;
        const QFileInfo stage(temporary_.path());
        parent_=stage.absolutePath(); name_=stage.fileName();
        if(!plainParent(parent_) || !knownLeaf(name_,allowedPrefixes())) return;
        identity_=identity(stage.absoluteFilePath());
        if(identity_.isEmpty()) return;
        const QDir base(parent_);
        receiptPath_=base.filePath(name_+receiptSuffix);
        const auto lockPath=base.filePath(name_+lockSuffix);
        if(PackFiles::redirected(QFileInfo(receiptPath_)) || PackFiles::redirected(QFileInfo(lockPath))) return;
        lock_=std::make_unique<QLockFile>(lockPath);
        lock_->setStaleLockTime(0);
        if(!lock_->tryLock(0)) return;
        QFile receipt(receiptPath_);
        if(!receipt.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return;
        const auto record=QJsonDocument(QJsonObject{{"format",1},{"name",name_},{"identity",identity_}}).toJson(QJsonDocument::Compact);
        if(receipt.write(record)!=record.size() || !receipt.flush()) {
            receipt.close(); QFile::remove(receiptPath_); return;
        }
        receipt.close();
        temporary_.setAutoRemove(false);
        valid_=true;
    }
    ~Directory() {
        if(valid_ && cleanOne(parent_,name_,identity_)) QFile::remove(receiptPath_);
    }
    Directory(const Directory &)=delete;
    Directory &operator=(const Directory &)=delete;
    bool isValid() const { return valid_; }
    QString path() const { return temporary_.path(); }
    QString filePath(const QString &path) const { return temporary_.filePath(path); }
};
}