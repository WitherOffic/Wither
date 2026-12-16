#include "relayreceive.h"
#include "packshareimport.h"
#include <QtEndian>
#include <QThread>
#include <QBuffer>
#include <QImageReader>
#ifdef Q_OS_WIN
#include <bcrypt.h>
#elif defined(WITHER_RELAY_OPENSSL)
#include <openssl/evp.h>
#include <openssl/crypto.h>
#endif

namespace {
void clear(QByteArray &bytes) {
#ifdef Q_OS_WIN
    SecureZeroMemory(bytes.data(),size_t(bytes.size()));
#elif defined(WITHER_RELAY_OPENSSL)
    OPENSSL_cleanse(bytes.data(),size_t(bytes.size()));
#else
    Q_UNUSED(bytes)
#endif
}

bool openChunk(QByteArray &key,int index,QByteArray &cipher,QByteArray &plain) {
    QByteArray nonce(12,'\0');
    qToBigEndian<quint32>(quint32(index),nonce.data()+8);
    if(key.size()!=32 || cipher.size()<17 || cipher.size()>RelayCode::part+16) return false;
    const auto length=int(cipher.size()-16);
    plain.resize(length);
#ifdef Q_OS_WIN
    BCRYPT_ALG_HANDLE alg=nullptr;
    BCRYPT_KEY_HANDLE handle=nullptr;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_AES_ALGORITHM,nullptr,0)<0) return false;
    const auto closeAlg=qScopeGuard([&]{BCryptCloseAlgorithmProvider(alg,0);});
    if(BCryptSetProperty(alg,BCRYPT_CHAINING_MODE,
        reinterpret_cast<PUCHAR>(const_cast<wchar_t *>(BCRYPT_CHAIN_MODE_GCM)),sizeof(BCRYPT_CHAIN_MODE_GCM),0)<0) return false;
    DWORD size=0,n=0;
    if(BCryptGetProperty(alg,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&size),sizeof(size),&n,0)<0 ||
       !size || size>1024*1024 || n!=sizeof(size)) return false;
    QByteArray object(int(size),'\0');
    const auto closeKey=qScopeGuard([&]{if(handle) BCryptDestroyKey(handle);clear(object);});
    if(BCryptGenerateSymmetricKey(alg,&handle,reinterpret_cast<PUCHAR>(object.data()),size,
                                  reinterpret_cast<PUCHAR>(key.data()),ULONG(key.size()),0)<0) return false;
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO auth;
    BCRYPT_INIT_AUTH_MODE_INFO(auth);
    auth.pbNonce=reinterpret_cast<PUCHAR>(nonce.data());auth.cbNonce=12;
    auth.pbTag=reinterpret_cast<PUCHAR>(cipher.data()+length);auth.cbTag=16;
    ULONG written=0;
    return BCryptDecrypt(handle,reinterpret_cast<PUCHAR>(cipher.data()),ULONG(length),&auth,nullptr,0,
                          reinterpret_cast<PUCHAR>(plain.data()),ULONG(length),&written,0)>=0 && written==ULONG(length);
#elif defined(WITHER_RELAY_OPENSSL)
    auto *ctx=EVP_CIPHER_CTX_new();
    if(!ctx) return false;
    const auto close=qScopeGuard([&]{EVP_CIPHER_CTX_free(ctx);});
    int written=0,tail=0;
    unsigned char final[16]{};
    return EVP_DecryptInit_ex(ctx,EVP_aes_256_gcm(),nullptr,
        reinterpret_cast<const unsigned char *>(key.constData()),reinterpret_cast<const unsigned char *>(nonce.constData()))==1 &&
        EVP_DecryptUpdate(ctx,reinterpret_cast<unsigned char *>(plain.data()),&written,
            reinterpret_cast<const unsigned char *>(cipher.constData()),length)==1 &&
        EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_SET_TAG,16,cipher.data()+length)==1 &&
        EVP_DecryptFinal_ex(ctx,final,&tail)==1 && written==length && tail==0;
#else
    return false;
#endif
}
}

static QString download(const RelayCode::Ticket &,QIODevice &,const RelayReceive::Chunk &,ContentTransfer &);

bool RelayReceive::available() {
#if defined(Q_OS_WIN) || defined(WITHER_RELAY_OPENSSL)
    return true;
#else
    return false;
#endif
}

