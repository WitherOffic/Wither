#pragma once
#include <QObject>
#include <QVariantList>
#include <QFutureWatcher>
#include <QByteArray>
#include <QUrl>
#include <memory>

class QQuickImageProvider;

// Only the application's own trusted catalog path may be passed here.
class ScreenshotGallery final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList shots READ shots NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool sourceBusy READ sourceBusy NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
public:
    explicit ScreenshotGallery(QString trustedCatalog, QObject *parent=nullptr);
    QVariantList shots() const { return shots_; }
    bool busy() const { return scanning_ || trashing_; }
    bool sourceBusy() const { return preparing_; }
    QString notice() const { return notice_; }
    QQuickImageProvider *imageProvider() const; // ownership transfers to QQmlEngine
    Q_INVOKABLE bool refresh();
    Q_INVOKABLE bool reveal(const QString &id);
    Q_INVOKABLE bool moveToTrash(const QString &id);
    // For eventual sharing. Revalidate ownership and identity, then read an immutable
    // JPEG/PNG copy. Consumers connect from C++, not QML; no network is used here.
    bool requestSource(const QString &id);
signals:
    void changed();
    void sourceReady(const QString &id, const QString &filename, const QString &mime, const QByteArray &bytes);
    void sourceFailed(const QString &id);
    void trashed(const QString &id);
private:
    struct Shared;
    class ImageProvider;
    std::shared_ptr<Shared> shared_;
    QString catalog_;
    QVariantList shots_;
    QString notice_;
    bool scanning_=false, preparing_=false, revealing_=false, trashing_=false;
};
