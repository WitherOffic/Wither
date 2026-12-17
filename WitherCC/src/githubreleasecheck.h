#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QUrl>
#include <QVariantMap>

namespace GitHubRelease {
struct Offer { int state=5; QString version; QUrl page; };
Offer inspect(const QByteArray &body,const QString &running,const QString &architecture);
}

class GitHubReleaseCheck final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int state READ state NOTIFY changed)
    Q_PROPERTY(QString availableVersion READ availableVersion NOTIFY changed)
    Q_PROPERTY(quint32 offerRevision READ offerRevision NOTIFY changed)
    Q_PROPERTY(bool hasVerifiedOffer READ hasVerifiedOffer NOTIFY changed)
    Q_PROPERTY(bool stagingSupported READ stagingSupported CONSTANT)
    Q_PROPERTY(bool opensReleasePage READ opensReleasePage CONSTANT)
    Q_PROPERTY(bool configured READ configured CONSTANT)
public:
    explicit GitHubReleaseCheck(QString running,QString architecture,QObject *parent=nullptr);
    int state() const {return state_;}
    QString availableVersion() const {return version_;}
    quint32 offerRevision() const {return revision_;}
    bool hasVerifiedOffer() const {return state_==4 && !page_.isEmpty();}
    bool stagingSupported() const {return false;}
    bool opensReleasePage() const {return true;}
    bool configured() const;
    Q_INVOKABLE QVariantMap installationOperation() const {return {};}
    Q_INVOKABLE void check();
    Q_INVOKABLE bool beginOnlineUpdate(quint32 revision);
signals:
    void changed();
private:
    QString running_,architecture_,version_;
    QUrl page_;
    QNetworkAccessManager network_;
    QPointer<QNetworkReply> active_;
    quint32 revision_=0;
    int state_=0;
};