QString RelayReceive::save(const RelayCode::Ticket &code,const QUrl &destination,const Chunk &read,ContentTransfer &task) {
    if(!available() || code.screenshot || !read || code.bytes<22 || code.bytes>RelayCode::limit)
        return QStringLiteral("Это вложение нельзя сохранить как сборку.");
    const auto path=PackFiles::localSelection(destination);
    if(path.isEmpty()) return QStringLiteral("Выбери новый локальный файл ZIP.");
    const QFileInfo target(path);
    const auto dir=target.absolutePath();
    if(!target.fileName().endsWith(".zip",Qt::CaseInsensitive) || !WorldZip::safeName(target.fileName()) ||
       !PackFiles::plainDirectoryTree(dir) || target.exists() || PackFiles::redirected(target))
        return QStringLiteral("Выбери новый локальный файл ZIP. Существующие файлы не заменяются.");
    const QStorageInfo disk(dir);
    if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<code.bytes+64LL*1024*1024)
        return QStringLiteral("Недостаточно места для архива.");
    QTemporaryDir stage(QDir(dir).filePath(".wither-receive-XXXXXX"));
    if(!stage.isValid()) return QStringLiteral("Не удалось создать временную папку.");
    const auto scratch=stage.filePath("archive.zip");
    QFile output(scratch);
    if(!output.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return QStringLiteral("Не удалось создать временный архив.");
    const auto cancelled=[] { return QStringLiteral("Скачивание отменено. Файл не сохранён."); };
    if(const auto error=download(code,output,read,task); !error.isEmpty()) return error;
    if(!output.flush()) return QStringLiteral("Не удалось записать архив на диск.");
    output.close();
    if(task.cancelled()) return cancelled();
    // Verify that the authenticated bytes are a compatible Wither share ZIP, not merely a file named .zip.
    const auto archive=PackShareImport::read(stage.path(),scratch,{}, {},task,true);
    if(task.cancelled()) return cancelled();
    if(!archive.error.isEmpty()) return QStringLiteral("Полученный файл не является совместимым ZIP сборки Wither.");
    if(QDateTime::currentSecsSinceEpoch()>=code.expires) return QStringLiteral("Код сборки истёк или архив больше недоступен.");
    if(!PackFiles::plainDirectoryTree(dir) || QFileInfo(target.absoluteFilePath()).exists() ||
       PackFiles::redirected(QFileInfo(target.absoluteFilePath())))
        return QStringLiteral("Место сохранения изменилось или файл уже есть.");
    if(!task.beginCommit()) return cancelled();
    if(!PackFiles::publishNewLocalFile(scratch,target.absoluteFilePath())) return QStringLiteral("Не удалось сохранить ZIP. Существующие файлы не изменены.");
    return {};
}

static QString download(const RelayCode::Ticket &code,QIODevice &output,const RelayReceive::Chunk &read,ContentTransfer &task) {
    task.downloading.store(true);task.copied.store(0);task.expected.store(code.bytes);
    QCryptographicHash sha(QCryptographicHash::Sha256);
    QByteArray key=code.key,plain;
    const auto secure=qScopeGuard([&]{clear(key);clear(plain);});
    const auto cancelled=[] { return QStringLiteral("Скачивание отменено. Файл не сохранён."); };
    const auto expired=[] { return QStringLiteral("Код сборки истёк или архив больше недоступен."); };
    for(qint64 offset=0,i=0;offset<code.bytes;++i) {
        const auto count=qMin<qint64>(RelayCode::part,code.bytes-offset);
        QByteArray encrypted;
        int status=0;
        for(int attempt=0;attempt<3;++attempt) {
            if(task.cancelled()) return cancelled();
            if(QDateTime::currentSecsSinceEpoch()>=code.expires) return expired();
            encrypted.clear();
            status=read(int(i),count+16,encrypted,task);
            if(status==200 || (status!=0 && status!=408 && status!=429 && status<500)) break;
            if(attempt<2) for(int step=0;step<8*(attempt+1) && !task.cancelled();++step) QThread::msleep(100);
        }
        if(task.cancelled()) return cancelled();
        if(status==401 || status==403 || status==404 || status==410) return expired();
        if(status!=200) return QStringLiteral("Сервис обмена не вернул часть архива.");
        if(encrypted.size()!=count+16 || !openChunk(key,int(i),encrypted,plain))
            return QStringLiteral("Не удалось проверить и расшифровать часть архива.");
        if(output.write(plain)!=count) return QStringLiteral("Не удалось сохранить часть архива на диск.");
        sha.addData(plain);clear(plain);
        offset+=count;task.copied.store(offset);
    }
    if(sha.result()!=code.digest) return QStringLiteral("Контрольная сумма SHA-256 не совпала. Файл не сохранён.");
    if(task.cancelled()) return cancelled();
    task.downloading.store(false);task.verifying.store(true);
    return {};
}

