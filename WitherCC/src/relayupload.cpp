#include "relayupload.h"
#include "relaycode.h"
#include <QCryptographicHash>
#include <QScopeGuard>
#include <QThread>
#include <QtEndian>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <bcrypt.h>
#elif defined(WITHER_RELAY_OPENSSL)
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#endif

namespace {
constexpr qint64 Day=86400;
constexpr qint64 ShortestZip=22;

struct Parsed { QByteArray id; qint64 size,expires; };
std::optional<Parsed> parseTicket(const QString &ticket,char scope,qint64 now) {
    static const QRegularExpression id(R"(\A[0-9a-f]{32}\z)"),mac(R"(\A[0-9a-f]{64}\z)"),
        digits(R"(\A[1-9][0-9]{0,11}\z)");
    if(ticket.size()>128) return {};
    const auto fields=ticket.split('.');
    if(fields.size()!=5 || !id.match(fields[0]).hasMatch() || !mac.match(fields[4]).hasMatch() ||
       !digits.match(fields[1]).hasMatch() || !digits.match(fields[2]).hasMatch() ||
       fields[3]!=QChar::fromLatin1(scope)) return {};
    const auto size=fields[1].toLongLong(),expiry=fields[2].toLongLong();
    if(size<ShortestZip || size>RelayCode::limit || expiry<=now || expiry>now+Day+120) return {};
    return Parsed{fields[0].toLatin1(),size,expiry};
}

void wipe(QByteArray &bytes) {
    if(bytes.isEmpty()) return;
#ifdef Q_OS_WIN
    SecureZeroMemory(bytes.data(),size_t(bytes.size()));
#elif defined(WITHER_RELAY_OPENSSL)
    OPENSSL_cleanse(bytes.data(),size_t(bytes.size()));
#else
    Q_UNUSED(bytes)
#endif
}

bool random(QByteArray &bytes) {
#ifdef Q_OS_WIN
    return BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(bytes.data()),ULONG(bytes.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0;
#elif defined(WITHER_RELAY_OPENSSL)
    return RAND_bytes(reinterpret_cast<unsigned char *>(bytes.data()),int(bytes.size()))==1;
#else
    Q_UNUSED(bytes)
    return false;
#endif
}

class Encryptor {
public:
    bool initialize(QByteArray &key) {
        if(key.size()!=32) return false;
#ifdef Q_OS_WIN
        if(BCryptOpenAlgorithmProvider(&algorithm_,BCRYPT_AES_ALGORITHM,nullptr,0)<0 ||
           BCryptSetProperty(algorithm_,BCRYPT_CHAINING_MODE,
                reinterpret_cast<PUCHAR>(const_cast<wchar_t *>(BCRYPT_CHAIN_MODE_GCM)),sizeof(BCRYPT_CHAIN_MODE_GCM),0)<0)
            return false;
        DWORD size=0,written=0;
        if(BCryptGetProperty(algorithm_,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&size),sizeof(size),&written,0)<0 ||
           !size || size>1024*1024 || written!=sizeof(size)) return false;
        object_.resize(size);
        return BCryptGenerateSymmetricKey(algorithm_,&key_,reinterpret_cast<PUCHAR>(object_.data()),size,
            reinterpret_cast<PUCHAR>(key.data()),ULONG(key.size()),0)>=0;
#elif defined(WITHER_RELAY_OPENSSL)
        ctx_=EVP_CIPHER_CTX_new();
        if(!ctx_) return false;
        key_=&key;
        return true;
#else
        return false;
#endif
    }

    bool seal(int index,QByteArray &plain,int count,QByteArray &cipher) {
        if(index<0 || index>238 || count<1 || count>RelayCode::part || plain.size()<count) return false;
        QByteArray nonce(12,'\0');
        qToBigEndian<quint32>(quint32(index),nonce.data()+8);
        cipher.resize(count+16);
#ifdef Q_OS_WIN
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO auth;
        BCRYPT_INIT_AUTH_MODE_INFO(auth);
        auth.pbNonce=reinterpret_cast<PUCHAR>(nonce.data());auth.cbNonce=12;
        auth.pbTag=reinterpret_cast<PUCHAR>(cipher.data()+count);auth.cbTag=16;
        ULONG written=0;
        return BCryptEncrypt(key_,reinterpret_cast<PUCHAR>(plain.data()),ULONG(count),&auth,nullptr,0,
            reinterpret_cast<PUCHAR>(cipher.data()),ULONG(count),&written,0)>=0 && written==ULONG(count);
#elif defined(WITHER_RELAY_OPENSSL)
        int written=0,tail=0;
        unsigned char final[16]{};
        return EVP_EncryptInit_ex(ctx_,EVP_aes_256_gcm(),nullptr,
                    reinterpret_cast<const unsigned char *>(key_->constData()),
                    reinterpret_cast<const unsigned char *>(nonce.constData()))==1 &&
               EVP_EncryptUpdate(ctx_,reinterpret_cast<unsigned char *>(cipher.data()),&written,
                    reinterpret_cast<const unsigned char *>(plain.constData()),count)==1 &&
               EVP_EncryptFinal_ex(ctx_,final,&tail)==1 && written==count && tail==0 &&
               EVP_CIPHER_CTX_ctrl(ctx_,EVP_CTRL_GCM_GET_TAG,16,cipher.data()+count)==1;
#else
        return false;
#endif
    }

    ~Encryptor() {
#ifdef Q_OS_WIN
        if(key_) BCryptDestroyKey(key_);
        wipe(object_);
        if(algorithm_) BCryptCloseAlgorithmProvider(algorithm_,0);
#elif defined(WITHER_RELAY_OPENSSL)
        EVP_CIPHER_CTX_free(ctx_);
#endif
    }
    Encryptor()=default;
    Encryptor(const Encryptor &)=delete;
    Encryptor &operator=(const Encryptor &)=delete;
private:
#ifdef Q_OS_WIN
    BCRYPT_ALG_HANDLE algorithm_=nullptr;
    BCRYPT_KEY_HANDLE key_=nullptr;
    QByteArray object_;
#elif defined(WITHER_RELAY_OPENSSL)
    EVP_CIPHER_CTX *ctx_=nullptr;
    const QByteArray *key_=nullptr;
#endif
};

QJsonArray names(const QJsonArray &values,int length) {
    QJsonArray out;
    for(qsizetype i=0;i<qMin<qsizetype>(8,values.size());++i) {
        const auto text=RelayCode::clean(values.at(i).toString(),length);
        if(!text.isEmpty()) out.append(text);
    }
    return out;
}

QString code(const QString &read,const QByteArray &key,const QByteArray &digest,const QJsonObject &details) {
    const QJsonObject base{{"Ticket",read},{"Key",QString::fromLatin1(key.toHex())},
        {"Digest",QString::fromLatin1(digest.toHex())}};
    const auto encode=[](const QJsonObject &json) {
        return QStringLiteral("wither-share:")+QString::fromLatin1(QJsonDocument(json).toJson(QJsonDocument::Compact)
            .toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals));
    };
    QString title=RelayCode::clean(details["Name"].toString(),64);
    if(!title.isEmpty()) {
        QJsonArray mods=names(details["Mods"].toArray(),52),folders=names(details["Folders"].toArray(),24);
        QString cover=details["CoverId"].toString();
        static const QRegularExpression coverId(R"(\A[A-Za-z0-9_-]{1,48}\z)");
        if(!coverId.match(cover).hasMatch()) cover.clear();
        while(!title.isEmpty()) {
            QJsonObject payload=base;
            QJsonObject preview{{"Name",title},{"ModCount",qBound(0,details["ModCount"].toInt(),49998)},
                {"Mods",mods},{"Folders",folders}};
            if(details["Kind"]=="screenshot") preview["Kind"]="screenshot";
            if(!cover.isEmpty()) preview["CoverId"]=cover;
            payload["Preview"]=preview;
            const auto value=encode(payload);
            if(value.size()<=1024) return value;
            if(!mods.isEmpty()) mods.removeLast();
            else if(!folders.isEmpty()) folders.removeLast();
            else if(!cover.isEmpty()) cover.clear();
            else if(title.size()>20) title=RelayCode::clean(title,title.size()-8);
            else break;
        }
    }
    return encode(base);
}

