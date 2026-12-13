#include "wpfvectorpaint.h"
#include <QPainter>
#include <QJSValue>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

WpfVectorPaint::WpfVectorPaint(QQuickItem *p):QQuickPaintedItem(p) {
    setAntialiasing(true);
    setAcceptedMouseButtons(Qt::NoButton);
}
void WpfVectorPaint::setPaths(const QVariantList &p){if(p!=paths_){paths_=p;rebuild();emit iconChanged();}}
void WpfVectorPaint::setInk(const QColor &c){if(c!=ink_){ink_=c;rebuild();emit iconChanged();}}
void WpfVectorPaint::setPenWidth(double w){w=std::clamp(w,1.,3.);if(!qFuzzyCompare(w,width_)){width_=w;rebuild();emit iconChanged();}}
void WpfVectorPaint::rebuild(){
    QString xml=QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>");
    static const QRegularExpression allowed(QStringLiteral("^[MmLlHhVvCcSsQqTtAaZz0-9eE+., -]+$"));
    for(const auto &candidate:paths_){
        auto part=candidate.toList();
        if(part.isEmpty() && candidate.canConvert<QJSValue>()) part=candidate.value<QJSValue>().toVariant().toList();
        if(part.size()!=2)continue;
        const auto d=part[1].toString();
        if(d.size()>4000 || !allowed.match(d).hasMatch()) continue;
        const auto value=part[0].toString();
        const QColor c=value.isEmpty()?ink_:QColor::fromString(value);
        if(!c.isValid())continue;
        const auto hex=c.name();
        const auto alpha=QString::number(c.alphaF());
        if(value.isEmpty())
            xml+=QStringLiteral("<path d='%1' fill='none' stroke='%2' stroke-opacity='%3' stroke-width='%4' stroke-linecap='round' stroke-linejoin='round'/>")
                    .arg(d,hex,alpha,QString::number(width_));
        else
            xml+=QStringLiteral("<path d='%1' fill='%2' fill-opacity='%3' fill-rule='evenodd'/>").arg(d,hex,alpha);
    }
    xml+=QStringLiteral("</svg>");
    svg_.load(xml.toUtf8()); update();
}
void WpfVectorPaint::paint(QPainter *p){
    if(!svg_.isValid())return;
    const auto side=std::min(width(),height());
    p->setRenderHint(QPainter::Antialiasing);
    svg_.render(p,QRectF((width()-side)/2,(height()-side)/2,side,side));
}
