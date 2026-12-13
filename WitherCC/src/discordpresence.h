#pragma once
#include <QObject>
#include <QLocalSocket>
#include <QTimer>
#include <QJsonObject>
#include <QByteArray>
#include <QStringList>
#include <functional>
#include <optional>

namespace WitherDiscord {
inline constexpr auto appId="1579022055779602532"; // WPF WitherDiscordApplicationId.
inline constexpr auto landing="https://witherlauncher.top/launcher/discord/#";
struct Game { QString name; qint64 started=0; QJsonObject published; };
struct Snapshot { QString verifiedNickname; std::optional<Game> game; };
QStringList nativeEndpoints();
QJsonObject activity(int mode, bool links, bool english, qint64 started, const Snapshot &snapshot);
QByteArray frame(quint32 opcode, const QByteArray &body);
}

class DiscordPresence final : public QObject {
    Q_OBJECT
public:
    using Snapshot=std::function<WitherDiscord::Snapshot()>;
    explicit DiscordPresence(QStringList endpoints, Snapshot snapshot, QObject *parent=nullptr);
    ~DiscordPresence() override;
    Q_INVOKABLE void configure(int mode,bool links,bool english,bool localProfile=false);
    void refresh();
    void shutdown();
private:
    enum class Phase { Idle, Connecting, Handshake, Ready };
    void connectNext();
    void schedule(int delay);
    void fail();
    void closePipe();
    void read();
    void push();
    bool send(quint32 opcode,const QByteArray &bytes);
    void sendActivity(const QJsonObject &activity);
    QLocalSocket pipe_;
    QTimer retry_,deadline_,renew_;
    QStringList endpoints_;
    Snapshot snapshot_;
    QByteArray incoming_;
    QJsonObject desired_,lastSent_;
    QString nonce_;
    int next_=0, mode_=0;
    bool links_=false,english_=false,localProfile_=false,stopped_=false,awaiting_=false,closing_=false;
    qint64 started_=0;
    Phase phase_=Phase::Idle;
};