bool transient(int status) { return !status || status==408 || status==429 || status>=500; }
bool okay(int status) { return status>=200 && status<300; }
}

bool RelayUpload::available() {
#if defined(Q_OS_WIN) || defined(WITHER_RELAY_OPENSSL)
    return true;
#else
    return false;
#endif
}

bool RelayUpload::allowedOrigin(const QUrl &u,bool test) {
    if(!u.isValid() || u.isEmpty() || u.authority().contains('@') || u.hasQuery() || u.hasFragment() ||
       (!u.path().isEmpty() && u.path()!="/")) return false;
    if(test && u.scheme()=="http" && (u.host()=="127.0.0.1" || u.host()=="::1") && u.port()>0) return true;
    static const QRegularExpression dns(R"(\A(?=.{1,253}\z)(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\.)+[a-z][a-z0-9-]{1,63}\z)");
    return u.scheme()=="https" && u.port(443)==443 && dns.match(u.host()).hasMatch() &&
           !u.host().endsWith(".local") && (u.authority()==u.host() || u.authority()==u.host()+":443");
}

RelayUpload::Result RelayUpload::send(QIODevice &archive,qint64 length,const QJsonObject &preview,
                                   const Transport &wire,ContentTransfer &task) {
    const auto fail=[](const QString &message){return Result{{},message};};
    const auto cancelled=[&]{return fail(QStringLiteral("Отправка отменена. Код для чата не создан."));};
    if(task.cancelled()) return cancelled();
    if(!available() || !wire.config || !wire.permit || !wire.put) return fail(QStringLiteral("Шифрованный обмен недоступен."));
    const bool screenshot=preview["Kind"]=="screenshot";
    if(length<(screenshot?1:ShortestZip) || length>(screenshot?RelayCode::screenshotLimit:RelayCode::limit) || archive.isSequential() || !archive.isReadable() ||
       archive.isWritable() || archive.size()!=length || archive.pos()!=0)
        return fail(QStringLiteral("Нужен подготовленный архив сборки не более 2 GB."));
    QByteArray key(32,'\0'),requestId(16,'\0'),plain(qMin<qint64>(RelayCode::part,length),'\0');
    const auto clean=qScopeGuard([&]{wipe(key);wipe(plain);});
    Encryptor aes;
    if(!random(key) || !random(requestId) || !aes.initialize(key))
        return fail(QStringLiteral("Не удалось подготовить безопасное шифрование."));
    const auto id=requestId.toHex();
    const auto config=wire.config(task);
    if(task.cancelled()) return cancelled();
    if(!okay(config.status)) return fail(QStringLiteral("Сервис обмена сборками недоступен."));
    const QUrl origin(config.body["origin"].toString(),QUrl::StrictMode);
    if(!allowedOrigin(origin,wire.allowLoopbackFixture))
        return fail(QStringLiteral("Сервис обмена вернул некорректный адрес."));
    const auto ticket=wire.permit(id,length,task);
    if(task.cancelled()) return cancelled();
    if(ticket.status==429) return fail(QStringLiteral("Дневной лимит обмена исчерпан. Попробуй позже."));
    if(!okay(ticket.status)) return fail(QStringLiteral("Сервис обмена не выдал разрешение на отправку."));
    const QUrl permitOrigin(ticket.body["origin"].toString(),QUrl::StrictMode);
    const auto normalize=[](QUrl u){u.setPath("/");if(u.scheme()=="https")u.setPort(-1); return u;};
    if(!allowedOrigin(permitOrigin,wire.allowLoopbackFixture) || normalize(permitOrigin)!=normalize(origin))
        return fail(QStringLiteral("Адрес запрошенного разрешения не совпал с настройками сервиса."));
    const auto upload=ticket.body["upload"].toString(), read=ticket.body["read"].toString();
    const auto now=QDateTime::currentSecsSinceEpoch();
    const auto u=parseTicket(upload,'u',now), r=parseTicket(read,'r',now);
    if(!u || !r || u->id!=id || r->id!=id || u->size!=length || r->size!=length)
        return fail(QStringLiteral("Разрешения на загрузку и скачивание не совпали с архивом."));
    const auto expired=[&]{return QDateTime::currentSecsSinceEpoch()>=qMin(u->expires,r->expires);};
    QCryptographicHash sha(QCryptographicHash::Sha256);
    task.expected.store(length);
    task.copied.store(0);
    for(qint64 offset=0,index=0;offset<length;++index) {
        if(task.cancelled()) return cancelled();
        if(expired()) return fail(QStringLiteral("Разрешение на обмен истекло."));
        const auto lengthPart=int(qMin<qint64>(RelayCode::part,length-offset));
        for(qint64 got=0;got<lengthPart;) {
            if(task.cancelled()) return cancelled();
            const auto step=archive.read(plain.data()+got,lengthPart-got);
            if(step<=0) return fail(QStringLiteral("Архив сборки изменился или недоступен."));
            got+=step;
        }
        sha.addData(QByteArrayView(plain.constData(),lengthPart));
        QByteArray encrypted;
        if(!aes.seal(int(index),plain,lengthPart,encrypted)) return fail(QStringLiteral("Не удалось зашифровать часть архива."));
        wipe(plain);
        int status=0;
        for(int attempt=0;attempt<3;++attempt) {
            if(task.cancelled()) return cancelled();
            if(expired()) return fail(QStringLiteral("Разрешение на обмен истекло."));
            status=wire.put(origin,upload.toLatin1(),id,int(index),encrypted,task);
            if(okay(status) || !transient(status)) break;
            if(attempt<2) for(int step=0;step<10*(attempt+1) && !task.cancelled();++step) QThread::msleep(100);
        }
        if(task.cancelled()) return cancelled();
        if(!okay(status)) return fail(QStringLiteral("Сервис обмена не принял часть архива."));
        offset+=lengthPart;
        task.copied.store(offset);
    }
    if(!archive.atEnd() || archive.size()!=length) return fail(QStringLiteral("Архив сборки изменился во время отправки."));
    if(expired()) return fail(QStringLiteral("Разрешение на обмен истекло."));
    if(task.cancelled()) return cancelled();
    return {code(read,key,sha.result(),preview),{}};
}
