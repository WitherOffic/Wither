#include "minecraftauthcontroller.h"
#include <QDesktopServices>
#include <QFile>
#include <QTcpSocket>
#include <QtConcurrentRun>

namespace {
using Kind=MinecraftAuth::Callback::Kind;
QByteArray page(Kind kind) {
    QFile templ(":/wither/auth/assets/microsoft-callback.html");
    if(!templ.open(QIODevice::ReadOnly)) return QByteArray("<html><meta charset=utf-8><title>Wither</title><p>Вернись в Wither.</p>");
    auto html=templ.read(64*1024);
    static const QByteArray scene=[](){
        QFile art(":/qt/qml/Wither/assets/cosmetics/ender-observatory-background.jpg");
        if(!art.open(QIODevice::ReadOnly) || art.size()>2*1024*1024) return QByteArray{};
        return QByteArray("<img class=\"scene\" alt=\"\" aria-hidden=\"true\" src=\"data:image/jpeg;base64,")+
               art.readAll().toBase64()+"\" width=\"1600\" height=\"900\">";
    }();
    const bool ready=kind==Kind::Code, cancelled=kind==Kind::Cancelled;
    const QByteArray title=ready?"Добро пожаловать в мир Wither":cancelled?"Вход отменён":"Не удалось завершить вход";
    html.replace("@SCENE@",scene).replace("@TONE@",ready?"ready":"neutral").replace("@TITLE@",title);
    html.replace("@ICON@",ready?"<path class=\"trace\" pathLength=\"100\" d=\"m7 13 3.5 3.5L19 8\"/>":
        cancelled?"<path d=\"m8 8 8 8m0-8-8 8\"/>":"<path d=\"M12 7v5m0 4h.01\"/>");
    html.replace("@STATUS@",ready?"ГОТОВО В БРАУЗЕРЕ":cancelled?"ВХОД ОТМЕНЁН":"ВХОД НЕ ЗАВЕРШЁН");
    html.replace("@HEADING@",ready?"Добро пожаловать <span>в мир Wither</span>":title);
    html.replace("@COPY@",ready?"Вернитесь в лаунчер. Wither завершит проверку аккаунта Minecraft Java.":
        cancelled?"Вернись в Wither, если хочешь попробовать снова.":"Этот ответ не подтверждает вход. Вернись в Wither и при необходимости начни вход заново.");
    html.replace("@FOOTER@",ready?"Эту вкладку уже можно закрыть.":"Вернитесь в Wither, чтобы начать заново.");
    return html;
}
}
MinecraftAuthController::MinecraftAuthController(QObject *parent,Browser browser,MinecraftAuth::Request request,
                                               QString storageRoot,SkinSource skinSource,AccountSkinSource accountSkinSource)
    :QObject(parent),browser_(browser?std::move(browser):Browser([](const QUrl &u){return QDesktopServices::openUrl(u);})),
      request_(request?std::move(request):MinecraftAuth::Request(WitherHttp::minecraftJson)),
      skinSource_(std::move(skinSource)),accountSkinSource_(std::move(accountSkinSource)),store_(std::move(storageRoot)) {
    deadline_.setSingleShot(true);
    expiry_.setSingleShot(true);
    renewal_.setSingleShot(true);
    connect(&renewal_,&QTimer::timeout,this,&MinecraftAuthController::renew);
    server_.setMaxPendingConnections(8);
    connect(&deadline_,&QTimer::timeout,this,&MinecraftAuthController::timeout);
    connect(&expiry_,&QTimer::timeout,this,[this]{
        identity_.reset();
        clearProfileSkin();
        cancelProfileSkinUpload();
        if(!busy()) report(tr("Срок сеанса истёк. Войди снова."));
        else emit changed();
    });
    connect(&server_,&QTcpServer::newConnection,this,[this]{
        while(auto *socket=server_.nextPendingConnection()) {
            if(!listening_ || server_.findChildren<QTcpSocket *>(QString{},Qt::FindDirectChildrenOnly).size()>8) {
                socket->abort(); socket->deleteLater(); continue;
            }
            socket->setReadBufferSize(16385);
            connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
            connect(socket,&QTcpSocket::readyRead,this,[this,socket]{receive(socket);});
            QTimer::singleShot(2500,socket,[socket]{socket->abort();socket->deleteLater();});
            if(socket->bytesAvailable()) receive(socket);
        }
    });
    connect(&watcher_,&QFutureWatcher<MinecraftAuth::Outcome>::finished,this,[this]{
        auto result=watcher_.result();
        const bool renewal=refreshing_;
        refreshing_=false;
        const bool cancelled=task_ && task_->cancelled();
        task_.reset();
        deadline_.stop();
        if(timedOut_) {report(renewal?tr("Не удалось обновить сеанс Microsoft вовремя."):tr("Время входа Microsoft истекло."));return;}
        if(cancelled) {report(renewal?tr("Обновление сеанса отменено."):tr("Вход отменён."));return;}
        if(!result.identity) {report(result.notice);return;}
        auto notice=result.notice;
        if(store_.enabled() && !result.refresh.isEmpty()) {
            const MinecraftSessionStore::Account next{result.identity->id,result.refresh};
            if(!store_.save(next,renewal && saved_ ? &*saved_ : nullptr)) {
                if(renewal) {
                    saved_.reset();identity_.reset();clearProfileSkin();expiry_.stop();renewal_.stop();
                    report(tr("Сохранённый сеанс изменился или недоступен. Войди снова."));return;
                }
                if(!store_.clear()) {
                    report(tr("Не удалось заменить сохранённый сеанс Microsoft. Новый аккаунт не активирован."));return;
                }
                saved_.reset();
                notice+=tr(" Сеанс не сохранён на диске.");
            } else saved_=next;
        } else if(!renewal) {
            if(!store_.clear()) {report(tr("Не удалось убрать прежний сохранённый сеанс Microsoft."));return;}
            saved_.reset();
            if(store_.enabled()) notice+=tr(" Microsoft не вернула данные для сохранения сеанса.");
        }
        identity_=std::move(result.identity);
        refreshProfileSkin();
        const auto remaining=int(qBound(qint64(1),QDateTime::currentDateTimeUtc().msecsTo(identity_->expires),qint64(86400000)));
        expiry_.start(remaining);
        renewal_.stop();
        if(saved_ && remaining>180000) renewal_.start(remaining-60000);
        report(notice);
        if(!renewal) emit authenticated();
        emit sessionReady(!renewal);
    });
}
MinecraftAuthController::~MinecraftAuthController() {
    closeListener();
    clearProfileSkin();
    if(skinUploadTask_) skinUploadTask_->cancel();
    if(task_) task_->cancel();
    if(watcher_.isRunning()) watcher_.waitForFinished();
}
bool MinecraftAuthController::current() const {
    return identity_ && identity_->expires>QDateTime::currentDateTimeUtc();
}
void MinecraftAuthController::clearProfileSkin() {
    if(skinTask_) skinTask_->cancel();
    skinTask_.reset();
    profileSkin_.clear();
    skinOwner_.clear();
    skinNickname_.clear();
    skinDescriptor_.reset();
    skinMetadataPresent_=false;
}
void MinecraftAuthController::refreshProfileSkin() {
    if(!current() || (!skinSource_ && !accountSkinSource_)) {
        clearProfileSkin();
        return;
    }
    const auto owner=identity_->id;
    const auto skin=identity_->skin;
    const bool metadata=identity_->skinMetadataPresent;
    const auto nickname=identity_->name;
    if(skinOwner_==owner && skinNickname_==nickname && skinMetadataPresent_==metadata && skinDescriptor_==skin && (!profileSkin_.isEmpty() || skinTask_)) return;
    clearProfileSkin();
    skinOwner_=owner;
    skinNickname_=nickname;
    skinDescriptor_=skin;
    skinMetadataPresent_=metadata;
    auto task=skinTask_=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<QVariantMap>(this);
    connect(watcher,&QFutureWatcher<QVariantMap>::finished,this,[this,watcher,task,owner,skin,nickname,metadata]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(skinTask_!=task || task->cancelled()) return;
        skinTask_.reset();
        if(!current() || identity_->id!=owner || identity_->name!=nickname || identity_->skin!=skin || identity_->skinMetadataPresent!=metadata || result.isEmpty()) return;
        profileSkin_=result;
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run([skin,task,owner,nickname,metadata,source=skinSource_,fallback=accountSkinSource_]{
        if(task->cancelled()) return QVariantMap{};
        auto portrait=skin && source ? source(skin->texture,skin->slim,*task) : QVariantMap{};
        // Never replace a known ACTIVE account texture with a potentially stale session portrait.
        if(!metadata && !skin && !task->cancelled() && fallback)
            portrait=fallback(owner,nickname,*task);
        return task->cancelled()?QVariantMap{}:portrait;
    }));
}
bool MinecraftAuthController::uploadProfileSkin(const QString &sourcePngBase64,bool slim) {
    constexpr qsizetype maxBase64=4*((64*1024+2)/3);
    if(!current() || busy() || skinUploadBusy() || sourcePngBase64.isEmpty() || sourcePngBase64.size()>maxBase64) return false;
    const auto account=*identity_;
    const auto task=skinUploadTask_=std::make_shared<ContentTransfer>();
    auto *watcher=new QFutureWatcher<MinecraftAuth::SkinUploadOutcome>(this);
    connect(watcher,&QFutureWatcher<MinecraftAuth::SkinUploadOutcome>::finished,this,[this,watcher,task,owner=account.id]{
        const auto result=watcher->result();
        watcher->deleteLater();
        if(skinUploadTask_!=task) return;
        skinUploadTask_.reset();
        if(task->cancelled()) {emit skinUploadChanged(); return;}
        if(!current() || identity_->id!=owner) {
            skinUploadNotice_=tr("Аккаунт изменился до подтверждения смены скина.");
            emit skinUploadChanged();
            emit skinUploadFinished(false);
            return;
        }
        skinUploadNotice_=result.notice;
        if(result.ok) {
            identity_->skin=result.skin;
            identity_->skinMetadataPresent=true;
            refreshProfileSkin();
            emit changed();
        }
        emit skinUploadChanged();
        emit skinUploadFinished(result.ok);
    });
    skinUploadNotice_=tr("Отправляю скин в Minecraft…");
    watcher->setFuture(QtConcurrent::run([account,encoded=sourcePngBase64.toLatin1(),slim,request=request_,task]{
        return MinecraftAuth::uploadSkin(account,encoded,slim,request,*task);
    }));
    emit skinUploadChanged();
    return true;
}
void MinecraftAuthController::cancelProfileSkinUpload() {
    if(!skinUploadTask_) {
        if(!current() && !skinUploadNotice_.isEmpty()) {skinUploadNotice_.clear();emit skinUploadChanged();}
        return;
    }
    // Do not admit a second upload while a cancelled HTTP request is still unwinding.
    if(!skinUploadTask_->cancel()) return;
    skinUploadNotice_=current()?tr("Подтверждение отменено. При необходимости проверь скин в Minecraft."):QString{};
    emit skinUploadChanged();
    emit skinUploadFinished(false);
}
void MinecraftAuthController::report(QString text) {notice_=std::move(text);emit changed();}
void MinecraftAuthController::closeListener() {
    listening_=false;
    server_.close();
    state_.clear();verifier_.clear();redirect_.clear();
}
bool MinecraftAuthController::begin() {
    if(busy() || skinUploadBusy()) return false;
    timedOut_=false;
    if(!server_.listen(QHostAddress::LocalHost,0)) {report(tr("Не удалось открыть локальный порт входа."));return false;}
    listening_=true;
    redirect_=QStringLiteral("http://localhost:%1/").arg(server_.serverPort());
    state_=MinecraftAuth::random();
    verifier_=MinecraftAuth::random();
    const auto url=MinecraftAuth::authorize(redirect_,state_,verifier_);
    if(url.isEmpty() || !browser_(url)) {
        closeListener();
        report(tr("Не удалось открыть браузер для входа Microsoft."));
        return false;
    }
    deadline_.start(180000);
    report(tr("Выбери аккаунт Microsoft в системном браузере."));
    return true;
}
void MinecraftAuthController::cancel() {
    if(!busy()) return;
    if(task_) {
        if(task_->cancel()) report(tr("Отменяю вход…"));
    } else {
        closeListener();deadline_.stop();report(tr("Вход отменён."));
    }
}
void MinecraftAuthController::timeout() {
    timedOut_=true;
    if(task_) task_->cancel();
    closeListener();
    report(tr("Время входа Microsoft истекло."));
}
void MinecraftAuthController::restore() {
    if(busy() || current() || !store_.enabled()) return;
    QString error;
    saved_=store_.load(error);
    if(!saved_) {if(!error.isEmpty()) report(error);return;}
    renew();
}
void MinecraftAuthController::renew() {
    if(busy() || !saved_) return;
    if(skinUploadBusy()) {renewal_.start(5000);return;}
    timedOut_=false;refreshing_=true;
    auto task=std::make_shared<ContentTransfer>();task_=task;
    deadline_.start(30000);
    report(tr("Обновляю сохранённый сеанс Microsoft…"));
    watcher_.setFuture(QtConcurrent::run([task,record=*saved_,request=request_]{
        return MinecraftAuth::refresh(record.id,record.refresh,request,*task);
    }));
}
bool MinecraftAuthController::signOut() {
    if(busy()) return false;
    if(!store_.clear()) {report(tr("Не удалось удалить сохранённый сеанс Microsoft."));return false;}
    saved_.reset();identity_.reset();clearProfileSkin();expiry_.stop();renewal_.stop();
    cancelProfileSkinUpload();
    report(tr("Сеанс Microsoft завершён."));
    return true;
}
void MinecraftAuthController::respond(QTcpSocket *socket,Kind kind) {
    const auto body=page(kind);
    const QByteArray status=kind==Kind::Code?"200 OK":"400 Bad Request";
    socket->write("HTTP/1.1 "+status+
        "\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\n"
        "X-Content-Type-Options: nosniff\r\nContent-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; img-src data:; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n"
        "Connection: close\r\nContent-Length: "+QByteArray::number(body.size())+"\r\n\r\n"+body);
    socket->disconnectFromHost();
}
void MinecraftAuthController::receive(QTcpSocket *socket) {
    if(socket->property("answered").toBool()) return;
    const auto head=socket->property("request").toByteArray()+socket->readAll();
    const auto end=head.indexOf("\r\n\r\n");
    if(end<0 && head.size()<=16384) { socket->setProperty("request",head);return; }
    socket->setProperty("answered",true);
    socket->setProperty("request",QByteArray{});
    MinecraftAuth::Callback cb;
    if(listening_ && end>=0 && end<=16384) {
        const auto lines=head.left(end).split('\n');
        const auto line=lines.value(0).trimmed().split(' ');
        QByteArray host;
        int hostCount=0;
        for(qsizetype i=1;i<lines.size();++i) if(lines[i].toLower().startsWith("host:")) {
            ++hostCount;
            host=lines[i].mid(5).trimmed().toLower();
        }
        const auto expected="localhost:"+QByteArray::number(server_.serverPort());
        if(hostCount==1 && host==expected && line.size()==3 && line.at(0)=="GET" && line.at(2)=="HTTP/1.1")
            cb=MinecraftAuth::callback(line.at(1),state_);
    }
    respond(socket,cb.kind);
    if(cb.kind==Kind::Invalid) return;
    const auto verifier=verifier_;
    const auto redirect=redirect_;
    closeListener();
    if(cb.kind!=Kind::Code) {
        deadline_.stop();
        report(cb.kind==Kind::Cancelled?tr("Вход отменён."):tr("Microsoft не подтвердила вход."));
        return;
    }
    auto task=std::make_shared<ContentTransfer>(); task_=task;
    report(tr("Проверяю лицензию и профиль Minecraft Java…"));
    watcher_.setFuture(QtConcurrent::run([task,code=cb.code,redirect,verifier,request=request_]{
        return MinecraftAuth::exchange(code,redirect,verifier,request,*task);
    }));
}
