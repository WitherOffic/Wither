#pragma once

#include "contenttransfer.h"
#include "archiveversionresolver.h"
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QUrl>
#include <functional>
#include <memory>
#include <optional>

class CreationVersions final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList games READ games NOTIFY changed)
    Q_PROPERTY(QStringList builds READ builds NOTIFY changed)
    Q_PROPERTY(QString game READ game NOTIFY changed)
    Q_PROPERTY(QString loader READ loader NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
public:
    using Source = std::function<QByteArray(const QUrl &, qint64, ContentTransfer &)>;
    explicit CreationVersions(bool server, bool live, QObject *parent=nullptr, Source source={});
    ~CreationVersions() override;
    QStringList games() const { return games_; }
    QStringList builds() const { return builds_; }
    QString game() const { return game_; }
    QString loader() const { return loader_; }
    QString notice() const { return notice_; }
    bool busy() const { return busy_; }
    static QString compatibleArchiveBuild(const QString &game,const QString &loader,const QString &preferred,
                                          const ArchiveVersionFilter &accept,ContentTransfer &task);
    Q_INVOKABLE void load(const QString &loader, const QString &preferredGame);
    Q_INVOKABLE void loadForImport(const QString &loader, const QString &preferredGame);
    Q_INVOKABLE bool canInstallBuild(const QString &build) const;
    Q_INVOKABLE void selectGame(const QString &game);
    Q_INVOKABLE void retry();
    Q_INVOKABLE void cancel();

signals:
    void changed();

private:
    struct Request { QString loader, game, preferredGame; bool archiveImport=false; };
    struct Result { QStringList rows; QHash<QString, QStringList> bulkBuilds; QString error; };
    struct Cached { Result data; qint64 observed; };
    static Result request(bool server, const Request &, const Source &, ContentTransfer &);
    static Result fixture(const Request &);
    void loadCatalogue(const QString &loader, const QString &preferredGame, bool archiveImport);
    void queue(Request);
    void process();
    void apply(const Request &, const Result &);
    static QString cacheKey(const Request &);

    const bool server_;
    const bool live_;
    Source source_;
    QHash<QString, Cached> cache_;
    QElapsedTimer age_;
    QFutureWatcher<Result> watcher_;
    std::shared_ptr<ContentTransfer> task_;
    std::optional<Request> active_, pending_;
    QStringList games_, builds_;
    QString game_, loader_, notice_;
    bool busy_=false, archiveImport_=false;
};
