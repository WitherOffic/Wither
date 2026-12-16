#include "durableclientwin.h"
#include "clientjournal.h"
#include "packfiles.h"
#include "playtimereceipt.h"
#include <QJsonArray>
#include <QScopeGuard>
#include <algorithm>
#include <array>
#include <qt_windows.h>
#include <utility>

namespace {
constexpr int frameLimit=1024*1024;
constexpr DWORD startupMs=10000;
class Handle {
public:
    HANDLE h=nullptr;
    ~Handle(){reset();}
    void reset(){if(h && h!=INVALID_HANDLE_VALUE) CloseHandle(h);h=nullptr;}
};
bool pipe(Handle &reader,Handle &writer,bool inheritRead) {
    SECURITY_ATTRIBUTES security{sizeof(security),nullptr,TRUE};
    return CreatePipe(&reader.h,&writer.h,&security,65536) &&
           SetHandleInformation(inheritRead?writer.h:reader.h,HANDLE_FLAG_INHERIT,0);
}
QString quote(const QString &value) {
    QString out(QChar('"'));
    int backslashes=0;
    for(const QChar ch:value) {
        if(ch=='\\'){++backslashes;continue;}
        if(ch=='"') out+=QString(2*backslashes+1,'\\')+'"';
        else out+=QString(backslashes,'\\')+ch;
        backslashes=0;
    }
    return out+QString(2*backslashes,'\\')+'"';
}
bool ordinaryEnvironmentEntry(const QString &key,const QString &value) {
    return !key.isEmpty() && !key.contains('=') && !key.contains(QChar(0)) && !value.contains(QChar(0));
}
bool spawn(const QString &executable,const QStringList &args,const QString &cwd,
           const QProcessEnvironment *environment,HANDLE in,HANDLE out,HANDLE err,DWORD flags,
           PROCESS_INFORMATION &info,DWORD *nativeError=nullptr,bool *environmentRejected=nullptr) {
    if(nativeError) *nativeError=0;
    if(environmentRejected) *environmentRejected=false;
    if(!QDir::isAbsolutePath(executable) || !PackFiles::plain(executable)) return false;
    QString cmd=quote(QDir::toNativeSeparators(executable));
    for(const auto &arg:args) {
        if(!PackFiles::plain(arg) || cmd.size()+arg.size()>32765) return false;
        cmd+=' '+quote(arg);
        if(cmd.size()>32765) return false;
    }
    QString env;
    if(environment) {
        auto keys=environment->keys();
        std::sort(keys.begin(),keys.end(),[](const auto &a,const auto &b){
            return QString::compare(a,b,Qt::CaseInsensitive)<0;
        });
        for(const auto &key:keys) {
            const auto v=environment->value(key);
            if(!ordinaryEnvironmentEntry(key,v)) {
                if(nativeError) *nativeError=ERROR_BAD_ENVIRONMENT;
                if(environmentRejected) *environmentRejected=true;
                return false;
            }
            env+=key+'='+v+QChar(0);
        }
        if(env.isEmpty()) return false;
        env+=QChar(0);
        flags|=CREATE_UNICODE_ENVIRONMENT;
    }
    const auto exe=QDir::toNativeSeparators(executable).toStdWString();
    const auto dir=QDir::toNativeSeparators(cwd).toStdWString();
    std::array<HANDLE,3> keep{in,out,err};
    SIZE_T size=0;
    InitializeProcThreadAttributeList(nullptr,1,0,&size);
    if(!size || size>16384) return false;
    auto *attributes=static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(HeapAlloc(GetProcessHeap(),0,size));
    if(!attributes) return false;
    const auto free=qScopeGuard([&]{HeapFree(GetProcessHeap(),0,attributes);});
    if(!InitializeProcThreadAttributeList(attributes,1,0,&size)) return false;
    const auto drop=qScopeGuard([&]{DeleteProcThreadAttributeList(attributes);});
    if(!UpdateProcThreadAttribute(attributes,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,keep.data(),
                                  sizeof(HANDLE)*(out==err?2:3),nullptr,nullptr)) return false;
    STARTUPINFOEXW si{};
    si.StartupInfo.cb=sizeof(si);si.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput=in;si.StartupInfo.hStdOutput=out;si.StartupInfo.hStdError=err;
    si.lpAttributeList=attributes;
    const bool created=CreateProcessW(exe.c_str(),reinterpret_cast<wchar_t *>(cmd.data()),nullptr,nullptr,TRUE,
        flags|EXTENDED_STARTUPINFO_PRESENT,environment?env.data():nullptr,cwd.isEmpty()?nullptr:dir.c_str(),
        &si.StartupInfo,&info)!=FALSE;
    if(!created && nativeError) *nativeError=GetLastError();
    return created;
}
bool writeAll(HANDLE h,QByteArrayView data) {
    while(!data.isEmpty()) {
        DWORD n=0;
        if(!WriteFile(h,data.data(),DWORD(data.size()),&n,nullptr) || !n) return false;
        data=data.sliced(n);
    }
    return true;
}
bool readExact(HANDLE h,char *out,DWORD count,ULONGLONG deadline) {
    while(count) {
        const auto now=GetTickCount64();
        if(now>=deadline) return false;
        DWORD avail=0,n=0;
        if(!PeekNamedPipe(h,nullptr,0,nullptr,&avail,nullptr)) return false;
        if(!avail){Sleep(8);continue;}
        if(!ReadFile(h,out,qMin(avail,count),&n,nullptr) || !n) return false;
        out+=n;count-=n;
    }
    return true;
}
QByteArray readFrame(HANDLE h,ULONGLONG deadline) {
    quint32 length=0;
    if(!readExact(h,reinterpret_cast<char *>(&length),sizeof(length),deadline) ||
       !length || length>frameLimit) return {};
    QByteArray data(length,0);
    if(!readExact(h,data.data(),length,deadline)) return {};
    return data;
}
bool writeFrame(HANDLE h,QByteArrayView data) {
    if(data.isEmpty() || data.size()>frameLimit) return false;
    quint32 n=quint32(data.size());
    return writeAll(h,QByteArrayView(reinterpret_cast<const char *>(&n),sizeof(n))) && writeAll(h,data);
}
QJsonObject object(const DurableClient::Plan &p) {
    QJsonObject environment;
    // Qt preserves Windows pseudo-variables such as =C: and =ExitCode from
    // inherited environments. They are not portable name/value entries, and
    // the child already receives absolute executable and directory paths.
    // Normalize only the producer's environment. Keep the worker's wire validation strict.
    for(const auto &key:p.environment.keys()) {
        const auto value=p.environment.value(key);
        if(ordinaryEnvironmentEntry(key,value)) environment.insert(key,value);
    }
    return {{"root",p.root},{"game",p.gameDirectory},{"exe",p.executable},{"run",p.run},
        {"pack",p.pack},{"key",p.key},{"owner",p.owner},{"args",QJsonArray::fromStringList(p.arguments)},
        {"env",environment},{"bearer",QString::fromLatin1(p.bearer)}};
}
std::wstring leasePath(const QString &scope) {
    return QDir::toNativeSeparators(QDir(scope).filePath("active-java-run.v1.lock")).toStdWString();
}
bool lockIsPlain(HANDLE h) {
    BY_HANDLE_FILE_INFORMATION info{};
    return h!=INVALID_HANDLE_VALUE && GetFileInformationByHandle(h,&info) &&
        GetFileType(h)==FILE_TYPE_DISK && info.nNumberOfLinks==1 &&
        !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
}
bool plainFile(const QString &path) {
    const QFileInfo f(path);
    return f.isAbsolute() && f.isFile() && !PackFiles::redirected(f) && PackFiles::plainDirectoryTree(f.absolutePath());
}
}

