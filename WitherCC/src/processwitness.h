#pragma once

#include <QString>
#include <memory>
#include <optional>

namespace PlaytimeProof {
// Windows-native creation time is an exact FILETIME value, not rounded Unix milliseconds.
struct Fingerprint {
    quint32 pid=0;
    quint64 creation100ns=0;
    QString image;
    quint64 firstUptimeMs=0;
};
class ProcessWitness {
public:
    // The launcher must pass its own handle returned by CreateProcessW. Never mint a fresh
    // fingerprint from a caller-selected numeric PID. The returned object holds a duplicate.
    static std::unique_ptr<ProcessWitness> launched(void *launcherOwnedHandle,const QString &expectedImage);
    // Reopens only an already-certified process and retains this exact kernel handle.
    static std::unique_ptr<ProcessWitness> recover(const Fingerprint &stored);
    static bool available();
    static quint64 uptimeMs();
    ~ProcessWitness();
    ProcessWitness(const ProcessWitness &)=delete;
    ProcessWitness &operator=(const ProcessWitness &)=delete;
    const Fingerprint &fingerprint() const { return fingerprint_; }
    bool alive() const;
    bool stopForConfirmedUninstall() const;
    // Process must be exited and the time is read from the same retained kernel handle.
    std::optional<quint64> exitTime100ns() const;
    std::optional<int> exitCode() const;
private:
    ProcessWitness(void *handle,Fingerprint fingerprint);
    void *handle_=nullptr;
    Fingerprint fingerprint_;
};
}
