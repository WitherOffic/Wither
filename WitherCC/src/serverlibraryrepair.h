#pragma once
#include "contentdownload.h"
#include "serverloader.h"
#include <memory>

class QThread;

namespace ServerLibraryRepair {
// The caller authenticates the catalogue independently of the server folder.
// Both callbacks run off the UI thread and must enforce timeout/cancellation.
// No credentials, cross-host redirects or fallback to untrusted pack metadata.
struct Source {
    std::function<QJsonObject(const QString &loader,const QString &minecraft,
                              const QString &build,ContentTransfer &task)> catalogue;
    ContentDownload::Source download;
    explicit operator bool() const {return catalogue && download;}
};

class Batch {
public:
    Batch();
    ~Batch();
    void abandon();
    Batch(const Batch &)=delete;
    Batch &operator=(const Batch &)=delete;
    // Keep verified files open until commit or destruction. Never overwrite.
    QString stage(const QDir &root,const ServerLoader::Plan &plan,const Source &source,
                  ContentTransfer &task,QThread *owner);
    QString publish(const QDir &root,const QJsonObject &server,const QJsonObject &version,
                    const ServerLoader::Plan &plan,ContentTransfer &task);
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
