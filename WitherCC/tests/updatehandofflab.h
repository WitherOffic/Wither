#pragma once
// Private Windows test protocol. Not compiled into WitherCC or distributed.
// A test controller answers the consent prompt in fixtures. Standard input
// must be a dedicated inherited pipe and carries one bounded request.
namespace UpdateWorkerLab {
using LauncherRollbackLab::Plan;
enum class Status { BadGrant=30, WrongRoot, BadWindow, Busy, WaitTimeout, WindowFailed, Changed, Completed=0 };

struct WindowsHandle {
    HANDLE value=nullptr;
    ~WindowsHandle(){if(value && value!=INVALID_HANDLE_VALUE) CloseHandle(value);}
    WindowsHandle(const WindowsHandle &)=delete;
    WindowsHandle &operator=(const WindowsHandle &)=delete;
    explicit WindowsHandle(HANDLE h):value(h){}
    bool valid() const {return value && value!=INVALID_HANDLE_VALUE;}
};
inline QString rootFileId(const QString &path) {
    WindowsHandle h(CreateFileW(QDir::toNativeSeparators(path).toStdWString().c_str(),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    if(!h.valid() || !GetFileInformationByHandle(h.value,&info) ||
       (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) || !(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)) return {};
    return QString::number(info.dwVolumeSerialNumber)+':'+QString::number(info.nFileIndexHigh)+':'+QString::number(info.nFileIndexLow);
}
inline quint64 born(HANDLE h) {
    FILETIME a{},b{},c{},d{};
    if(!GetProcessTimes(h,&a,&b,&c,&d)) return 0;
    return (quint64(a.dwHighDateTime)<<32)|a.dwLowDateTime;
}
inline QString image(HANDLE h) {
    std::wstring name(32768,L'\0');
    DWORD n=DWORD(name.size());
    if(!QueryFullProcessImageNameW(h,0,name.data(),&n) || !n) return {};
    return QFileInfo(QString::fromWCharArray(name.data(),qsizetype(n))).canonicalFilePath();
}
inline QByteArray pipeRequest(DWORD timeout=4000) {
    const HANDLE input=GetStdHandle(STD_INPUT_HANDLE);
    if(!input || input==INVALID_HANDLE_VALUE || GetFileType(input)!=FILE_TYPE_PIPE) return {};
    QByteArray bytes;
    const auto deadline=GetTickCount64()+timeout;
    while(GetTickCount64()<deadline) {
        DWORD available=0;
        if(!PeekNamedPipe(input,nullptr,0,nullptr,&available,nullptr)) return {};
        if(available>4096 || bytes.size()+available>4096) return {};
        if(available) {
            char buffer[4096];DWORD read=0;
            if(!ReadFile(input,buffer,available,&read,nullptr) || !read) return {};
            bytes.append(buffer,int(read));
            if(bytes.endsWith('\n')) return bytes.count('\n')==1?bytes:QByteArray{};
        } else Sleep(5);
    }
    return {};
}
inline bool announceArmed() {
    return std::fputs("ARMED\n",stdout)>=0 && std::fflush(stdout)==0;
}
inline QJsonObject makeTicket(const QString &root,const QString &owner,const Plan &plan,quint32 pid,
                              quint64 creation,bool explicitYes,quint64 expires) {
    const auto canonical=QFileInfo(root).canonicalFilePath();
    return {{"format",1},{"approved",explicitYes},{"root",canonical},{"rootId",rootFileId(root)},{"owner",owner},
        {"old",QString::fromLatin1(plan.oldDigest.toHex())},{"new",QString::fromLatin1(plan.newDigest.toHex())},
        {"nonce",plan.nonce},{"version",plan.version},{"pid",qint64(pid)},{"born",QString::number(creation)},
        {"expires",QString::number(expires)}};
}
using AfterPromotion=std::function<int(const QString &,const QString &,const Plan &)>;
using OwnerCheck=std::function<bool(const QString &)>;
inline int run(const QString &root,const AfterPromotion &next,const OwnerCheck &ownerCheck={},
               const LauncherRollbackLab::Hook &hook={}) {
    using namespace LauncherRollbackLab;
    const auto ticket=QJsonDocument::fromJson(pipeRequest()).object();
    const auto current=GetTickCount64();
    const auto expires=ticket.value("expires").toString().toULongLong();
    const auto pid=ticket.value("pid").toInteger();
    const auto creation=ticket.value("born").toString().toULongLong();
    const auto owner=ticket.value("owner").toString();
    const auto identity=ticket.value("rootId").toString();
    const Plan plan{ticket.value("version").toString(),ticket.value("nonce").toString(),
                    QByteArray::fromHex(ticket.value("old").toString().toLatin1()),
                    QByteArray::fromHex(ticket.value("new").toString().toLatin1())};
    static const QRegularExpression hex(QStringLiteral(R"(\A[0-9a-f]{64}\z)"));
    static const QRegularExpression semver(QStringLiteral(R"(\A(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})\z)"));
    if(ticket.size()!=12 || ticket.value("format").toInt()!=1 || !ticket.value("approved").toBool() ||
       !creation || pid<1 || pid>0xffffffffLL || expires<=current || expires-current>20000 ||
       plan.oldDigest==plan.newDigest || !hex.match(ticket.value("old").toString()).hasMatch() ||
       !hex.match(ticket.value("new").toString()).hasMatch() ||
       !semver.match(plan.version).hasMatch() || !PackFiles::isCanonicalId(plan.nonce)) return int(Status::BadGrant);
    const QDir slot(root);
    const auto rootMatches=[&] {
        return !identity.isEmpty() && ownsRoot(root,owner) && rootFileId(root)==identity &&
            (!ownerCheck || ownerCheck(owner)) &&
            QFileInfo(root).canonicalFilePath().compare(ticket.value("root").toString(),Qt::CaseInsensitive)==0;
    };
    if(!rootMatches()) return int(Status::WrongRoot);
    const auto armPath=slot.filePath("worker-arm.lock");
    if(PackFiles::redirected(QFileInfo(armPath))) return int(Status::WrongRoot);
    QLockFile lock(armPath);
    lock.setStaleLockTime(0);
    if(!lock.tryLock(0)) return int(Status::Busy);
    if(!rootMatches()) return int(Status::WrongRoot);
    if(QFileInfo::exists(slot.filePath("intent.json"))) return int(Status::Changed);
    // No termination rights. The handle is opened while the old fixture is alive, then
    // retained across the wait, so a recycled PID cannot acknowledge the old app's exit.
    WindowsHandle old(OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,DWORD(pid)));
    const auto expected=QFileInfo(slot.filePath("active/bin/Wither-owner-lab.exe")).canonicalFilePath();
    if(!old.valid() || expected.isEmpty() || image(old.value).compare(expected,Qt::CaseInsensitive)!=0 ||
       born(old.value)!=creation || WaitForSingleObject(old.value,0)!=WAIT_TIMEOUT) return int(Status::BadWindow);
    if(!announceArmed()) return int(Status::BadGrant);
    const auto now=GetTickCount64();
    if(now>=expires || WaitForSingleObject(old.value,DWORD(qMin<quint64>(expires-now,6000)))!=WAIT_OBJECT_0)
        return int(Status::WaitTimeout);
    DWORD code=0;
    if(!GetExitCodeProcess(old.value,&code) || code!=0) return int(Status::WindowFailed);
    if(!rootMatches() || GetTickCount64()>=expires) return int(Status::WrongRoot);
    // The existing journal layer compares both complete runtime receipts before the
    // first move and refuses redirects/unknown contents at every move.
    const auto promoted=begin(root,owner,plan,hook);
    if(promoted!=Result::Promoted) return int(Status::Changed);
    return next(root,owner,plan);
}
}
