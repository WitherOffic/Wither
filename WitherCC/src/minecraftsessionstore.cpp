#include "minecraftsessionstore.h"
#include "packfiles.h"
#include <QLockFile>
#include <QSaveFile>

#ifdef Q_OS_WIN
#include <wincrypt.h>
#endif

namespace {
constexpr qint64 limit=65536;
const QString filename="microsoft-session.bin";
bool valid(const MinecraftSessionStore::Account &a) {
    static const QRegularExpression uuid(QStringLiteral(R"(\A[0-9a-f]{32}\z)"));
    if(!uuid.match(a.id).hasMatch() || a.id==QString(32,'0') ||
       a.refresh.isEmpty() || a.refresh.size()>16384) return false;
    for(const auto ch:a.refresh) if(ch<=32 || ch>=127) return false;
    return true;
}
#ifdef Q_OS_WIN
QByteArray dpapi(QByteArray bytes,bool protect) {
    if(bytes.isEmpty() || bytes.size()>limit) return {};
    QByteArray context("WitherCC desktop Microsoft session v1");
    auto blob=[](QByteArray &value){
        return DATA_BLOB{static_cast<DWORD>(value.size()),reinterpret_cast<BYTE *>(value.data())};
    };
    auto in=blob(bytes),salt=blob(context);
    DATA_BLOB out{};
    const auto flags=DWORD(CRYPTPROTECT_UI_FORBIDDEN);
    const auto ok=protect?CryptProtectData(&in,L"WitherCC Microsoft session",&salt,nullptr,nullptr,flags,&out):
        CryptUnprotectData(&in,nullptr,&salt,nullptr,nullptr,flags,&out);
    SecureZeroMemory(bytes.data(),static_cast<SIZE_T>(bytes.size()));
    const auto data=ok && out.cbData>0 && out.cbData<=limit?
        QByteArray(reinterpret_cast<const char *>(out.pbData),out.cbData):QByteArray{};
    if(out.pbData){SecureZeroMemory(out.pbData,out.cbData);LocalFree(out.pbData);}
    return data;
}
#else
QByteArray dpapi(QByteArray,bool){return {};}
#endif
}

MinecraftSessionStore::MinecraftSessionStore(QString root):root_(std::move(root)){}
bool MinecraftSessionStore::enabled() const {
#ifdef Q_OS_WIN
    return !root_.isEmpty() && QDir::isAbsolutePath(root_) && !root_.startsWith("//");
#else
    return false;
#endif
}
std::optional<MinecraftSessionStore::Account> MinecraftSessionStore::load(QString &error) const {
    error.clear();
    if(!enabled()) return {};
    const auto path=QDir(root_).filePath(filename);
    const QFileInfo info(path);
    if(!info.exists() && !PackFiles::redirected(info)) return {};
    QFile file(path);
    if(!PackFiles::plainDirectoryTree(root_) || !info.isFile() || PackFiles::redirected(info) ||
       info.size()<=0 || info.size()>limit || !file.open(QIODevice::ReadOnly)){
        error=QStringLiteral("Защищённое хранилище Microsoft недоступно.");return {};
    }
    const auto sealed=file.read(limit+1);
    auto plain=dpapi(sealed,false);
    const auto value=QJsonDocument::fromJson(plain).object();
    plain.fill('\0');
    Account record{value["profile"].toString(),value["refresh"].toString().toUtf8()};
    if(value["version"].toInt(-1)!=1 || !valid(record)) {
        error=QStringLiteral("Не удалось открыть сохранённый сеанс Microsoft.");return {};
    }
    return record;
}
bool MinecraftSessionStore::save(const Account &account,const Account *expected) const {
    if(!enabled() || !valid(account) || !PackFiles::plainDirectoryTree(root_)) return false;
    const auto path=QDir(root_).filePath(filename);
    const auto lockPath=path+".lock";
    QLockFile lock(lockPath);
    if(PackFiles::redirected(QFileInfo(lockPath)) || !lock.tryLock(0) ||
       PackFiles::redirected(QFileInfo(path))) return false;
    if(expected) {
        QString error;
        const auto current=load(error);
        if(!current || *current!=*expected) return false;
    }
    const auto bytes=dpapi(QJsonDocument(QJsonObject{{"version",1},{"profile",account.id},
        {"refresh",QString::fromLatin1(account.refresh)}}).toJson(QJsonDocument::Compact),true);
    if(bytes.isEmpty()) return false;
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && file.write(bytes)==bytes.size() && file.commit();
}
bool MinecraftSessionStore::clear() const {
    if(!enabled()) return true;
    const auto path=QDir(root_).filePath(filename);
    const QFileInfo info(path);
    if(!info.exists() && !PackFiles::redirected(info)) return true;
    if(!PackFiles::plainDirectoryTree(root_) || !info.isFile() || PackFiles::redirected(info)) return false;
    const auto lockPath=path+".lock";
    QLockFile lock(lockPath);
    return !PackFiles::redirected(QFileInfo(lockPath)) && lock.tryLock(0) &&
        !PackFiles::redirected(QFileInfo(path)) && (!QFileInfo::exists(path) || QFile::remove(path));
}
