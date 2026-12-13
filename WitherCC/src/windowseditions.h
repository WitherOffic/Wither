#pragma once
#include <QObject>
#include <QVariantMap>
#include <QTimer>
#include <QElapsedTimer>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <functional>
#include <atomic>
#include <memory>

class QIODevice;
struct ContentTransfer;
struct HorizonJob;

namespace WindowsEditions {
using Lifetime = std::function<bool()>;
struct Result {
    QString state, version, application, detail;
    Lifetime lifetime;
    bool fromThisLaunch=false;
};
using BedrockProbe = std::function<Result()>;
struct Activation { quint32 processId=0; QString error; quint64 dispatchedAt=0; };
using Activate = std::function<Activation(const QString &)>;
using Observe = std::function<bool(quint32,const std::atomic_bool &)>;
using Prove = std::function<Lifetime(quint32,quint64)>;
bool retailBedrockId(const QString &appId);
bool retailBedrockRunning();
Result playBedrock(const BedrockProbe &fresh,const Activate &activate,const Observe &observe,const std::atomic_bool &cancel,const Prove &prove={});
Result launchBedrock(const std::atomic_bool &cancel);
using Running = std::function<bool(const QString &)>;
struct HorizonHashes { QByteArray launcher, client, prepare; };
Result parseBedrock(const QByteArray &output, bool ok);
Result inspectHorizon(const QString &root, bool supported, const HorizonHashes &hashes, const Running &running);
Result probe(int edition, const QString &horizonRoot);
using HorizonFetch = std::function<bool(const QUrl &, QIODevice &, qint64, ContentTransfer &)>;
Result installHorizon(const QString &root, ContentTransfer &transfer, const HorizonFetch &fixtureFetch={});
struct HorizonChallenge { QUrl url; QString code; };
HorizonChallenge parseHorizonChallenge(const QString &line);
bool horizonOwnsJava(const QByteArray &accountJson);
bool horizonToolDirectorySafe(const QString &toolDirectory);
using HorizonCommand = std::function<bool(const QStringList &,int,QByteArray &)>;
Result runHorizonFlow(bool signIn,const HorizonCommand &command,const std::function<bool()> &running,const std::atomic_bool &cancel);
}

class WindowsEditionStatus final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString version READ version NOTIFY changed)
    Q_PROPERTY(QString detail READ detail NOTIFY changed)
    Q_PROPERTY(bool horizonInstallAvailable READ horizonInstallAvailable NOTIFY changed)
    Q_PROPERTY(int horizonProgress READ horizonProgress NOTIFY changed)
    Q_PROPERTY(QString horizonDeviceCode READ horizonDeviceCode NOTIFY changed)
    Q_PROPERTY(QUrl horizonDeviceUrl READ horizonDeviceUrl NOTIFY changed)
public:
    using Probe = std::function<WindowsEditions::Result(int)>;
    using Launch = std::function<WindowsEditions::Result(const std::atomic_bool &)>;
    explicit WindowsEditionStatus(Probe probe,Launch launch={});
    ~WindowsEditionStatus() override;
    QString state() const { return result_.state; }
    QString version() const { return result_.version; }
    QString detail() const { return result_.detail; }
    // Still true after navigating to another edition while the proven process lives.
    bool bedrockActive() const { return launchCancel_ || (bedrockRun_.lifetime && bedrockRun_.lifetime()); }
    Q_INVOKABLE void refresh(int edition);
    Q_INVOKABLE bool playBedrock();
    void configureHorizon(const QString &scopedRoot);
    bool horizonInstallAvailable() const { return !horizonRoot_.isEmpty(); }
    int horizonProgress() const;
    Q_INVOKABLE QVariantMap installationOperation() const;
    bool isHorizonBusy() const;
    Q_INVOKABLE bool installHorizon();
    Q_INVOKABLE void cancelHorizon();
    Q_INVOKABLE bool playHorizon();
    Q_INVOKABLE bool signInHorizon();
    QUrl horizonDeviceUrl() const;
    QString horizonDeviceCode() const;
signals:
    void changed();
    void bedrockLaunchRequested();
    void bedrockLaunchObserved(const WindowsEditions::Result &run);
private:
    Probe probe_;
    Launch launch_;
    std::shared_ptr<std::atomic_bool> launchCancel_;
    bool inFlight_[3] = {};
    int edition_ = 0;
    WindowsEditions::Result result_,bedrockRun_,horizonRun_;
    QTimer bedrockTick_, horizonTick_, horizonRunTick_;
    QString horizonRoot_;
    std::shared_ptr<ContentTransfer> horizonTransfer_;
    std::shared_ptr<HorizonJob> horizonJob_;
    bool startHorizonJob(bool signIn);
    void acceptHorizon(WindowsEditions::Result result);
    void acceptBedrock(WindowsEditions::Result result);
};
