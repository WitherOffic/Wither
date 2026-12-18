#pragma once
#include "witherscope.h"
#include "launchermemory.h"
#include "launcherupdatecheck.h"
#include <QObject>
#ifdef Q_OS_MACOS
#include "macmessagenotice.h"
#include <QGuiApplication>
#endif
#include <QProcess>
#include <QRegularExpression>
#include <QFile>
#include <vector>
#include <functional>
#include <utility>

#include <QVariantMap>
#include <QSettings>
#include <QDir>
#include <QFileInfo>
#include <QUrl>
#include <QDesktopServices>
#include <QStandardPaths>
#include <QDataStream>
#include <QIODevice>
#include <QBuffer>
#include <QStorageInfo>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <tlhelp32.h>
#include <winver.h>
#include "packfiles.h"

#endif

class SettingsBridge final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool managedUninstallAvailable READ managedUninstallAvailable CONSTANT)
    Q_PROPERTY(bool managedUninstallBusy READ managedUninstallBusy NOTIFY managedUninstallChanged)
    Q_PROPERTY(QString managedUninstallNotice READ managedUninstallNotice NOTIFY managedUninstallChanged)
    Q_PROPERTY(int memoryLimit READ memoryLimit CONSTANT)
    Q_PROPERTY(bool systemMotion READ systemMotion CONSTANT)
    Q_PROPERTY(QString logsPath READ logsPath CONSTANT)
    Q_PROPERTY(QString dataDisplayPath READ dataDisplayPath CONSTANT)
    Q_PROPERTY(double diskAvailable READ diskAvailable NOTIFY diskChanged)
    Q_PROPERTY(LauncherUpdateCheck* launcherUpdates READ launcherUpdates CONSTANT)
public:
    explicit SettingsBridge(bool interactive, bool hardwareFixture,WitherScope scope,QObject *parent=nullptr):
        QObject(parent),interactive_(interactive),hardwareFixture_(hardwareFixture),scope_(std::move(scope)),launcherUpdates_(interactive,this){}
    LauncherUpdateCheck *launcherUpdates() {return &launcherUpdates_;}
    bool managedUninstallAvailable() const { return !managedUninstaller().isEmpty(); }
    bool managedUninstallBusy() const { return uninstallBusy_; }
    QString managedUninstallNotice() const { return uninstallNotice_; }
    void bindManagedUninstall(std::function<void()> handler) { uninstallHandler_=std::move(handler); }
    void setManagedUninstallStatus(bool busy,const QString &notice) {
        uninstallBusy_=busy;uninstallNotice_=notice;emit managedUninstallChanged();
    }
    Q_INVOKABLE bool openManagedUninstaller() {
        if(uninstallBusy_ || !uninstallHandler_ || !managedUninstallAvailable()) return false;
        uninstallHandler_();
        return true;
    }
    bool spawnManagedUninstaller() const {
        const auto exe=managedUninstaller();
        // The helper's normal UI still makes the irreversible deletion choice.
        return !exe.isEmpty() && QProcess::startDetached(exe,{},QFileInfo(exe).absolutePath());
    }
    double diskAvailable() const { return double(diskAvailable_); }
    Q_INVOKABLE void refreshDisk() {
        if(!interactive_ || diskReading_ || scope_.root.isEmpty()) return;
        diskReading_=true;
        auto *watcher=new QFutureWatcher<qint64>(this);
        connect(watcher,&QFutureWatcher<qint64>::finished,this,[this,watcher]{
            const auto value=watcher->result();
            diskReading_=false;
            watcher->deleteLater();
            if(value<0 || diskAvailable_==value) return;
            diskAvailable_=value;
            emit diskChanged();
        });
        watcher->setFuture(QtConcurrent::run([path=scope_.root]()->qint64 {
            QDir probe(path);
            // The profile directory may not exist on a fresh install yet.
            for(int i=0;i<32 && !probe.exists();++i) {
                // cdUp() requires the immediate parent to exist; a new data
                // path can have several missing ancestors on a valid drive.
                const auto current=probe.absolutePath();
                const auto parent=QFileInfo(current).absolutePath();
                if(parent.isEmpty() || parent==current) return -1;
                probe.setPath(parent);
            }
            if(!probe.exists())return -1;
            const QStorageInfo drive(probe.absolutePath());
            return drive.isValid() && drive.isReady() ? drive.bytesAvailable() : -1;
        }));
    }
    QVariantMap load() const { return interactive_ && scope_.settingsAllowed() ? scope_.settings().value("ui/launcherSettings").toMap() : QVariantMap{}; }
    Q_INVOKABLE bool save(const QVariantMap &values) const {
        if(!interactive_) return true;
        if(!scope_.settingsAllowed()) return false;
        auto prefs=scope_.settings(); prefs.setValue("ui/launcherSettings",values); prefs.sync();
        return prefs.status()==QSettings::NoError;
    }
    int memoryLimit() const {
        return interactive_ || hardwareFixture_ ? LauncherMemory::safeLimitMiB() : LauncherMemory::MaximumMiB;
    }
    bool systemMotion() const {
#ifdef Q_OS_WIN
        BOOL animate=TRUE;
        if(SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animate,0)) return animate;
