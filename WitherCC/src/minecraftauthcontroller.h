#pragma once
#include "minecraftauth.h"
#include "minecraftsessionstore.h"
#include <QFutureWatcher>
#include <QTcpServer>
#include <QTimer>
#include <QUuid>
#include <QVariantMap>
#include <memory>

class QTcpSocket;

class MinecraftAuthController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString nickname READ nickname NOTIFY changed)
    Q_PROPERTY(QString verifiedUuid READ verifiedUuid NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QVariantMap profileSkin READ profileSkin NOTIFY changed)
    Q_PROPERTY(bool skinUploadBusy READ skinUploadBusy NOTIFY skinUploadChanged)
    Q_PROPERTY(QString skinUploadNotice READ skinUploadNotice NOTIFY skinUploadChanged)
public:
    using Browser=std::function<bool(const QUrl &)>;
    using AccountSkinSource=std::function<QVariantMap(const QString &,const QString &,ContentTransfer &)>;
    using SkinSource=std::function<QVariantMap(const QUrl &,bool,ContentTransfer &)>;
    MinecraftAuthController(QObject *parent=nullptr, Browser browser={}, MinecraftAuth::Request request={},
                            QString storageRoot={}, SkinSource skinSource={}, AccountSkinSource accountSkinSource={});
    ~MinecraftAuthController() override;
    bool busy() const {return listening_ || bool(task_);}
    QString nickname() const {return current()?identity_->name:QString{};}
    QString verifiedUuid() const {
        if(!current()) return {};
        const auto text=identity_->id.toLatin1().toLower();
        if(text.size()!=32) return {};
        const auto bytes=QByteArray::fromHex(text);
        if(bytes.size()!=16 || bytes.toHex()!=text) return {};
        const auto id=QUuid::fromRfc4122(bytes);
        return id.isNull()?QString{}:id.toString(QUuid::WithoutBraces);
    }
    QString notice() const {return notice_;}
    QVariantMap profileSkin() const {return current()?profileSkin_:QVariantMap{};}
    // For the native launch worker only, never marshalled to QML.
    std::optional<MinecraftAuth::Identity> launchIdentity() const {return current()?identity_:std::nullopt;}
    bool skinUploadBusy() const { return bool(skinUploadTask_); }
    QString skinUploadNotice() const { return skinUploadNotice_; }
    Q_INVOKABLE bool uploadProfileSkin(const QString &sourcePngBase64,bool slim);
    Q_INVOKABLE void cancelProfileSkinUpload();
    Q_INVOKABLE bool begin();
    void restore();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE bool signOut();
signals:
    void changed();
    void authenticated();
    void sessionReady(bool interactive);
    void skinUploadChanged();
    void skinUploadFinished(bool success);
private:
    bool current() const;
    void receive(QTcpSocket *socket);
    void respond(QTcpSocket *socket,MinecraftAuth::Callback::Kind kind);
    void closeListener();
    void timeout();
    void renew();
    void report(QString text);
    void refreshProfileSkin();
    void clearProfileSkin();
    Browser browser_;
    MinecraftAuth::Request request_;
    SkinSource skinSource_;
    AccountSkinSource accountSkinSource_;
    QTcpServer server_;
    QTimer deadline_,expiry_,renewal_;
    MinecraftSessionStore store_;
    std::optional<MinecraftSessionStore::Account> saved_;
    bool refreshing_=false;
    QFutureWatcher<MinecraftAuth::Outcome> watcher_;
    std::shared_ptr<ContentTransfer> task_;
    std::optional<MinecraftAuth::Identity> identity_;
    std::shared_ptr<ContentTransfer> skinTask_;
    QVariantMap profileSkin_;
    QString skinOwner_, skinNickname_;
    bool skinMetadataPresent_=false;
    std::shared_ptr<ContentTransfer> skinUploadTask_;
    QString skinUploadNotice_;
    std::optional<MinecraftAuth::Skin> skinDescriptor_;
    QByteArray state_,verifier_;
    QString redirect_,notice_;
    bool listening_=false,timedOut_=false;
};
