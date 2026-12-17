#include "launcherupdatestage.h"
#include "worldzip.h"
#include <QDirIterator>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QVersionNumber>
#ifdef Q_OS_WIN
#include <winver.h>
#endif

namespace LauncherUpdateStage {
struct FileReceipt {
    qint64 size=0;
    QByteArray sha256;
};
struct Prepared {
    explicit Prepared(const QString &parent)
        :folder(QDir(parent).filePath(QStringLiteral("WitherCC-stage-XXXXXX"))) {}
    mutable QTemporaryDir folder;
    QHash<QString,FileReceipt> files;
    QSet<QString> directories;
};

namespace {
constexpr int maxEntries=10000;
constexpr qint64 maxFile=192LL*1024*1024;
constexpr qint64 maxUnpacked=1024LL*1024*1024;

const QStringList required{
    QStringLiteral("bin/Wither.exe"),QStringLiteral("bin/qt.conf"),
    QStringLiteral("bin/Qt6Core.dll"),QStringLiteral("bin/Qt6Gui.dll"),QStringLiteral("bin/Qt6Network.dll"),
    QStringLiteral("bin/Qt6Qml.dll"),QStringLiteral("bin/Qt6Quick.dll"),QStringLiteral("bin/Qt6QuickControls2.dll"),
    QStringLiteral("plugins/platforms/qwindows.dll"),QStringLiteral("qml/QtQuick/qmldir"),
    QStringLiteral("qml/QtQuick/Controls/Basic/qmldir")
};

bool allowsWindows(const WorldZip::Entry &entry) {
    const auto parts=entry.path.split('/');
    const auto root=parts.front(),name=parts.back();
    const auto suffix=QFileInfo(name).suffix().toLower();
    if(root=="bin") {
        if(entry.directory) return parts.size()==1;
        return parts.size()==2 && (name=="Wither.exe" || name=="qt.conf" || suffix=="dll");
    }
    if(root=="plugins") return entry.directory || (parts.size()>=3 && suffix=="dll");
    if(root=="qml") return entry.directory || (parts.size()>=3 &&
        (name=="qmldir" || suffix=="dll" || suffix=="qml" || suffix=="qmltypes" ||
         suffix=="js" || suffix=="mjs" || suffix=="json"));
    if(root=="translations") return entry.directory ? parts.size()==1 : parts.size()==2 && suffix=="qm";
    if(root=="demo") return entry.directory ? parts.size()==1 :
        parts.size()==2 && (name=="instances.json" || name=="library-reference.json");
    return false;
}

const QStringList requiredLinux{
    "bin/Wither","bin/qt.conf","lib/libQt6Core.so.6","lib/libQt6Gui.so.6","lib/libQt6Network.so.6",
    "lib/libQt6Qml.so.6","lib/libQt6Quick.so.6","lib/libQt6QuickControls2.so.6",
    "plugins/platforms/libqxcb.so","qml/QtQuick/qmldir","qml/QtQuick/Controls/Basic/qmldir",
    "WitherPortableLinux.version"
};
bool allowsLinux(const WorldZip::Entry &entry) {
    const auto parts=entry.path.split('/');
    const auto root=parts.front(),name=parts.back();
    const auto suffix=QFileInfo(name).suffix();
    if(parts.size()==1)
        return entry.directory ? QStringList{"bin","lib","plugins","qml","translations","demo","licenses"}.contains(root) :
            root=="WitherPortableLinux.version" || root=="README-Linux.txt" || root=="WitherRuntimeInventory.sha256";
    if(root=="bin") return !entry.directory && parts.size()==2 && (name=="Wither" || name=="qt.conf");
    if(root=="lib") return !entry.directory && parts.size()==2 &&
        QRegularExpression(R"(\AlibQt6[A-Za-z0-9_]+[.]so[.]6\z)").match(name).hasMatch();
    if(root=="plugins") return entry.directory ? parts.size()==2 : parts.size()==3 && suffix=="so";
    if(root=="qml") return entry.directory || (parts.size()>=3 &&
        (name=="qmldir" || QStringList{"so","qml","qmltypes","js","mjs","json","png","svg","qsb","metainfo"}.contains(suffix)));
    if(root=="translations") return !entry.directory && parts.size()==2 && suffix=="qm";
    if(root=="licenses") return !entry.directory && parts.size()==2 && suffix=="txt";
    if(root=="demo") return !entry.directory && parts.size()==2 &&
        (name=="instances.json" || name=="library-reference.json");
    return false;
}
bool matchingLinuxElf(const QString &path,bool application) {
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly)) return false;
    const auto elf=f.read(64);
    if(elf.size()!=64 || elf.left(7)!=QByteArray("\x7f""ELF\x02\x01\x01",7) ||
       WorldZip::read16(elf,18)!=62 || WorldZip::read32(elf,20)!=1) return false;
    const auto type=WorldZip::read16(elf,16);
    return type==3 || (application && type==2);
}
bool copySignedArchive(QFile &source,QFile &destination,const LauncherUpdateTrust::Release &release,ContentTransfer &transfer) {
    if(source.size()!=release.bytes || release.bytes<128 || release.bytes>LauncherUpdateTrust::maxPackage ||
       release.sha256.size()!=32 || !destination.open(QIODevice::ReadWrite|QIODevice::NewOnly)) return false;
    QCryptographicHash sha(QCryptographicHash::Sha256);
    qint64 left=release.bytes;
    while(left>0 && !transfer.cancelled()) {
        const auto block=source.read(qMin<qint64>(left,128*1024));
        if(block.isEmpty() || destination.write(block)!=block.size()) return false;
        sha.addData(block);
        left-=block.size();
    }
    return !transfer.cancelled() && !left && source.atEnd() && destination.flush() && sha.result()==release.sha256;
}

