#pragma once
#include <QAbstractListModel>
#include <QString>
#include <QVector>
#include <QVariantMap>

class ServerConsole final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(int level READ level WRITE setLevel NOTIFY levelChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QVariantMap processMetrics READ processMetrics NOTIFY metricsChanged)
public:
    explicit ServerConsole(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    QString query() const { return query_; }
    int level() const { return level_; }
    bool running() const { return running_; }
    int count() const { return rowCount(); }
    void setQuery(const QString &query);
    void setLevel(int level);
    Q_INVOKABLE void togglePreview();
    void setProcessRunning(bool running);
    void clear();
    QVariantMap processMetrics() const { return metrics_; }
    void setProcessMetrics(const QVariantMap &metrics);
    void appendProcessLine(const QString &text,bool standardError);
signals:
    void queryChanged();
    void levelChanged();
    void runningChanged();
    void metricsChanged();
    void countChanged();
private:
    struct Line { QString text; int level; };
    void rebuild();
    QVector<Line> lines_;
    QVector<int> visible_;
    QString query_;
    int level_ = 0;
    bool running_ = false;
    QVariantMap metrics_;
};

class ServerPlayers final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(int tab READ tab WRITE setTab NOTIFY tabChanged)
    Q_PROPERTY(bool known READ known NOTIFY countChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    explicit ServerPlayers(ServerConsole &console, QObject *parent = nullptr, bool preview = true);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    QString query() const { return query_; }
    int tab() const { return tab_; }
    bool known() const;
    void setDirectory(const QVariantMap &directory);
    int count() const { return rowCount(); }
    void setQuery(const QString &query);
    void setTab(int tab);
signals:
    void queryChanged();
    void tabChanged();
    void countChanged();
private:
    struct Player { QString name; QString status; };
    void rebuild();
    ServerConsole &console_;
    const bool preview_;
    QVariantMap directory_;
    QVector<Player> visible_;
    QString query_;
    int tab_ = 0;
};
