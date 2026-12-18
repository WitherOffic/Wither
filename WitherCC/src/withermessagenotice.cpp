#include "withertime.h"
#include "chatpage.h"
#ifdef Q_OS_MACOS
#include "macmessagenotice.h"
#endif
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QJsonArray>
#include <QScreen>
#include <QWindow>
#include <QtConcurrentRun>
#include <algorithm>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <mmsystem.h>
#include <tlhelp32.h>
#endif

void WitherTime::publishMessageNotice(const QVariantMap &before,const QVariantList &after) {
    QString peer,label;
    int count=0;
    const auto focused=chatViewing_ && canReadChat(chatPeer_) ? chatPeer_ : QUuid{};
    for(const auto &value:after) {
        const auto row=value.toMap();
        const auto id=row.value("id").toString();
        if(id.isEmpty() || (QUuid(id)==focused) || row.value("count").toInt()<=before.value(id).toInt()) continue;
        peer=id;
        label=row.value("name").toString();
        if(++count>1) {peer.clear();label.clear();break;}
    }
    if(!count) return;
    noticeOfferActive_=true;
    noticeCandidate_=peer;
    emit messageNoticeOffered(peer,label);
    noticeOfferActive_=false;
    noticeCandidate_.clear();
}

QString WitherTime::claimMessageNotice(const QString &peer) {
    if(!trackingAllowed() || !noticeOfferActive_ || noticeCandidate_!=peer || noticeReply_) return {};
    noticeOfferActive_=false;
    noticeTicket_=QUuid::createUuid();
    noticePeer_=QUuid(peer);
    return noticeTicket_.toString(QUuid::WithoutBraces);
}

void WitherTime::clearMessageNotice() {
    if(noticeReply_) noticeReply_->cancel();
    noticeReply_.reset();
    noticeTicket_=noticePeer_=QUuid{};
    noticeOfferActive_=false;
    noticeCandidate_.clear();
}

void WitherTime::dismissMessageNotice(const QString &ticket) {
    if(!noticeTicket_.isNull() && QUuid(ticket)==noticeTicket_) clearMessageNotice();
}

bool WitherTime::replyToMessageNotice(const QString &ticket,const QString &draft) {
    const auto peer=noticePeer_,key=QUuid(ticket),owner=owner_;
    // The peer is fixed by the authenticated unread event; the server still checks friendship.
    if(!trackingAllowed() || key.isNull() || key!=noticeTicket_ || peer.isNull() ||
       noticeReply_ || !messageNoticeMayShow(false)) return false;
    auto text=draft;
    text.replace("\r\n","\n").replace('\r','\n');
    text=text.trimmed();
    if(text.isEmpty() || text.size()>500) return false;
    if(!session_ || session_->expires<=QDateTime::currentDateTimeUtc().addSecs(15)) {
        if(!task_) poll_.start(0);
        return false;
    }
    if(pendingSendOwner_!=owner) {
        pendingSends_.clear();
        pendingSendOwner_=owner;
    }
    const auto signature=QCryptographicHash::hash(peer.toRfc4122()+text.toUtf8(),QCryptographicHash::Sha256);
    if(!pendingSends_.contains(signature) && pendingSends_.size()>=128) return false;
    auto &id=pendingSends_[signature];
    if(id.isNull()) id=QUuid::createUuid();
    const auto nonce=id;
    const auto bearer=session_->token;
    auto work=noticeReply_=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<WitherHttp::Result>(this);
    connect(watcher,&QFutureWatcher<WitherHttp::Result>::finished,this,[this,watcher,work,owner,peer,key,nonce,signature,text,bearer]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(noticeReply_!=work || owner_!=owner || noticeTicket_!=key || !trackingAllowed() || work->cancelled()) return;
        noticeReply_.reset();
        const auto message=result.body["message"].toObject();
        const auto page=result.ok ? parseChatPage({{"messages",QJsonArray{message}},{"has_older",false}},0) : std::nullopt;
        const bool ok=page && message["mine"].toBool() && message["text"].toString()==text &&
                      !page->lines.first().toMap().value("sharedPack").toBool();
        if(ok) {
            if(pendingSends_.value(signature)==nonce) pendingSends_.remove(signature);
            if(chatPeer_==peer && canReadChat(peer)) {
                chatLivePending_=true;
                drainLiveChat();
            }
        } else if(result.status==401 && session_ && session_->token==bearer) {
            session_.reset();
            if(!task_) poll_.start(0);
        }
        emit messageNoticeReplyFinished(key.toString(QUuid::WithoutBraces),ok);
    });
    watcher->setFuture(QtConcurrent::run([api=api_,peer,nonce,text,bearer,work]{
        return api.sendChat(peer,nonce,text,bearer,*work);
    }));
    return true;
}

static qint64 noticeClock() {
    static const auto timer=[] {QElapsedTimer t;t.start();return t;}();
    return timer.elapsed();
}

