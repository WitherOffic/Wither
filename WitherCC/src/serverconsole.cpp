#include "serverconsole.h"
#include <QStringList>

ServerConsole::ServerConsole(QObject *parent) : QAbstractListModel(parent) { rebuild(); }
int ServerConsole::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(visible_.size());
}
QVariant ServerConsole::data(const QModelIndex &idx, int role) const {
    if (!idx.isValid() || idx.column() != 0 || idx.row() < 0 || idx.row() >= visible_.size()) return {};
    const auto &line = lines_.at(visible_.at(idx.row()));
    if (role == Qt::DisplayRole || role == Qt::UserRole + 1) return line.text;
    if (role == Qt::UserRole + 2) {
        static const QStringList levels{QString{}, QStringLiteral("INFO"), QStringLiteral("WARN"), QStringLiteral("ERROR")};
        return levels.at(line.level);
    }
    if (role == Qt::UserRole + 3) return visible_.at(idx.row()) + 1;
    return {};
}
QHash<int, QByteArray> ServerConsole::roleNames() const {
    return {{Qt::UserRole + 1, "lineText"}, {Qt::UserRole + 2, "severity"}, {Qt::UserRole + 3, "lineNumber"}};
}
void ServerConsole::setQuery(const QString &value) {
    if (value == query_) return;
    query_ = value;
    rebuild();
    emit queryChanged();
}
void ServerConsole::setLevel(int value) {
    if (value < 0 || value > 4 || value == level_) return;
    level_ = value;
    rebuild();
    emit levelChanged();
}
void ServerConsole::setProcessRunning(bool running) {
    if(running_==running) return;
    running_=running;
    emit runningChanged();
}
void ServerConsole::setProcessMetrics(const QVariantMap &metrics) {
    if(metrics_==metrics) return;
    metrics_=metrics;
    emit metricsChanged();
}
void ServerConsole::clear() {
    if(lines_.isEmpty()) return;
    lines_.clear();
    rebuild();
}
void ServerConsole::appendProcessLine(const QString &text,bool standardError) {
    int level=standardError || text.contains("/ERROR]") || text.contains("/FATAL]")?3:
        text.contains("/WARN]")?2:1;
    lines_.append({text,level});
    if(lines_.size()>500) lines_.removeFirst();
    rebuild();
}
void ServerConsole::togglePreview() {
    running_ = !running_;
    if (running_) {
        lines_.append({tr("[Wither] Тестовый сценарий: запуск."), 1});
        lines_.append({tr("[Предпросмотр] Реальный процесс Java не запущен."), 2});
    } else {
        lines_.append({tr("[Wither] Тестовый сценарий: остановка."), 1});
    }
    constexpr qsizetype maxLines = 500;
    if (lines_.size() > maxLines) lines_.remove(0, lines_.size() - maxLines);
    rebuild();
    emit runningChanged();
}
void ServerConsole::rebuild() {
    beginResetModel();
    visible_.clear();
    const auto needle = query_.trimmed();
    for (int i = 0; i < lines_.size(); ++i) {
        const auto &line = lines_.at(i);
        if ((level_ == 0 || level_ == line.level || (level_ == 4 && line.level >= 2)) && line.text.contains(needle, Qt::CaseInsensitive))
            visible_.append(i);
    }
    endResetModel();
    emit countChanged();
}

ServerPlayers::ServerPlayers(ServerConsole &console, QObject *parent,bool preview) : QAbstractListModel(parent), console_(console), preview_(preview) {
    connect(&console_, &ServerConsole::runningChanged, this, &ServerPlayers::rebuild);
    rebuild();
}
int ServerPlayers::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(visible_.size());
}
QVariant ServerPlayers::data(const QModelIndex &idx, int role) const {
    if (!idx.isValid() || idx.column() != 0 || idx.row() < 0 || idx.row() >= visible_.size()) return {};
    auto const &player = visible_.at(idx.row());
    if (role == Qt::DisplayRole || role == Qt::UserRole + 1) return player.name;
    if (role == Qt::UserRole + 2) return player.status;
    return {};
}
QHash<int, QByteArray> ServerPlayers::roleNames() const {
    return {{Qt::UserRole + 1, "playerName"}, {Qt::UserRole + 2, "playerStatus"}};
}
void ServerPlayers::setQuery(const QString &query) {
    if (query_ == query) return;
    query_ = query;
    rebuild();
    emit queryChanged();
}
void ServerPlayers::setTab(int tab) {
    if (tab < 0 || tab > 3 || tab == tab_) return;
    tab_ = tab;
    const bool clear = !query_.isEmpty();
    query_.clear();
    rebuild();
    if (clear) emit queryChanged();
    emit tabChanged();
}
namespace {
const QStringList playerTabs{"online","whitelist","operators","bans"};
}
bool ServerPlayers::known() const {return preview_ || directory_.contains(playerTabs.at(tab_));}
void ServerPlayers::setDirectory(const QVariantMap &directory) {
    if(preview_) return;
    const auto key=playerTabs.at(tab_);
    const bool changed=directory.value(key)!=directory_.value(key);
    directory_=directory;
    if(changed) rebuild();
}
void ServerPlayers::rebuild() {
    beginResetModel();
    visible_.clear();
    const auto needle = query_.trimmed();
    const auto add = [&](const QString &name, const QString &status) {
        if (name.contains(needle, Qt::CaseInsensitive)) visible_.append({name, status});
    };
    if (!preview_) {
        const QStringList labels{tr("В сети"),tr("В белом списке"),tr("Оператор"),tr("В списке блокировок")};
        const auto names=directory_.value(playerTabs.at(tab_)).toStringList();
        for(const auto &name:names) add(name,labels.at(tab_));
        endResetModel(); emit countChanged(); return;
    }
    if (tab_ == 0 && console_.running()) {
        add(QStringLiteral("Alex"), tr("В сети"));
        add(QStringLiteral("Steve"), tr("В сети"));
    } else if (tab_ == 1) {
        add(QStringLiteral("Alex"), tr("Разрешён вход"));
        add(QStringLiteral("Steve"), tr("Разрешён вход"));
    } else if (tab_ == 2) {
        add(QStringLiteral("Alex"), tr("Оператор"));
    }
    endResetModel();
    emit countChanged();
}
