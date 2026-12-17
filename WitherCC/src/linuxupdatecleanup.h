#pragma once
#if defined(__linux__) && __has_include(<linux/openat2.h>)
#include <linux/openat2.h>
#include <sys/syscall.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <QByteArray>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <cerrno>
#include <QString>
#include <QRegularExpression>
#include <QMap>
#include <QSet>
#include <QScopeGuard>

namespace LinuxUpdateCleanup {
inline constexpr auto inventoryName="WitherRuntimeInventory.sha256";
#if defined(SYS_openat2)
inline int openChild(int base,const QByteArray &name,bool directory){
    open_how h{};
    h.flags=O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK|(directory?O_DIRECTORY:0);
    h.resolve=RESOLVE_BENEATH|RESOLVE_NO_XDEV|RESOLVE_NO_SYMLINKS;
    return int(syscall(SYS_openat2,base,name.constData(),&h,sizeof(h)));
}
inline bool same(const struct stat &a,const struct stat &b,bool content){
    return a.st_dev==b.st_dev && a.st_ino==b.st_ino && a.st_uid==b.st_uid &&
        a.st_mode==b.st_mode && (!content || (a.st_nlink==b.st_nlink && a.st_size==b.st_size &&
        a.st_ctim.tv_sec==b.st_ctim.tv_sec && a.st_ctim.tv_nsec==b.st_ctim.tv_nsec));
}
inline QByteArray digest(int fd,qint64 size){
    if(size<0 || size>192LL*1024*1024) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray data(128*1024,Qt::Uninitialized);
    for(qint64 off=0;off<size;){
        const auto n=pread(fd,data.data(),size_t(qMin<qint64>(data.size(),size-off)),off);
        if(n<=0) return {};
        hash.addData(QByteArrayView(data.constData(),n));off+=n;
    }
    return hash.result().toHex();
}
struct Snapshot {
    QMap<QByteArray,struct stat> files,dirs;
    QMap<QByteArray,QByteArray> expected;
    qint64 bytes=0;
};
inline bool scan(int fd,const QByteArray &prefix,Snapshot &out){
    if(prefix.count('/')>32) return false;
    const int listing=openChild(fd,".",true);
    if(listing<0) return false;
    DIR *dir=fdopendir(listing);
    if(!dir){close(listing);return false;}
    const auto closeDir=qScopeGuard([&]{closedir(dir);});
    for(;;){
        errno=0;
        const auto *e=readdir(dir);
        if(!e) return errno==0;
        const QByteArray name=e->d_name;
        if(name=="." || name=="..") continue;
        if(out.files.size()+out.dirs.size()>=10000) return false;
        const auto rel=prefix+name;
        struct stat st{},after{};
        if(fstatat(fd,name.constData(),&st,AT_SYMLINK_NOFOLLOW)!=0 || st.st_uid!=geteuid() || (st.st_mode&0022)) return false;
        const bool folder=S_ISDIR(st.st_mode);
        if(!folder && (!S_ISREG(st.st_mode) || st.st_nlink!=1)) return false;
        const int child=openChild(fd,name,folder);
        if(child<0) return false;
        const auto closeChild=qScopeGuard([&]{close(child);});
        if(fstat(child,&after)!=0 || !same(st,after,!folder)) return false;
        if(folder){
            const auto leaf=rel+'/';
            auto iter=out.expected.lowerBound(leaf);
            if(iter==out.expected.end() || !iter.key().startsWith(leaf)) return false;
            out.dirs.insert(rel,st);
            if(!scan(child,leaf,out)) return false;
        } else {
            if(!out.expected.contains(rel) || st.st_size<0 || (out.bytes+=st.st_size)>1024LL*1024*1024 ||
               digest(child,st.st_size)!=out.expected[rel] || fstat(child,&after)!=0 || !same(st,after,true)) return false;
            out.files.insert(rel,st);
        }
    }
}
inline bool removeEntry(int root,const QByteArray &relative,const struct stat &expected,bool directory){
    const auto cut=relative.lastIndexOf('/');
    const auto leaf=relative.mid(cut+1);
    const int parent=openChild(root,cut<0?QByteArray("."):relative.left(cut),true);
    if(parent<0) return false;
    const auto closeParent=qScopeGuard([&]{close(parent);});
    struct stat now{};
    const int fd=openChild(parent,leaf,directory);
    if(fd<0) return false;
    const auto closeEntry=qScopeGuard([&]{close(fd);});
    return fstat(fd,&now)==0 && same(expected,now,!directory) &&
        fstatat(parent,leaf.constData(),&now,AT_SYMLINK_NOFOLLOW)==0 && same(expected,now,!directory) &&
        unlinkat(parent,leaf.constData(),directory?AT_REMOVEDIR:0)==0;
}
inline bool prune(const QString &path,dev_t expectedDev,ino_t expectedInode){
    const QFileInfo p(path);
    const int holder=open(QFile::encodeName(p.absolutePath()).constData(),O_RDONLY|O_CLOEXEC|O_DIRECTORY|O_NOFOLLOW);
    if(holder<0) return false;
    const auto closeHolder=qScopeGuard([&]{close(holder);});
    const auto leaf=QFile::encodeName(p.fileName());
    const int root=openChild(holder,leaf,true);
    if(root<0) return false;
    const auto closeRoot=qScopeGuard([&]{close(root);});
    struct stat owned{};
    if(fstat(root,&owned)!=0 || owned.st_uid!=geteuid() || owned.st_dev!=expectedDev ||
       owned.st_ino!=expectedInode || (owned.st_mode&0022)) return false;
    const int inv=openChild(root,inventoryName,false);
    if(inv<0) return false;
    const auto closeInv=qScopeGuard([&]{close(inv);});
    struct stat st{};
    if(fstat(inv,&st)!=0 || !S_ISREG(st.st_mode) || st.st_uid!=geteuid() || st.st_nlink!=1 ||
       (st.st_mode&0022) || st.st_size<32 || st.st_size>2*1024*1024) return false;
    QFile source;
    if(!source.open(inv,QIODevice::ReadOnly,QFileDevice::DontCloseHandle)) return false;
    const auto raw=source.read(2*1024*1024+1);
    if(raw.size()!=st.st_size || !raw.startsWith("WitherCC.LinuxInventory.v1\n") || !raw.endsWith('\n')) return false;
    Snapshot all;
    static const QRegularExpression allowed(R"(\A[0-9a-f]{64} [A-Za-z0-9_@+(). /-]+\z)");
    auto rows=raw.split('\n'); rows.removeFirst(); rows.removeLast();
    if(rows.size()>9998) return false;
    for(const auto &row:rows){
        if(!allowed.match(QString::fromLatin1(row)).hasMatch()) return false;
        const auto relative=row.mid(65);
        if(relative==inventoryName || relative.endsWith(' ') || all.expected.contains(relative)) return false;
        for(const auto &part:relative.split('/'))
            if(part.isEmpty() || part.startsWith('.')) return false;
        all.expected.insert(relative,row.left(64));
    }
    if(!all.expected.contains("bin/Wither") || !all.expected.contains("WitherPortableLinux.version")) return false;
    all.expected.insert(inventoryName,QCryptographicHash::hash(raw,QCryptographicHash::Sha256).toHex());
    if(!scan(root,{},all) || all.files.size()!=all.expected.size()) return false;
    // No directory discovery or recursive deletion after preflight. Unknown or replaced entries stop cleanup.
    for(auto i=all.files.cbegin(); i!=all.files.cend(); ++i)
        if(!removeEntry(root,i.key(),i.value(),false)) return false;
    auto i=all.dirs.cend();
    while(i!=all.dirs.cbegin()){
        --i;
        if(!removeEntry(root,i.key(),i.value(),true)) return false;
    }
    return removeEntry(holder,leaf,owned,true);
}
#else
inline bool prune(const QString &,dev_t,ino_t){return false;}
#endif
}
#endif
