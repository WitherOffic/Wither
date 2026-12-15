#pragma once
#include <QObject>
#include <QString>
#include <QVariantMap>
#include <functional>
#include <memory>

class MacLauncherUpdate final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int state READ state NOTIFY changed)
    Q_PROPERTY(QString availableVersion READ availableVersion NOTIFY changed)
    Q_PROPERTY(quint32 offerRevision READ offerRevision NOTIFY changed)
    Q_PROPERTY(bool hasVerifiedOffer READ hasVerifiedOffer NOTIFY changed)
    Q_PROPERTY(bool stagingSupported READ configured CONSTANT)
    Q_PROPERTY(bool configured READ configured CONSTANT)
public:
    explicit MacLauncherUpdate(std::function<bool()> restartAllowed,QObject *parent=nullptr);
    ~MacLauncherUpdate() override;
    int state() const { return state_; }
    QString availableVersion() const { return version_; }
    quint32 offerRevision() const { return revision_; }
    bool hasVerifiedOffer() const { return configured() && !version_.isEmpty(); }
    bool configured() const;
    Q_INVOKABLE void check();
    Q_INVOKABLE bool beginOnlineUpdate(quint32 revision);
    Q_INVOKABLE QVariantMap installationOperation() const { return {}; }
signals:
    void changed();
private:
    struct Native;
    std::unique_ptr<Native> native_;
    std::function<bool()> restartAllowed_;
    QString version_;
    quint32 revision_=0;
    int state_=0;
};
