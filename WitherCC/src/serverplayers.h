#pragma once
#include <QElapsedTimer>
#include <QTimer>
#include <QUuid>
#include <QVariantMap>
#include <QRegularExpression>

namespace PlayerAdmin {
enum class Command { List, Allow, Disallow, Enable, Disable, Op, Deop, Ban, Pardon, Kick,
                     Survival, Creative, Adventure, Spectator, SaveWorld, SaveOff, Flush, SaveOn };
inline bool gameMode(Command cmd) {
    using enum Command;
    return cmd==Survival || cmd==Creative || cmd==Adventure || cmd==Spectator;
}
inline int timeoutMs(Command cmd) {return cmd==Command::SaveWorld?8000:5000;}
inline bool validName(const QString &name) {
    static const QRegularExpression pattern(R"(\A[A-Za-z0-9_]{1,16}\z)");
    return name.size()<=16 && pattern.match(name).hasMatch();
}
inline bool takesName(Command cmd) {
    using enum Command;
    return cmd!=List && cmd!=Enable && cmd!=Disable && cmd!=SaveWorld && cmd!=SaveOff && cmd!=SaveOn && cmd!=Flush;
}
struct State {
    QVariantMap files,operation,errors;
    QMap<QString,QByteArray> hashes;
    QString profile,run,revision;
    QUuid removing;
    QStringList online;
    bool listed=false,kicked=false,left=false,saving=false;
    Command pending=Command::List;
    QElapsedTimer since;
    QTimer poll,expiry;
};
}