DurableClient::Occupancy DurableClient::occupancy(const QString &scope) {
    if(!QDir::isAbsolutePath(scope) || !PackFiles::plainDirectoryTree(scope)) return Occupancy::Unavailable;
    const auto path=leasePath(scope);
    Handle lock;
    lock.h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                       nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(lock.h==INVALID_HANDLE_VALUE) {
        const auto error=GetLastError();
        if(error==ERROR_FILE_NOT_FOUND) return Occupancy::Idle;
        if(error==ERROR_SHARING_VIOLATION) return Occupancy::Busy;
        return Occupancy::Unavailable;
    }
    return lockIsPlain(lock.h) ? Occupancy::Idle : Occupancy::Unavailable;
}

std::optional<QString> DurableClient::launch(const QString &exe,const Plan &p) {
    if(!plainFile(exe)) return {};
    Handle read,write,ack,reply,process,thread;
    if(!pipe(read,write,true) || !pipe(ack,reply,false)) return {};
    PROCESS_INFORMATION i{};
    if(!spawn(exe,{"--private-client-worker"},{},nullptr,read.h,reply.h,reply.h,CREATE_NO_WINDOW,i)) return {};
    process.h=i.hProcess;thread.h=i.hThread;
    read.reset();reply.reset();
    QByteArray payload=QJsonDocument(object(p)).toJson(QJsonDocument::Compact);
    const auto release=qScopeGuard([&]{payload.fill(0);});
    // The bounded worker drains the channel with its own deadline; it never waits on the launcher thereafter.
    const auto sent=writeFrame(write.h,payload);
    write.reset();
    const auto response=sent ? readFrame(ack.h,GetTickCount64()+startupMs) : QByteArray{};
    if(response.isEmpty() || response.size()>8192) {
        // Before acknowledgement worker owns rollback. Do not terminate an unknown live child here.
        return {};
    }
    return QString::fromUtf8(response);
}