bool WitherTime::messageNoticeMayShow(bool initial) const {
    if(noticeFixtureForeground_) return *noticeFixtureForeground_;
#ifdef Q_OS_WIN
    if(QGuiApplication::platformName()!=QStringLiteral("windows")) return false;
    if(initial) {
        QUERY_USER_NOTIFICATION_STATE state=QUNS_ACCEPTS_NOTIFICATIONS;
        if(SUCCEEDED(SHQueryUserNotificationState(&state)) && state!=QUNS_ACCEPTS_NOTIFICATIONS) return false;
    }
    const auto top=GetForegroundWindow();
    if(!top || top==GetShellWindow()) return true;
    DWORD pid=0;
    GetWindowThreadProcessId(top,&pid);
    return pid==GetCurrentProcessId();
#elif defined(Q_OS_MACOS)
    Q_UNUSED(initial);
    return QGuiApplication::platformName()==QStringLiteral("cocoa") &&
           QGuiApplication::applicationState()==Qt::ApplicationActive;
#else
    Q_UNUSED(initial);
    return false;
#endif
}

bool WitherTime::bedrockActiveForNotice() const {
#ifdef Q_OS_WIN
    if(noticeFixtureForeground_) return false;
    const auto now=noticeClock();
    if(noticeBedrockChecked_>=0 && now-noticeBedrockChecked_<1800) return noticeBedrockLast_;
    noticeBedrockLast_=false;
    noticeBedrockChecked_=now;
    const auto snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snap!=INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W row{};
        row.dwSize=sizeof(row);
        if(Process32FirstW(snap,&row)) do {
            if(lstrcmpiW(row.szExeFile,L"Minecraft.Windows.exe")==0) {noticeBedrockLast_=true;break;}
        } while(Process32NextW(snap,&row));
        CloseHandle(snap);
    }
    return noticeBedrockLast_;
#else
    return false;
#endif
}

void WitherTime::placeMessageNotice(QObject *popup,QObject *owner,bool prepare) const {
    auto *window=qobject_cast<QWindow*>(popup);
    auto *shell=qobject_cast<QWindow*>(owner);
    if(!window || !shell || window==shell) return;
    if(prepare) {
        window->setProperty("_q_showWithoutActivating",true);
        if(const auto *screen=shell->screen()) {
            const auto area=screen->availableGeometry();
            window->setPosition(qMax(area.left(),area.x()+area.width()-window->width()-16),
                                qMax(area.top(),area.y()+area.height()-window->height()-16));
        }
    }
#ifdef Q_OS_WIN
    else if(!noticeFixtureForeground_ && window->isVisible()) {
        const auto hwnd=reinterpret_cast<HWND>(window->winId());
        const auto ownerHwnd=reinterpret_cast<HWND>(shell->winId());
        MONITORINFO info{};
        info.cbSize=sizeof(info);
        if(!hwnd || !ownerHwnd || !GetMonitorInfoW(MonitorFromWindow(ownerHwnd,MONITOR_DEFAULTTONEAREST),&info)) return;
        const auto area=info.rcWork;
        const auto scale=qMax(1u,GetDpiForWindow(ownerHwnd))/96.0;
        const int pad=qRound(16*scale);
        const int w=std::clamp(qRound(window->width()*scale),1,int(qMax(1L,area.right-area.left-pad)));
        const int h=std::clamp(qRound(window->height()*scale),1,int(qMax(1L,area.bottom-area.top-pad)));
        SetWindowPos(hwnd,nullptr,qMax(area.left,area.right-w-pad),qMax(area.top,area.bottom-h-pad),
                     w,h,SWP_NOACTIVATE | SWP_NOZORDER);
    }
#endif
}

#ifdef Q_OS_MACOS
bool MacMessageNotice::playSample() {
    static const auto wave=[] {
        QFile clip(QStringLiteral(":/wither-notice/assets/social/notice.wav"));
        return clip.open(QIODevice::ReadOnly)?clip.readAll():QByteArray{};
    }();
    return !wave.isEmpty() && playNative(wave.constData(),std::size_t(wave.size()));
}
#endif

void WitherTime::postMacMessageNotice(bool english,bool sound) {
#ifdef Q_OS_MACOS
    if(noticeFixtureForeground_ || !trackingAllowed() || !noticeOfferActive_ ||
       QGuiApplication::platformName()!=QStringLiteral("cocoa") ||
       QGuiApplication::applicationState()==Qt::ApplicationActive) return;
    const auto now=noticeClock();
    if(noticeLastSound_>=0 && now-noticeLastSound_<1500) return;
    noticeLastSound_=now;
    MacMessageNotice::post(english,sound);
#else
    Q_UNUSED(english);
    Q_UNUSED(sound);
#endif
}

void WitherTime::playMessageNoticeSound() {
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    if(noticeFixtureForeground_) return;
    const auto now=noticeClock();
    if(noticeLastSound_>=0 && now-noticeLastSound_<1500) return;
#ifdef Q_OS_MACOS
    if(QGuiApplication::platformName()==QStringLiteral("cocoa") && MacMessageNotice::playSample())
        noticeLastSound_=now;
#else
    static const auto wave=[] {
        QFile clip(QStringLiteral(":/wither-notice/assets/social/notice.wav"));
        return clip.open(QIODevice::ReadOnly)?clip.readAll():QByteArray{};
    }();
    if(!wave.isEmpty() && PlaySoundW(reinterpret_cast<LPCWSTR>(wave.constData()),nullptr,SND_MEMORY|SND_ASYNC|SND_NODEFAULT))
        noticeLastSound_=now;
#endif
#endif
}