bool matchingPe(const QString &path,quint16 machine,bool dll) {
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly)) return false;
    const auto dos=f.read(64);
    if(dos.size()!=64 || !dos.startsWith("MZ")) return false;
    const auto start=WorldZip::read32(dos,0x3c);
    if(start<64 || start>1024*1024 || !f.seek(start)) return false;
    const auto pe=f.read(26);
    if(pe.size()!=26 || pe.left(4)!=QByteArray("PE\0\0",4)) return false;
    const auto characteristics=WorldZip::read16(pe,22);
    return WorldZip::read16(pe,4)==machine && (characteristics&0x0002) &&
           bool(characteristics&0x2000)==dll && WorldZip::read16(pe,20)>=112 &&
           WorldZip::read16(pe,24)==0x020b; // Windows x64/ARM64 require PE32+.
}

bool matchingVersion(const QString &path,const QString &version) {
#ifdef Q_OS_WIN
    const auto expected=QVersionNumber::fromString(version);
    if(expected.segmentCount()!=3 || expected.toString()!=version) return false;
    const auto native=QDir::toNativeSeparators(path).toStdWString();
    DWORD reserved=0;
    const DWORD size=GetFileVersionInfoSizeW(native.c_str(),&reserved);
    if(!size || size>1024*1024) return false;
    QByteArray resource(size,Qt::Uninitialized);
    if(!GetFileVersionInfoW(native.c_str(),0,size,resource.data())) return false;
    void *p=nullptr;
    UINT bytes=0;
    if(!VerQueryValueW(resource.constData(),L"\\",&p,&bytes) || !p || bytes<sizeof(VS_FIXEDFILEINFO)) return false;
    const auto *meta=static_cast<const VS_FIXEDFILEINFO*>(p);
    if(meta->dwSignature!=0xfeef04bd || meta->dwFileType!=VFT_APP ||
       HIWORD(meta->dwFileVersionMS)!=expected.majorVersion() ||
       LOWORD(meta->dwFileVersionMS)!=expected.minorVersion() ||
       HIWORD(meta->dwFileVersionLS)!=expected.microVersion() || LOWORD(meta->dwFileVersionLS)!=0) return false;
    // This is the explicitly documented translation of the Wither Windows resource.
    const auto field=[&](const wchar_t *key) {
        void *value=nullptr;UINT length=0;
        if(!VerQueryValueW(resource.constData(),key,&value,&length) || !value || !length || length>128) return QString{};
        return QString::fromWCharArray(static_cast<const wchar_t*>(value),length-1);
    };
    return field(LR"(\StringFileInfo\040904b0\ProductName)")==QStringLiteral("Wither") &&
           field(LR"(\StringFileInfo\040904b0\OriginalFilename)")==QStringLiteral("Wither.exe");
#else
    Q_UNUSED(path);
    Q_UNUSED(version);
    return false;
#endif
}

