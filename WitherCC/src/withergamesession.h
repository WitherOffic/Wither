#pragma once
#include "minecraftauth.h"
#include <QFutureWatcher>
#include <QObject>
#include <QUuid>
#include <memory>

class WitherGameSession final : public QObject {
    Q_OBJECT
public:
    explicit WitherGameSession(WitherHttp::Api api=WitherHttp::Api{},int intervalMs=30000,int retryMs=650,QObject *parent=nullptr);
    ~WitherGameSession() override;
    bool begin(const MinecraftAuth::Identity &identity,const QString &key,const QString &title,
               std::optional<WitherHttp::Session> token={});
    QUuid beginOwned(const MinecraftAuth::Identity &identity,const QString &key,const QString &title,
                      std::optional<WitherHttp::Session> token={});
    void endOwned(const QUuid &ticket);
    void update(const std::optional<MinecraftAuth::Identity> &identity,bool allowed);
    void end();
    bool pending() const;
signals:
    void settled(const QString &owner,bool acknowledged);
private:
    struct Run;
    WitherHttp::Api api_;
    int intervalMs_,retryMs_;
    std::shared_ptr<Run> run_;
    QFutureWatcher<bool> done_;
};
