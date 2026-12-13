#pragma once
// Disposable Windows setup and recovery entry points, never packaged.
#include <io.h>

namespace PortableOwnershipLab {
using namespace LauncherRollbackLab;
using UpdateWorkerLab::WindowsHandle;

inline QString checkedPath(const QString &path) {
    if(!QDir::isAbsolutePath(path) || QDir::cleanPath(path)!=path) return {};
    const QFileInfo f(path);
    static const QRegularExpression name(QStringLiteral(R"(\AWitherCC-rollback-lab-[A-Za-z0-9]{6}\z)"));
    const auto canonical=f.canonicalFilePath();
    if(!name.match(f.fileName()).hasMatch() || PackFiles::redirected(f) ||
       canonical.compare(path,Qt::CaseInsensitive)!=0 ||
       QDir(f.absolutePath()).canonicalPath().compare(QDir(QDir::tempPath()).canonicalPath(),Qt::CaseInsensitive)!=0)
        return {};
    return canonical;
}

inline HANDLE holdRoot(const QString &path) {
    if(checkedPath(path).isEmpty()) return INVALID_HANDLE_VALUE;
    return CreateFileW(QDir::toNativeSeparators(path).toStdWString().c_str(),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
}

inline QByteArray encode(const QJsonObject &o) {
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

inline QByteArray receipt(const QString &root,const QString &owner) {
    QJsonObject row{{"format",1},{"kind","wither-portable-lab"},{"owner",owner},
        {"root",root},{"rootId",UpdateWorkerLab::rootFileId(root)}};
    if(row.value("rootId").toString().isEmpty()) return {};
    row.insert("checksum",QString::fromLatin1(QCryptographicHash::hash(encode(row),QCryptographicHash::Sha256).toHex()));
    return encode(row);
}

// This is an ownership receipt, not a signature against arbitrary code running as this Windows user.
inline QString installedOwner(const QString &root) {
    const auto canonical=checkedPath(root);
    if(canonical.isEmpty()) return {};
    const auto p=QDir(root).filePath("portable-owner.json");
    const QFileInfo info(p);
    QFile file(p);
    if(!info.isFile() || PackFiles::redirected(info) || !file.open(QIODevice::ReadOnly)) return {};
    const auto bytes=file.read(4097);
    if(bytes.isEmpty() || bytes.size()>4096 || !file.atEnd()) return {};
    const auto owner=QJsonDocument::fromJson(bytes).object().value("owner").toString();
    if(!PackFiles::isCanonicalId(owner) || receipt(canonical,owner)!=bytes || !ownsRoot(root,owner)) return {};
    return owner;
}

inline bool writeReceipt(const QString &root,const QByteArray &bytes) {
    QFile f(QDir(root).filePath(".setup.pending"));
    if(bytes.isEmpty() || !f.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return false;
    if(f.write(bytes)!=bytes.size() || !f.flush() ||
       !FlushFileBuffers(reinterpret_cast<HANDLE>(_get_osfhandle(f.handle())))) return false;
    f.close();
    return MoveFileExW(QDir::toNativeSeparators(f.fileName()).toStdWString().c_str(),
        QDir::toNativeSeparators(QDir(root).filePath("portable-owner.json")).toStdWString().c_str(),
        MOVEFILE_WRITE_THROUGH);
}

inline bool newFile(const QString &path,const QByteArray &bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly|QIODevice::NewOnly) && file.write(bytes)==bytes.size() && file.flush();
}

// Setup never takes a destination. It owns a new OS-temp directory from creation.
inline int setup(const std::function<bool(const QDir &)> &putRuntime={}) {
    QTemporaryDir dir(QDir::temp().filePath("WitherCC-rollback-lab-XXXXXX"));
    if(!dir.isValid()) return 40;
    const auto canonical=checkedPath(QFileInfo(dir.path()).canonicalFilePath());
    if(canonical.isEmpty()) return 41;
    const QDir slot(canonical);
    const auto owner=QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto provision=[&] {
        return putRuntime?putRuntime(slot):(slot.mkpath("active/bin") &&
           QFile::copy(QCoreApplication::applicationFilePath(),slot.filePath("active/bin/Wither-owner-lab.exe")));
    };
    if(!provision() || !slot.mkpath("profile") ||
       !newFile(slot.filePath("profile/settings.ini"),"[Launcher]\nname=portable-fixture\n") ||
       !newFile(slot.filePath("lab-owner"),owner.toLatin1()) ||
       treeDigest(slot.filePath("active")).size()!=32 ||
       !writeReceipt(canonical,receipt(canonical,owner)) || installedOwner(canonical)!=owner)
        return 42;
    const auto output=encode({{"root",canonical}})+'\n';
    if(std::fwrite(output.data(),1,size_t(output.size()),stdout)!=size_t(output.size()) || std::fflush(stdout)!=0)
        return 43;
    dir.setAutoRemove(false);
    return 0;
}

inline int recoverOnly(const QString &root) {
    WindowsHandle pinned(holdRoot(root));
    const auto owner=pinned.valid()?installedOwner(root):QString{};
    const auto lockPath=QDir(root).filePath("worker-arm.lock");
    if(owner.isEmpty() || PackFiles::redirected(QFileInfo(lockPath))) return 100+int(Result::Conflict);
    QLockFile serialization(lockPath);
    serialization.setStaleLockTime(0);
    if(!serialization.tryLock(0)) return 100+int(Result::Busy);
    if(installedOwner(root)!=owner) return 100+int(Result::Conflict);
    return 100+int(recover(root,owner));
}

inline int activate(const QString &root,bool interruptAfterOldMove,
                    const UpdateWorkerLab::AfterPromotion &finish={}) {
    using namespace UpdateWorkerLab;
    WindowsHandle pinned(holdRoot(root));
    const auto owner=pinned.valid()?installedOwner(root):QString{};
    if(owner.isEmpty()) return int(Status::WrongRoot);
    return run(root,[&](const QString &selected,const QString &approvedOwner,const Plan &plan) {
        return finish?finish(selected,approvedOwner,plan):
            100+int(confirm(selected,approvedOwner,{plan.version,plan.nonce}));
    },[&](const QString &candidateOwner) {
        return candidateOwner==owner && installedOwner(root)==owner;
    },[&](Edge edge) {
        if(interruptAfterOldMove && edge==Edge::AfterOldMove) std::_Exit(77);
    });
}
}
