#pragma once
#include <QQuickImageProvider>
#include <QPainter>
#include <QPainterPath>
#include <QImageReader>
#include <QCache>
#include <QSet>
#include <algorithm>
#include <cmath>

// WPF BannerArtworkFrame, HeroArtwork.Soft and ControlAppearance.CoverViewbox.
class WitherBanner final : public QQuickImageProvider {
public:
    WitherBanner() : QQuickImageProvider(QQmlImageProviderBase::Image, QQmlImageProviderBase::ForceAsynchronousImageLoading) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &request) override {
        const auto parts=id.split('/');
        static const QSet<QString> keys{"mountains","ruins","pines","desert","snow","mushrooms","coast","swamp","cherry","islands"};
        if(parts.size()==2 && parts[0]=="card-gray") {
            const auto &key=parts[1];
            if(key!="java" && !keys.contains(key)) return {};
            const auto root=QStringLiteral(":/qt/qml/Wither/assets/");
            QImageReader reader(key=="java" ? root+"java.jpg" : root+"server/covers/"+key+"/summer/sunset.jpg");
            const auto original=reader.size();
            if(original.isEmpty()) return {};
            const int width=std::min(original.width(),std::clamp(request.width()>0?request.width():480,16,768));
            reader.setScaledSize(QSize(width,std::max(1,qRound(double(width)*original.height()/original.width()))));
            const auto grayscale=reader.read().convertToFormat(QImage::Format_Grayscale8);
            if(size) *size=grayscale.size();
            return grayscale;
        }
        if((parts.size()!=2 && parts.size()!=3) || !keys.contains(parts[0]) || request.isEmpty()) return {};
        const QString season=parts.value(2,QStringLiteral("winter"));
        static const QSet<QString> seasons{"winter","spring","summer","autumn"};
        if(!seasons.contains(season)) return {};
        const QColor tone("#"+parts[1]);
        if(!tone.isValid() || parts[1].size()!=6) return {};
        const QSize box(std::clamp(request.width(),16,2560),std::clamp(request.height(),16,640));
        const QString cacheKey=parts[0]+"/"+season;
        auto *source=images.object(cacheKey);
        if(!source){
            const auto directory=":/qt/qml/Wither/assets/server/covers/"+parts[0]+"/";
            QImageReader reader(season=="winter" ? directory+"sunset.jpg" : directory+season+"/sunset.jpg");
            if(reader.size().isEmpty()) reader.setFileName(directory+"summer/sunset.jpg");
            if(reader.size().isEmpty()) reader.setFileName(directory+"sunset.jpg");
            if(reader.size().isEmpty()) return {};
            reader.setScaledSize(reader.size().scaled(QSize(1600,800),Qt::KeepAspectRatio));
            auto art=reader.read();
            if(art.isNull()) return {};
            auto soft=art.scaled(QSize(256,126),Qt::KeepAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
            const int r=std::clamp(std::min(soft.width(),soft.height())/8,2,14);
            for(int i=0;i<2;++i) soft=blur(blur(soft,r,false),r,true);
            images.insert(cacheKey,new Pair{art,soft});
            source=images.object(cacheKey);
        }
        const QRectF all(QPointF(0,0),QSizeF(box));
        const auto span=std::min(all.width(),all.height()*3.25);
        const bool cropped = span+.5 < all.width();
        QRectF rhs(all.width()-span,0,span,all.height());
        QImage sharp(box,QImage::Format_ARGB32_Premultiplied); sharp.fill(Qt::transparent);
        {
            QPainter p(&sharp); p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.drawImage(rhs,source->art,crop(source->art,rhs));
            p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            QLinearGradient mask(rhs.topLeft(),rhs.topRight());
            mask.setColorAt(0,Qt::transparent); mask.setColorAt(cropped?.02:.14,Qt::transparent);
            mask.setColorAt(cropped?.12:.30,QColor(0,0,0,52)); mask.setColorAt(cropped?.32:.51,QColor(0,0,0,202));
            mask.setColorAt(cropped?.48:.69,Qt::black); mask.setColorAt(1,Qt::black);
            p.fillRect(rhs,mask);
        }
        QImage combined(box,QImage::Format_RGB32);
        {
            QPainter p(&combined); p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.drawImage(all,source->soft,crop(source->soft,all)); p.drawImage(0,0,sharp);
            QLinearGradient shade(all.topLeft(),all.topRight());
            const bool light=tone.lightnessF()>.6;
            QColor tint=light?tone:QColor(int(tone.red()*.57),int(tone.green()*.58),int(tone.blue()*.62));
            auto stop=[&](qreal at,int alpha){tint.setAlpha(alpha);shade.setColorAt(at,tint);};
            if(light){stop(0,227);stop(.27,222);stop(.43,196);stop(.64,90);stop(.84,0);}
            else{stop(0,186);stop(.27,157);stop(.44,104);stop(.62,23);stop(.79,0);}
            p.fillRect(all,shade);
        }
        QImage out(box,QImage::Format_ARGB32_Premultiplied); out.fill(Qt::transparent);
        {
            QPainter p(&out); p.setRenderHint(QPainter::Antialiasing);
            QPainterPath shape; shape.addRoundedRect(all,16,16);
            p.fillPath(shape,QBrush(combined));
        }
        if(size) *size=box;
        return out;
    }
private:
    struct Pair { QImage art, soft; };
    QCache<QString,Pair> images{4};
    static QRectF crop(const QImage &im,const QRectF &to){
        const qreal iw=im.width(), ih=im.height(), ratio=(to.width()/to.height())/(iw/ih);
        const qreal w=iw*std::min(qreal(1),ratio), h=ih*std::min(qreal(1),1/ratio);
        return QRectF((iw-w)*.70,(ih-h)*.50,w,h);
    }
    static QImage blur(const QImage &in,int radius,bool vertical){
        QImage out(in.size(),QImage::Format_RGB32);
        const int length=vertical?in.height():in.width(), lines=vertical?in.width():in.height(), n=2*radius+1;
        for(int line=0;line<lines;++line){
            auto px=[&](int i){i=std::clamp(i,0,length-1);return vertical?in.pixel(line,i):in.pixel(i,line);};
            int r=0,g=0,b=0;
            auto add=[&](QRgb col,int k){r+=k*qRed(col);g+=k*qGreen(col);b+=k*qBlue(col);};
            for(int i=-radius;i<=radius;++i) add(px(i),1);
            for(int i=0;i<length;++i){
                const auto col=qRgb((r+n/2)/n,(g+n/2)/n,(b+n/2)/n);
                out.setPixel(vertical?line:i,vertical?i:line,col);
                add(px(i+radius+1),1); add(px(i-radius),-1);
            }
        }
        return out;
    }
};
