#pragma once
#include <QImage>
#include <QQuickPaintedItem>
#include <QQuickItemGrabResult>
#include <QQmlEngine>

class WorkspaceRiftPaint : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(double phase READ phase WRITE setPhase NOTIFY phaseChanged)
    Q_PROPERTY(double snapshotPixels READ snapshotPixels NOTIFY snapshotChanged)
    Q_PROPERTY(bool reusedFrame READ reusedFrame NOTIFY snapshotChanged)
public:
    explicit WorkspaceRiftPaint(QQuickItem *parent=nullptr);
    void paint(QPainter *painter) override;
    double phase() const { return phase_; }
    void setPhase(double value);
    double snapshotPixels() const { return double(image_.width())*image_.height(); }
    bool reusedFrame() const { return reused_; }
    Q_INVOKABLE bool capture(QQuickItem *surface,int request,const QColor &backing);
    Q_INVOKABLE bool begin(int request,double x,double y,int direction,int palette,double clipTop,bool edition);
    Q_INVOKABLE void clear();
signals:
    void captured(int request);
    void phaseChanged();
    void snapshotChanged();
private:
    struct Frame { QPointF anchor; int direction=1,palette=0; double top=0; bool edition=false; };
    QSharedPointer<QQuickItemGrabResult> pending_;
    QImage staged_,image_;
    int request_=-1;
    double phase_=1;
    bool reused_=false, stagedReused_=false;
    Frame frame_;
};
