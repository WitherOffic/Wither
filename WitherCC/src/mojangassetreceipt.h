#pragma once
#include "packreadiness.h"
#include <QMutex>
#include <QMutexLocker>
#include <optional>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace MojangAssetReceipt {
#ifdef Q_OS_WIN
struct Proof {
    quint64 file=0;
    qint64 created=0,changed=0,written=0;
    DWORD volume=0;
    QString digest;
    qint64 size=0;
    bool operator==(const Proof &) const=default;
};
inline QHash<QString,Proof> receipts;
inline QMutex mutex;
#endif
class Session {
#ifdef Q_OS_WIN
    bool localNtfs_=false;
    DWORD serial_=0;
#endif
public:
    explicit Session(const QString &root) {
#ifdef Q_OS_WIN
        const auto drive=QDir::toNativeSeparators(root.left(3));
        if(drive.size()!=3 || drive.at(1)!=':' || drive.at(2)!='\\' || !drive.at(0).isLetter() ||
           GetDriveTypeW(drive.toStdWString().c_str())!=DRIVE_FIXED) return;
        wchar_t fs[32]{};
        if(!GetVolumeInformationW(drive.toStdWString().c_str(),nullptr,0,&serial_,nullptr,nullptr,fs,DWORD(std::size(fs))) ||
           QString::fromWCharArray(fs)!="NTFS") return;
        localNtfs_=true;
#else
        Q_UNUSED(root);
#endif
    }
    Session(const Session &)=delete;
    Session &operator=(const Session &)=delete;
    qsizetype reused=0;
    bool enabled() const {
#ifdef Q_OS_WIN
        return localNtfs_;
#else
        return false;
#endif
    }
    std::optional<PackReadiness::State> check(const QString &root,const QString &digest,qint64 size,
                                               qint64 &budget,ContentTransfer &task) {
#ifdef Q_OS_WIN
        using namespace PackReadiness;
        if(!localNtfs_) return {};
        if(task.cancelled() || size<0 || size>budget || !sha1(digest)) return Limit;
        const auto rel="assets/objects/"+digest.left(2)+"/"+digest;
        const auto path=QDir::cleanPath(QDir(root).filePath(rel));
        const auto native=QDir::toNativeSeparators(path);
        const auto expected=QStringLiteral("\\\\?\\")+native;
        const auto file=CreateFileW(expected.toStdWString().c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                                    FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
        if(file==INVALID_HANDLE_VALUE) return {};
        const auto close=qScopeGuard([&]{CloseHandle(file);});
        BY_HANDLE_FILE_INFORMATION info{};
        wchar_t actual[4096]{};
        const auto count=GetFinalPathNameByHandleW(file,actual,DWORD(std::size(actual)),FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
        if(!count || count>=std::size(actual) ||
           QString::fromWCharArray(actual,qsizetype(count)).compare(expected,Qt::CaseInsensitive)!=0 ||
           !GetFileInformationByHandle(file,&info) || info.dwVolumeSerialNumber!=serial_ ||
           (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) || info.nNumberOfLinks!=1)
            return {};
        if(((quint64(info.nFileSizeHigh)<<32)|info.nFileSizeLow)!=quint64(size)) return Unreadable;
        FILE_BASIC_INFO basic{};
        if(!GetFileInformationByHandleEx(file,FileBasicInfo,&basic,sizeof(basic)) ||
           basic.CreationTime.QuadPart<=0 || basic.ChangeTime.QuadPart<=0 || basic.LastWriteTime.QuadPart<=0)
            return {};
        const quint64 id=(quint64(info.nFileIndexHigh)<<32)|info.nFileIndexLow;
        if(!id) return {};
        // This is a process-local integrity optimization, not a local-user anti-tamper boundary.
        // On this NTFS handle no writer or delete/rename can coexist. Do not rely on LastWriteTime
        // alone: common copy/restore tools may preserve it while changing file contents.
        const Proof proof{id,basic.CreationTime.QuadPart,basic.ChangeTime.QuadPart,basic.LastWriteTime.QuadPart,
                          info.dwVolumeSerialNumber,digest,size};
        budget-=size;
        {
            QMutexLocker lock(&mutex);
            const auto prior=receipts.constFind(path);
            if(prior!=receipts.cend() && *prior==proof) {
                ++reused;
                return Match;
            }
        }
        QCryptographicHash sha(QCryptographicHash::Sha1);
        QByteArray bytes(256*1024,Qt::Uninitialized);
        for(qint64 left=size;left>0;) {
            if(task.cancelled()) return Limit;
            DWORD read=0;
            if(!ReadFile(file,bytes.data(),DWORD(qMin(left,qint64(bytes.size()))),&read,nullptr) || !read) return Unreadable;
            sha.addData(QByteArrayView(bytes.constData(),read));
            left-=read;
        }
        if(sha.result().toHex()!=digest.toLatin1()) return Unreadable;
        QMutexLocker lock(&mutex);
        if(receipts.size()>=65536 && !receipts.contains(path)) receipts.clear();
        receipts.insert(path,proof);
        return Match;
#else
        Q_UNUSED(root);Q_UNUSED(digest);Q_UNUSED(size);Q_UNUSED(budget);Q_UNUSED(task);
        return {};
#endif
    }
};
}