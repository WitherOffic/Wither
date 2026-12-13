#include "fabricprofile.h"
#include "packfiles.h"
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace FabricProfile {
namespace {
constexpr qint64 MiB=1024*1024;
bool sha256(const QByteArray &v) {
    if(v.size()!=64) return false;
    return std::all_of(v.begin(),v.end(),[](char c){return (c>='0'&&c<='9') || (c>='a'&&c<='f');});
}
QString mavenPath(const QString &coord) {
    const auto parts=coord.split(':');
    if(parts.size()!=3 || !safeVersion(parts[1]) || !safeVersion(parts[2])) return {};
    static const QRegularExpression group(QStringLiteral(R"(\A[A-Za-z0-9_]+(?:\.[A-Za-z0-9_]+)*\z)"));
    if(parts[0].size()>100 || !group.match(parts[0]).hasMatch()) return {};
    auto prefix=parts[0];prefix.replace('.','/');
    return prefix+"/"+parts[1]+"/"+parts[2]+"/"+parts[1]+"-"+parts[2]+".jar";
}
QByteArray markerData(const Profile &p) {
    return QJsonDocument(QJsonObject{{"game",p.version},{"loader",p.loader},{"id",p.id}}).toJson(QJsonDocument::Compact);
}
bool writeNew(const QString &path,const QByteArray &data) {
    QFile f(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && !QFileInfo::exists(path) &&
           f.open(QIODevice::WriteOnly|QIODevice::NewOnly) && f.write(data)==data.size() && f.flush();
}
}

QString Profile::familyName() const { return family==Family::Quilt ? QStringLiteral("Quilt") : QStringLiteral("Fabric"); }
QString Profile::markerName() const {
    return "wither-"+familyName().toLower()+(side==Side::Server?"-server.json":".json");
}
QStringList Profile::serverArguments() const {
    if(side!=Side::Server) return {};
    QStringList paths;
    for(const auto &lib:libraries) paths<<lib.path;
    auto args=jvm;
    args<<(family==Family::Quilt?"-Dloader.gameJarPath=server.jar":"-Dfabric.gameJarPath=server.jar")
        <<"-cp"<<paths.join(QDir::listSeparator())<<mainClass<<"nogui";
    return args;
}
bool safeVersion(const QString &v) {
    static const QRegularExpression id(QStringLiteral(R"(\A[A-Za-z0-9][A-Za-z0-9_+.-]{0,63}\z)"));
    return id.match(v).hasMatch() && !v.contains("..") && !v.endsWith('.');
}
bool officialUrl(const QUrl &u) {
    return u.isValid() && u.scheme()=="https" && u.port(443)==443 && !u.authority().contains('@') &&
        !u.hasQuery() && !u.hasFragment() &&
        (u.host()=="meta.fabricmc.net" || u.host()=="maven.fabricmc.net" ||
         (u.host()=="meta.quiltmc.org" && u.path().startsWith("/v3/versions/loader/")) ||
         (u.host()=="maven.quiltmc.org" && u.path().startsWith("/repository/release/")));
}
std::optional<Profile> resolve(const QString &version,const QString &loader,const Document &doc,
                               ContentTransfer &task,QString &error,Side side,Family family) {
    const bool quilt=family==Family::Quilt;
    const auto title=quilt?QStringLiteral("Quilt"):QStringLiteral("Fabric");
    const auto fail=[&](const QString &why){error=why;return std::optional<Profile>{};};
    if(!doc || !safeVersion(version) || !safeVersion(loader) || task.cancelled())
        return fail(QStringLiteral("Некорректный профиль %1.").arg(title));
    auto url=QUrl(quilt?"https://meta.quiltmc.org":"https://meta.fabricmc.net");
    const bool server=side==Side::Server;
    url.setPath(QString(quilt?"/v3/versions/loader/":"/v2/versions/loader/")+version+"/"+loader+(server?"/server/json":"/profile/json"));
    const auto bytes=doc(url,MiB,task);
    const auto data=QJsonDocument::fromJson(bytes).object();
    const auto id=title.toLower()+"-loader-"+loader+"-"+version;
    const auto main=data["mainClass"].toString();
    const QString prefix=quilt?"org.quiltmc":"net.fabricmc";
    const QString knot=QStringLiteral(".launch.knot.Knot")+(server?"Server":"Client");
    const bool supportedMain=main==prefix+".loader.impl"+knot || (!quilt && main==prefix+".loader"+knot);
    if(bytes.size()>MiB || data["id"]!=id || data["inheritsFrom"]!=version || !supportedMain)
        return fail(QStringLiteral("Официальный профиль %1 отсутствует или не соответствует сборке.").arg(title));
    Profile p{version,loader,id,main,{},{},side,family};
    const auto args=data["arguments"].toObject();
    const auto jvm=args["jvm"].toArray();
    const auto game=args["game"];
    const bool optionalJvm=quilt && server && args["jvm"].isUndefined();
    if(!game.isArray() || !game.toArray().isEmpty() || (!optionalJvm && !args["jvm"].isArray()) || jvm.size()>8)
        return fail(QStringLiteral("Профиль %1 содержит неподдерживаемые параметры запуска.").arg(title));
    const QSet<QString> supported{"-XX:+UnlockDiagnosticVMOptions","-XX:-UseBASE64Intrinsics",
        "-DFabricMcEmu= net.minecraft.client.main.Main "};
    for(const auto &item:jvm) {
        const auto text=item.toString();
        if(!supported.contains(text) || p.jvm.contains(text) || ((server || quilt) && text.startsWith("-DFabricMcEmu=")))
            return fail(QStringLiteral("Профиль %1 содержит неподдерживаемый параметр Java.").arg(title));
        p.jvm.append(text);
    }
    const auto libs=data["libraries"].toArray();
    if(!data["libraries"].isArray() || libs.isEmpty() || libs.size()>64)
        return fail(QStringLiteral("Некорректный список библиотек %1.").arg(title));
    QSet<QString> seen;
    bool loaderItem=false,intermediary=false,hashed=false;
    for(const auto &item:libs) {
        if(task.cancelled()) return fail(QStringLiteral("Подготовка %1 отменена.").arg(title));
        const auto o=item.toObject();
        const auto coordinate=o["name"].toString();
        const auto path=mavenPath(coordinate);
        const bool fromQuilt=o["url"]=="https://maven.quiltmc.org/repository/release/";
        const bool fromFabric=o["url"]=="https://maven.fabricmc.net/";
        if(path.isEmpty() || seen.contains(path.toCaseFolded()) ||
           (!quilt && !fromFabric) || (quilt && (coordinate.startsWith("org.quiltmc:") ? !fromQuilt : !fromFabric)))
            return fail(QStringLiteral("Несовместимый источник или повтор библиотеки %1.").arg(title));
        seen.insert(path.toCaseFolded());
        const auto size=o["size"].toInteger(-1);
        auto digest=o["sha256"].toString().toLatin1().toLower();
        auto artifact=QUrl(fromQuilt?"https://maven.quiltmc.org":"https://maven.fabricmc.net");
        artifact.setPath((fromQuilt?"/repository/release/":"/")+path);
        if(digest.isEmpty()){
            auto checksum=artifact;checksum.setPath(artifact.path()+".sha256");
            digest=doc(checksum,1024,task).trimmed().toLower();
        }
        if(!sha256(digest) || (o.contains("size") && (size<=0 || size>16*MiB)))
            return fail(QStringLiteral("Не найдена действительная контрольная сумма SHA-256 библиотеки %1.").arg(title));
        loaderItem|=coordinate==(quilt?"org.quiltmc:quilt-loader:":"net.fabricmc:fabric-loader:")+loader;
        hashed|=coordinate=="org.quiltmc:hashed:"+version;
        intermediary|=coordinate=="net.fabricmc:intermediary:"+version;
        p.libraries.append({"libraries/"+path,digest,size,artifact});
    }
    if(!loaderItem || !intermediary || (quilt && !hashed))
        return fail(QStringLiteral("Профиль %1 не содержит запрошенный загрузчик или маппинги.").arg(title));
    error.clear();
    return p;
}

bool install(const QString &stage,const Profile &profile,const Document &doc,ContentTransfer &task,QString &error) {
    qint64 total=0;
    for(const auto &lib:profile.libraries) {
        if(task.cancelled()) {error=QStringLiteral("Подготовка %1 отменена.").arg(profile.familyName());return false;}
        const auto cap=lib.size>0 ? lib.size : 16*MiB;
        const auto bytes=doc(lib.url,cap,task);
        total+=bytes.size();
        if(bytes.isEmpty() || bytes.size()>cap || (lib.size>=0 && bytes.size()!=lib.size) || total>128*MiB ||
           QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()!=lib.hash ||
           !writeNew(QDir(stage).filePath(lib.path),bytes)){
            error=QStringLiteral("Не удалось скачать или проверить библиотеку %1: %2.").arg(profile.familyName(),lib.path);return false;
        }
    }
    if(!writeNew(QDir(stage).filePath(profile.markerName()),markerData(profile))) {
        error=QStringLiteral("Не удалось сохранить профиль %1.").arg(profile.familyName());return false;
    }
    return true;
}

bool verify(const QString &root,const Profile &profile,ContentTransfer &task,QString &error) {
    const auto markerPath=QDir(root).filePath(profile.markerName());
    QFile file(markerPath);
    const auto expected=markerData(profile);
    if(!PackFiles::plainDirectoryTree(root) || PackFiles::redirected(QFileInfo(file)) ||
       !file.open(QIODevice::ReadOnly) || file.size()!=expected.size() || file.read(expected.size())!=expected){
        error=QStringLiteral("Локальная сборка %1 не совпадает с выбранным профилем.").arg(profile.familyName());return false;
    }
    for(const auto &lib:profile.libraries) {
        QFile jar(QDir(root).filePath(lib.path));
        const QFileInfo target(jar);
        if(task.cancelled() || !target.isFile() || !PackFiles::plainDirectoryTree(target.absolutePath()) ||
           PackFiles::redirected(target) || !jar.open(QIODevice::ReadOnly) || jar.size()<=0 || jar.size()>16*MiB ||
           (lib.size>=0 && jar.size()!=lib.size) ||
           QCryptographicHash::hash(jar.read(16*MiB+1),QCryptographicHash::Sha256).toHex()!=lib.hash) {
            error=QStringLiteral("Локальная библиотека %1 не прошла проверку: %2.").arg(profile.familyName(),lib.path);return false;
        }
    }
    return true;
}
}
