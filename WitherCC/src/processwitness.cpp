#include "processwitness.h"
#include <QDir>
#include <QScopeGuard>
#include <utility>
#ifdef Q_OS_WIN
#include <qt_windows.h>

namespace {
quint64 nativeTime(const FILETIME &value) {
    return quint64(value.dwHighDateTime)<<32 | value.dwLowDateTime;
}

QString imagePath(HANDLE kernelHandle) {
    QString text(32768,'\0');
    DWORD length=DWORD(text.size());
    if(!QueryFullProcessImageNameW(kernelHandle,0,reinterpret_cast<wchar_t *>(text.data()),&length) ||
       !length || length>=text.size()) return {};
    text.truncate(length);
    // Compare the pinned path in Windows ordinal case-insensitive form, not a filename/Java search.
    return QDir::fromNativeSeparators(text);
}
bool equalWindowsPath(const QString &a,const QString &b) {
    if(a.isEmpty() || b.isEmpty() || a.size()>32767 || b.size()>32767 || a.contains(QChar(0)) || b.contains(QChar(0)))
        return false;
    return CompareStringOrdinal(reinterpret_cast<const wchar_t *>(a.utf16()),int(a.size()),
        reinterpret_cast<const wchar_t *>(b.utf16()),int(b.size()),TRUE)==CSTR_EQUAL;
}
bool absoluteLocalImage(const QString &image) {
    return image.size()>=4 && image.size()<=32767 && !image.contains(QChar(0)) &&
        ((image.at(0)>='A' && image.at(0)<='Z') || (image.at(0)>='a' && image.at(0)<='z')) &&
        image.at(1)==':' && image.at(2)=='/' && QDir::cleanPath(image)==image;
}
std::optional<PlaytimeProof::Fingerprint> inspect(HANDLE handle,quint64 opened) {
    const auto pid=GetProcessId(handle);
    if(!pid || WaitForSingleObject(handle,0)!=WAIT_TIMEOUT) return {};
    FILETIME creation{},exit{},cpu{},kernel{};
    if(!GetProcessTimes(handle,&creation,&exit,&kernel,&cpu)) return {};
    const auto timestamp=nativeTime(creation);
    const auto image=imagePath(handle);
    if(!timestamp || !absoluteLocalImage(image) || WaitForSingleObject(handle,0)!=WAIT_TIMEOUT) return {};
    return PlaytimeProof::Fingerprint{pid,timestamp,image,opened};
}
}

bool PlaytimeProof::ProcessWitness::available() { return true; }
quint64 PlaytimeProof::ProcessWitness::uptimeMs() { return GetTickCount64(); }

std::unique_ptr<PlaytimeProof::ProcessWitness> PlaytimeProof::ProcessWitness::launched(void *launcherOwnedHandle,const QString &expectedImage) {
    const auto expected=QDir::fromNativeSeparators(expectedImage);
    if(!launcherOwnedHandle || launcherOwnedHandle==INVALID_HANDLE_VALUE || !absoluteLocalImage(expected)) return {};
    HANDLE held=nullptr;
    auto close=qScopeGuard([&]{if(held) CloseHandle(held);});
    const auto thisProcess=GetCurrentProcess();
    if(!DuplicateHandle(thisProcess,launcherOwnedHandle,thisProcess,&held,
            PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,0)) return {};
    const auto fingerprint=inspect(held,uptimeMs());
    if(!fingerprint || !equalWindowsPath(fingerprint->image,expected)) return {};
    return std::unique_ptr<ProcessWitness>(new ProcessWitness(std::exchange(held,nullptr),*fingerprint));
}
std::unique_ptr<PlaytimeProof::ProcessWitness> PlaytimeProof::ProcessWitness::recover(const Fingerprint &stored) {
    if(!stored.pid || !stored.creation100ns || !stored.firstUptimeMs ||
       !absoluteLocalImage(stored.image) || uptimeMs()<stored.firstUptimeMs) return {};
    auto held=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,DWORD(stored.pid));
    if(!held) return {};
    auto close=qScopeGuard([&]{if(held) CloseHandle(held);});
    const auto check=inspect(held,stored.firstUptimeMs);
    if(!check || check->pid!=stored.pid || check->creation100ns!=stored.creation100ns ||
       !equalWindowsPath(check->image,stored.image)) return {};
    return std::unique_ptr<ProcessWitness>(new ProcessWitness(std::exchange(held,nullptr),*check));
}
PlaytimeProof::ProcessWitness::~ProcessWitness() { if(handle_) CloseHandle(handle_); }
bool PlaytimeProof::ProcessWitness::alive() const {
    return handle_ && WaitForSingleObject(handle_,0)==WAIT_TIMEOUT;
}
bool PlaytimeProof::ProcessWitness::stopForConfirmedUninstall() const {
    if(!alive()) return true;
    const auto target=OpenProcess(PROCESS_TERMINATE|PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,fingerprint_.pid);
    if(!target) return !alive();
    const auto close=qScopeGuard([&]{CloseHandle(target);});
    const auto current=inspect(target,uptimeMs());
    if(!current || current->pid!=fingerprint_.pid || current->creation100ns!=fingerprint_.creation100ns ||
       !equalWindowsPath(current->image,fingerprint_.image)) return !alive();
    return TerminateProcess(target,1) || !alive();
}
std::optional<quint64> PlaytimeProof::ProcessWitness::exitTime100ns() const {
    if(!handle_ || WaitForSingleObject(handle_,0)!=WAIT_OBJECT_0) return {};
    FILETIME start{},exit{},cpu{},kernel{};
    if(!GetProcessTimes(handle_,&start,&exit,&kernel,&cpu) || nativeTime(start)!=fingerprint_.creation100ns ||
       nativeTime(exit)<fingerprint_.creation100ns) return {};
    return nativeTime(exit);
}

std::optional<int> PlaytimeProof::ProcessWitness::exitCode() const {
    DWORD code=0;
    if(!handle_ || WaitForSingleObject(handle_,0)!=WAIT_OBJECT_0 || !GetExitCodeProcess(handle_,&code)) return {};
    return int(code);
}
#else
bool PlaytimeProof::ProcessWitness::available() { return false; }
quint64 PlaytimeProof::ProcessWitness::uptimeMs() { return 0; }
std::unique_ptr<PlaytimeProof::ProcessWitness> PlaytimeProof::ProcessWitness::launched(void *,const QString &) { return {}; }
std::unique_ptr<PlaytimeProof::ProcessWitness> PlaytimeProof::ProcessWitness::recover(const Fingerprint &) { return {}; }
PlaytimeProof::ProcessWitness::~ProcessWitness() = default;
bool PlaytimeProof::ProcessWitness::alive() const { return false; }
bool PlaytimeProof::ProcessWitness::stopForConfirmedUninstall() const { return false; }
std::optional<quint64> PlaytimeProof::ProcessWitness::exitTime100ns() const { return {}; }
std::optional<int> PlaytimeProof::ProcessWitness::exitCode() const { return {}; }
#endif

PlaytimeProof::ProcessWitness::ProcessWitness(void *handle,Fingerprint fingerprint)
 : handle_(handle),fingerprint_(std::move(fingerprint)) {}

