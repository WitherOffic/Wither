#pragma once
#include <QString>
#include <atomic>

struct ContentTransfer {
    enum Phase { Copying, Cancelled, Committing };
    std::atomic<Phase> phase{Copying};
    std::atomic<qint64> expected{0},copied{0},networkBytes{0};
    std::atomic_int migrationPack{0}, migrationTotal{0}, scannedFiles{0}, verifiedFiles{0};
    std::atomic_bool verifying{false},downloading{false};
    bool cancelled() const { return phase.load()==Cancelled; }
    bool cancel() { auto before=Copying; return phase.compare_exchange_strong(before,Cancelled); }
    bool beginCommit() { auto before=Copying; return phase.compare_exchange_strong(before,Committing); }
    static QString cancelMessage() { return QStringLiteral("Импорт отменён. Существующие файлы не изменены."); }
};
