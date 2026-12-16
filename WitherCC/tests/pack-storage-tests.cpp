#include "../src/packstorage.h"
#include <QCoreApplication>
#include <QTemporaryDir>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QTemporaryDir root;
    if(!root.isValid()) return 1;
    const auto write=[&](const QString &rel) {
        const auto path=root.filePath(rel);
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        if(!file.open(QIODevice::NewOnly|QIODevice::ReadWrite)||file.write("123")==-1||!file.flush()) return false;
        return file.setFileTime(QDateTime::currentDateTimeUtc().addDays(-3),QFileDevice::FileModificationTime);
    };
    if(!write("game/saves/test/level.dat") || !write("game/mods/test.jar") ||
       !write("game/screenshots/test.png") || !write("game/cache/forge.xml") ||
       !write("cache/forge.xml") || !write("cache/do-not-touch.xml")) return 2;
    bool partial=false;
    for(const auto &key:QStringList{"saves","mods","screenshots","cache"})
        if(PackStorage::measure(root.filePath("game/"+key),partial)!=3 || partial) return 3;
    if(!PackStorage::candidate(root.path(),"../game/cache/forge.xml").isEmpty() ||
       !PackStorage::candidate(root.path(),"do-not-touch.xml").isEmpty()) return 4;
#ifdef Q_OS_WIN
    auto good=PackStorage::candidate(root.path(),"forge.xml");
    if(good.isEmpty()) return 5;
    auto stale=good; stale["bytes"]=4;
    if(PackStorage::removeCandidate(root.path(),stale)) return 6;
    QFile held(root.filePath("cache/forge.xml"));
    if(!held.open(QIODevice::ReadOnly) || PackStorage::removeCandidate(root.path(),good)) return 7;
    held.close();
    if(!PackStorage::removeCandidate(root.path(),good) || QFile::exists(held.fileName())) return 8;
#endif
    for(const auto &p:QStringList{"game/saves/test/level.dat","game/mods/test.jar","game/screenshots/test.png",
                                "game/cache/forge.xml","cache/do-not-touch.xml"})
        if(!QFile::exists(root.filePath(p))) return 9;
    return 0;
}