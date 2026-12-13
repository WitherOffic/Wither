#pragma once
#include "contenttransfer.h"
#include <QFutureWatcher>
#include <QTimer>
#include <QVariantMap>
#include <memory>

namespace ServerRestore {
struct State {
    QFutureWatcher<QVariantMap> worker;
    QTimer tick;
    std::shared_ptr<ContentTransfer> task;
    QVariantMap status;
};
bool pending(const QString &root,const QString &profile);
bool seal(const QString &home,const QString &profile,const QString &name,const QString &hash);
QString receipt(const QString &home,const QString &profile,const QString &name);
}
