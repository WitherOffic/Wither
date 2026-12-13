#pragma once
#include "contenttransfer.h"
#include <QFile>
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
public:
    bool failed = false;
    Sink(QFile &file, ContentTransfer &task, qint64 size) : file(file), task(task), left(size) {
        open(WriteOnly | Unbuffered);
    }
    bool isSequential() const override { return true; }
    qint64 readData(char *,qint64) override { return -1; }
    qint64 writeData(const char *data,qint64 size) override {
        if (failed || task.cancelled() || size > left || file.write(data,size) != size) {
            failed = true;
            return -1;
        }
        left -= size;
        task.copied.fetch_add(size);
        return size;
    }
};
}
