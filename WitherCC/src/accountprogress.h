#pragma once
#include <QObject>
#include <QJsonObject>
#include <QVariantMap>
#include <QUuid>
#include <QSet>

class AccountProgress final:public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap profile READ profile NOTIFY changed)
    Q_PROPERTY(QVariantList awards READ awards NOTIFY changed)
    Q_PROPERTY(QVariantMap playtime READ playtime NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    using QObject::QObject;
    static QVariantMap rankDisplay(int xp,bool ranked);
    // The identity is the authenticated session owner, not the service player id.
    // Invalidate all outstanding replies on account change, logout or refresh.
    quint64 begin(QUuid identity,const QList<QUuid> &peers={});
    bool acceptProgress(quint64 request,const QJsonObject &response);
    bool acceptStats(quint64 request,const QJsonObject &response);
    bool acceptPlaytime(quint64 request,const QJsonObject &response);
    Q_INVOKABLE bool select(const QString &filter,const QString &category);
    Q_INVOKABLE QVariantMap peer(const QUuid &id) const {return profiles_.value(id);}
    QVariantMap profile() const {return profiles_.value(self_);}
    QVariantList awards() const;
    QVariantMap playtime() const {return playtime_;}
    const QHash<QString,qint64> &packTimes() const {return packTimes_;}
    QString error() const {return error_;}
signals:
    void changed();
private:
    bool reject(const QString &error);
    bool current(quint64 request) const {return request && request==request_ && !identity_.isNull();}
    quint64 request_=0;
    QUuid identity_,self_;
    QSet<QUuid> peers_;
    QHash<QUuid,QVariantMap> profiles_;
    QString filter_="all",category_="all",error_;
    QVariantMap playtime_,counts_;
    QHash<QString,qint64> packTimes_;
    qint64 participants_=0;
};
