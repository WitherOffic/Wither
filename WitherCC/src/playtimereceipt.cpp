#include "playtimereceipt.h"
#include "packfiles.h"
#include <QSaveFile>
#ifdef Q_OS_WIN
#include <wincrypt.h>
#endif

namespace PlaytimeProof {
#ifdef Q_OS_WIN
namespace {
constexpr int limit=32768;
constexpr auto fileName="active-java-run.v1.bin";
bool ownerAndPack(const QString &pack,const QString &key,const QString &owner) {
    static const QRegularExpression account(QStringLiteral(R"(\A[0-9a-f]{32}\z)"));
    static const QRegularExpression provider(QStringLiteral(R"(\Amodrinth:[A-Za-z0-9]{1,24}\z)"));
    return PackFiles::isCanonicalId(pack) && owner!=QString(32,'0') && account.match(owner).hasMatch() &&
        (key=="local:"+QUuid(pack).toString(QUuid::Id128) || provider.match(key).hasMatch());
}
bool localRoot(const QString &root) {
    return root.size()>=3 && root.at(0).isLetter() && root.mid(1,2)==":/" &&
        PackFiles::plain(root) && QDir::cleanPath(root)==root && !PackFiles::redirected(QFileInfo(root)) &&
        PackFiles::plainDirectoryTree(root);
}
QByteArray protect(QByteArray bytes,const QString &root,bool write) {
    if(bytes.isEmpty() || bytes.size()>limit) return {};
    auto purpose=QByteArray("WitherCC:active-java-run:v1:")+root.toCaseFolded().toUtf8();
    auto blob=[](QByteArray &v){return DATA_BLOB{DWORD(v.size()),reinterpret_cast<BYTE *>(v.data())};};
    auto data=blob(bytes),salt=blob(purpose);
    DATA_BLOB output{};
    auto release=qScopeGuard([&]{
        SecureZeroMemory(bytes.data(),SIZE_T(bytes.size()));
        if(output.pbData) {SecureZeroMemory(output.pbData,output.cbData);LocalFree(output.pbData);}
    });
    const auto flags=DWORD(CRYPTPROTECT_UI_FORBIDDEN);
    const auto ok=write ? CryptProtectData(&data,L"Wither active Java",&salt,nullptr,nullptr,flags,&output)
                        : CryptUnprotectData(&data,nullptr,&salt,nullptr,nullptr,flags,&output);
    return ok && output.cbData && output.cbData<=limit ?
        QByteArray(reinterpret_cast<const char *>(output.pbData),output.cbData) : QByteArray{};
}
QByteArray readBounded(const QString &path,bool *absent=nullptr) {
    if(absent) *absent=false;
    const auto native=QDir::toNativeSeparators(path).toStdWString();
    const auto handle=CreateFileW(native.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(handle==INVALID_HANDLE_VALUE) {
        if(absent) *absent=GetLastError()==ERROR_FILE_NOT_FOUND;
        return {};
    }
    const auto release=qScopeGuard([&]{CloseHandle(handle);});
    BY_HANDLE_FILE_INFORMATION info{};
    if(!GetFileInformationByHandle(handle,&info) || info.nNumberOfLinks!=1 || info.nFileSizeHigh ||
       !info.nFileSizeLow || info.nFileSizeLow>limit || GetFileType(handle)!=FILE_TYPE_DISK ||
       info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) return {};
    QByteArray data(int(info.nFileSizeLow),0);
    DWORD actual=0;
    if(!ReadFile(handle,data.data(),DWORD(data.size()),&actual,nullptr) || actual!=DWORD(data.size())) return {};
    return data;
}
std::optional<quint64> decimal(const QJsonValue &v) {
    const auto s=v.toString();
    bool ok=false;
    const auto n=s.toULongLong(&ok,10);
    if(!ok || !n || s!=QString::number(n)) return {};
    return n;
}
}

bool saveReceipt(const QString &root,const QString &runId,const QString &pack,const QString &key,const QString &owner,
                 const ProcessWitness &launched) {
    if(!localRoot(root) || !PackFiles::isCanonicalId(runId) || !ownerAndPack(pack,key,owner) || !launched.alive()) return false;
    const auto &p=launched.fingerprint();
    // Reject local names that could make the versioned record unexpectedly large.
    if(!PackFiles::plain(p.image) || p.image.size()>4096 || !p.firstUptimeMs) return false;
    const auto target=QDir(root).filePath(fileName);
    bool absent=false;
    if(readBounded(target,&absent).isEmpty() && !absent) return false;
    const auto bytes=protect(QJsonDocument(QJsonObject{
        {"format",1},{"run",runId},{"pack",pack},{"key",key},{"owner",owner},
        {"pid",QString::number(p.pid)},{"creation",QString::number(p.creation100ns)},
        {"image",p.image},{"uptime",QString::number(p.firstUptimeMs)}
    }).toJson(QJsonDocument::Compact),root,true);
    if(bytes.isEmpty()) return false;
    QSaveFile next(target);
    next.setDirectWriteFallback(false);
    return next.open(QIODevice::WriteOnly) && next.write(bytes)==bytes.size() && launched.alive() && next.commit();
}

std::optional<RecoveredRun> recoverForOwner(const QString &root,const QString &owner,
                                            const std::function<QString(const QString &)> &lookup) {
    if(!localRoot(root) || !lookup) return {};
    auto bytes=protect(readBounded(QDir(root).filePath(fileName)),root,false);
    const auto value=QJsonDocument::fromJson(bytes).object();
    bytes.fill(0);
    if(value.size()!=9 || value["format"]!=1 || value["owner"]!=owner) return {};
    const auto pack=value["pack"].toString(),key=value["key"].toString();
    if(!ownerAndPack(pack,key,owner) || lookup(pack)!=key) return {};
    const auto run=value["run"].toString();
    const auto pid=decimal(value["pid"]),creation=decimal(value["creation"]),uptime=decimal(value["uptime"]);
    const auto image=value["image"].toString();
    if(!PackFiles::isCanonicalId(run) || !pid || *pid>0xffffffffu || !creation || !uptime ||
       image.isEmpty() || image.size()>4096 || !PackFiles::plain(image)) return {};
    auto process=ProcessWitness::recover(Fingerprint{quint32(*pid),*creation,image,*uptime});
    if(!process) return {};
    return RecoveredRun{run,pack,key,owner,std::move(process)};
}
#else
bool saveReceipt(const QString &,const QString &,const QString &,const QString &,const QString &,const ProcessWitness &) {return false;}
std::optional<RecoveredRun> recoverForOwner(const QString &,const QString &,const std::function<QString(const QString &)> &) {return {};}
#endif
std::optional<RecoveredRun> recoverReceipt(const QString &root,const QString &pack,const QString &key,const QString &owner) {
    return recoverForOwner(root,owner,[&](const QString &id){return id==pack?key:QString{};});
}
}
