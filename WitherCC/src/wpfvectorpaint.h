#pragma once
#include <QColor>
#include <QQuickPaintedItem>
#include <QQmlEngine>
#include <QSvgRenderer>
#include <QVariantList>

class WpfVectorPaint : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList paths READ paths WRITE setPaths NOTIFY iconChanged)
    Q_PROPERTY(QColor ink READ ink WRITE setInk NOTIFY iconChanged)
    Q_PROPERTY(double penWidth READ penWidth WRITE setPenWidth NOTIFY iconChanged)
public:
    explicit WpfVectorPaint(QQuickItem *parent=nullptr);
    void paint(QPainter *painter) override;
    QVariantList paths() const { return paths_; }
    QColor ink() const { return ink_; }
    double penWidth() const { return width_; }
    void setPaths(const QVariantList &paths);
    void setInk(const QColor &ink);
    void setPenWidth(double width);
signals:
    void iconChanged();
private:
    void rebuild();
    QSvgRenderer svg_;
    QVariantList paths_;
    QColor ink_=Qt::white;
    double width_=1.75;
};
