#pragma once
#include "modrinthcontent.h"
#include <QFutureWatcher>
#include <QQuickImageProvider>
#include <QThreadPool>
#include <QtConcurrentRun>

class ModrinthArt final : public QQuickAsyncImageProvider {
    class Response final : public QQuickImageResponse {
    public:
        Response(QThreadPool &pool,QUrl url,int extent) {
            connect(&watcher_,&QFutureWatcher<QImage>::finished,this,[this] {
                image_=watcher_.result();
                emit finished();
            });
            watcher_.setFuture(QtConcurrent::run(&pool,[url=std::move(url),extent,task=task_] {
                QImage image;
                if(task->cancelled() || !ModrinthContent::mediaUrl(url)) return image;
                QNetworkAccessManager net;
                const auto safe=ModrinthContent::renderMedia(net,url,*task,QDeadlineTimer(7000),extent,
                    extent <= 64 ? 1024*1024 : 5*1024*1024,extent<=64 ? 64*1024 : 4*1024*1024);
                if(!safe.isEmpty() && !task->cancelled())
                    image.loadFromData(QByteArray::fromBase64(safe.mid(22).toLatin1()),"PNG");
                return image;
            }));
        }
        ~Response() override { cancel(); }
        void cancel() override { task_->cancel(); }
        QQuickTextureFactory *textureFactory() const override {
            return image_.isNull() ? nullptr : QQuickTextureFactory::textureFactoryForImage(image_);
        }
    private:
        std::shared_ptr<ContentTransfer> task_=std::make_shared<ContentTransfer>();
        QFutureWatcher<QImage> watcher_;
        QImage image_;
    };
public:
    ModrinthArt() { pool_.setMaxThreadCount(4); }
    QQuickImageResponse *requestImageResponse(const QString &id,const QSize &size) override {
        const auto icon=id.startsWith("icon/");
        const auto origin=icon ? id.mid(5) : id.startsWith("gallery/") ? id.mid(8) : QString{};
        const auto url=QUrl(QStringLiteral("https://")+origin,QUrl::StrictMode);
        const auto extent=qBound(icon ? 32 : 240,qMax(size.width(),size.height()),icon ? 64 : 1280);
        return new Response(pool_,url,extent);
    }
private:
    QThreadPool pool_;
};
