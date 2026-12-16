#pragma once
#include <QProcess>
#ifdef Q_OS_WIN
#include <qt_windows.h>

namespace ForgeInstallerJob {
// The launcher owns the job handle. Only Qt's three stdio handles are
// inherited; CreateProcess assigns the child to its job before code runs.
class Scope {
    HANDLE job_=nullptr;
    STARTUPINFOEXW info_{};
    QByteArray storage_;
    HANDLE handles_[3]{};
    bool initialized_=false;
public:
    Scope() {
        job_=CreateJobObjectW(nullptr,nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION policy{};
        policy.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if(job_ && !SetInformationJobObject(job_,JobObjectExtendedLimitInformation,&policy,sizeof(policy))) {
            CloseHandle(job_);job_=nullptr;
        }
    }
    Scope(const Scope &)=delete;
    Scope &operator=(const Scope &)=delete;
    ~Scope() {
        if(initialized_) DeleteProcThreadAttributeList(info_.lpAttributeList);
        if(job_) CloseHandle(job_);
    }
    bool ready() const { return job_!=nullptr; }
    bool configure(QProcess::CreateProcessArguments *call) {
        if(!ready() || initialized_ || !call || !call->startupInfo) return false;
        SIZE_T bytes=0;
        InitializeProcThreadAttributeList(nullptr,2,0,&bytes);
        if(!bytes || bytes>65536) return false;
        storage_.resize(qsizetype(bytes));
        info_.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage_.data());
        if(!InitializeProcThreadAttributeList(info_.lpAttributeList,2,0,&bytes)) return false;
        initialized_=true;
        info_.StartupInfo=*call->startupInfo;
        info_.StartupInfo.cb=sizeof(info_);
        handles_[0]=info_.StartupInfo.hStdInput;
        handles_[1]=info_.StartupInfo.hStdOutput;
        handles_[2]=info_.StartupInfo.hStdError;
        if(!UpdateProcThreadAttribute(info_.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_JOB_LIST,
                                     &job_,sizeof(job_),nullptr,nullptr) ||
           !UpdateProcThreadAttribute(info_.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                     handles_,sizeof(handles_),nullptr,nullptr)) return false;
        call->startupInfo=&info_.StartupInfo;
        call->flags|=EXTENDED_STARTUPINFO_PRESENT;
        call->inheritHandles=true;
        return true;
    }
};
}
#endif