bool qtPrefix(const QString &path,bool linuxRuntime) {
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly) || f.size()>128) return false;
    const auto config=f.readAll().replace("\r\n","\n").trimmed();
    return linuxRuntime ? config=="[Paths]\nPrefix=..\nLibraries=lib\nPlugins=plugins\nQmlImports=qml" :
        config=="[Paths]\nPrefix = ..";
}

void addDirs(QSet<QString> &dirs,QString p) {
    while(!p.isEmpty() && !dirs.contains(p)) {
        dirs.insert(p);
        const auto slash=p.lastIndexOf('/');
        if(slash<0) break;
        p.truncate(slash);
    }
}
}

bool supported(const QString &platform) {
#ifdef Q_OS_WIN
    return platform=="windows-x64" || platform=="windows-arm64";
#elif defined(Q_OS_LINUX) && defined(Q_PROCESSOR_X86_64)
    return platform=="linux-x64";
#else
    Q_UNUSED(platform);
    return false;
#endif
}

bool linuxRuntimeEntryAllowed(const QString &path,bool directory) {
    WorldZip::Entry entry;
    entry.path=path;
    entry.directory=directory;
    return allowsLinux(entry);
}
bool linuxRuntimeVersion(const QString &root,const QString &version) {
    const QFileInfo marker(QDir(root).filePath("WitherPortableLinux.version"));
    QFile f(marker.absoluteFilePath());
    return marker.isFile() && !PackFiles::redirected(marker) && f.open(QIODevice::ReadOnly) &&
        f.read(128)==QByteArray("WitherCC.LinuxPortable.v1\n")+version.toUtf8()+'\n' && f.atEnd();
}

QString runtimePath(const Prepared &stage) {
    return QDir(stage.folder.path()).filePath(QStringLiteral("runtime"));
}

void retainLinuxRollback(const Prepared &stage) { stage.folder.setAutoRemove(false); }

bool intact(const Prepared &stage) {
    const auto root=runtimePath(stage);
    if(!PackFiles::plainDirectoryTree(root) || stage.files.isEmpty()) return false;
    QSet<QString> files,dirs;
    QDirIterator scan(root,QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot,QDirIterator::Subdirectories);
    const QDir base(root);
    while(scan.hasNext()) {
        const auto path=scan.next();
        const auto key=base.relativeFilePath(path);
        const auto info=scan.fileInfo();
        if(PackFiles::redirected(info)) return false;
        if(info.isDir()) {
            if(!stage.directories.contains(key)) return false;
            dirs.insert(key);
        } else {
            const auto row=stage.files.constFind(key);
            if(row==stage.files.cend() || !info.isFile() || info.size()!=row->size) return false;
            QFile f(path);
            if(!f.open(QIODevice::ReadOnly)) return false;
            QCryptographicHash sha(QCryptographicHash::Sha256);
            if(!sha.addData(&f) || f.size()!=row->size || sha.result()!=row->sha256) return false;
            files.insert(key);
        }
    }
    return files.size()==stage.files.size() && dirs==stage.directories;
}

