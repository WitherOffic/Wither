#pragma once
#include "contenttransfer.h"
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <functional>

namespace ContentDownload {
// Synchronous worker callback. Enforce timeout, cancellation and host policy
// on every redirect. Never pass account credentials to archive URLs.
using Source = std::function<bool(const QUrl &, qint64, QIODevice &, ContentTransfer &)>;
// The provider has no destination path, cannot seek, and cannot write past
// the declared size even if it ignores a failed write.
class Sink final : public QIODevice {
    QFile &file;
    ContentTransfer &task;
    qint64 left;
    const qint64 capacity;
    const bool rewindEligible;
    const bool countNetwork;
    qint64 stagingCredit=0;
public:
    bool failed = false;
    Sink(QFile &file, ContentTransfer &task, qint64 size, bool countNetwork=false) : file(file), task(task), left(size), capacity(size), rewindEligible(file.isWritable() && !file.isSequential() && file.pos()==0 && file.size()==0), countNetwork(countNetwork) {
        open(WriteOnly | Unbuffered);
    }
    // Retry an unpublished partial response without appending or crediting it twice.
    bool rewindUnpublishedAttempt() {
        const auto written=capacity-left;
        if(!rewindEligible || failed || task.cancelled() || !file.isWritable() || file.isSequential() ||
           written<0 || !file.flush() || file.size()!=written || file.pos()!=written ||
           !file.resize(0) || !file.seek(0)) return false;
        task.copied.fetch_sub(written);
        left=capacity;
        return true;
    }
    QString spoolDirectory() const { return QFileInfo(file.fileName()).absolutePath(); }
    void creditStagedBytes(qint64 bytes) {
        stagingCredit+=bytes;
        task.copied.fetch_add(bytes);
        if(countNetwork) task.networkBytes.fetch_add(bytes);
    }
    void releaseStagingCredit() {
        task.copied.fetch_sub(stagingCredit);
        stagingCredit=0;
    }

    bool isSequential() const override { return true; }
    qint64 readData(char *,qint64) override { return -1; }
    qint64 writeData(const char *data,qint64 size) override {
        if (failed || task.cancelled() || size > left || file.write(data,size) != size) {
            failed = true;
            return -1;
        }
        left -= size;
        const auto pending=qMin(stagingCredit,size);
        stagingCredit-=pending;
        task.copied.fetch_add(size-pending);
        if(countNetwork) task.networkBytes.fetch_add(size-pending);
        return size;
    }
};
}
