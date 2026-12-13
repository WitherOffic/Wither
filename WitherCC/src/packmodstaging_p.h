#pragma once
#include "contentdownload.h"
#include "modjarcache.h"
#include "packmodplan_p.h"
#include "packmodjournal_p.h"
#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#else
#include <sys/stat.h>
#endif

namespace PackModInstall::Staging {
using ModrinthContent::Asset;

using ContentDownload::Sink;

inline bool digestMatches(QFile &file, const Asset &asset, const ContentTransfer &task) {
    if (file.size() != asset.size || !file.seek(0)) return false;
    QCryptographicHash sha(QCryptographicHash::Sha512);
    for (qint64 left = asset.size; left > 0;) {
        if (task.cancelled()) return false;
        const auto chunk = file.read(qMin<qint64>(left,128*1024));
        if (chunk.isEmpty()) return false;
        sha.addData(chunk);
        left -= chunk.size();
    }
    return file.size() == asset.size && sha.result() == asset.hash;
}

// Reject an arbitrary ZIP renamed to .jar. Do not execute classes or extract
// any entries onto disk. Library JARs need not carry a loader descriptor.
inline bool hasJarContent(const WorldZip::Layout &layout) {
    for (const auto &entry : layout.entries) {
        if (entry.directory || !entry.size) continue;
        const auto &path = entry.path;
        if (path.endsWith(".class") || path == "META-INF/MANIFEST.MF" ||
            path == "fabric.mod.json" || path == "quilt.mod.json" || path == "mcmod.info" ||
            path == "META-INF/mods.toml" || path == "META-INF/neoforge.mods.toml") return true;
    }
    return false;
}

// Keep the verified file open through publication and rollback. On Windows
// the same non-shareable handle owns creation, rename and deletion.
struct Staged {
    Asset asset;
    QString temp, target;
    QFile file;
    bool created = false, published = false;
    Staged(const Asset &asset, const QString &path, const QString &mods)
        : asset(asset), temp(path), target(QDir(mods).filePath(asset.name)) {}

#ifdef Q_OS_WIN
    HANDLE handle() const { return reinterpret_cast<HANDLE>(_get_osfhandle(file.handle())); }
    bool create() {
        const auto path = QDir::toNativeSeparators(temp).toStdWString();
        HANDLE h = CreateFileW(path.c_str(),GENERIC_READ | GENERIC_WRITE | DELETE,0,nullptr,
                               CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        const int fd = _open_osfhandle(reinterpret_cast<intptr_t>(h),_O_BINARY | _O_RDWR);
        if (fd < 0 || !file.open(fd,QIODevice::ReadWrite,QFileDevice::AutoCloseHandle)) {
            FILE_DISPOSITION_INFO drop{TRUE};
            SetFileInformationByHandle(h,FileDispositionInfo,&drop,sizeof(drop));
            if (fd < 0) CloseHandle(h); else _close(fd);
            return false;
        }
        created = true;
        return true;
    }
    bool publish() {
        published = Journal::renameNew(file,target);
        return published;
    }
    bool discard() {
        if (!created) return true;
        FILE_DISPOSITION_INFO drop{TRUE};
        const bool ok = SetFileInformationByHandle(handle(),FileDispositionInfo,&drop,sizeof(drop));
        file.close();
        return ok;
    }
#else
    bool create() {
        file.setFileName(temp);
        created = file.open(QIODevice::NewOnly | QIODevice::ReadWrite);
        return created;
    }
    bool owns(const QString &path) const {
        struct stat fd{}, entry{};
        return PackFiles::plainDirectoryTree(QFileInfo(path).absolutePath()) &&
               ::fstat(file.handle(),&fd) == 0 && ::lstat(QFile::encodeName(path).constData(),&entry) == 0 &&
               S_ISREG(entry.st_mode) && fd.st_dev == entry.st_dev && fd.st_ino == entry.st_ino;
    }
    bool publish() {
        published = owns(temp) && PackFiles::publishNewLocalFile(temp,target);
        return published;
    }
    bool discard() {
        if (!created) return true;
        bool ok = true;
        if (published) ok = owns(target) && QFile::remove(target);
        return owns(temp) && QFile::remove(temp) && ok;
    }
#endif
    bool finish() {
#ifndef Q_OS_WIN
        if (!owns(temp) || !QFile::remove(temp)) return false;
#endif
        file.close();
        return true;
    }
};

inline QString prepare(Staged &item, const Download &download, ContentTransfer &task,
                   qint64 expected, qint64 &downloaded, qint64 &expanded, QFile *local = nullptr,
                   const QString &cacheProfile = {}) {
    if (!PackFiles::plainDirectoryTree(QFileInfo(item.temp).absolutePath()) || !item.create()) return "stage";
    const auto &asset = item.asset;
    const auto cached=(!local && ModJarCache::official(asset.url))
        ? ModJarCache::entry(cacheProfile,asset.name,asset.size,asset.hash):QString{};
    const bool cacheHit=!cached.isEmpty() && QFileInfo::exists(cached) &&
                        ModJarCache::read(cached,item.file,asset.size,asset.hash,task);
    if(task.cancelled()) return "cancelled";
    if(!cacheHit && item.file.pos() && (!item.file.resize(0) || !item.file.seek(0))) return "write";
    Sink sink(item.file,task,asset.size);
    bool received = cacheHit;
    if(cacheHit) {
        task.copied.fetch_add(asset.size);
    } else if (local) {
        if (local->size() != asset.size || !local->seek(0)) return "backup-changed";
        while (!task.cancelled() && !local->atEnd()) {
            const auto part = local->read(128*1024);
            if (part.isEmpty()) return "backup-changed";
            if (sink.write(part) != part.size()) break;
        }
        received = local->pos() == asset.size;
    } else {
        task.downloading = true;
        received = download(asset.url,asset.size,sink,task);
        task.downloading = false;
    }
    if (task.cancelled()) return "cancelled";
    if (sink.failed) return "write";
    if (!received) return local ? "backup-changed" : "download";
    if (!Journal::sync(item.file)) return "write";
    if (item.file.size() != asset.size) return "size";
    task.verifying = true;
    const auto restore = qScopeGuard([&]{
        task.verifying = false;
        task.expected = expected;
        task.copied = downloaded;
    });
    downloaded += asset.size;
    if (!digestMatches(item.file,asset,task)) return "sha512";
    WorldZip::Layout layout;
    if (!WorldZip::inspect(item.file,layout,task,false) || !hasJarContent(layout) ||
        layout.payloadBytes > WorldZip::ByteLimit-expanded ||
        !WorldZip::verifyWorldPayload(item.file,layout,task)) return "jar";
    if(!cacheHit) ModJarCache::remember(cached,item.file,asset.size,asset.hash,task);
    if(task.cancelled()) return "cancelled";
    expanded += layout.payloadBytes;
    return {};
}
}