#endif
        return true;
    }

    QString logsPath() const {
        return interactive_ ? QDir(dataPath()).filePath("logs") : QStringLiteral("C:/Wither-Fixture/logs");
    }
    QString dataDisplayPath() const { return interactive_ ? QDir::toNativeSeparators(scope_.root) : QStringLiteral("C:/Wither-Fixture/data"); }
    Q_INVOKABLE bool openData() const { return openFolder(dataPath()); }
    Q_INVOKABLE bool openLogs() const { return openFolder(logsPath()); }
    Q_INVOKABLE void requestMacNotifications() const {
#ifdef Q_OS_MACOS
        if(interactive_ && QGuiApplication::platformName()==QStringLiteral("cocoa"))
            MacMessageNotice::requestPermission();
#endif
    }
    Q_INVOKABLE bool playSample() const {
#ifdef Q_OS_WIN
        if(!interactive_) return false;
        // Exact LauncherNoticeSound profile; PCM remains alive for async playback.
        static const QByteArray wave=[] {
            constexpr int rate=44100, duration=240, frames=rate*duration/1000;
            constexpr double pi=3.14159265358979323846;
            QByteArray bytes;
            QDataStream out(&bytes,QIODevice::WriteOnly); out.setByteOrder(QDataStream::LittleEndian);
            out.writeRawData("RIFF",4); out<<quint32(36+frames*2); out.writeRawData("WAVEfmt ",8);
            out<<quint32(16)<<quint16(1)<<quint16(1)<<quint32(rate)<<quint32(rate*2)<<quint16(2)<<quint16(16);
            out.writeRawData("data",4); out<<quint32(frames*2);
            for(int i=0;i<frames;++i){
                const double t=double(i)/rate, phase=t*2*pi;
                const double tail=std::clamp((.240-t)/.065,0.,1.), attack=std::sin(std::min(1.,t/.013)*pi/2);
                const double s=(.21*std::sin(phase*196)*std::exp(-16*t)+.115*std::sin(phase*317)*std::exp(-23*t)+.045*std::sin(phase*489)*std::exp(-42*t))*attack*attack*tail*tail;
                out<<qint16(std::lround(32767*s));
            }
            return bytes;
        }();
        return PlaySoundW(reinterpret_cast<LPCWSTR>(wave.constData()),nullptr,SND_MEMORY|SND_ASYNC|SND_NODEFAULT);
#elif defined(Q_OS_MACOS)
        return interactive_ && QGuiApplication::platformName()==QStringLiteral("cocoa") && MacMessageNotice::playSample();
#else
        return false;
#endif
    }
signals:
    void diskChanged();
    void managedUninstallChanged();
