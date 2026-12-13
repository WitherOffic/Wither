#include "skinpreview.h"
#include "packfiles.h"
#include "minecraftauth.h"
#include "githubworlddownload.h"
#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QPainter>

namespace {
QString png(const QImage &image) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "PNG")) return {};
    return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(bytes.toBase64());
}
}

QVariantMap SkinPreview::fromPng(const QUrl &file, bool slim) const {
    const auto path=PackFiles::localSelection(file);
    if(path.isEmpty()) return {};
    const QFileInfo info(path);
    if(!PackFiles::portableName(info.fileName()) || !PackFiles::plainDirectoryTree(info.absolutePath()) ||
       PackFiles::redirected(info) || !info.isFile()) return {};
    QFile input(path);
    constexpr qint64 limit = 1024 * 1024;
    if (!input.open(QIODevice::ReadOnly) || input.size() <= 0 || input.size() > limit) return {};
    return readBytes(input.read(limit + 1), slim);
}

QVariantMap SkinPreview::fromEncoded(const QString &base64, bool slim) const {
    if(base64.isEmpty() || base64.size()>128*1024) return {};
    const auto decoded=QByteArray::fromBase64Encoding(base64.toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
    return decoded ? readBytes(decoded.decoded,slim) : QVariantMap{};
}

QVariantMap SkinPreview::downloadOfficial(const QUrl &texture, bool slim, ContentTransfer &task) {
    const auto endpoint=MinecraftAuth::skinTextureUrl(texture.toString(QUrl::FullyEncoded));
    if(endpoint.isEmpty() || task.cancelled()) return {};
    // Origin is fixed; this GET never carries a profile bearer, cookies or redirects.
    QNetworkAccessManager net;
    QDeadlineTimer deadline(9000);
    QBuffer bytes;
    bytes.open(QIODevice::WriteOnly);
    if(!GitHubWorld::request(net,endpoint,true,bytes,64*1024,deadline,task,"image/png").ok || task.cancelled()) return {};
    return task.cancelled() ? QVariantMap{} : displayBytes(bytes.data(),slim);
}

QVariantMap SkinPreview::displayBytes(QByteArray bytes, bool slim) {
    auto result=readBytes(std::move(bytes),slim);
    result.remove("sourcePng");
    return result;
}

QString SkinPreview::publicFace(const QByteArray &bytes) {
    if(bytes.size()>64*1024 || !bytes.startsWith("\x89PNG\r\n\x1a\n")) return {};
    QBuffer buffer; buffer.setData(bytes); buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer,"png");
    const auto size=reader.size();
    if(size!=QSize(64,32) && size!=QSize(64,64)) return {};
    const auto skin=reader.read();
    if(skin.isNull() || skin.size()!=size) return {};
    bool hat=size.height()==64;
    for(int y=8;!hat && y<16;++y)
        for(int x=40;!hat && x<48;++x) hat=qAlpha(skin.pixel(x,y))<255;
    QImage out=skin.copy(8,8,8,8).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if(hat) {
        QPainter p(&out);
        p.drawImage(QRect(0,0,8,8),skin,QRect(40,8,8,8));
    }
    return png(out);
}

QVariantMap SkinPreview::readBytes(QByteArray bytes, bool slim) {
    if (bytes.size() > 1024*1024 || !bytes.startsWith("\x89PNG\r\n\x1a\n")) return {};
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "png");
    const auto size = reader.size();
    if (size != QSize(64, 32) && size != QSize(64, 64)) return {};
    const auto skin=reader.read();
    if(skin.isNull()) return {};
    auto result=render(skin,slim);
    QByteArray clean;
    QBuffer encoded(&clean);
    if(!encoded.open(QIODevice::WriteOnly) || !skin.save(&encoded,"PNG")) return {};
    result.insert("sourcePng",QString::fromLatin1(clean.toBase64()));
    result.insert("slim",slim && size.height()==64);
    return result;
}

QVariantMap SkinPreview::fixture(bool slim) const {
    QImage skin(64,64,QImage::Format_ARGB32);
    skin.fill(Qt::transparent);
    QPainter p(&skin);
    p.fillRect(8,8,8,8,QColor("#ce9e7c"));
    p.fillRect(24,8,8,8,QColor("#53403a"));
    p.fillRect(8,8,8,2,QColor("#53403a"));
    p.fillRect(9,12,2,1,QColor("#3a5368"));
    p.fillRect(13,12,2,1,QColor("#3a5368"));
    p.fillRect(20,20,20,12,QColor("#37898e"));
    for (const int x : {44,47,51,52}) {
        p.fillRect(x,20,4,12,QColor("#ad805f"));
        p.fillRect(x,20,4,4,QColor("#37898e"));
    }
    for (const int x : {36,43,44}) {
        p.fillRect(x,52,4,12,QColor("#ad805f"));
        p.fillRect(x,52,4,4,QColor("#37898e"));
    }
    for (const int x : {4,12}) p.fillRect(x,20,4,12,QColor("#4b5477"));
    for (const int x : {20,28}) p.fillRect(x,52,4,12,QColor("#4b5477"));
    p.end();
    return render(skin,slim);
}

QVariantMap SkinPreview::render(const QImage &skin, bool slim) {
    if (skin.isNull()) return {};
    const bool modern = skin.height() == 64;
    const int arm = slim && modern ? 3 : 4;
    bool hat = modern;
    for (int y=8; !hat && y<16; ++y)
        for (int x=40; !hat && x<64; ++x) hat = qAlpha(skin.pixel(x,y)) < 255;
    const auto view = [&](bool back) {
        QImage out(16,32,QImage::Format_ARGB32_Premultiplied);
        out.fill(Qt::transparent);
        QPainter p(&out);
        const auto draw = [&](int u,int v,int w,int h,int x,int y,bool mirror=false) {
            if (mirror) p.drawImage(x,y,skin.copy(u,v,w,h).mirrored(true,false));
            else p.drawImage(QRect(x,y,w,h),skin,QRect(u,v,w,h));
        };
        const auto limb = [&](int u,int v,int ou,int ov,int w,int x,int y,bool mirror=false) {
            const int offset = back ? 8+w : 4;
            draw(u+offset,v+4,w,12,x,y,mirror);
            if (modern) draw(ou+offset,ov+4,w,12,x,y);
        };
        draw(back?24:8,8,8,8,4,0);
        draw(back?32:20,20,8,12,4,8);
        limb(40,16,40,32,arm,back?12:4-arm,8);
        limb(modern?32:40,modern?48:16,48,48,arm,back?4-arm:12,8,!modern);
        limb(0,16,0,32,4,back?8:4,20);
        limb(modern?16:0,modern?48:16,0,48,4,back?4:8,20,!modern);
        if (modern) draw(back?32:20,36,8,12,4,8);
        if (hat) draw(back?56:40,8,8,8,4,0);
        p.end();
        return out;
    };
    const auto front = view(false);
    return {{QStringLiteral("front"),png(front)}, {QStringLiteral("back"),png(view(true))},
            {QStringLiteral("face"),png(front.copy(4,0,8,8))},
            {QStringLiteral("modern"),modern}};
}
