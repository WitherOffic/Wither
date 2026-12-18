#pragma once
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QSaveFile>
#include <QLockFile>
#include <QSet>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QScopeGuard>
#include <QUuid>
#include <QUrl>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace PackFiles {
inline bool plain(const QString &s) {
    for(const QChar ch:s) if(ch.category()==QChar::Other_Control || ch.category()==QChar::Other_Format) return false;
    return true;
}
inline bool validManifestFields(const QString &name,const QString &game,const QString &loader,const QString &build) {
    const auto normalized=name.simplified();
    return !normalized.isEmpty() && normalized.size()<=84 && plain(name) &&
        !game.trimmed().isEmpty() && game.size()<=80 && plain(game) &&
        (loader=="Vanilla" || loader=="Forge" || loader=="Fabric" || loader=="Quilt" || loader=="NeoForge") &&
        build.size()<=120 && plain(build);
}
inline bool validSource(const QJsonObject &o) {
    static const QRegularExpression id(QStringLiteral("\\A[A-Za-z0-9]{1,24}\\z"));
    static const QRegularExpression hash(QStringLiteral("\\A[0-9a-fA-F]{128}\\z"));
    return id.match(o.value("Project").toString()).hasMatch() &&
        id.match(o.value("Version").toString()).hasMatch() &&
        hash.match(o.value("Sha512").toString()).hasMatch();
}
#ifdef Q_OS_WIN
// Keep Win32 paths consistent with Qt's extended-length file I/O.
inline std::wstring win32FilePath(const QString &path) {
    const auto slash=QDir::fromNativeSeparators(path);
    const auto native=QDir::toNativeSeparators(slash);
    if(native.size()<248) return native.toStdWString();
    if(QDir::cleanPath(slash)!=slash || !plain(slash)) return {};
    const bool unc=slash.startsWith("//");
    static const QRegularExpression drive(QStringLiteral("\\A[A-Za-z]:/"));
    if(!unc && !drive.match(slash).hasMatch()) return {};
    const auto parts=slash.mid(unc?2:3).split('/');
    if(unc && parts.size()<2) return {};
    for(const auto &part:parts)
        if(part.isEmpty() || part.endsWith('.') || part.endsWith(' ') ||
           part.contains(':') || part.contains('?') || part.contains('*')) return {};
    return (unc?QStringLiteral("\\\\?\\UNC\\")+native.mid(2):
                QStringLiteral("\\\\?\\")+native).toStdWString();
}
#endif
inline bool redirected(const QFileInfo &info) {
    if(info.isSymLink() || info.isJunction()) return true;
#ifdef Q_OS_WIN
    const auto native=win32FilePath(info.absoluteFilePath());
    if(native.empty()) return true;
    const auto attrs=GetFileAttributesW(native.c_str());
    return attrs!=INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    return false;
#endif
}
inline QJsonObject readManifest(const QString &path, QString &error) {
    const auto fail=[&](QString reason){error=std::move(reason); return QJsonObject{};};
    constexpr qint64 limit=16*1024;
    const QFileInfo info(path);
    QFile file(path);
    if(!info.isAbsolute() || !info.isFile() || redirected(info) || !file.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("Не удалось прочитать локальный манифест."));
    if(file.size()>limit) return fail(QStringLiteral("Манифест больше 16 КБ."));
    const auto bytes=file.read(limit+1);
    if(file.error()!=QFileDevice::NoError || bytes.size()>limit)
        return fail(QStringLiteral("Не удалось прочитать манифест целиком."));
    QJsonParseError err;
    const auto doc=QJsonDocument::fromJson(bytes,&err);
    if(err.error!=QJsonParseError::NoError || !doc.isObject())
        return fail(QStringLiteral("В файле нет корректного манифеста Wither."));
    const auto o=doc.object();
    const auto format=o.value("Format").toInt();
    const auto src=o.value("Source");
    if(!((format==1 && (src.isNull() || src.isUndefined())) || (format==2 && validSource(src.toObject()))))
        return fail(QStringLiteral("Эта версия или источник манифеста не поддерживается."));
    const auto rawName=o.value("Name").toString();
    const auto name=rawName.simplified();
    const auto game=o.value("Minecraft").toString();
    const auto loader=o.value("Loader").toString();
    const auto build=o.value("LoaderVersion").toString();
    if(!validManifestFields(rawName,game,loader,build))
        return fail(QStringLiteral("Проверь название, версию Minecraft и загрузчик в манифесте."));
    QJsonObject source;
    if(format==2) for(const auto *key:{"Project","Version","Sha512"}) source.insert(key,src.toObject().value(key));
    return {{"name",name},{"game",game.trimmed()},{"loader",loader},{"build",loader=="Vanilla"?QString{}:build.trimmed()},
            {"source",source},{"fingerprint",QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex())}};
}
inline bool isCanonicalId(const QString &id) {
    const QUuid uuid(id);
    return !uuid.isNull() && uuid.toString(QUuid::WithoutBraces)==id;
}
inline bool plainDirectoryTree(const QString &path) {
    QFileInfo info(path);
    for (int depth=0;depth<128;++depth) {
        if(redirected(info) || !info.isDir()) return false;
        const QString parent=info.absolutePath();
        if(info.absoluteFilePath()==parent) return true;
        info.setFile(parent);
    }
    return false;
}
// Reject ambiguous picker URLs lexically, before asking the OS about any path.
inline QString localSelection(const QUrl &url) {
    if(!url.isLocalFile() || !url.authority().isEmpty() || url.hasQuery() || url.hasFragment()) return {};
    const auto path=QDir::fromNativeSeparators(url.toLocalFile());
    if(!plain(path) || path.startsWith("//") || path.contains('\\') || path.endsWith('/')) return {};
#ifdef Q_OS_WIN
    static const QRegularExpression drive(QStringLiteral("\\A[A-Za-z]:/"));
    if(!drive.match(path).hasMatch() || path.indexOf(':',2)>=0) return {};
#else
    if(!path.startsWith('/')) return {};
#endif
    if(QDir::cleanPath(path)!=path) return {};
    return path;
}
inline bool portableName(const QString &name) {
    if(name.isEmpty() || name.size()>200 || name.endsWith(' ') || name.endsWith('.') || !plain(name)) return false;
    for(const QChar c:name) if(QStringLiteral("<>:\"/\\|?*").contains(c)) return false;
    static const QRegularExpression reserved(QStringLiteral("\\A(CON|PRN|AUX|NUL|CONIN\\$|CONOUT\\$|COM[1-9¹²³]|LPT[1-9¹²³])\\z"),
                                              QRegularExpression::CaseInsensitiveOption);
    return !reserved.match(name.section('.',0,0).trimmed()).hasMatch();
}
inline QString suggestedManifestName(QString name) {
    for(auto &ch:name)
        if(!plain(QString(ch)) || QStringLiteral("<>:\"/\\|?*").contains(ch)) ch=QChar('_');
    while(name.endsWith(' ') || name.endsWith('.')) name.chop(1);
    return name.isEmpty()?QStringLiteral("modpack.with"):name+QStringLiteral(".with");
}
inline bool publishNewLocalFile(const QString &staged,const QString &target) {
#ifdef Q_OS_WIN
    const auto from=win32FilePath(staged);
    const auto to=win32FilePath(target);
    return !from.empty() && !to.empty() && MoveFileExW(from.c_str(),to.c_str(),0);
#else
    const auto from=QFile::encodeName(staged);
    const auto to=QFile::encodeName(target);
    return ::link(from.constData(),to.constData())==0;
#endif
}
inline QString writeManifest(const QUrl &file,const QJsonObject &manifest) {
    const auto invalid=QStringLiteral("Выбери локальный файл с расширением .with.");
    const auto path=localSelection(file);
    if(path.isEmpty()) return invalid;
    const QFileInfo target(path);
    const auto name=target.fileName();
    static const QRegularExpression reserved(QStringLiteral(
        "\\A(?:con|prn|aux|nul|com[0-9¹²³]|lpt[0-9¹²³])(?:\\.|\\z)"),QRegularExpression::CaseInsensitiveOption);
    if(!portableName(name) ||
       !name.endsWith(".with",Qt::CaseInsensitive) || name.size()<=5 ||
       suggestedManifestName(name.chopped(5))!=name.chopped(5)+".with" || reserved.match(name).hasMatch()) return invalid;
    const auto occupied=QStringLiteral("Файл уже существует. Выбери другое имя; старый файл не изменён.");
    const auto failed=QStringLiteral("Не удалось сохранить манифест в эту папку.");
    if(!plainDirectoryTree(target.absolutePath())) return failed;
    if(target.exists() || redirected(target)) return occupied;
    QString staged;
    const auto cleanup=qScopeGuard([&]{if(!staged.isEmpty()) QFile::remove(staged);});
    {
        QTemporaryFile stage(QDir(target.absolutePath()).filePath(".withercc-manifest-XXXXXX"));
        const auto bytes=QJsonDocument(manifest).toJson(QJsonDocument::Indented);
        if(bytes.size()>16*1024 || !stage.open() || stage.write(bytes)!=bytes.size() || !stage.flush()) return failed;
        staged=stage.fileName();
        stage.setAutoRemove(false);
    }
    if(publishNewLocalFile(staged,target.absoluteFilePath())) return {};
    const QFileInfo after(target.absoluteFilePath());
    return after.exists() || redirected(after) ? occupied : failed;
}
inline QString namedInstanceComponent(QString display) {
    display=display.normalized(QString::NormalizationForm_C).simplified();
    for(auto &ch:display)
        if(!plain(QString(ch)) || QStringLiteral("<>:\"/\\|?*").contains(ch)) ch=QChar('_');
    display=display.left(64);
    if(!display.isEmpty() && display.back().isHighSurrogate()) display.chop(1);
    while(display.endsWith('.') || display.endsWith(' ')) display.chop(1);
    if(display.isEmpty() || display.startsWith('.') || !portableName(display) || isCanonicalId(display.toLower()))
        display=QStringLiteral("Сборка ")+display;
    return portableName(display)?display:QStringLiteral("Сборка");
}
inline QString ownedInstanceMarker(const QString &path) {
    return QDir(path).filePath(".withercc-owner");
}
inline QByteArray instanceRecord(const QString &path) {
    const QFileInfo info(path);
    QFile file(path);
    if(redirected(info) || !info.isFile() || info.size()<=0 || info.size()>1024 || !file.open(QIODevice::ReadOnly)) return {};
    return file.read(1025);
}
inline bool bindInstanceOwner(const QString &path,const QString &id) {
    if(!isCanonicalId(id) || !plainDirectoryTree(path)) return false;
    const auto marker=ownedInstanceMarker(path);
    const QFileInfo before(marker);
    if(redirected(before)) return false;
    if(before.exists()) return instanceRecord(marker)==id.toLatin1();
    QFile out(marker);
    const auto bytes=id.toLatin1();
    return out.open(QIODevice::WriteOnly|QIODevice::NewOnly) && out.write(bytes)==bytes.size() && out.flush();
}
inline QString instancePath(const QString &root,const QString &id) {
    if(!isCanonicalId(id) || !QDir::isAbsolutePath(root) || !plainDirectoryTree(root)) return {};
    const auto base=QDir(root).filePath("instances");
    const QFileInfo dir(base);
    if(redirected(dir) || (dir.exists() && !plainDirectoryTree(base))) return {};
    const auto legacy=QDir(base).filePath(id);
    const QFileInfo old(legacy);
    if(redirected(old) || (old.exists() && !plainDirectoryTree(legacy))) return {};
    const auto registry=QDir(root).filePath(".withercc-instance-paths");
    const QFileInfo rd(registry);
    if(redirected(rd) || (rd.exists() && !plainDirectoryTree(registry))) return {};
    const auto record=QDir(registry).filePath(id);
    const QFileInfo info(record);
    if(redirected(info)) return {};
    if(!info.exists()) return legacy;
    const auto bytes=instanceRecord(record);
    const auto name=QString::fromUtf8(bytes);
    if(bytes.size()>1024 || name.toUtf8()!=bytes || !portableName(name) ||
       name.startsWith('.') || isCanonicalId(name.toLower()) || old.exists()) return {};
    const auto result=QDir(base).filePath(name);
    const QFileInfo slot(result);
    if(redirected(slot) || (slot.exists() && (!plainDirectoryTree(result) ||
       instanceRecord(ownedInstanceMarker(result))!=id.toLatin1()))) return {};
    return result;
}
inline QString newInstancePath(const QString &root,const QString &id,const QString &title) {
    if(!isCanonicalId(id) || !QDir::isAbsolutePath(root)) return {};
    if(!plainDirectoryTree(root)) {
        const QFileInfo target(root);
        if(redirected(target) || target.exists() || !plainDirectoryTree(target.absolutePath()) ||
           !QDir().mkdir(root) || !plainDirectoryTree(root)) return {};
    }
    const auto base=QDir(root).filePath("instances");
    const auto registry=QDir(root).filePath(".withercc-instance-paths");
    for(const auto &path:{base,registry})
        if(redirected(QFileInfo(path)) || !QDir().mkpath(path) || !plainDirectoryTree(path)) return {};
    const auto lockPath=QDir(registry).filePath("reserve.lock");
    if(redirected(QFileInfo(lockPath))) return {};
    QLockFile lock(lockPath);
    if(!lock.tryLock(0)) return {};
    const auto old=instancePath(root,id);
    if(old!=QDir(base).filePath(id) || QFileInfo::exists(old) || redirected(QFileInfo(old))) return {};
    const auto basename=namedInstanceComponent(title);
    QSet<QString> reserved;
    QDirIterator entries(registry,QDir::Files|QDir::System|QDir::Hidden|QDir::NoDotAndDotDot);
    while(entries.hasNext()) {
        entries.next();
        if(!isCanonicalId(entries.fileName())) continue;
        const auto bytes=instanceRecord(entries.filePath());
        const auto name=QString::fromUtf8(bytes);
        if(reserved.size()>20000 || !portableName(name) || name.toUtf8()!=bytes) return {};
        reserved.insert(name.toCaseFolded());
    }
    QString name;
    for(int n=1;n<10000;++n) {
        name=n==1?basename:basename+QStringLiteral(" (%1)").arg(n);
        const QFileInfo slot(QDir(base).filePath(name));
        if(!reserved.contains(name.toCaseFolded()) && !slot.exists() && !redirected(slot)) break;
        name.clear();
    }
    if(name.isEmpty()) return {};
    QSaveFile record(QDir(registry).filePath(id));
    record.setDirectWriteFallback(false);
    const auto bytes=name.toUtf8();
    if(!record.open(QIODevice::WriteOnly) || record.write(bytes)!=bytes.size() || !record.commit()) return {};
    return QDir(base).filePath(name);
}
inline void abandonInstanceReservation(const QString &root,const QString &id,const QString &target) {
    if(target.isEmpty() || !isCanonicalId(id) || !plainDirectoryTree(root)) return;
    const auto registry=QDir(root).filePath(".withercc-instance-paths");
    if(!plainDirectoryTree(registry)) return;
    const auto lockPath=QDir(registry).filePath("reserve.lock");
    if(redirected(QFileInfo(lockPath))) return;
    QLockFile lock(lockPath);
    if(!lock.tryLock(0)) return;
    const auto record=QDir(registry).filePath(id);
    const auto filename=QFileInfo(target).fileName();
    if(instanceRecord(record)!=filename.toUtf8() || instancePath(root,id)!=target) return;
    if(QFileInfo::exists(target)) {
        const auto entries=QDir(target).entryList(QDir::AllEntries|QDir::System|QDir::Hidden|QDir::NoDotAndDotDot);
        const auto marker=ownedInstanceMarker(target);
        if(entries!=QStringList{".withercc-owner"} || instanceRecord(marker)!=id.toLatin1() ||
           !QFile::remove(marker)) return;
        if(!QDir().rmdir(target)) { bindInstanceOwner(target,id); return; }
    }
    QFile::remove(record);
}
inline QString ensureFolder(const QString &root,const QString &id,bool create=true) {
    const auto path=instancePath(root,id);
    if(path.isEmpty()) return {};
    const QFileInfo before(path);
    if(redirected(before)) return {};
    if(!before.exists()) {
        if(!create || (!QDir().mkpath(path) && !QFileInfo(path).isDir())) return {};
        if(before.fileName()!=id && !bindInstanceOwner(path,id)) return {};
    }
    return instancePath(root,id)==path && plainDirectoryTree(path)?path:QString{};
}
}