std::shared_ptr<const Prepared> prepare(const QUrl &selectedFile,const LauncherUpdateTrust::Release &release,
                                       const QString &platform,ContentTransfer &transfer,const QString &sameVolumeParent) {
    const auto parent=sameVolumeParent.isEmpty()?QDir::tempPath():sameVolumeParent;
    if(!supported(platform) || transfer.cancelled() || !PackFiles::plainDirectoryTree(parent)) return {};
    const auto raw=PackFiles::localSelection(selectedFile);
    if(!raw.endsWith(".zip",Qt::CaseInsensitive)) return {};
    const QFileInfo original(raw);
    if(!PackFiles::portableName(original.fileName()) || !PackFiles::plainDirectoryTree(original.absolutePath()) ||
       PackFiles::redirected(original) || !original.isFile()) return {};
    QFile source(original.absoluteFilePath());
    if(!source.open(QIODevice::ReadOnly)) return {};
    auto prepared=std::make_shared<Prepared>(parent);
    if(!prepared->folder.isValid() || !PackFiles::plainDirectoryTree(prepared->folder.path())) return {};
    const QDir privateRoot(prepared->folder.path());
    QFile archive(privateRoot.filePath("package.snapshot"));
    if(!copySignedArchive(source,archive,release,transfer)) return {};
    source.close();
    WorldZip::Layout layout;
    if(!WorldZip::inspect(archive,layout,transfer,false) || layout.entries.size()>maxEntries ||
       layout.payloadBytes<=0 || layout.payloadBytes>maxUnpacked) return {};
    const QStorageInfo targetDrive(privateRoot.path());
    if(targetDrive.isValid() && targetDrive.isReady() && targetDrive.bytesAvailable()<layout.payloadBytes) return {};
    const bool linuxRuntime=platform=="linux-x64";
    QSet<QString> contents;
    for(const auto &entry:layout.entries) {
        if(!(linuxRuntime ? allowsLinux(entry) : allowsWindows(entry)) || entry.size>maxFile) return {};
        if(!entry.directory && entry.size) contents.insert(entry.path);
    }
    for(const auto &path:(linuxRuntime?requiredLinux:required)) if(!contents.contains(path)) return {};
    if(!privateRoot.mkdir("runtime")) return {};
    const QDir runtime(runtimePath(*prepared));
    const quint16 machine=platform=="windows-x64"?0x8664:0xaa64;
    transfer.expected.store(layout.payloadBytes);
    qint64 written=0;
    for(const auto &entry:layout.entries) {
        if(transfer.cancelled()) return {};
        const auto path=runtime.filePath(entry.path);
        const auto dir=entry.directory?entry.path:entry.path.section('/',0,-2);
        addDirs(prepared->directories,dir);
        if(!dir.isEmpty() && (!runtime.mkpath(dir) || !PackFiles::plainDirectoryTree(runtime.filePath(dir)))) return {};
        if(entry.directory) continue;
        QFile file(path);
        if(!file.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return {};
        QCryptographicHash sha(QCryptographicHash::Sha256);
        if(!WorldZip::extractFile(archive,file,entry,transfer,written,&sha)) return {};
        file.close();
        prepared->files.insert(entry.path,{entry.size,sha.result()});
        const bool dll=entry.path.endsWith(".dll",Qt::CaseInsensitive);
        if(linuxRuntime) {
            const bool app=entry.path=="bin/Wither";
            if((app || entry.path.endsWith(".so") || entry.path.endsWith(".so.6")) && !matchingLinuxElf(path,app))
                return {};
            if(app && !QFile::setPermissions(path,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner))
                return {};
        } else if((dll || entry.path=="bin/Wither.exe") && !matchingPe(path,machine,dll)) return {};
    }
    if(written!=layout.payloadBytes ||
       !(linuxRuntime ? linuxRuntimeVersion(runtime.path(),release.version) :
                         matchingVersion(runtime.filePath("bin/Wither.exe"),release.version)) ||
       !qtPrefix(runtime.filePath("bin/qt.conf"),linuxRuntime) || transfer.cancelled() || !intact(*prepared)) return {};
    archive.close();
    if(!archive.remove()) return {};
    if(!transfer.beginCommit()) return {};
    return prepared;
}
}
