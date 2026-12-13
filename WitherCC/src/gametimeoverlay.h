#pragma once
#include <QObject>
#include <QImage>
#include <QRect>
#include <QTimer>
#include <functional>
#include <memory>
#include <optional>

class GameTimeOverlay final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
public:
    struct Sample { qint64 pid; qint64 seconds; };
    using Lookup=std::function<std::optional<Sample>()>;
    using Foreground=std::function<quintptr()>;
    explicit GameTimeOverlay(Lookup lookup,Foreground foreground={});
    ~GameTimeOverlay() override;
    bool enabled() const { return enabled_; }
    void setEnabled(bool enabled);
    void refresh();
    static QString format(qint64 seconds);
    static QRect placement(const QRect &client,int dpi,const QString &text);
    static QImage render(const QSize &pixels,int dpi,const QString &text);
    static bool supported();
    quintptr windowHandle() const;
signals:
    void enabledChanged();
private:
    struct Surface;
    Lookup lookup_;
    Foreground foreground_;
    QTimer timer_;
    bool enabled_=false;
    std::unique_ptr<Surface> surface_;
    void hide();
};
