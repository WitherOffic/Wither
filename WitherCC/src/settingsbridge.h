#pragma once
#include "witherscope.h"
#include "launcherupdatecheck.h"
#include <QObject>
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
#endif

class SettingsBridge final : public QObject {
    Q_OBJECT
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
        if(!interactive_ && !hardwareFixture_) return 32768;
#ifdef Q_OS_WIN
        MEMORYSTATUSEX m{}; m.dwLength=sizeof(m);
        if(GlobalMemoryStatusEx(&m)){
            const auto physical=int(std::clamp<quint64>(m.ullTotalPhys/(1024*1024),512,65536));
            return std::clamp((physical-std::clamp(physical/4,1024,4096))/512*512,512,32768);
        }
#endif
        return 32768;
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
#else
        return false;
#endif
    }
signals:
    void diskChanged();
private:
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
