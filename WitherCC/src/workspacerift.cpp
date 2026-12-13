#include "workspacerift.h"
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace {
constexpr int PointCount=154, SparkCount=43;
constexpr double Budget=1500000;
using Ring=std::array<QPointF,PointCount>;
struct Ray { QPointF unit; double sin4,cos4,sin7,cos7,sin13,cos13; };
const auto rays=[] {
    std::array<Ray,PointCount> result{};
    for(int i=0;i<PointCount;++i){
        const double a=i*(2*std::numbers::pi/PointCount);
        result[i]={{std::cos(a),std::sin(a)},std::sin(a*4),std::cos(a*4),
                   std::sin(a*7),std::cos(a*7),std::sin(a*13),std::cos(a*13)};
    }
    return result;
}();
constexpr QRgb palettes[5][8]={
    {0x8053c8,0xb67df9,0xe1a3ff,0xae78e1,0xe7c1ff,0xffe2f2,0xe7b8ff,0xbc92f0},
    {0x427bad,0x69bbef,0xafe9ff,0x64a9dc,0xcbf3ff,0xe4fbff,0xa9e9ff,0x78bee7},
    {0x557a47,0x80af63,0xc4ea92,0x7ba366,0xdcf5ba,0xf5ffd9,0xc8f196,0x9cc577},
    {0x246764,0x2f9287,0x65bdb2,0x337f78,0x2b847b,0x2a6e67,0x418e85,0x347d73},
    {0x9d4949,0xe47571,0xffaaa2,0xc76b67,0xffc8bc,0xffe9db,0xffb8aa,0xde837e}
};
double ease(double t){t=std::clamp(t,0.,1.);return t*t*(3-2*t);}
QColor ink(QRgb rgb,double alpha) {auto c=QColor::fromRgb(rgb); c.setAlphaF(std::clamp(alpha,0.,1.)); return c;}
Ring ring(const QRectF &bounds,QPointF anchor,int direction,double t){
    const auto w=bounds.width(),h=bounds.height(),ramp=ease(t);
    const auto end=std::hypot(std::max(anchor.x(),w-anchor.x()),std::max(std::abs(anchor.y()),std::abs(h-anchor.y())))+65;
    const auto radius=4+(end+25)*ramp, swell=std::min(1.,radius/135), angle=direction*.68+t*2.35;
    const auto s4=std::sin(angle),c4=std::cos(angle),s7=std::sin(-t*2.7),c7=std::cos(-t*2.7),
               s13=std::sin(angle*.9),c13=std::cos(angle*.9);
    Ring result;
    for(int i=0;i<PointCount;++i){
        const auto &ray=rays[i];
        const auto jitter=swell*((ray.sin4*c4+ray.cos4*s4)*23+(ray.sin7*c7+ray.cos7*s7)*11+
                                 (ray.sin13*c13+ray.cos13*s13)*4.7);
        result[i]=anchor+ray.unit*(radius+jitter)+QPointF(direction*14*ramp,0);
    }
    return result;
}
QPainterPath outline(const Ring &points){
    QPainterPath result; result.moveTo(points.front());
    for(size_t i=1;i<points.size();++i)result.lineTo(points[i]);
    result.closeSubpath(); return result;
}
void backdrop(QPainter &p,const QRectF &bounds,const QImage &image,const QPainterPath &opening,double top){
    p.save();
    const auto body=bounds.adjusted(0,top,0,0);
    p.setClipRect(body,Qt::IntersectClip);
    QPainterPath mask; mask.setFillRule(Qt::OddEvenFill);
    mask.addRect(body); if(!opening.isEmpty()) mask.addPath(opening);
    p.setClipPath(mask,Qt::IntersectClip);
    p.drawImage(bounds,image);
    p.restore();
}
void edge(QPainter &p,const QRectF &bounds,const QPainterPath &opening,const Ring &points,int palette,bool reversal,bool edition,double t){
    auto strength=(.6+.4*ease(t/.18))*(1-ease((t-.86)/.14));
    if(edition) strength*=ease(t/.20);
    else if(reversal) strength*=ease(t/.12);
    const int level=int(std::lround(strength*32));
    if(!level)return;
    const auto &colors=palettes[std::clamp(palette,0,4)];
    constexpr double widths[]={33,25,17,5.5}, alpha[]={.045,.085,.26,.57};
    for(int i=0;i<4;++i){
        const double a=level/32.*alpha[i];
        QLinearGradient g(0,0,bounds.width(),bounds.height()*.64);
        g.setColorAt(0,ink(colors[0],a)); g.setColorAt(.33,ink(colors[1],a));
        g.setColorAt(.59,ink(colors[2],a)); g.setColorAt(1,ink(colors[3],a));
        p.strokePath(opening,QPen(QBrush(g),widths[i],Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    }
    p.strokePath(opening,QPen(ink(colors[4],.84*level/32.),1.65,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    p.setPen(Qt::NoPen);
    for(int i=0;i<SparkCount;++i){
        const int v=(i*53+7)%PointCount;
        const double age=std::fmod(t*2.7+double(i*17%SparkCount)/SparkCount,1.);
        const auto at=points[v]+rays[v].unit*(3+age*(12+i%13));
        if(!bounds.adjusted(-5,-5,5,5).contains(at))continue;
        const double size=i%9==0?1.8:i%3==0?1.18:.82;
        p.setBrush(ink(colors[5+(i%7==0?0:i%3==0?1:2)],.68*std::round(strength*std::sin(std::numbers::pi*age)*32)/32));
        p.drawEllipse(at,size,size);
    }
}
}
WorkspaceRiftPaint::WorkspaceRiftPaint(QQuickItem *parent):QQuickPaintedItem(parent) {
    setAcceptedMouseButtons(Qt::NoButton);
    setAcceptHoverEvents(false);
    setAntialiasing(true);
    setMipmap(false);
}
void WorkspaceRiftPaint::setPhase(double value){
    if(qFuzzyCompare(phase_,value))return;
    phase_=value; update(); emit phaseChanged();
}
bool WorkspaceRiftPaint::capture(QQuickItem *surface,int request,const QColor &backing){
    if(!surface || !surface->isVisible() || !surface->window() || surface->width()<10 || surface->height()<10)return false;
    const QSizeF size(surface->width(),surface->height());
    const double ratio=std::min({1.5,surface->window()->effectiveDevicePixelRatio(),std::sqrt(Budget/(size.width()*size.height()))});
    const QSize target(std::max(1,int(size.width()*ratio)),std::max(1,int(size.height()*ratio)));
    const auto previous=image_; const auto frame=frame_; const double progress=phase_;
    staged_={}; stagedReused_=false; request_=request;
    pending_=surface->grabToImage(target);
    if(!pending_)return false;
    connect(pending_.get(),&QQuickItemGrabResult::ready,this,[this,request,size,previous,frame,progress,backing] {
        if(request_!=request || !pending_)return;
        auto grab=std::exchange(pending_,{});
        auto image=grab->image();
        if(double(image.width())*image.height()>Budget){
            const auto scale=std::sqrt(Budget/(double(image.width())*image.height()));
            image=image.scaled(int(image.width()*scale),int(image.height()*scale),Qt::KeepAspectRatio,Qt::SmoothTransformation);
        }
        if(!image.isNull() && backing.alpha()>0){
            image=image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
            QPainter p(&image);
            p.setCompositionMode(QPainter::CompositionMode_DestinationOver);
            p.fillRect(QRectF(0,0,image.width()/image.devicePixelRatio(),image.height()/image.devicePixelRatio()),backing);
        }
        if(!image.isNull() && !previous.isNull() && progress<1){
            image=image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
            image.setDevicePixelRatio(1);
            QPainter p(&image);
            p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
            p.scale(image.width()/size.width(),image.height()/size.height());
            QRectF bounds(QPointF(0,0),size);
            // Capture only the outgoing pixels still visible; never retain old glow or sparks.
            backdrop(p,bounds,previous,progress>0?outline(ring(bounds,frame.anchor,frame.direction,progress)):QPainterPath{},frame.top);
            stagedReused_=true;
        }
        staged_=std::move(image);
        emit captured(request);
    },Qt::SingleShotConnection);
    return true;
}
bool WorkspaceRiftPaint::begin(int request,double x,double y,int direction,int palette,double clipTop,bool edition){
    if(request!=request_ || staged_.isNull())return false;
    image_=std::exchange(staged_,{}); reused_=stagedReused_;
    frame_={{x,y},direction,palette,clipTop,edition};
    setPhase(0); update(); emit snapshotChanged();
    return true;
}
void WorkspaceRiftPaint::clear(){
    request_=-1;
    if(pending_)disconnect(pending_.get(),nullptr,this,nullptr);
    pending_.clear(); staged_={}; image_={}; reused_=false; stagedReused_=false;
    update(); emit snapshotChanged();
}
void WorkspaceRiftPaint::paint(QPainter *p){
    if(image_.isNull() || phase_>=1)return;
    const QRectF bounds(0,0,width(),height());
    p->setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
    if(phase_<=0) {backdrop(*p,bounds,image_,{},frame_.top);return;}
    auto points=ring(bounds,frame_.anchor,frame_.direction,phase_);
    auto opening=outline(points);
    backdrop(*p,bounds,image_,opening,frame_.top);
    edge(*p,bounds,opening,points,frame_.palette,reused_,frame_.edition,phase_);
}
