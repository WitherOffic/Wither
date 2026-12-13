#pragma once
#include "packmodupdate.h"
#include <QJsonArray>

namespace PackModUpdate::Backup {
struct Receipt {
    QString path, receiptId;
    QByteArray receipt;
};
QString backupInstance(const Scope &scope);
QJsonArray readReceipt(const QString &instance, const QString &pack, Receipt &input);
// For a cleanup check under the three operation locks. Do not recover any
// pending journal as a side effect of testing whether a backup can be kept.
bool canRestore(const Scope &scope, const QString &path, const Metadata &metadata,
                ContentTransfer &task, const QMap<QString,QByteArray> &snapshot);
}
