#pragma once
#include "../src/witherscope.h"
#include "../src/localjava.h"
#include <QEvent>
#include <QDirIterator>
#include <QLockFile>
#include <QElapsedTimer>
#include <windows.h>

namespace RealPlaytimeCheck {
struct Match { DWORD pid; HWND hwnd=nullptr; };
inline BOOL CALLBACK window(HWND h,LPARAM data) {
    auto &match=*reinterpret_cast<Match *>(data);
    DWORD pid=0;GetWindowThreadProcessId(h,&pid);
    if(pid!=match.pid || !IsWindowVisible(h)) return TRUE;
    wchar_t title[128]{},type[64]{};
    if(GetWindowTextW(h,title,128)>0 && GetClassNameW(h,type,64)>0 &&
       QString::fromWCharArray(title).startsWith("Minecraft") && QString::fromWCharArray(type).startsWith("GLFW")) {
        match.hwnd=h;return FALSE;
    }
    return TRUE;
}
inline HWND gameWindow(qint64 pid) {
    if(pid<=0 || pid>0xffffffffLL) return nullptr;
    Match result{static_cast<DWORD>(pid)};
    EnumWindows(window,reinterpret_cast<LPARAM>(&result));
    return result.hwnd;
}
inline std::optional<QPair<qint64,qint64>> snapshot(const WitherHttp::Api &api,const QByteArray &token,const QString &key) {
    ContentTransfer task;
    const auto reply=api.read(WitherHttp::Read::Playtime,token,task);
    const auto total=reply.body["total_seconds"].toInteger(-1);
    const auto rows=reply.body["packs"];
    if(!reply.ok || total<0 || !rows.isArray()) return {};
    qint64 pack=0;
    for(const auto &row:rows.toArray()) {
        const auto item=row.toObject();
        if(item["pack_key"].toString().compare(key,Qt::CaseInsensitive)!=0) continue;
        const auto seconds=item["seconds"].toInteger(-1);
        if(seconds<0 || seconds>total) return {};
        pack=qMax(pack,seconds);
    }
    return QPair{total,pack};
}
inline bool copyOfficialTree(const QDir &source,const QDir &target) {
    // Read only the stock binaries/assets from the previous isolated local smoke.
    // The production launch plan will recheck the official manifest, libraries and game JAR.
    int files=0;qint64 bytes=0;
    for(const QString leaf:{"assets","libraries","versions"}) {
        const auto from=source.filePath(leaf);
        if(!PackFiles::plainDirectoryTree(from) || !QDir().mkpath(target.filePath(leaf))) return false;
        QDirIterator entries(from,QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System,QDirIterator::Subdirectories);
        const QDir base(from);
        while(entries.hasNext()) {
            entries.next();
            const auto info=entries.fileInfo();
            const auto relative=base.relativeFilePath(info.absoluteFilePath());
            if(PackFiles::redirected(info) || relative.startsWith("../") || QDir::isAbsolutePath(relative)) return false;
            const auto dst=target.filePath(leaf+'/'+relative);
            if(info.isDir()) {
                if(!QDir().mkpath(dst)) return false;
            } else {
                if(!info.isFile() || ++files>20000 || !PackFiles::plainDirectoryTree(info.absolutePath()) ||
                   info.size()<0 || (bytes+=info.size())>1024LL*1024*1024 ||
                   !QDir().mkpath(QFileInfo(dst).absolutePath()) || !QFile::copy(info.absoluteFilePath(),dst)) return false;
            }
        }
    }
    return true;
}
inline int run(QCoreApplication &app) {
    if(app.arguments().size()!=4 || app.arguments().at(2)!="Wither_101") return 51;
    const auto java=QDir::cleanPath(app.arguments().at(3));
    if(LocalJava::inspect(QUrl::fromLocalFile(java),17)["state"]!="match") {
        std::puts("An existing Java 17 runtime was not confirmed.");return 52;
    }
    const QDir proof(QDir::current().filePath("evidence/WpfRealPlaytime-138"));
    if(!PackFiles::plainDirectoryTree(proof.absolutePath()) || !proof.exists() ||
       QFileInfo::exists(proof.filePath("authorized-launch-attempt.txt"))) return 53;
    QTemporaryDir scratch;
    Library library;
    if(!scratch.isValid() || !library.setOwnedPath(scratch.filePath("library.json"))) return 54;
    const auto pack=library.addPreviewPack("Wither API QA", "1.20.1","Vanilla","","",false);
    if(pack.isEmpty()) return 55;
    qputenv("JAVA_HOME",java.toUtf8());
    // Keep host-level Java injection and private library content outside the clean QA instance.
    for(const char *v:{"JAVA_TOOL_OPTIONS","JDK_JAVA_OPTIONS","_JAVA_OPTIONS","CLASSPATH"}) qunsetenv(v);
    VanillaClientControl client(library,scratch.path());
    auto wait=[](const auto &done,int timeout) {
        QElapsedTimer clock;clock.start();
        while(!done() && clock.elapsed()<timeout) {
            QCoreApplication::processEvents(QEventLoop::AllEvents,20);
            QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
            QThread::msleep(25);
        }
        return done();
    };
    std::puts("Preparing one clean official Vanilla 1.20.1 client. No existing game profile will be touched.");std::fflush(stdout);
    const QDir previous(QDir::current().filePath("build/local-smoke-vanilla-1201/instances"));
    const auto previousPacks=previous.entryList(QDir::Dirs|QDir::NoDotAndDotDot);
    if(previousPacks.size()==1 && QFileInfo::exists(previous.filePath(previousPacks.first()+"/game/versions/1.20.1/1.20.1.jar"))) {
        const auto target=library.ensurePackFolder(pack);
        if(target.isEmpty() || !copyOfficialTree(QDir(previous.filePath(previousPacks.first()+"/game")),QDir(QDir(target).filePath("game")))) {
            std::puts("Clean game asset staging failed before using the production account.");return 56;
        }
    } else if(!client.start(pack) || !wait([&]{return !client.busy();},400000)) {
        std::fprintf(stderr,"Official game preparation failed: %s\n",qUtf8Printable(client.notice()));return 56;
    }
    if(!client.preparedFiles(pack)) {std::puts("No runnable clean game files.");return 56;}
    const auto scope=WitherScope::legacyRoot();
    const auto lockPath=QDir(scope).filePath(".wither-launcher-window.lock");
    if(!PackFiles::plainDirectoryTree(scope) || PackFiles::redirected(QFileInfo(lockPath))) return 57;
    QLockFile lock(lockPath);lock.setStaleLockTime(0);
    if(!lock.tryLock(0)) {std::puts("Installed account profile is in use, no game was launched.");return 58;}
    // Destroy the game before unlocking or destroying the normal-auth controller.
    MinecraftAuthController auth(nullptr,[](const QUrl &){return false;},{},scope);
    auth.restore();
    if(!wait([&]{return !auth.busy();},36000)) return 59;
    const auto identity=auth.launchIdentity();
    if(!identity || identity->name.compare(app.arguments().at(2),Qt::CaseInsensitive)!=0) return 60;
    const WitherHttp::Api api;
    ContentTransfer task;
    const auto session=api.exchange(identity->minecraftBearer,false,task);
    if(!session) return 61;
    const auto key=library.playtimeKey(pack);
    const auto before=snapshot(api,session->token,key);
    if(!before || before->second!=0) return 62;
    std::printf("Wither production baseline: total %lld s, this unique QA pack %lld s.\n",before->first,before->second);std::fflush(stdout);
    client.setAuth(&auth);
    WitherGameSession tracking(api);
    PlaytimeBinding binding(client,auth,tracking,{
        [&]{const auto who=auth.launchIdentity();return who && who->id==identity->id;},
        [](const QString &){return false;}, // never publish the QA pack title
        [&](const QString &owner){return owner==identity->id?session:std::nullopt;},
        [](const QString &){}
    });
    bool ended=false,settled=false,ack=false;
    QObject::connect(&client,&VanillaClientControl::gameEnded,&app,[&]{ended=true;});
    QObject::connect(&tracking,&WitherGameSession::settled,&app,[&](const QString &owner,bool ok){
        settled=owner==identity->id;ack=ok;
    });
    QFile audit(proof.filePath("authorized-launch-attempt.txt"));
    if(!audit.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return 63;
    audit.write("One authorized real Java client launch attempt; do not retry an uncertain production start.\n");audit.close();
    if(!client.launch(pack) || !wait([&]{return client.liveGame() || ended;},36000) || !client.liveGame()) {
        std::fprintf(stderr,"Real Java process did not start: %s\n",qUtf8Printable(client.notice()));return 64;
    }
    const auto target=client.playtimeTarget();
    if(!target || target->key!=key || target->owner!=identity->id || !tracking.pending()) return 65;
    QElapsedTimer alive;alive.start();
    const auto hwnd=[&]{return gameWindow(target->pid);};
    if(!wait([&]{return hwnd() || ended;},70000) || ended || !hwnd()) {
        std::puts("Minecraft window did not appear; time verification not accepted.");
        if(const auto h=hwnd()) PostMessageW(h,WM_CLOSE,0,0);
        return 66;
    }
    std::puts("Actual Minecraft window matched the launcher-owned Java PID; waiting for normal game heartbeats.");std::fflush(stdout);
    const auto hold=wait([&]{return ended || alive.elapsed()>=72000;},75000);
    if(!hold || ended) {std::puts("The game exited before the controlled observation completed.");return 67;}
    const auto h=hwnd();
    if(!h || !PostMessageW(h,WM_CLOSE,0,0) ||
       !wait([&]{return ended && settled && !tracking.pending();},40000) || !ack) {
        std::puts("Clean game close and acknowledged Wither end were not both confirmed.");return 68;
    }
    const auto after=snapshot(api,session->token,key);
    if(!after || after->second<=0 || after->second>alive.elapsed()/1000+15 || after->first<before->first+after->second)
        return 69;
    std::printf("Production end acknowledged. This pack gained %lld s; account total: %lld -> %lld s. No world or server was opened.\n",
        after->second,before->first,after->first);
    return 0;
}
}
