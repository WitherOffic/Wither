#pragma once
#include <QString>
#include <optional>
#include <QByteArray>

class MinecraftSessionStore {
public:
    struct Account {
        QString id;
        QByteArray refresh;
        bool operator==(const Account &) const=default;
    };
    explicit MinecraftSessionStore(QString root={});
    bool enabled() const;
    std::optional<Account> load(QString &error) const;
    // On renewal, do not resurrect a session removed or replaced by another process.
    bool save(const Account &account,const Account *expected=nullptr) const;
    bool clear() const;
private:
    QString root_;
};