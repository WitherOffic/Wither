#pragma once
#include <QtGlobal>
#ifdef Q_OS_WIN
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QString>
#include <windows.h>
#include <shlobj.h>
#include <memory>
#include <vector>

namespace WitherInstalledUpdate {
// Standalone authorization primitive. It never writes, executes, or enables the updater.
// Callers must also authenticate the installed baseline and every signed generation.
struct Slot {
    QString root,profile,installHome,installId;
    std::vector<std::shared_ptr<void>> pins;
    explicit operator bool() const { return !root.isEmpty() && !pins.empty(); }
};
namespace Detail {
inline bool ordinaryLocalPath(const QString &path) {
    return path.size()>3 && path[0].isLetter() && path[1]==u':' && path[2]==u'/' &&
        !path.contains(u'\\') && !path.mid(2).contains(u':') && !path.endsWith(u'/') &&
        QDir::cleanPath(path)==path &&
        GetDriveTypeW(QDir::toNativeSeparators(path.left(3)).toStdWString().c_str())==DRIVE_FIXED;
}
inline std::shared_ptr<void> pin(const QString &path,bool directory) {
    const auto flags=FILE_FLAG_OPEN_REPARSE_POINT|(directory?FILE_FLAG_BACKUP_SEMANTICS:0);
    const auto h=CreateFileW(QDir::toNativeSeparators(path).toStdWString().c_str(),
        directory?FILE_READ_ATTRIBUTES:GENERIC_READ,FILE_SHARE_READ|(directory?FILE_SHARE_WRITE:0),
        nullptr,OPEN_EXISTING,flags,nullptr);
    if(h==INVALID_HANDLE_VALUE) return {};
    std::shared_ptr<void> result(h,[](void *value){ CloseHandle(value); });
    BY_HANDLE_FILE_INFORMATION stat{};
    if(!GetFileInformationByHandle(h,&stat) || (stat.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) ||
        bool(stat.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=directory || (!directory && stat.nNumberOfLinks!=1))
        return {};
    return result;
}
inline bool pinTree(const QString &path,std::vector<std::shared_ptr<void>> &pins) {
    if(!ordinaryLocalPath(path)) return false;
    QString sub=path.left(3);
    for(const auto &part:path.mid(3).split(u'/')) {
        if(part.isEmpty() || part.endsWith(u'.') || part.endsWith(u' ')) return false;
        sub+=(sub.endsWith(u'/')?QString():QString(u'/'))+part;
        auto h=pin(sub,true);
        if(!h) return false;
        pins.push_back(std::move(h));
    }
    return true;
}
inline QString knownLocalAppData() {
    PWSTR p=nullptr;
    const auto hr=SHGetKnownFolderPath(FOLDERID_LocalAppData,KF_FLAG_DONT_VERIFY,nullptr,&p);
    const auto path=SUCCEEDED(hr)&&p?QDir::fromNativeSeparators(QString::fromWCharArray(p)):QString();
    CoTaskMemFree(p);
    return path;
}
inline bool exactInstallMarker(const QString &path,const QString &id,std::vector<std::shared_ptr<void>> &pins) {
    auto h=pin(path,false);
    if(!h) return false;
    char bytes[51]{};
    DWORD size=0;
    if(!ReadFile(h.get(),bytes,sizeof bytes,&size,nullptr) ||
        QByteArray(bytes,qsizetype(size))!=QByteArrayLiteral("Wither.Install.v1:")+id.toLatin1()) return false;
    pins.push_back(std::move(h));
    return true;
}
}
inline Slot open(const QString &runningRegisteredBootstrap) {
    // Requires exact bootstrap identity from the registered Windows installation, not merely an EXE basename.
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Wither"),QSettings::Registry64Format);
    const auto home=QDir::fromNativeSeparators(reg.value(QStringLiteral("InstallLocation")).toString());
    const auto id=reg.value(QStringLiteral("WitherId")).toString();
    static const QRegularExpression guid(QStringLiteral(R"(\A[0-9a-fA-F]{32}\z)"));
    const auto bootstrap=QDir::fromNativeSeparators(runningRegisteredBootstrap);
    if(!guid.match(id).hasMatch() || !Detail::ordinaryLocalPath(home) ||
        bootstrap.compare(home+QStringLiteral("/Wither.exe"),Qt::CaseInsensitive)!=0) return {};
    const auto local=Detail::knownLocalAppData();
    if(!Detail::ordinaryLocalPath(local)) return {};
    const auto base=local+QStringLiteral("/Wither");
    Slot s{base+QStringLiteral("/UpdateSlot-v1"),base+QStringLiteral("/WitherCCData"),home,id,{}};
    if(!Detail::pinTree(home,s.pins) ||
        !Detail::exactInstallMarker(home+QStringLiteral("/.wither-install-v1"),id,s.pins) ||
        !Detail::pinTree(s.root,s.pins) || !Detail::pinTree(s.profile,s.pins) ||
        QFileInfo(home+QStringLiteral("/WitherCCData")).exists() ||
        QFileInfo(home+QStringLiteral("/WitherCCData")).isSymLink()) return {};
    auto exe=Detail::pin(bootstrap,false);
    if(!exe) return {};
    s.pins.push_back(std::move(exe));
    return s;
}
}
#endif
