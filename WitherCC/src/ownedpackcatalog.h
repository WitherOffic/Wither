#pragma once
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <utility>

class OwnedPackCatalog final {
public:
    explicit OwnedPackCatalog(QString trustedPath) : path_(std::move(trustedPath)) {}
    static constexpr qint64 limit=8*1024*1024;
    QString error() const { return error_; }
    QString directory() const { return QFileInfo(path_).absolutePath(); }
    QString path() const { return path_; }

    // Only the app's own trusted local path. Never construct this using a picked external file.
    bool load(QJsonArray &rows) {
        rows=QJsonArray{}; revision_.clear(); ready_=false; existed_=false;
        const QFileInfo target(path_);
        if(path_.isEmpty() || !target.isAbsolute() || target.isSymLink()) return fail(QStringLiteral("Недопустимый путь к списку сборок."));
        if(!target.exists()) { ready_=true; error_.clear(); return true; }
        existed_=true;
        QByteArray bytes;
        if(!readBytes(bytes)) return false;
        QJsonParseError err;
        const auto json=QJsonDocument::fromJson(bytes,&err);
        if(err.error!=QJsonParseError::NoError || !json.isObject() ||
           json.object().value("version").toInt()!=1 || !json.object().value("packs").isArray())
            return fail(QStringLiteral("Список сборок не прочитан. Файл не будет перезаписан."));
        rows=json.object().value("packs").toArray();
        revision_=bytes; ready_=true; error_.clear(); return true;
    }

    bool save(const QJsonArray &rows) {
        if(!ready_) return fail(QStringLiteral("Список сборок закрыт для записи."));
        if(rows.size()>5000) return fail(QStringLiteral("Слишком много сборок в списке."));
        const auto bytes=QJsonDocument(QJsonObject{{"version",1},{"packs",rows}}).toJson(QJsonDocument::Compact);
        if(bytes.size()>limit) return fail(QStringLiteral("Список сборок слишком большой."));
        const QFileInfo target(path_);
        if(!QDir().mkpath(target.absolutePath()) || target.isSymLink())
            return fail(QStringLiteral("Не удалось открыть папку библиотеки Wither."));
        QLockFile lock(path_+QStringLiteral(".lock"));
        if(!lock.tryLock(0)) return fail(QStringLiteral("Библиотека используется другим экземпляром Wither."));
        // Check the file snapshot under the same advisory lock before atomically committing.
        const QFileInfo current(path_);
        if(current.isSymLink() || current.exists()!=existed_)
            return fail(QStringLiteral("Библиотека изменилась в другом окне. Открой её заново."));
        if(existed_) {
            QByteArray currentBytes;
            if(!readBytes(currentBytes)) return false;
            if(currentBytes!=revision_) return fail(QStringLiteral("Библиотека изменилась в другом окне. Открой её заново."));
        }
        QSaveFile out(path_);
        out.setDirectWriteFallback(false);
        if(!out.open(QIODevice::WriteOnly) || out.write(bytes)!=bytes.size() || !out.commit())
            return fail(QStringLiteral("Не удалось сохранить список сборок. Изменения не применены."));
        revision_=bytes; existed_=true; error_.clear(); return true;
    }

    void protect() { ready_=false; } // Call if the model rejects any row after structural validation.
private:
    QString path_,error_;
    QByteArray revision_;
    bool ready_=false,existed_=false;
    bool fail(QString why){error_=std::move(why);return false;}
    bool readBytes(QByteArray &bytes) {
        QFile file(path_);
        if(!file.open(QIODevice::ReadOnly) || file.size()>limit)
            return fail(QStringLiteral("Не удалось прочитать список сборок."));
        bytes=file.read(limit+1);
        if(file.error()!=QFile::NoError || bytes.size()>limit)
            return fail(QStringLiteral("Не удалось прочитать список сборок или файл слишком большой."));
        return true;
    }
};
