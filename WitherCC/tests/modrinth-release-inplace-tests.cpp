#include "packreleaseinplace.h"
#include "mrpackfiles.h"
#include <QCoreApplication>
#include <cstdio>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QTemporaryDir lab;
    if(!lab.isValid()) return 1;
    const auto partialStage=lab.filePath("partial");
    if(!QDir().mkpath(partialStage)) return 30;
    const QList<QUrl> mirrors{QUrl("https://cdn.modrinth.com/fixture.jar")};
    const QJsonObject downloadRow{{"Path","mods/fixture.jar"},{"Bytes",6},
        {"Sha512",QString::fromLatin1(QCryptographicHash::hash("abcdef",QCryptographicHash::Sha512).toHex())}};
    const auto downloaded=lab.filePath("published/mods/fixture.jar");
    ContentTransfer partial;
    partial.copied=100;
    const ContentDownload::Source interrupted=[](const QUrl &,qint64,QIODevice &sink,ContentTransfer &) {
        sink.write("abc",3);
        return false;
    };
    if(MrpackFiles::fetch(downloadRow,mirrors,partialStage,downloaded,interrupted,partial).isEmpty() ||
       partial.copied!=100 || partial.networkBytes!=3 || partial.downloading || partial.verifying ||
       QFileInfo::exists(downloaded) || !QDir(partialStage).entryList(QDir::Files|QDir::Hidden).isEmpty()) return 31;
    const ContentDownload::Source complete=[](const QUrl &,qint64,QIODevice &sink,ContentTransfer &) {
        return sink.write("abcdef",6)==6;
    };
    if(!MrpackFiles::fetch(downloadRow,mirrors,partialStage,downloaded,complete,partial).isEmpty() ||
       partial.copied!=106 || partial.networkBytes!=9 || partial.downloading || partial.verifying ||
       QFileInfo(downloaded).size()!=6) return 32;
    const auto root=lab.filePath("owned"), before=lab.filePath("before"), after=lab.filePath("after");
    const QString id="3d958fb4-38c0-4b89-bcac-692c95ded429";
    const bool named=app.arguments().contains("--named");
    if(!QDir().mkpath(root)) return 10;
    if(named && PackFiles::newInstancePath(root,id,QString::fromUtf8("Моя сборка")).isEmpty()) return 11;
    const auto current=PackFiles::ensureFolder(root,id,true);
    if(current.isEmpty()) return 12;
    const auto put=[](const QString &where,const QString &rel,const QByteArray &v){
        const auto target=QDir(where).filePath(rel);
        QFile f(target);
        return QDir().mkpath(QFileInfo(target).absolutePath()) && f.open(QIODevice::WriteOnly) &&
            f.write(v)==v.size() && f.flush();
    };
    const auto get=[](const QString &where,const QString &rel) {
        QFile f(QDir(where).filePath(rel));
        return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
    };
    const auto meta=[&](const QString &home){
        return put(home,"import-pending.json",R"({"Format":1,"Provider":"Modrinth","Version":"fixture","Required":[]})") &&
               put(home,"import-verified.json",R"({"Format":1,"Files":{}})");
    };
    if(!put(before,"game/mods/old.jar","old") || !put(before,"game/config/main.toml","upstream-1") ||
       !put(current,"game/mods/old.jar","old") || !put(current,"game/mods/local.jar","local") ||
       !put(current,"game/config/main.toml","my-config") || !put(current,"game/saves/World/level.dat","my-world") ||
       !put(current,"game/options.txt","my-options") || !put(after,"game/mods/new.jar","new") ||
       !put(after,"game/config/main.toml","upstream-2") || !put(after,"game/config/extra.toml","new-config") ||
       !meta(before) || !meta(after) || !meta(current)) return 2;
    const QJsonObject old{{"Project","project"},{"Version","old"},{"Sha512",QString(128,'a')}};
    const QJsonObject next{{"Project","project"},{"Version","next"},{"Sha512",QString(128,'b')}};
    ContentTransfer reject;
    if(!put(current,"game/mods/new.jar","local-conflict")) return 21;
    const auto conflict=PackReleaseInPlace::merge(root,id,before,after,"loader2",reject);
    if(conflict.error.isEmpty() || get(current,"game/mods/new.jar")!="local-conflict" ||
       !QFile::remove(QDir(current).filePath("game/mods/new.jar"))) return 22;
    ContentTransfer stop;stop.cancel();
    if(PackReleaseInPlace::merge(root,id,before,after,"loader2",stop).error.isEmpty()) return 23;
    const auto staged=[&](ContentTransfer &meter) {
        auto prepared=PackReleaseInPlace::merge(root,id,before,after,"loader2",meter);
        if(!prepared.error.isEmpty()) std::fprintf(stderr,"merge: %s\n",qUtf8Printable(prepared.error));
        return prepared;
    };
    ContentTransfer restore;
    const auto plan=staged(restore);
    if(!plan.stage || PackReleaseInPlace::commit(root,id,old,next,plan,restore,[]{return false;}).isEmpty() ||
       get(current,"game/mods/old.jar")!="old" || QFileInfo::exists(QDir(current).filePath("game/mods/new.jar")) ||
       get(current,"game/saves/World/level.dat")!="my-world") return 3;
    ContentTransfer apply;
    const auto ready=staged(apply);
    if(!ready.stage || !PackReleaseInPlace::commit(root,id,old,next,ready,apply,[]{return true;}).isEmpty() ||
       get(current,"game/mods/new.jar")!="new" || get(current,"game/mods/local.jar")!="local" ||
       get(current,"game/saves/World/level.dat")!="my-world" || get(current,"game/config/main.toml")!="my-config" ||
       get(current,"game/config/extra.toml")!="new-config" || get(current,"game/options.txt")!="my-options" ||
       QFileInfo::exists(QDir(current).filePath("game/mods/old.jar")) ||
       QFileInfo::exists(PackReleaseInPlace::transaction(root,id))) return 4;
    const auto retained=QDir(PackReleaseInPlace::instances(root)).entryList({".withercc-release-backup-*"},
        QDir::Dirs|QDir::Hidden|QDir::NoDotAndDotDot);
    if(retained.size()!=2) return 5;
    bool oldSaved=false;
    for(const auto &candidate:retained) {
        const auto saved=QDir(PackReleaseInPlace::instances(root)).filePath(candidate+"/original");
        if(get(saved,"game/mods/old.jar")=="old" && get(saved,"game/saves/World/level.dat")=="my-world") oldSaved=true;
    }
    if(!oldSaved) return 6;
    // Restart recovery with disk arrangement from each durable boundary.
    for(int state=0;state<4;++state) {
        const auto caseRoot=lab.filePath("restart-"+QString::number(state));
        if(!QDir().mkpath(caseRoot)) return 13;
        if(named && PackFiles::newInstancePath(caseRoot,id,QString::fromUtf8("Моя сборка")).isEmpty()) return 14;
        const auto slot=PackReleaseInPlace::slot(caseRoot,id);
        if(slot.isEmpty()) return 15;
        const auto tx=PackReleaseInPlace::transaction(caseRoot,id);
        const QString marker="42dce89c-3032-4abd-96c8-9852910cc065";
        if(!QDir().mkpath(tx) || !PackReleaseInPlace::write(QDir(tx).filePath("transaction.json"),
                {{"Id",id},{"Nonce",marker},{"Old",old},{"New",next}}) ||
           !put(state==0?slot:QDir(tx).filePath("original"),"game/saves/test","old world")) return 7;
        if(named && !PackFiles::bindInstanceOwner(state==0?slot:QDir(tx).filePath("original"),id)) return 16;
        if(state>=2 && (!put(slot,"game/saves/test","copied world") ||
            !PackReleaseInPlace::write(QDir(slot).filePath(".withercc-release-ready.json"),{{"Nonce",marker}}))) return 8;
        if(named && state>=2 && !PackFiles::bindInstanceOwner(slot,id)) return 17;
        if(!PackReleaseInPlace::recover(caseRoot,id,state==3?next:old) ||
           get(slot,"game/saves/test")!=(state==3?"copied world":"old world") ||
           QFileInfo::exists(tx) || !PackReleaseInPlace::recover(caseRoot,id,state==3?next:old)) return 9;
    }
    std::puts("PASS restart recovery: before swap, old moved, uncommitted new, committed new");
    std::puts("PASS in-place Modrinth: mod refresh, unchanged ID, worlds, settings, extra mods, conflicts, cancellation, rollback, backup");
    return 0;
}
