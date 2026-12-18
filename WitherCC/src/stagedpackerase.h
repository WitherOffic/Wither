#pragma once
#include "packfiles.h"
#include <QElapsedTimer>
#include <QThread>
#include <QScopeGuard>
#include <optional>

namespace StagedPackErase {
struct Result { bool complete=false, changed=false; quint32 systemError=0; };
struct Identity { quint32 volume=0, high=0, low=0; quint64 created=0; bool operator==(const Identity &) const=default; };
#ifdef Q_OS_WIN
inline bool matchesPath(HANDLE f,const QString &path) {
    wchar_t result[32768];
    const auto n=GetFinalPathNameByHandleW(f,result,32768,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
    if(!n || n>=32768) return false;
    const auto actual=QDir::fromNativeSeparators(QString::fromWCharArray(result,int(n)));
    return actual.compare(QDir::fromNativeSeparators(path),Qt::CaseInsensitive)==0;
}
inline bool same(const BY_HANDLE_FILE_INFORMATION &a,const BY_HANDLE_FILE_INFORMATION &b) {
    return a.dwVolumeSerialNumber==b.dwVolumeSerialNumber && a.nFileIndexHigh==b.nFileIndexHigh &&
           a.nFileIndexLow==b.nFileIndexLow;
}
inline bool checked(HANDLE h,const QString &path,bool directory,BY_HANDLE_FILE_INFORMATION &i) {
    return GetFileInformationByHandle(h,&i) && !(i.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) &&
           bool(i.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)==directory && matchesPath(h,path);
}
inline Identity identity(const BY_HANDLE_FILE_INFORMATION &i) {
    return {i.dwVolumeSerialNumber,i.nFileIndexHigh,i.nFileIndexLow,
            (quint64(i.ftCreationTime.dwHighDateTime)<<32)|i.ftCreationTime.dwLowDateTime};
}
inline std::optional<Identity> capture(const QString &path,bool directory) {
    if(!PackFiles::plainDirectoryTree(QFileInfo(path).absolutePath())) return {};
    const auto name=(QStringLiteral("\\\\?\\")+QDir::toNativeSeparators(path)).toStdWString();
    const auto h=CreateFileW(name.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                             nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if(h==INVALID_HANDLE_VALUE) return {};
    const auto close=qScopeGuard([&]{CloseHandle(h);});
    BY_HANDLE_FILE_INFORMATION i{};
    if(!checked(h,path,directory,i)) return {};
    return identity(i);
}
inline bool missing(const QString &path) {
    const auto name=(QStringLiteral("\\\\?\\")+QDir::toNativeSeparators(path)).toStdWString();
    if(GetFileAttributesW(name.c_str())!=INVALID_FILE_ATTRIBUTES) return false;
    const auto error=GetLastError();
    return error==ERROR_FILE_NOT_FOUND || error==ERROR_PATH_NOT_FOUND;
}
#endif
inline Result exactEntry(const QString &stage,const QString &path,bool directory,QElapsedTimer &retryBudget,const Identity *authorized=nullptr) {
    const auto contained=[&] {
        const QFileInfo f(path);
        return path.startsWith(stage+"/") && PackFiles::plainDirectoryTree(f.absolutePath()) &&
               !PackFiles::redirected(f) && (directory?f.isDir():f.isFile());
    };
    if(!contained()) return {};
#ifdef Q_OS_WIN
    const auto name=QStringLiteral("\\\\?\\")+QDir::toNativeSeparators(path);
    const auto native=name.toStdWString();
    constexpr DWORD mode=FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS;
    const auto probe=CreateFileW(native.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                                 nullptr,OPEN_EXISTING,mode,nullptr);
    if(probe==INVALID_HANDLE_VALUE) return {false,false,GetLastError()};
    auto closeProbe=qScopeGuard([&]{CloseHandle(probe);});
    BY_HANDLE_FILE_INFORMATION expected{};
    if(!checked(probe,path,directory,expected) || (authorized && identity(expected)!=*authorized)) return {};
    for(;;) {
        if(!contained()) return {};
        const auto h=CreateFileW(native.c_str(),DELETE|FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,
                                  nullptr,OPEN_EXISTING,mode,nullptr);
        if(h==INVALID_HANDLE_VALUE) {
            const auto code=GetLastError();
            if(code!=ERROR_SHARING_VIOLATION) return {false,false,code};
            if(!retryBudget.isValid()) retryBudget.start();
            if(retryBudget.elapsed()>=1200) return {false,false,code};
            QThread::msleep(60);
            continue;
        }
        auto closeHandle=qScopeGuard([&]{CloseHandle(h);});
        BY_HANDLE_FILE_INFORMATION actual{};
        if(!checked(h,path,directory,actual) || !same(expected,actual)) return {};
        FILE_DISPOSITION_INFO removal{TRUE};
        if(!SetFileInformationByHandle(h,FileDispositionInfo,&removal,sizeof(removal)))
            return {false,false,GetLastError()};
        CloseHandle(h); closeHandle.dismiss();
        CloseHandle(probe); closeProbe.dismiss();
        // Name may remain until pre-existing sharing handles exit.
        for(;;) {
            const auto attrs=GetFileAttributesW(native.c_str());
            const auto code=(attrs==INVALID_FILE_ATTRIBUTES)?GetLastError():DWORD(ERROR_SHARING_VIOLATION);
            if(code==ERROR_FILE_NOT_FOUND || code==ERROR_PATH_NOT_FOUND) return {true,true,0};
            if(code!=ERROR_ACCESS_DENIED && code!=ERROR_SHARING_VIOLATION) return {false,true,code};
            if(!retryBudget.isValid()) retryBudget.start();
            if(retryBudget.elapsed()>=1200) return {false,true,code};
            QThread::msleep(60);
        }
    }
#else
    Q_UNUSED(retryBudget); Q_UNUSED(authorized);
    const bool removed=directory?QDir().rmdir(path):QFile::remove(path);
    return {removed,removed,0};
#endif
}
}
