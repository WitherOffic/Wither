#pragma once
#ifdef Q_OS_WIN
#include <winternl.h>
#include <fcntl.h>
#include <vector>
#include <algorithm>
#include <utility>
namespace PackShareZip {
class BackupWindowsRead {
    struct H {
        HANDLE v=INVALID_HANDLE_VALUE;
        H()=default;
        explicit H(HANDLE value):v(value){}
        ~H(){if(v!=INVALID_HANDLE_VALUE) CloseHandle(v);}
        H(H&& o) noexcept : v(std::exchange(o.v,INVALID_HANDLE_VALUE)) {}
        H& operator=(H&&)=delete;
        H(const H&)=delete;
        explicit operator bool() const {return v!=INVALID_HANDLE_VALUE;}
        HANDLE release(){return std::exchange(v,INVALID_HANDLE_VALUE);}
    };
    using Open=decltype(&NtCreateFile);
    Open nt = reinterpret_cast<Open>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtCreateFile"));
    H root;
    std::vector<std::pair<QString,H>> dirs;
    BY_HANDLE_FILE_INFORMATION rootId{};
    static bool info(HANDLE h,bool dir,BY_HANDLE_FILE_INFORMATION &i){
        return GetFileInformationByHandle(h,&i) &&
            (bool(i.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)==dir) &&
            !(i.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT);
    }
    static bool same(const BY_HANDLE_FILE_INFORMATION &a,const BY_HANDLE_FILE_INFORMATION &b){
        return a.dwVolumeSerialNumber==b.dwVolumeSerialNumber &&
            a.nFileIndexHigh==b.nFileIndexHigh && a.nFileIndexLow==b.nFileIndexLow;
    }
    static H rootOpen(const QString &path){
        const auto n=QDir::toNativeSeparators(path).toStdWString();
        return H(CreateFileW(n.c_str(),FILE_LIST_DIRECTORY|FILE_READ_ATTRIBUTES|SYNCHRONIZE,FILE_SHARE_READ,
               nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    }
    H component(HANDLE parent,const QString &name,bool directory){
        if(name.isEmpty() || name=="." || name==".." || name.contains('/') || name.contains('\\') || name.contains(':') || name.contains(QChar(0))) return H();
        auto n=name.toStdWString();
        UNICODE_STRING u{USHORT(n.size()*sizeof(wchar_t)),USHORT(n.size()*sizeof(wchar_t)),n.data()};
        OBJECT_ATTRIBUTES attrs{};
        InitializeObjectAttributes(&attrs,&u,OBJ_CASE_INSENSITIVE,parent,nullptr);
        IO_STATUS_BLOCK ios{};
        HANDLE handle=INVALID_HANDLE_VALUE;
        const auto kind=directory?FILE_DIRECTORY_FILE:FILE_NON_DIRECTORY_FILE;
        const auto access=(directory?FILE_LIST_DIRECTORY:FILE_READ_DATA)|FILE_READ_ATTRIBUTES|SYNCHRONIZE;
        if(nt(&handle,access,&attrs,&ios,nullptr,0,FILE_SHARE_READ,FILE_OPEN,
              kind|FILE_SYNCHRONOUS_IO_NONALERT|FILE_OPEN_REPARSE_POINT,nullptr,0)<0) return H();
        return H(handle);
    }
    static bool matches(const BY_HANDLE_FILE_INFORMATION &i,qint64 size,const QDateTime &modified){
        const quint64 bytes=(quint64(i.nFileSizeHigh)<<32)|i.nFileSizeLow;
        const quint64 time=(quint64(i.ftLastWriteTime.dwHighDateTime)<<32)|i.ftLastWriteTime.dwLowDateTime;
        return bytes==quint64(size) && time>=116444736000000000ULL &&
            qint64((time-116444736000000000ULL)/10000)==modified.toMSecsSinceEpoch();
    }
    HANDLE parent() const {return dirs.empty()?root.v:dirs.back().second.v;}
public:
    enum Mode { Unsupported, Rejected, Ready };
    Mode begin(const QString &path){
        if(!nt) return Unsupported;
        const auto absolute=QDir::fromNativeSeparators(path);
        if(absolute.size()<3 || absolute[1]!=QChar(':') || absolute[2]!=QChar('/') ||
           GetDriveTypeW((absolute.left(2)+QStringLiteral("\\")).toStdWString().c_str())!=DRIVE_FIXED)
            return Unsupported;
        // A fixed-looking DOS drive can still be a SUBST alias or a provider mapping.
        wchar_t device[512]{};
        if(!QueryDosDeviceW(absolute.left(2).toStdWString().c_str(),device,512)) return Unsupported;
        const auto dos=QString::fromWCharArray(device);
        const auto prefix=QStringLiteral("\\Device\\HarddiskVolume");
        const auto suffix=dos.mid(prefix.size());
        if(!dos.startsWith(prefix,Qt::CaseInsensitive) || suffix.isEmpty() ||
           !std::all_of(suffix.begin(),suffix.end(),[](QChar c){return c>=QChar('0') && c<=QChar('9');}))
            return Unsupported;
        if(!PackFiles::plainDirectoryTree(path)) return Rejected;
        H candidate=rootOpen(path);
        if(!candidate || !info(candidate.v,true,rootId)) return Rejected;
        wchar_t fs[16]{};
        if(!GetVolumeInformationByHandleW(candidate.v,nullptr,0,nullptr,nullptr,nullptr,fs,16) ||
           QString::fromWCharArray(fs)!="NTFS") return Unsupported;
        root.v=candidate.release();
        return current(path)?Ready:Rejected;
    }
    bool current(const QString &path){
        if(!PackFiles::plainDirectoryTree(path)) return false;
        const auto verify=rootOpen(path);
        BY_HANDLE_FILE_INFORMATION id{};
        return verify && info(verify.v,true,id) && same(id,rootId);
    }
    bool open(QFile &f,const QString &relative,qint64 size,const QDateTime &modified){
        const auto components=relative.split('/');
        if(components.isEmpty() || components.size()>31) return false;
        size_t keep=0;
        while(keep<dirs.size() && keep+1<size_t(components.size()) && dirs[keep].first==components[keep]) ++keep;
        while(dirs.size()>keep) dirs.pop_back();
        for(;keep+1<size_t(components.size());++keep){
            auto next=component(parent(),components[keep],true);
            BY_HANDLE_FILE_INFORMATION i{};
            if(!next || !info(next.v,true,i)) return false;
            dirs.emplace_back(components[keep],std::move(next));
        }
        auto leaf=component(parent(),components.last(),false);
        BY_HANDLE_FILE_INFORMATION i{};
        if(!leaf || !info(leaf.v,false,i) || !matches(i,size,modified)) return false;
        const int fd=_open_osfhandle(reinterpret_cast<intptr_t>(leaf.v),_O_BINARY|_O_RDONLY);
        if(fd<0) return false;
        leaf.release();
        if(!f.open(fd,QIODevice::ReadOnly,QFileDevice::AutoCloseHandle)){_close(fd);return false;}
        return true;
    }
    bool verify(QFile &f,const QString &relative,qint64 size,const QDateTime &modified){
        const auto saved=reinterpret_cast<HANDLE>(_get_osfhandle(f.handle()));
        const auto current=component(parent(),relative.section('/',-1),false);
        BY_HANDLE_FILE_INFORMATION a{},b{};
        return current && info(saved,false,a) && info(current.v,false,b) && same(a,b) && matches(a,size,modified) && matches(b,size,modified);
    }
};
}
#endif
