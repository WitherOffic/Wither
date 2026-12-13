#pragma once
#include <QObject>
#include <QUrl>
#include <QVariantMap>
#include <QImage>

struct ContentTransfer;

class SkinPreview final : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE QVariantMap fromPng(const QUrl &file, bool slim) const;
    Q_INVOKABLE QVariantMap fixture(bool slim) const;
    QVariantMap fromEncoded(const QString &base64, bool slim) const;
    static QVariantMap displayBytes(QByteArray png, bool slim);
    static QString publicFace(const QByteArray &png);
    static QVariantMap downloadOfficial(const QUrl &texture, bool slim, ContentTransfer &task);
private:
    static QVariantMap readBytes(QByteArray bytes, bool slim);
    static QVariantMap render(const QImage &skin, bool slim);
};
