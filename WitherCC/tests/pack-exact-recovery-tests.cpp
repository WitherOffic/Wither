#include "../src/packexactrecovery.h"
#include <QCoreApplication>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QTemporaryDir root(QDir::current().filePath("exact-modrinth-XXXXXX"));
    if(!root.isValid() || !QDir().mkpath(root.filePath("game/mods"))) return 1;
    const auto write=[&](const QString &relative,const QByteArray &v){
        QFile f(root.filePath(relative));
        return f.open(QIODevice::NewOnly|QIODevice::WriteOnly) && f.write(v)==v.size();
    };
    const auto read=[&](const QString &relative){
        QFile f(root.filePath(relative));
        return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
    };
    const auto digest=[](const QByteArray &v) {
        return QString::fromLatin1(QCryptographicHash::hash(v,QCryptographicHash::Sha512).toHex());
    };
    const auto exact=digest("clean"), unavailable=digest("other"), user=digest("saved");
    const auto pin=[](const QString &name,const QString &sha) {
        return QJsonObject{{"Path",name},{"Sha512",sha},{"Bytes",5}};
    };
    const auto notes=QJsonDocument(QJsonObject{{"Format",1},{"Provider","Modrinth"},
        {"Required",QJsonArray{pin("mods/clean.jar",exact),pin("mods/other.jar",unavailable),pin("mods/user.jar",user)}}});
    if(!write("import-pending.json",notes.toJson()) || !write("game/mods/user.jar","mine!")) return 2;
    const QUrl cdn("https://cdn.modrinth.com/data/injected/fixture.jar");
    const auto file=[](const QString &hash,const QUrl &uri,qint64 size=5) {
        return QJsonObject{{"hashes",QJsonObject{{"sha512",hash}}},{"url",uri.toString()},{"size",size}};
    };
    bool sawExpected=false;
    const auto lookup=[&](bool mismatch) {
        return [&,mismatch](const QStringList &requested,ContentTransfer &) {
            sawExpected=requested.contains(exact) && requested.contains(unavailable) && !requested.contains(user);
            return QJsonDocument(QJsonObject{
                {exact,QJsonObject{{"files",QJsonArray{file(mismatch?unavailable:exact,cdn)}}}},
                {unavailable,QJsonObject{{"files",QJsonArray{
                    file(unavailable,QUrl("https://unofficial.invalid/file.jar")),file(unavailable,cdn,10)}}}}
            });
        };
    };
    int fetched=0;
    const auto transport=[&](const QByteArray &body) {
        return [&,body](const QUrl &u,qint64 size,QIODevice &out,ContentTransfer &) {
            ++fetched;
            return u==cdn && size==body.size() && out.write(body)==body.size();
        };
    };
    ContentTransfer metadataMismatch;
    auto r=PackExactRecovery::download(root.path(),{},lookup(true),transport("clean"),metadataMismatch);
    if(!sawExpected || r.error.isEmpty() || fetched || QFileInfo::exists(root.filePath("game/mods/clean.jar"))) return 3;
    ContentTransfer bytesMismatch;
    r=PackExactRecovery::download(root.path(),{},lookup(false),transport("wrong"),bytesMismatch);
    if(r.error.isEmpty() || fetched!=1 || QFileInfo::exists(root.filePath("game/mods/clean.jar"))) return 4;
    ContentTransfer matching;
    r=PackExactRecovery::download(root.path(),{},lookup(false),transport("clean"),matching);
    if(!r.error.isEmpty() || r.added!=1 || r.remaining!=2 || fetched!=2 ||
       read("game/mods/clean.jar")!="clean" || read("game/mods/user.jar")!="mine!" ||
       QFileInfo::exists(root.filePath("game/mods/other.jar"))) return 5;
    return 0;
}