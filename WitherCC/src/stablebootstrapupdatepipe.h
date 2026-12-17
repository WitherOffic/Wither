#pragma once
#include "launcherupdatetrust.h"
#include <QByteArray>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QElapsedTimer>
#include <QThread>
#include <memory>

#ifdef Q_OS_WIN
#include <windows.h>
namespace StableBootstrapUpdatePipe {
// No argument or environment string creates authority. Both handles must belong to
// the exact already authenticated registered bridge, which is held for the lifetime.
class Peer {
    HANDLE out_=nullptr;
    QByteArray nonce_;
    QString owner_;
    std::shared_ptr<void> parent_;
    bool used_=false;
public:
    explicit operator bool() const { return bool(parent_) && !nonce_.isEmpty() && out_; }
    QByteArray challengeToken() const {return nonce_;}
    static Peer accept(const QString &ownedBridge,const QString &owner) {
        static const QRegularExpression guid(QStringLiteral(R"(\A[0-9a-f]{32}\z)"));
        if(!guid.match(owner).hasMatch() || !QDir::isAbsolutePath(ownedBridge)) return {};
        const auto in=GetStdHandle(STD_INPUT_HANDLE), out=GetStdHandle(STD_OUTPUT_HANDLE);
        if(!in || in==INVALID_HANDLE_VALUE || !out || out==INVALID_HANDLE_VALUE ||
           GetFileType(in)!=FILE_TYPE_PIPE || GetFileType(out)!=FILE_TYPE_PIPE) return {};
        DWORD reader=0,writer=0;
        if(!GetNamedPipeServerProcessId(in,&reader) || !GetNamedPipeServerProcessId(out,&writer) ||
           !reader || reader!=writer || reader==GetCurrentProcessId()) return {};
        const auto h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,reader);
        if(!h) return {};
        std::shared_ptr<void> parent(h,[](void *value){CloseHandle(value);});
        wchar_t image[32768]{}; DWORD size=DWORD(sizeof(image)/sizeof(*image));
        if(!QueryFullProcessImageNameW(h,0,image,&size) ||
            QDir::fromNativeSeparators(QString::fromWCharArray(image,qsizetype(size))).compare(QDir::fromNativeSeparators(ownedBridge),Qt::CaseInsensitive)!=0 ||
            WaitForSingleObject(h,0)!=WAIT_TIMEOUT ||
            !SetHandleInformation(in,HANDLE_FLAG_INHERIT,0) || !SetHandleInformation(out,HANDLE_FLAG_INHERIT,0)) return {};
        QByteArray prompt;
        QElapsedTimer clock; clock.start();
        while(prompt.size()<112 && clock.elapsed()<2500) {
            DWORD avail=0;
            if(!PeekNamedPipe(in,nullptr,0,nullptr,&avail,nullptr) || WaitForSingleObject(h,0)!=WAIT_TIMEOUT) return {};
            if(!avail) {QThread::msleep(8);continue;}
            char c=0; DWORD read=0;
            if(!ReadFile(in,&c,1,&read,nullptr) || read!=1) return {};
            if(c=='\n') {
                if(prompt.endsWith('\r')) prompt.chop(1);
                const auto prefix=QByteArrayLiteral("WITHER_SETUP_CHALLENGE_V1 ");
                const auto nonce=prompt.mid(prefix.size());
                static const QRegularExpression hex(QStringLiteral(R"(\A[0-9a-f]{64}\z)"));
                if(!prompt.startsWith(prefix) || !hex.match(QString::fromLatin1(nonce)).hasMatch()) return {};
                Peer result;result.out_=out;result.nonce_=nonce;result.owner_=owner;result.parent_=std::move(parent);
                return result;
            }
            if((c<32 && c!='\r') || c>126)return {};
            prompt.append(c);
        }
        return {};
    }
    bool proposeGitHubAtClosedExit(const LauncherUpdateTrust::Release &r) {
        if(used_||!*this||WaitForSingleObject(parent_.get(),0)!=WAIT_TIMEOUT||r.sha256.size()!=32||r.bytes<=0)return false;
        FILETIME created{},exited{},kernel{},user{};
        if(!GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user))return false;
        const auto birth=(quint64(created.dwHighDateTime)<<32)|quint64(created.dwLowDateTime);
        const QByteArray wire=QByteArrayLiteral("WITHER_SETUP_PROPOSAL_GITHUB_V1 ")+nonce_+' '+owner_.toLatin1()+' '+
             QByteArray::number(GetCurrentProcessId())+' '+QByteArray::number(birth)+' '+r.version.toLatin1()+' '+
             QByteArray::number(r.bytes)+' '+r.sha256.toHex()+'\n';
        used_=true;DWORD done=0;
        return WriteFile(out_,wire.constData(),DWORD(wire.size()),&done,nullptr)&&done==DWORD(wire.size());
    }
    // Call only from Qt's already-approved close completion after its own gate,
    // with an exact signed installer offer. Merely creating a Peer does not send.
    bool proposeAtClosedExit(const QByteArray &envelope,const LauncherUpdateTrust::Policy &policy) {
        if(used_ || !*this || envelope.size()>LauncherUpdateTrust::maxManifest ||
           WaitForSingleObject(parent_.get(),0)!=WAIT_TIMEOUT) return false;
        const auto offer=LauncherUpdateTrust::checkWindowsInstaller(envelope,policy);
        if(offer.status!=LauncherUpdateTrust::Status::Available) return false;
        FILETIME created{},exited{},kernel{},user{};
        if(!GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user)) return false;
        const auto birth=(quint64(created.dwHighDateTime)<<32)|quint64(created.dwLowDateTime);
        const QByteArray wire=QByteArrayLiteral("WITHER_SETUP_PROPOSAL_V1 ")+nonce_+' '+owner_.toLatin1()+' '+
            QByteArray::number(GetCurrentProcessId())+' '+QByteArray::number(birth)+' '+envelope.toBase64()+'\n';
        if(wire.size()>90000) return false;
        used_=true;
        DWORD done=0;
        return WriteFile(out_,wire.constData(),DWORD(wire.size()),&done,nullptr) && done==DWORD(wire.size());
    }
};
}
#endif