PackShareImport::Prepared RelayReceive::preparePack(const RelayCode::Ticket &code,const QString &root,
                                                    const Chunk &read,ContentTransfer &task) {
    const auto fail=[](const QString &notice){return PackShareImport::Prepared{notice};};
    if(!available() || code.screenshot || !read || code.bytes<22 || code.bytes>RelayCode::limit)
        return fail(QStringLiteral("Это вложение нельзя импортировать как сборку Wither."));
    if(!QDir::isAbsolutePath(root) || !PackFiles::plainDirectoryTree(root))
        return fail(QStringLiteral("Папка библиотеки недоступна."));
    const QStorageInfo disk(root);
    if(disk.isValid() && disk.isReady() && disk.bytesAvailable()>=0 && disk.bytesAvailable()<code.bytes+64LL*1024*1024)
        return fail(QStringLiteral("Недостаточно места для архива."));
    ImportStage::Directory downloadStage(QDir(root).filePath(".wither-receive-XXXXXX"));
    if(!downloadStage.isValid()) return fail(QStringLiteral("Не удалось создать временную папку."));
    const auto path=downloadStage.filePath("archive.zip");
    QFile output(path);
    if(!output.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return fail(QStringLiteral("Не удалось создать временный архив."));
    if(const auto problem=download(code,output,read,task); !problem.isEmpty()) return fail(problem);
    if(!output.flush()) return fail(QStringLiteral("Не удалось записать архив на диск."));
    output.close();
    if(task.cancelled()) return fail(QStringLiteral("Импорт отменён. Сборка не добавлена."));
    if(QDateTime::currentSecsSinceEpoch()>=code.expires) return fail(QStringLiteral("Код сборки истёк."));
    // Do not invoke the generic external importer (Modrinth/CurseForge): a chat ticket may
    // contain only Wither's intentionally limited share format. Extract, verify and stage.
    return PackShareImport::read(root,path,{}, {},task);
}

RelayReceive::Picture RelayReceive::picture(const RelayCode::Ticket &code,const Chunk &read,ContentTransfer &task) {
    if(!available() || !code.screenshot || !read || code.bytes<=0 || code.bytes>RelayCode::screenshotLimit)
        return {{},{},{},QStringLiteral("Скриншот превышает лимит 20 МБ или недоступен.")};
    QByteArray bytes;
    bytes.reserve(qsizetype(code.bytes));
    QBuffer buffer(&bytes);
    if(!buffer.open(QIODevice::ReadWrite)) return {{},{},{},QStringLiteral("Не удалось открыть скриншот.")};
    if(const auto error=download(code,buffer,read,task); !error.isEmpty()) return {{},{},{},error};
    buffer.seek(0);
    const auto format=bytes.startsWith(QByteArray::fromHex("89504e470d0a1a0a")) ? QByteArray("png") :
                      bytes.startsWith(QByteArray::fromHex("ffd8ff")) ? QByteArray("jpeg") : QByteArray{};
    if(format.isEmpty()) return {{},{},{},QStringLiteral("Скриншот должен быть в формате PNG или JPEG.")};
    QImageReader reader(&buffer,format);
    reader.setAutoDetectImageFormat(false);
    reader.setAutoTransform(true);
    const QSize size=reader.size();
    if(!size.isValid() || size.width()>16384 || size.height()>16384 ||
       qint64(size.width())*size.height()>40000000)
        return {{},{},{},QStringLiteral("Изображение слишком большое или повреждено.")};
    auto image=reader.read();
    if(image.isNull() || task.cancelled() || QDateTime::currentSecsSinceEpoch()>=code.expires)
        return {{},{},{},QStringLiteral("Скриншот повреждён, отменён или больше недоступен.")};
    if(image.width()>1600 || image.height()>1200) image=image.scaled(1600,1200,Qt::KeepAspectRatio,Qt::SmoothTransformation);
    QByteArray preview;
    QBuffer encoded(&preview);
    if(!encoded.open(QIODevice::WriteOnly) || !image.save(&encoded,"PNG") || task.cancelled())
        return {{},{},{},QStringLiteral("Не удалось подготовить предпросмотр.")};
    return {std::move(bytes),QStringLiteral("data:image/png;base64,")+QString::fromLatin1(preview.toBase64()),
            QString::fromLatin1(format),{}};
}

QString RelayReceive::savePicture(const Picture &picture,const QUrl &destination,ContentTransfer &task) {
    const auto path=PackFiles::localSelection(destination);
    if(path.isEmpty()) return QStringLiteral("Выбери новый локальный файл скриншота.");
    const QFileInfo target(path);
    const auto dir=target.absolutePath(), suffix=target.suffix().toLower();
    const bool matches=picture.format=="png" ? suffix=="png" : picture.format=="jpeg" && (suffix=="jpg" || suffix=="jpeg");
    if(!picture.error.isEmpty() || picture.original.isEmpty() || picture.original.size()>RelayCode::screenshotLimit ||
       task.cancelled() || !matches ||
       !WorldZip::safeName(target.fileName()) || !PackFiles::plainDirectoryTree(dir) || target.exists() ||
       PackFiles::redirected(target))
        return QStringLiteral("Выбери новый локальный файл в формате оригинала. Существующие файлы не заменяются.");
    QTemporaryDir stage(QDir(dir).filePath(".wither-image-XXXXXX"));
    if(!stage.isValid()) return QStringLiteral("Не удалось создать временную папку.");
    const auto scratch=stage.filePath("screenshot."+suffix);
    QFile output(scratch);
    if(!output.open(QIODevice::WriteOnly|QIODevice::NewOnly) || output.write(picture.original)!=picture.original.size() || !output.flush())
        return QStringLiteral("Не удалось записать скриншот.");
    output.close();
    if(!PackFiles::plainDirectoryTree(dir) || QFileInfo(target.absoluteFilePath()).exists() ||
       PackFiles::redirected(QFileInfo(target.absoluteFilePath())) || !task.beginCommit() ||
       !PackFiles::publishNewLocalFile(scratch,target.absoluteFilePath()))
        return QStringLiteral("Скриншот не сохранён. Другие файлы не изменены.");
    return {};
}

