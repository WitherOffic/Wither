#pragma once
#include <QObject>
#include <QString>
#include <QUrl>

class JournalReport final : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE QString clean(const QString &source) const;
    Q_INVOKABLE bool copyReport(const QString &source) const;
    Q_INVOKABLE bool saveReport(const QUrl &file, const QString &source) const;
};