private:
    QString managedUninstaller() const {
#ifdef Q_OS_WIN
        if(!interactive_ || !scope_.portable) return {};
        // Installed Qt runs inside an extracted runtime, launched by the stable
        // owned Wither.exe. A nearby file or a random HKCU entry is insufficient.
        DWORD parentPid=0;
        const HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
        if(snapshot==INVALID_HANDLE_VALUE) return {};
        PROCESSENTRY32W row{}; row.dwSize=sizeof(row);
        if(Process32FirstW(snapshot,&row)) do {
            if(row.th32ProcessID==GetCurrentProcessId()) { parentPid=row.th32ParentProcessID; break; }
        } while(Process32NextW(snapshot,&row));
        CloseHandle(snapshot);
        const HANDLE parent=parentPid?OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,parentPid):nullptr;
        if(!parent) return {};
        wchar_t image[32768]; DWORD size=DWORD(sizeof(image)/sizeof(*image));
        FILETIME pc{},pe{},pk{},pu{},cc{},ce{},ck{},cu{};
        const bool ok=QueryFullProcessImageNameW(parent,0,image,&size) &&
            GetProcessTimes(parent,&pc,&pe,&pk,&pu) &&
            GetProcessTimes(GetCurrentProcess(),&cc,&ce,&ck,&cu) && CompareFileTime(&pc,&cc)<=0;
        CloseHandle(parent);
        if(!ok) return {};
        const QFileInfo host(QDir::fromNativeSeparators(QString::fromWCharArray(image,qsizetype(size))));
        const auto dir=host.absolutePath();
        if(host.fileName().compare("Wither.exe",Qt::CaseInsensitive)!=0 || !host.isFile() ||
           PackFiles::redirected(host) || !PackFiles::plainDirectoryTree(dir)) return {};
        QSettings reg(QStringLiteral(R"(HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Uninstall\Wither)"),QSettings::NativeFormat);
        const auto registered=QDir::fromNativeSeparators(reg.value("InstallLocation").toString());
        const auto token=reg.value("WitherId").toString();
        static const QRegularExpression guid(QStringLiteral(R"(\A[0-9A-Fa-f]{32}\z)"));
        if(registered.compare(dir,Qt::CaseInsensitive)!=0 || !guid.match(token).hasMatch()) return {};
        const QFileInfo marker(QDir(dir).filePath(".wither-install-v1"));
        QFile receipt(marker.absoluteFilePath());
        const auto expected=QByteArrayLiteral("Wither.Install.v1:")+token.toLatin1();
        if(!marker.isFile() || PackFiles::redirected(marker) || !receipt.open(QIODevice::ReadOnly) ||
           receipt.size()!=expected.size() || receipt.readAll()!=expected) return {};
        const QFileInfo helper(QDir(dir).filePath("WitherUninstall.exe"));
        const auto path=helper.absoluteFilePath();
        if(!helper.isFile() || PackFiles::redirected(helper) ||
           reg.value("UninstallString").toString().compare("\""+QDir::toNativeSeparators(path)+"\"",Qt::CaseInsensitive)!=0) return {};
        const auto native=QDir::toNativeSeparators(path).toStdWString();
        DWORD unused=0;
        const auto bytes=GetFileVersionInfoSizeW(native.c_str(),&unused);
        if(!bytes || bytes>1024*1024) return {};
        std::vector<char> version(bytes);
        if(!GetFileVersionInfoW(native.c_str(),0,bytes,version.data())) return {};
        struct Translation { WORD language, codepage; };
        void *raw=nullptr; UINT length=0;
        if(!VerQueryValueW(version.data(),L"\\VarFileInfo\\Translation",&raw,&length) ||
           !raw || length<sizeof(Translation)) return {};
        const auto *translation=static_cast<const Translation *>(raw);
        for(unsigned i=0;i<length/sizeof(Translation);++i) {
            const auto group=QStringLiteral("\\StringFileInfo\\%1%2\\")
                .arg(translation[i].language,4,16,QChar(u'0')).arg(translation[i].codepage,4,16,QChar(u'0'));
            const auto matches=[&](const QString &field) {
                void *value=nullptr; UINT count=0;
                return VerQueryValueW(version.data(),(group+field).toStdWString().c_str(),&value,&count) &&
                    value && count==20 && QString::fromWCharArray(static_cast<const wchar_t *>(value),count-1)==QStringLiteral("WitherUninstall.exe");
            };
            if(matches("OriginalFilename") && matches("InternalName")) return path;
        }
#endif
        return {};
    }
    std::function<void()> uninstallHandler_;
    bool uninstallBusy_=false;
    QString uninstallNotice_;
    qint64 diskAvailable_=-1;
    bool diskReading_=false;
    bool interactive_;
    bool hardwareFixture_;
    WitherScope scope_;
    LauncherUpdateCheck launcherUpdates_;
    QString dataPath() const { return scope_.root; }
    bool openFolder(const QString &path) const {
        return interactive_ && WitherScope::ensureDirectory(path) && QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    }
};