int DurableClient::worker() {
    const auto input=GetStdHandle(STD_INPUT_HANDLE),reply=GetStdHandle(STD_OUTPUT_HANDLE);
    if(GetFileType(input)!=FILE_TYPE_PIPE || GetFileType(reply)!=FILE_TYPE_PIPE ||
       !SetHandleInformation(input,HANDLE_FLAG_INHERIT,0) || !SetHandleInformation(reply,HANDLE_FLAG_INHERIT,0)) return 1;
    auto payload=readFrame(input,GetTickCount64()+startupMs);
    CloseHandle(input);
    const auto root=QJsonDocument::fromJson(payload).object();
    payload.fill(0);
    const auto scope=root["root"].toString(),game=root["game"].toString(),exe=root["exe"].toString();
    const auto pack=root["pack"].toString(),owner=root["owner"].toString();
    const auto bearer=root["bearer"].toString().toLatin1();
    const auto instance=PackFiles::instancePath(scope,pack);
    if(root.size()!=10 || !plainFile(exe) || !QDir::isAbsolutePath(scope) || !QDir::isAbsolutePath(game) ||
       !PackFiles::isCanonicalId(pack) || !PackFiles::plainDirectoryTree(scope) || !PackFiles::plainDirectoryTree(game) ||
       instance.isEmpty() || !QDir::cleanPath(game).startsWith(instance+"/",Qt::CaseInsensitive) ||
       bearer.isEmpty() || bearer.size()>16384 || !PackFiles::plain(QString::fromLatin1(bearer))) return 2;
    Handle runLock;
    const auto lockPath=leasePath(scope);
    runLock.h=CreateFileW(lockPath.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,
                         FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(!lockIsPlain(runLock.h)) return 2;
    QStringList args;
    for(const auto &v:root["args"].toArray()) {
        if(!v.isString()) return 2;
        args.append(v.toString());
    }
    QProcessEnvironment env;
    const auto vars=root["env"].toObject();
    for(auto it=vars.begin();it!=vars.end();++it) {
        if(!it.value().isString()) return 2;
        env.insert(it.key(),it.value().toString());
    }
    if(args.isEmpty() || args.size()>32768 || !args.contains(QString::fromLatin1(bearer)) || env.isEmpty()) return 2;
    if(PackFiles::instancePath(scope,pack)!=instance) return 2;
    const auto logRoot=QDir(instance).filePath("wither-journals");
    ClientJournal journal;
    if(!QDir().mkpath(logRoot) || !PackFiles::plainDirectoryTree(logRoot) || !journal.open(QDir(logRoot),bearer)) return 3;
    const auto fail=[&](const char *stage,int code,DWORD nativeError=0) {
        journal.event(QStringLiteral("Java startup failed: %1 (Windows code %2).").arg(QString::fromLatin1(stage)).arg(nativeError).toUtf8());
        return code;
    };
    Handle reader[2],writer[2],gameInput,gameProcess,gameThread,job;
    SECURITY_ATTRIBUTES security{sizeof(security),nullptr,TRUE};
    gameInput.h=CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&security,OPEN_EXISTING,0,nullptr);
    if(gameInput.h==INVALID_HANDLE_VALUE || !pipe(reader[0],writer[0],false) || !pipe(reader[1],writer[1],false))
        return fail("stdio-setup",3,GetLastError());
    job.h=CreateJobObjectW(nullptr,nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION policy{};
    policy.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if(!job.h || !SetInformationJobObject(job.h,JobObjectExtendedLimitInformation,&policy,sizeof(policy)))
        return fail("job-setup",3,GetLastError());
    PROCESS_INFORMATION i{};
    DWORD spawnError=0;
    bool environmentRejected=false;
    if(!spawn(exe,args,game,&env,gameInput.h,writer[0].h,writer[1].h,CREATE_SUSPENDED|CREATE_NO_WINDOW,i,&spawnError,&environmentRejected))
        return fail(environmentRejected?"environment-frame":"create-process",4,spawnError);
    gameProcess.h=i.hProcess;gameThread.h=i.hThread;
    bool committed=false;
    const auto rollback=qScopeGuard([&]{if(!committed){TerminateProcess(gameProcess.h,3);WaitForSingleObject(gameProcess.h,3000);}});
    writer[0].reset();writer[1].reset();gameInput.reset();
    if(!AssignProcessToJobObject(job.h,gameProcess.h)) return fail("job-assign",4,GetLastError());
    const auto proof=PlaytimeProof::ProcessWitness::launched(gameProcess.h,exe);
    if(!proof) return fail("process-identity",5);
    if(!PlaytimeProof::saveReceipt(scope,root["run"].toString(),pack,root["key"].toString(),owner,*proof))
        return fail("run-receipt",5);
    if(ResumeThread(gameThread.h)==DWORD(-1)) return fail("resume-process",5,GetLastError());
    // Flush the redacted journal regardless of whether the window is still alive to read the acknowledgement.
    journal.event("Minecraft process started.");
    if(!writeFrame(reply,journal.path().toUtf8())) return 5;
    CloseHandle(reply);
    committed=true;
    std::array<char,16384> chunk{};
    DWORD status=0;
    bool exited=false;
    for(;;) {
        if(!exited && WaitForSingleObject(gameProcess.h,0)==WAIT_OBJECT_0) {
            exited=true;
            GetExitCodeProcess(gameProcess.h,&status);
            // Stop only this run's descendants and let an already-written tail drain.
            job.reset();
        }
        bool drained=false;
        for(int ch=0;ch<2;++ch) {
            DWORD available=0,n=0;
            if(PeekNamedPipe(reader[ch].h,nullptr,0,nullptr,&available,nullptr) && available &&
               ReadFile(reader[ch].h,chunk.data(),qMin(DWORD(chunk.size()),available),&n,nullptr) && n) {
                journal.append(ch,QByteArrayView(chunk.data(),n));
                drained=true;
            }
        }
        if(drained) continue;
        if(exited) break;
        WaitForSingleObject(gameProcess.h,20);
    }
    journal.append(0,{},true);
    journal.append(1,{},true);
    journal.exit(status,status!=0);
    journal.close();
    return 0;
}
