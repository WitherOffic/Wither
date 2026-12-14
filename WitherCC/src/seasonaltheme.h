#pragma once
#include "seasonalclock.h"
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QTimer>

class SeasonalTheme final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString seasonId READ seasonId NOTIFY changed)
    Q_PROPERTY(QString seasonKey READ seasonKey NOTIFY changed)
    Q_PROPERTY(qint64 endsUtcMs READ endsUtcMs NOTIFY changed)
public:
    explicit SeasonalTheme(bool enabled) {
        tick_.setTimerType(Qt::PreciseTimer);
        tick_.setSingleShot(true);
        connect(&tick_,&QTimer::timeout,this,[this]{ synchronize(); });
        if (enabled) {
            connect(qGuiApp,&QGuiApplication::applicationStateChanged,this,[this](Qt::ApplicationState state){
                if (state==Qt::ApplicationActive) { nextProbe_=0; synchronize(); }
            });
            tick_.start(0);
        }
        enabled_=enabled;
    }

    ~SeasonalTheme() override {
        tick_.stop();
        if (pending_) disconnect(pending_,nullptr,this,nullptr);
    }

    bool available() const { return lease_.current(SeasonalClock::monotonicMs())!=nullptr; }
    QString seasonId() const {
        const auto *event=lease_.current(SeasonalClock::monotonicMs());
        return event ? QString::fromLatin1(event->id) : QString{};
    }
    QString seasonKey() const {
        const auto *event=lease_.current(SeasonalClock::monotonicMs());
        return event ? QString::fromLatin1(event->key) : QString{};
    }
    qint64 endsUtcMs() const {
        const auto *event=lease_.current(SeasonalClock::monotonicMs());
        return event ? event->ends : 0;
    }
signals:
    void changed();
private:
    // Same first-party time authority as the launcher health indicator.
    const QUrl endpoint_{QStringLiteral("https://witherlauncher.top/healthz")};
    QNetworkAccessManager network_;
    QTimer tick_;
    QPointer<QNetworkReply> pending_;
    SeasonalClock::Lease lease_;
    qint64 nextProbe_=0;
    bool enabled_=false;
    const SeasonalClock::Period *shown_=nullptr;

    void synchronize() {
        if (!enabled_) return;
        const auto now=SeasonalClock::monotonicMs();
        const auto *event=lease_.current(now);
        if (shown_!=event) { shown_=event; emit changed(); }
        if (now<0) { tick_.stop(); return; }
        const auto remaining=lease_.nextChange(now);
        if (!pending_ && now>=nextProbe_) probe(now);
        const auto next=pending_ ? 5000 : qint64(std::clamp(nextProbe_-now, qint64(1), qint64(30000)));
        tick_.start(int(remaining>0 ? std::min(remaining,next) : next));
    }

    void probe(qint64 sent) {
        nextProbe_=sent+30000;
        QNetworkRequest req(endpoint_);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
        req.setAttribute(QNetworkRequest::CacheLoadControlAttribute,QNetworkRequest::AlwaysNetwork);
        req.setAttribute(QNetworkRequest::CacheSaveControlAttribute,false);
        req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
        req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
        req.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
        req.setRawHeader("Cache-Control","no-cache, no-store");
        req.setTransferTimeout(int(SeasonalClock::requestBudgetMs));
        auto *reply=network_.get(req);
        reply->setReadBufferSize(8192);
        connect(reply,&QIODevice::readyRead,reply,[reply]{
            if (reply->bytesAvailable()>4096 && !reply->isFinished()) reply->abort();
        });
        pending_=reply;
        QTimer::singleShot(int(SeasonalClock::requestBudgetMs),reply,[reply]{ if (!reply->isFinished()) reply->abort(); });
        connect(reply,&QNetworkReply::finished,this,[this,reply,sent]{
            const auto code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (reply->error()==QNetworkReply::NoError && code==200 && reply->url()==endpoint_ &&
                    reply->bytesAvailable()<=4096 &&
                    QJsonDocument::fromJson(reply->readAll()).object().value("ok").toBool(false)) {
                const auto edge=reply->rawHeader("CF-Cache-Status").trimmed().toUpper();
                const bool cached=reply->attribute(QNetworkRequest::SourceIsFromCacheAttribute).toBool()
                    || edge=="HIT" || edge=="STALE" || edge=="UPDATING" || edge=="REVALIDATED";
                const auto epoch=SeasonalClock::headerUtcMs(reply->rawHeader("Date"),reply->rawHeader("Age"),
                    reply->rawHeader("Cache-Control"),cached);
                lease_.observe(epoch,sent,SeasonalClock::monotonicMs());
            }
            pending_.clear();
            reply->deleteLater();
            synchronize();
        });
    }
};