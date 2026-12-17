#pragma once
#include "launcherupdatetrust.h"
#include "witherinstalledupdateslot.h"
#include <QFile>
#include <QDir>

#ifdef Q_OS_WIN
#include <winver.h>
#include <vector>
namespace WitherInstalledUpdate {
namespace FullInstaller {
// A lease is an exact local signed EXE matching the compiled channel. It is not
// permission to execute until the installer has a crash-safe handoff contract.
struct Verified {
    LauncherUpdateTrust::Release release;
    QString file;
    std::vector<std::shared_ptr<void>> pins;
    explicit operator bool() const { return release.sha256.size()==32 && !pins.empty(); }
};
inline bool product(const QString &path,const QString &version) {
    const auto p=QDir::toNativeSeparators(path).toStdWString();
    DWORD ignored=0,n=GetFileVersionInfoSizeW(p.c_str(),&ignored);
    if(!n || n>64*1024) return false;
    QByteArray info(int(n),0);
    if(!GetFileVersionInfoW(p.c_str(),0,n,info.data())) return false;
    void *raw=nullptr; UINT bytes=0;
    if(!VerQueryValueW(info.constData(),L"\\",&raw,&bytes) || !raw || bytes<sizeof(VS_FIXEDFILEINFO)) return false;
    const auto *v=static_cast<VS_FIXEDFILEINFO *>(raw);
    if(v->dwSignature!=VS_FFI_SIGNATURE ||
       QStringLiteral("%1.%2.%3").arg(HIWORD(v->dwFileVersionMS)).arg(LOWORD(v->dwFileVersionMS)).
       arg(HIWORD(v->dwFileVersionLS))!=version || LOWORD(v->dwFileVersionLS)!=0) return false;
    if(!VerQueryValueW(info.constData(),L"\\VarFileInfo\\Translation",&raw,&bytes) || bytes<4 || !raw) return false;
    const auto *lang=static_cast<unsigned short *>(raw);
    const auto table=QStringLiteral("\\StringFileInfo\\%1%2\\").arg(uint(lang[0]),4,16,QChar(u'0')).arg(uint(lang[1]),4,16,QChar(u'0'));
    const auto get=[&](const QString &field){
        void *value=nullptr; UINT count=0;
        return VerQueryValueW(info.constData(),(table+field).toStdWString().c_str(),&value,&count) && value && count>0 && count<=256 ?
            QString::fromWCharArray(static_cast<const wchar_t *>(value),qsizetype(count-1)) : QString();
    };
    return get(QStringLiteral("ProductName"))==QStringLiteral("Wither Setup") &&
        get(QStringLiteral("OriginalFilename"))==QStringLiteral("WitherInstaller.dll") &&
        get(QStringLiteral("ProductVersion"))==version;
}
inline bool machine(QFile &f) {
    if(!f.seek(0)) return false;
    auto d=f.read(64);
    if(d.size()!=64 || !d.startsWith("MZ")) return false;
    quint32 pos=0;
    for(int i=0;i<4;++i) pos|=quint32(uchar(d[60+i]))<<(i*8);
    if(pos<64 || pos>65536 || !f.seek(pos)) return false;
    auto pe=f.read(26);
    return pe.size()==26 && pe.left(4)==QByteArray("PE\0\0",4) &&
        uchar(pe[4])==0x64 && uchar(pe[5])==0x86 && (uchar(pe[22])&0x02) && !(uchar(pe[23])&0x20) &&
        uchar(pe[24])==0x0b && uchar(pe[25])==0x02;
}
inline Verified inspect(const QString &ownedSlot,const QByteArray &manifest,const LauncherUpdateTrust::Policy &policy) {
    const auto checked=LauncherUpdateTrust::checkWindowsInstaller(manifest,policy);
    if(checked.status!=LauncherUpdateTrust::Status::Available) return {};
    const auto handoff=QDir(ownedSlot).filePath(QStringLiteral("handoff"));
    auto path=QDir(handoff).filePath(QStringLiteral("WitherInstaller.exe"));
    Verified v{checked.release,path,{}};
    if(!Detail::pinTree(handoff,v.pins)) return {};
    const auto exactDir=[&] {
        const auto entries=QDir(handoff).entryList(QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot);
        return entries==QStringList{QStringLiteral("WitherInstaller.exe")};
    };
    if(!exactDir()) return {};
    auto filePin=Detail::pin(path,false);
    if(!filePin) return {};
    v.pins.push_back(std::move(filePin));
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly) || !machine(f) ||
       !LauncherUpdateTrust::verifyPackage(f,checked.release) || !product(path,checked.release.version) || !exactDir()) return {};
    return v;
}
}
}
#endif
