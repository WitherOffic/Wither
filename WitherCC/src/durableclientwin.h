#pragma once
#include <QProcessEnvironment>
#include <QStringList>
#include <optional>

namespace DurableClient {
// Only validated launch plans from the launcher may call this entry point.
struct Plan {
    QString root, gameDirectory, executable, run, pack, key, owner;
    QStringList arguments;
    QProcessEnvironment environment;
    QByteArray bearer;
};
enum class Occupancy { Idle, Busy, Unavailable };
// No process scan or account lookup: callers must not start another game when Busy or Unavailable.
Occupancy occupancy(const QString &installedRoot);
// No bearer is passed in the helper command line or written to disk.
// Caller owns the existing installation-scope startup lock.
std::optional<QString> launch(const QString &workerExecutable, const Plan &plan);
// Internal one-shot worker entry point. Refuses non-pipe stdin/stdout.
int worker();
}
