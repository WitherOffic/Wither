#pragma once
#include "contenttransfer.h"
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QLockFile>
#include <QTemporaryDir>
#include <QTimer>
#include <QVariantMap>
#include <functional>
#include <memory>

namespace ServerBackup {
// A native provider must return an immutable, separately mounted snapshot.
// Keep its lease until the background archive worker has released the source.
struct Snapshot {
    QString root;
    std::shared_ptr<void> lease;
};
using Capture=std::function<Snapshot(const QString &,ContentTransfer &)>;
struct Result {
    QString error;
    Snapshot snapshot;
    std::shared_ptr<QTemporaryDir> stage;
    QString hash;
    qint64 size=0;
    QDateTime modified;
};
struct State {
    Capture capture;
    Snapshot snapshot;
    QString profile,run,phase,failure,name;
    bool restore=false;
    int attempts=0;
    QVariantMap last;
    QElapsedTimer clock;
    QTimer tick;
    std::shared_ptr<ContentTransfer> task;
    std::unique_ptr<QLockFile> lock;
    QFutureWatcher<Result> worker;
};
}
