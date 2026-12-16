#include "../src/serverpackwiz.h"
#include "../src/serverpackcreator.h"
#include <QCoreApplication>
#include <QTemporaryDir>
static bool put(const QDir &root,const QString &path,const QByteArray &bytes) {
    const auto dest=root.filePath(path);
    QFile f(dest);
    return QDir().mkpath(QFileInfo(dest).absolutePath()) && f.open(QIODevice::WriteOnly|QIODevice::Truncate) && f.write(bytes)==bytes.size();
}
static QByteArray sha(const QByteArray &bytes){return QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex();}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    QTemporaryDir tmp;if(!tmp.isValid())return 1;
    const QDir root(tmp.path());
    const QByteArray mod="test cfg";
    const QByteArray meta="filename = \"client.jar\"\nside = \"client\"\n";
    const auto index=[&](const QByteArray &path){
        const QByteArray ix="hash-format = \"sha256\"\n[[files]]\nfile = \""+path+"\"\nhash = \""+sha(mod)+
            "\"\n[[files]]\nfile = \"mods/client.pw.toml\"\nhash = \""+sha(meta)+"\"\nmetafile = true\n";
        return put(root,"index.toml",ix) && put(root,"pack.toml",
            "name = \"Fixture\"\npack-format = \"packwiz:1.1.0\"\n[index]\nfile = \"index.toml\"\nhash-format = \"sha256\"\nhash = \""+sha(ix)+
            "\"\n[versions]\nminecraft = \"1.20.1\"\nfabric = \"0.16.14\"\n");
    };
    if(!put(root,"config/test.txt",mod) || !put(root,"mods/client.pw.toml",meta) || !index("config/test.txt"))return 2;
    ContentTransfer task;
    for(const auto &vector:QList<QPair<QByteArray,quint32>>{
        {{},1540447798u},{"a",626045324u},{QByteArray("a\tb\nc\r d\ve"),2387042084u}}) {
        QBuffer buffer;buffer.setData(vector.first);
        if(!buffer.open(QIODevice::ReadOnly) || ServerPackwiz::murmur2(buffer,task)!=vector.second)return 11;
    }
    QByteArray cross(262150,Qt::Uninitialized);
    for(qsizetype i=0;i<cross.size();++i)cross[i]=char((i*31)&255);
    if(!ServerPackwiz::hashMatches(cross,"murmur2","4261463959",task) ||
       ServerPackwiz::hashMatches(cross,"murmur2","4261463958",task) ||
       ServerPackwiz::validDigest("murmur2","4294967296") ||
       ServerPackwiz::validDigest("murmur2","-1") ||
       ServerPackwiz::validDigest("murmur2","1.0"))return 12;
    const auto p=ServerPackwiz::inspect(root.filePath("pack.toml"),task);
    if(!p.error.isEmpty() || p.files.size()!=1 || p.files.first().path!="config/test.txt" ||
       p.game!="1.20.1" || p.loader!="fabric" || p.build!="0.16.14")return 3;
    if(!put(root,"mods/client.pw.toml","tampered") || ServerPackwiz::inspect(tmp.path(),task).error.isEmpty())return 4;
    if(!index("../test.txt") || ServerPackwiz::inspect(tmp.path(),task).error.isEmpty())return 5;
    if(ServerPackCreator::inspect(tmp.path()))return 6;
    if(!put(root,"start.sh","THIS MUST NEVER RUN") ||
       !put(root,"variables.txt","MINECRAFT_VERSION='1.20.1'\nMODLOADER=forge\nMODLOADER_VERSION=47.4.0\nJAVA_ARGS=ignored\n"))return 7;
    const auto creator=ServerPackCreator::inspect(tmp.path());
    if(!creator || !creator->error.isEmpty() || creator->loader!="Forge" || creator->build!="47.4.0")return 8;
    if(!put(root,"manifest.json",R"({"serverPackCreatorVersion":"1","files":[],"minecraftVersion":"1.20.2","modloader":"Forge","modloaderVersion":"47.4.0"})"))return 9;
    const auto mismatch=ServerPackCreator::inspect(tmp.path());
    if(!mismatch || mismatch->error.isEmpty())return 10;
    return 0;
}