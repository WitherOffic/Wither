#pragma once
#include "serverconsole.h"
#include "serverplayers.h"
#include "localserverstatus.h"
#include "fabricprofile.h"
#include "serverlibraryrepair.h"
#include <QFutureWatcher>
#include <QFile>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QLockFile>
#include <QProcess>
#include <QTimer>
#include <QTemporaryDir>
#include <memory>

class ServerRuntime final : public QObject {
    Q_OBJECT
public:
    explicit ServerRuntime(QObject *parent=nullptr);
    ~ServerRuntime() override;
    // Only trusted, user-approved local server directories and Java homes.
    bool start(const QString &directory,const QJsonObject &server,const QJsonObject &version,
               const QStringList &javaHomes,const std::optional<FabricProfile::Profile> &fabric=std::nullopt);
    bool stop(int timeoutMs=30000);
    bool setLibraryRepairSource(ServerLibraryRepair::Source source);
    bool repairing() const { return bool(repair_); }
    QVariantMap repairStatus() const;
    bool running() const { return bool(lock_); }
    bool ready() const { return ready_; }
    static bool localConfiguration(const QString &dir);
    static quint16 configuredLoopbackPort(const QString &dir);
    bool setStatusSource(LocalStatus::Source source);
    QVariantMap localStatus() const { return localStatus_; }
    quint16 localPort() const { return target_.port; }
    std::optional<LocalStatus::Session> joinSession() const;
    void resetView();
    QString lastError() const { return error_; }
    QString journalPath() const { return journal_.fileName(); }
    ServerConsole *console() { return &console_; }
signals:
    void playerLine(const QString &text,bool afterWrite);
    void started();
    void readyChanged();
    void localStatusChanged();
    void repairingChanged();
    void line(const QString &text,bool standardError);
    void finished(int code,bool requested,bool wasReady,const QString &error);
private:
    friend class VanillaServerControl;
    QString playerRun() const;
    bool writePlayerCommand(const QString &run,const QString &dir,PlayerAdmin::Command command,const QString &name);
    bool droppingLine_[2]={};
    bool journalFull_=false;
    quint64 stdoutRead_=0,replyAfter_=0;
    void beginMetrics();
    void sampleMetrics();
    void endMetrics();
    void pollStatus();
    void clearStatus();
    LocalStatus::Target target_;
    QUuid run_;
    QElapsedTimer statusAge_;
    LocalStatus::Source statusSource_;
    std::shared_ptr<std::atomic_bool> statusQuery_;
    QTimer statusTimer_;
    QVariantMap localStatus_;
    void drain(bool standardError,bool final=false);
    void record(const QString &text,bool standardError=false);
    void complete(int code,QString error);
    bool reject(const QString &reason);
    void launch(const QDir &root,const QString &java,const QStringList &args);
    ServerLibraryRepair::Source source_;
    std::shared_ptr<ContentTransfer> repair_;
    QFutureWatcher<QString> *repairWatcher_=nullptr;
    QProcess process_;
#ifdef Q_OS_WIN
    quintptr serverJob_=0;
    void closeServerJob();
#endif
    ServerConsole console_;
    QTimer timeout_,metricsTimer_;
    QElapsedTimer elapsed_;
    quintptr observedProcess_=0;
    quint64 cpuTime_=0;
    qint64 sampleTime_=-1;
    QVariantList cpuHistory_,ramHistory_;
    QFile journal_;
    std::unique_ptr<QLockFile> lock_;
    std::unique_ptr<QTemporaryDir> argumentFiles_;
    bool preparing_=false;
    QByteArray buffers_[2];
    bool requested_=false,ready_=false,forced_=false;
    QString error_;
};
