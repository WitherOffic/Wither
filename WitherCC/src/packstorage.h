#pragma once
#include "packfiles.h"
#include <QDateTime>
#include <QVariantMap>
#include <limits>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace PackStorage {
inline qint64 measure(const QString &path,bool &partial) {
    QList<QString> dirs{path};
    qint64 bytes=0;
    qsizetype entries=0;
    while(!dirs.isEmpty()) {
        const auto dir=dirs.takeLast();
        const QFileInfo slot(dir);
        if(PackFiles::redirected(slot)) {partial=true;continue;}
        if(!slot.exists()) continue;
        if(!slot.isDir() || !slot.isReadable() || !PackFiles::plainDirectoryTree(dir)) {partial=true;continue;}
        QDirIterator it(dir,QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System);
        while(it.hasNext()) {
            it.next();
            if(++entries>25000) {partial=true;return bytes;}
            const auto info=it.fileInfo();
            if(PackFiles::redirected(info)) {partial=true;continue;}
            if(info.isDir()) dirs.append(info.absoluteFilePath());
            else if(info.isFile()) bytes+=qBound<qint64>(0,info.size(),std::numeric_limits<qint64>::max()-bytes);
        }
    }
    return bytes;
}
inline QStringList allowed() {
    return {"mojang-versions.json","forge-promotions.json","forge.xml","neoforge.xml","neo-legacy.xml"};
}
inline QVariantMap candidate(const QString &root,const QString &name) {
#ifdef Q_OS_WIN
    if(!allowed().contains(name) || !PackFiles::plainDirectoryTree(root+"/cache")) return {};
    const QFileInfo info(root+"/cache/"+name);
    const auto now=QDateTime::currentMSecsSinceEpoch();
    const auto written=info.lastModified().toMSecsSinceEpoch();
    if(!info.isFile() || !info.isWritable() || PackFiles::redirected(info) ||
       written<=0 || written>=now-2LL*24*60*60*1000) return {};
    return {{"name",name},{"bytes",info.size()},{"written",written}};
#else
    Q_UNUSED(root);Q_UNUSED(name);
    return {};
#endif
}
inline bool removeCandidate(const QString &root,const QVariantMap &prior) {
#ifdef Q_OS_WIN
    const auto name=prior.value("name").toString();
    const auto current=candidate(root,name);
    if(current.isEmpty() || prior.isEmpty() || current.value("written").toLongLong()!=prior.value("written").toLongLong() ||
       current.value("bytes").toLongLong()!=prior.value("bytes").toLongLong()) return false;
    const auto target=QDir::toNativeSeparators(QDir::cleanPath(root+"/cache/"+name));
    if(target.size()<3 || target.at(1)!=':' || target.at(2)!='\\') return false;
    const auto file=CreateFileW(target.toStdWString().c_str(),DELETE|FILE_READ_ATTRIBUTES,0,nullptr,OPEN_EXISTING,
                                FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file==INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info{};
    wchar_t actual[4096]{};
    const auto n=GetFinalPathNameByHandleW(file,actual,4096,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
    bool removed=false;
    if(n>0 && n<4096 && QString::fromWCharArray(actual,n).compare(QStringLiteral("\\\\?\\")+target,Qt::CaseInsensitive)==0 &&
       GetFileInformationByHandle(file,&info) &&
       !(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_READONLY)) &&
       info.nNumberOfLinks==1) {
        const quint64 size=(quint64(info.nFileSizeHigh)<<32)|info.nFileSizeLow;
        const quint64 time=(quint64(info.ftLastWriteTime.dwHighDateTime)<<32)|info.ftLastWriteTime.dwLowDateTime;
        constexpr quint64 epoch=116444736000000000ULL;
        if(time>=epoch && (time-epoch)/10000==prior.value("written").toULongLong() && size==prior.value("bytes").toULongLong()) {
            FILE_DISPOSITION_INFO disposition{TRUE};
            removed=SetFileInformationByHandle(file,FileDispositionInfo,&disposition,sizeof(disposition));
        }
    }
    CloseHandle(file);
    return removed;
#else
    Q_UNUSED(root);Q_UNUSED(prior);
    return false;
#endif
}
}
