#pragma once
#include "vanillalaunchplan.h"
#include "minecraftauth.h"
#include "clientjournal.h"
#include <QProcess>
#ifdef Q_OS_WIN
#include "playtimereceipt.h"
#include <QFutureWatcher>
#include <QTimer>
#endif

class VanillaGameProcess final : public QObject {
    Q_OBJECT
public:
    explicit VanillaGameProcess(QObject *parent=nullptr);
    ~VanillaGameProcess() override;
    struct Scope {QString root,pack,key;};
    bool running() const;
    bool alive() const;
    qint64 livePid() const;
    bool start(VanillaLaunch::Plan plan,const MinecraftAuth::Identity &identity,const Scope &scope={});
    bool startOffline(VanillaLaunch::Plan plan,const QString &nickname);
    QString journal() const {return currentJournal_;}
#ifdef Q_OS_WIN
    bool adopt(std::unique_ptr<PlaytimeProof::ProcessWitness> process);
    bool stopForConfirmedUninstall();
#endif
    QString error() const {return error_;}
    static QStringList javaHomes();
signals:
    void started();
    void finished(int exitCode,const QString &error);
private:
    bool startManaged(VanillaLaunch::Plan plan,const QStringList &arguments,const QByteArray &secret);
    void drain(int channel,bool final=false);
    void complete(int code,QString error={},bool readOutput=true);
    QProcess *process_=nullptr;
    VanillaLaunch::Plan plan_;
    ClientJournal journal_;
    bool active_=false;
    QString error_,currentJournal_;
#ifdef Q_OS_WIN
    QTimer monitor_;
    QFutureWatcher<QString> durableLaunch_;
    std::unique_ptr<PlaytimeProof::ProcessWitness> witness_;
    QString receiptRoot_,receiptPack_,receiptKey_,receiptOwner_,receiptRun_;
#endif
};