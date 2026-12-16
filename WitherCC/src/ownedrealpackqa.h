#pragma once
// Compile only into an explicitly marked, Windows-only QA launcher.
#include "library.h"
#include "vanillaclientcontrol.h"
#include "packfiles.h"
#include "forgeserverprep.h"
#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMimeData>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimer>
#include <windows.h>
#include <tlhelp32.h>

namespace OwnedRealPackQa {
inline QString digest(const QString &path,qint64 max) {
    const QFileInfo p(path);
    QFile file(path);
    QCryptographicHash sum(QCryptographicHash::Sha256);
    return p.isFile() && p.size()<=max && !PackFiles::redirected(p) &&
        PackFiles::plainDirectoryTree(p.absolutePath()) && file.open(QIODevice::ReadOnly) &&
        sum.addData(&file) ? QString::fromLatin1(sum.result().toHex()) : QString{};
}

inline bool seededCacheScope(const QString &root,const QString &nonce) {
    const auto entries=QDir(root).entryInfoList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System);
    const auto requested=qEnvironmentVariable("WITHER_QA_SEEDED_CACHE_RUN");
    if(requested.isEmpty()) return entries.isEmpty(); // Default Cold.
    if(requested!=nonce || entries.size()!=1 || entries.first().fileName()!="mojang-cache-v1" ||
       !entries.first().isDir() || PackFiles::redirected(entries.first())) return false;
    const auto cache=entries.first().absoluteFilePath();
    if(!PackFiles::plainDirectoryTree(cache)) return false;
    const auto shards=QDir(cache).entryInfoList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System);
    if(shards.size()>256) return false;
    static const QRegularExpression shardName(R"(\A[0-9a-f]{2}\z)"),
        blobName(R"(\A([0-9a-f]{40})-(0|[1-9][0-9]{0,9})\.blob\z)");
    constexpr qint64 shardLimit=64LL*1024*1024, globalLimit=4LL*1024*1024*1024;
    qint64 total=0;
    qsizetype count=0;
    for(const auto &shard:shards) {
        if(!shardName.match(shard.fileName()).hasMatch() || !shard.isDir() ||
           PackFiles::redirected(shard) || !PackFiles::plainDirectoryTree(shard.absoluteFilePath())) return false;
        qint64 bytes=0;
        qsizetype files=0;
        QDirIterator current(shard.absoluteFilePath(),QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System);
        while(current.hasNext()) {
            current.next();
            const auto entry=current.fileInfo();
            const auto match=blobName.match(entry.fileName());
            if(++files>1024 || ++count>60000 || !match.hasMatch() ||
               match.captured(1).left(2)!=shard.fileName() || !entry.isFile() || PackFiles::redirected(entry)) return false;
            bool ok=false;
            const auto size=match.captured(2).toLongLong(&ok);
            if(!ok || size!=entry.size() || size>shardLimit-bytes || size>globalLimit-total) return false;
            bytes+=size;total+=size;
            const auto target=QStringLiteral("\\\\?\\")+QDir::toNativeSeparators(entry.absoluteFilePath());
            const auto native=CreateFileW(target.toStdWString().c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ,
                         nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
            if(native==INVALID_HANDLE_VALUE) return false;
            BY_HANDLE_FILE_INFORMATION file{};
            wchar_t name[4096]{};
            const auto len=GetFinalPathNameByHandleW(native,name,4096,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
            const bool stable=len>0 && len<4096 &&
                     QString::fromWCharArray(name,qsizetype(len)).compare(target,Qt::CaseInsensitive)==0 &&
                     GetFileInformationByHandle(native,&file) && file.nNumberOfLinks==1 &&
                     !(file.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) &&
                     ((quint64(file.nFileSizeHigh)<<32)|file.nFileSizeLow)==quint64(size);
            CloseHandle(native);
            if(!stable) return false;
        }
    }
    // SHA-1 + size were verified by the explicitly selected helper before publish.
    // Ordinary launcher code will still verify any cache hit against official metadata.
    return count>0;
}
struct Scope { QString archive, archiveHash, adapterHash, proof, nonce, jcmd, jfr, dependencyChoice, localMod; bool importOnly=false, accessibilityTest=false, prepareOnly=false, layoutOnly=false; };
inline std::optional<Scope> validate(const QCommandLineParser &args) {
    if(qEnvironmentVariableIntValue("WITHER_OWNED_REAL_PACK_QA")!=1) return {};
    static const QStringList permitted{"owned-real-pack-qa","portable-data","qa-archive","qa-archive-sha256","qa-run-id","qa-proof","qa-import-only","qa-accessibility-test","qa-dependency-choice","qa-dependency-prepare","qa-dependency-layout","qa-local-mod-drop"};
    for(const auto &name:args.optionNames()) if(!permitted.contains(name)) return {};
    if(!args.positionalArguments().isEmpty()) return {};
    const auto root=QFileInfo(args.value("portable-data")).canonicalFilePath();
    const auto caseDir=QFileInfo(root).absolutePath(),workspace=QFileInfo(caseDir).absolutePath();
    const auto audit=QStringLiteral("D:/WitherDev/Audit/Wither-Java-Parity-Private/");
    const auto nonce=args.value("qa-run-id");
    static const QRegularExpression nonceRule(R"(\A[0-9a-f]{32}\z)"), sha(R"(\A[0-9a-fA-F]{64}\z)");
    if(!nonceRule.match(nonce).hasMatch() || !root.startsWith(audit,Qt::CaseInsensitive) ||
       QFileInfo(root).fileName()!="portable" || QFileInfo(caseDir).fileName()!="case-"+nonce ||
       !PackFiles::plainDirectoryTree(root) || !seededCacheScope(root,nonce)) return {};
    const QFileInfo mark(QDir(workspace).filePath("ALLOW-OWNED-REAL-PACK-QA.txt"));
    if(!mark.isFile() || PackFiles::redirected(mark)) return {};
    DWORD session=0;
    if(!ProcessIdToSessionId(GetCurrentProcessId(),&session) || session!=WTSGetActiveConsoleSessionId() || session==0) return {};
    const QFileInfo input(args.value("qa-archive"));
    const auto archive=input.canonicalFilePath(),claimed=args.value("qa-archive-sha256");
    if(archive.isEmpty() || PackFiles::redirected(input) || !sha.match(claimed).hasMatch() ||
       QFileInfo(archive).absolutePath()!=QDir(workspace).filePath("archives") ||
       (input.suffix().compare("zip",Qt::CaseInsensitive)!=0 && input.suffix().compare("mrpack",Qt::CaseInsensitive)!=0)) return {};
    const auto found=digest(archive,2LL*1024*1024*1024);
    if(found.compare(claimed,Qt::CaseInsensitive)!=0) return {};
    const bool importOnly=args.isSet("qa-import-only");
    const bool accessibilityTest=args.isSet("qa-accessibility-test");
    if(importOnly && accessibilityTest) return {};
    const auto choice=args.value("qa-dependency-choice");
    if(args.isSet("qa-dependency-choice") && (!importOnly || (choice!="approve" && choice!="skip"))) return {};
    const bool prepareOnly=args.isSet("qa-dependency-prepare");
    if(prepareOnly && (!importOnly || choice!="approve")) return {};
    const bool layoutOnly=args.isSet("qa-dependency-layout");
    if(layoutOnly && (!importOnly || choice!="skip" || prepareOnly)) return {};
    QString localMod;
    if(args.isSet("qa-local-mod-drop")) {
        const QFileInfo f(args.value("qa-local-mod-drop"));
        localMod=f.canonicalFilePath();
        if(!importOnly || !choice.isEmpty() || prepareOnly || layoutOnly ||
           localMod.isEmpty() || PackFiles::redirected(f) || f.size()<22 || f.size()>32LL*1024*1024 ||
           f.fileName()!="qa-extra-mod.jar" || QFileInfo(localMod).absolutePath()!=QDir(workspace).filePath("archives")) return {};
    }
    const auto proof=QDir(caseDir).filePath(prepareOnly?"prepare-only-proof.json":importOnly?"import-only-proof.json":
        accessibilityTest?"accessibility-proof.json":"proof.json");
    if(QDir::cleanPath(args.value("qa-proof"))!=proof || QFileInfo::exists(proof)) return {};
    const auto self=QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath();
    if(!self.startsWith(audit,Qt::CaseInsensitive)) return {};
    const auto selfHash=digest(self,512LL*1024*1024);
    const auto jcmd=QFileInfo(qEnvironmentVariable("WITHER_QA_JCMD_FILE"));
    const auto jcmdPin=qEnvironmentVariable("WITHER_QA_JCMD_SHA256");
    if(selfHash.isEmpty() || jcmd.fileName().compare("jcmd.exe",Qt::CaseInsensitive)!=0 ||
       !sha.match(jcmdPin).hasMatch() ||
       digest(jcmd.absoluteFilePath(),64*1024*1024).compare(jcmdPin,Qt::CaseInsensitive)!=0) return {};
    const auto jfr=QFileInfo(QDir(jcmd.absolutePath()).filePath("jfr.exe"));
    static const QString jfrPin="1a9657ad8c599aa7df52dd88ad82a4a8cc07c727248296f9933743b823b80de2";
    return Scope{archive,found,selfHash,proof,nonce,jcmd.canonicalFilePath(),
        digest(jfr.absoluteFilePath(),64*1024*1024)==jfrPin?jfr.canonicalFilePath():QString{},choice,localMod,importOnly,accessibilityTest,prepareOnly,layoutOnly};
}
inline DWORD ownedJava() {
    const auto snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snap==INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W e{};e.dwSize=sizeof(e);
    DWORD result=0;
    for(BOOL ok=Process32FirstW(snap,&e);ok;ok=Process32NextW(snap,&e)) {
        if(e.th32ParentProcessID!=GetCurrentProcessId()) continue;
        const auto cmd=QString::fromWCharArray(e.szExeFile).toLower();
        if(cmd!="java.exe" && cmd!="javaw.exe") continue;
        if(result) {result=0;break;}
        result=e.th32ProcessID;
    }
    CloseHandle(snap);
    return result;
}
inline QByteArray menuFrame(const QByteArray &stack,const QString &game,const QString &loader) {
    bool render=false;
    static const QRegularExpression neo(R"(\bat (?:[^ /\r\n]+/)?net\.minecraft\.client\.gui\.screens\.TitleScreen\.render\([^)]*\))");
    static const QRegularExpression forge(R"(\bat (?:[^ /\r\n]+/)?net\.minecraft\.client\.gui\.screens\.TitleScreen\.m_88315_\([^)]*\))");
    // Forge 40.3.9 MCP config 1.18.2-20220404.173914: eeb.a(Ldtm;IIF)V -> m_6305_.
    static const QRegularExpression forge118(R"(\bat (?:[^ /\r\n]+/)?net\.minecraft\.client\.gui\.screens\.TitleScreen\.m_6305_\([^)]*\))");
    static const QRegularExpression inter(R"(\bat (?:[^ /\r\n]+/)?net\.minecraft\.class_442\.method_25394\([^)]*\))");
    static const QRegularExpression stock120(R"(\bat euw\.a\(SourceFile:(23[89]|2[4-8][0-9]|29[0-5])\))");
    static const QRegularExpression stock121(R"(\bat fof\.a\(SourceFile:(22[4-9]|2[3-6][0-9]|27[0-3])\))");
    for(const auto &line:stack.split('\n')) {
        if(line.startsWith('"')) render=line.startsWith("\"Render thread\"");
        if(!render) continue;
        const auto text=QString::fromUtf8(line);
        if(neo.match(text).hasMatch() ||
           (loader=="Forge" && game=="1.20.1" && forge.match(text).hasMatch()) ||
           (loader=="Forge" && game=="1.18.2" && forge118.match(text).hasMatch()) ||
           ((loader=="Fabric" || loader=="Quilt") && inter.match(text).hasMatch()) ||
           (game=="1.20.1" && stock120.match(text).hasMatch()) ||
           (game=="1.21.1" && stock121.match(text).hasMatch())) return line.trimmed();
    }
    return {};
}


inline QByteArray menuSample(const QByteArray &capture,const QString &game,const QString &loader) {
    if(capture.size()>12*1024*1024) return {};
    bool event=false,render=false,stack=false;
    static const QRegularExpression frame(
        R"(^    ([A-Za-z0-9_$.]+)\.([A-Za-z0-9_$]+)\([A-Za-z0-9_$.]+, int, int, float\) line: ([0-9]{1,6})\s*$)");
    for(const auto &raw:capture.split('\n')) {
        auto row=raw;
        if(row.endsWith('\r')) row.chop(1);
        if(row=="jdk.ExecutionSample {" || row=="jdk.NativeMethodSample {") {
            event=true; render=false; stack=false; continue;
        }
        if(row=="}") { event=false; render=false; stack=false; continue; }
        if(!event) continue;
        if(row.startsWith("  sampledThread = ")) { render=row.startsWith("  sampledThread = \"Render thread\""); continue; }
        if(!render) continue;
        if(row=="  stackTrace = [") {stack=true;continue;}
        if(row=="  ]") {stack=false;continue;}
        if(!stack || !row.startsWith("    ")) continue;
        const auto m=frame.match(QString::fromUtf8(row));
        if(!m.hasMatch()) continue;
        const auto cls=m.captured(1),name=m.captured(2);
        const auto line=m.captured(3).toInt();
        const bool mapped=cls=="net.minecraft.client.gui.screens.TitleScreen" &&
            (name=="render" || (loader=="Forge" && ((game=="1.20.1" && name=="m_88315_") ||
                                               (game=="1.18.2" && name=="m_6305_"))));
        const bool intermediary=(loader=="Fabric" || loader=="Quilt") && cls=="net.minecraft.class_442" && name=="method_25394";
        const bool stock=name=="a" && ((game=="1.20.1" && cls=="euw" && line>=238 && line<=295) ||
            (game=="1.21.1" && cls=="fof" && line>=224 && line<=273));
        if(mapped || intermediary || stock) return QByteArray("jfr:")+row.trimmed();
    }
    return {};
}
inline int run(QGuiApplication &app,QQuickWindow *window,Library &library,VanillaClientControl &client,const Scope &qa) {
    auto *page=window?window->findChild<QObject *>("libraryPage"):nullptr;
    auto *form=window?window->findChild<QObject *>("packEntry"):nullptr;
    if(!page || !form || library.total()!=0 || library.fixtureMode() || library.readOnly() || ownedJava()) return 91;
    QJsonArray rows;
    QElapsedTimer clock;
    clock.start();
    qint64 last=-1,heartbeat=0;
    QString id,game,loader,build;
    QByteArray proof;
    DWORD pid=0;
    int plays=0;
    bool dropped=false,saved=false,closed=false;
    auto add=[&](QString type,QJsonObject data={}) {
        const auto elapsed=qMax(clock.elapsed(),last+1);
        last=elapsed;data["millis"]=elapsed;data["type"]=type;
        rows.append(data);
    };
    bool decidedDependency=false, dialogNarrowed=false, narrowLayoutVerified=false;
    bool modDropSent=false, localModVerified=false;
    QString otherPack;
    const auto writeImportProof=[&](const QString &format,bool prepared) {
        const auto trace=QJsonObject{{"schema",prepared?"wither-dependency-prepare-1":"wither-import-only-1"},{"run",qa.nonce},
            {"archiveSha256",qa.archiveHash},{"adapterSha256",qa.adapterHash},{"format",format},
            {"events",rows},{"playClicks",plays},{"javaObserved",ownedJava()!=0},{"dependencyChoice",decidedDependency?qa.dependencyChoice:QString{}},
            {"prepared",prepared},{"layoutVerified",narrowLayoutVerified},{"modDropVerified",localModVerified}};
        const auto bytes=QJsonDocument(trace).toJson(QJsonDocument::Compact);
        QSaveFile out(qa.proof);out.setDirectWriteFallback(false);
        if((!qa.localMod.isEmpty() && !localModVerified) || (qa.layoutOnly && !narrowLayoutVerified) || (!qa.dependencyChoice.isEmpty() && !decidedDependency) || plays || ownedJava() || client.liveGame() || QFileInfo::exists(qa.proof) ||
           !out.open(QIODevice::WriteOnly) || out.write(bytes)!=bytes.size() || !out.commit()) {app.exit(94);return;}
        app.exit(0);
    };
    QObject::connect(&library,&Library::sharedImportFinished,&app,[&](const QString &next,const QString &){
        if(!dropped || saved || next.isEmpty() || library.total()!=1) {app.exit(92);return;}
        const auto pack=library.previewPack(next);
        if(pack.value("pendingFiles").toInt() || !PackFiles::isCanonicalId(next)) {app.exit(92);return;}
        id=next;game=pack.value("game").toString();loader=pack.value("loader").toString();build=pack.value("build").toString();
        if(game.isEmpty() || loader.isEmpty()) {app.exit(92);return;}
        saved=true;add("catalog-committed",{{"pack",id},{"minecraft",game},{"loader",loader},{"build",build}});
        if(!qa.localMod.isEmpty()) {
            otherPack=library.createPackWithMemory("Untouched QA pack",game,loader,build,4096,false);
            if(otherPack.isEmpty()) {app.exit(107);return;}
            window->setProperty("currentPage",QStringLiteral("library"));
            QMetaObject::invokeMethod(page,"choosePack",Q_ARG(QString,id));
            return;
        }
        if(qa.importOnly) {
            if(!qa.prepareOnly) writeImportProof(pack.value("archiveFormat").toString(),false);
            return;
        }
        window->setProperty("currentPage",QStringLiteral("library"));
        QMetaObject::invokeMethod(page,"choosePack",Q_ARG(QString,id));
    });
    QObject::connect(&library,&Library::archiveInspected,&app,[&](const QUrl &,const QVariantMap &,const QString &){
        QTimer::singleShot(100,&app,[&]{
            const bool manual=form->property("rawArchive").toBool() ||
                (form->property("downloadsMrpack").toBool() && !form->property("droppedOfficialModrinth").toBool());
            if(form->property("visible").toBool() && manual &&
               !library.sharedImportBusy() && !saved) app.exit(93);
        });
    });
    auto finishMenu=[&](const QByteArray &frame) {
        if(!pid || pid!=ownedJava() || client.runningId()!=id) return;
        if(frame.isEmpty() || !proof.isEmpty()) return;
        proof=QCryptographicHash::hash(frame,QCryptographicHash::Sha256).toHex();
        add("main-menu-confirmed",{{"pack",id},{"javaPid",qint64(pid)},{"method","mapped-TitleScreen-render"},
                                  {"proofSha256",QString::fromLatin1(proof)}});
        heartbeat=clock.elapsed();
        struct Close {DWORD pid;int hits=0;};
        Close close{pid};
        EnumWindows([](HWND window,LPARAM data)->BOOL {
            auto &state=*reinterpret_cast<Close *>(data);
            DWORD owner=0;GetWindowThreadProcessId(window,&owner);
            if(owner==state.pid && IsWindowVisible(window) && PostMessageW(window,WM_CLOSE,0,0)) ++state.hits;
            return TRUE;
        },reinterpret_cast<LPARAM>(&close));
        if(!close.hits && client.liveGame()) client.stopForConfirmedUninstall();
    };
    QProcess sample;
    QObject::connect(&sample,&QProcess::finished,&app,[&](int code,QProcess::ExitStatus exit) {
        const auto stack=sample.readAllStandardOutput();
        if(!code && exit==QProcess::NormalExit && stack.size()<=2*1024*1024) finishMenu(menuFrame(stack,game,loader));
    });
    QProcess recorder, printer;
    QString recording;
    qint64 recordingReady=0, nextRecording=0, spawned=0;
    int recordings=0;
    bool useDefaultJfrPeriods=false;
    QObject::connect(&recorder,&QProcess::finished,&app,[&](int code,QProcess::ExitStatus exit) {
        const auto message=recorder.readAllStandardOutput()+recorder.readAllStandardError();
        // Pre-17 JVMs reject the newer per-event command-line overrides.
        // Fall back to the supported stock profile without weakening menu proof.
        const bool rejected=!useDefaultJfrPeriods && message.contains("Unknown argument") &&
            (message.contains("jdk.ExecutionSample#period") || message.contains("jdk.NativeMethodSample#period"));
        if(rejected) {useDefaultJfrPeriods=true;nextRecording=clock.elapsed();}
        if(rejected || code || exit!=QProcess::NormalExit) {
            recording.clear(); recordingReady=0;
        }
    });
    QObject::connect(&printer,&QProcess::finished,&app,[&](int code,QProcess::ExitStatus exit) {
        const auto json=printer.readAllStandardOutput();
        if(!recording.isEmpty() && PackFiles::plainDirectoryTree(QFileInfo(recording).absolutePath())) QFile::remove(recording);
        recording.clear(); recordingReady=0;
        if(!code && exit==QProcess::NormalExit) finishMenu(menuSample(json,game,loader));
    });
    QObject::connect(&printer,&QProcess::readyReadStandardOutput,&app,[&]{
        if(printer.bytesAvailable()>12*1024*1024) printer.kill();
    });
    // Keep failed-path breadcrumbs separate from the signed-by-observation proof schema.
    const auto failureRecord=[&](const QString &phase,const QString &message) {
        const auto place=QFileInfo(qa.proof).absolutePath();
        const auto file=QDir(place).filePath("qa-failure.json");
        if(QFileInfo::exists(file) || !PackFiles::plainDirectoryTree(place)) return;
        const QJsonObject data{{"schema","wither-failed-qa-1"},{"run",qa.nonce},
            {"phase",phase},{"reason",message.simplified().left(230)},{"events",rows}};
        const auto bytes=QJsonDocument(data).toJson(QJsonDocument::Compact);
        QSaveFile out(file);
        out.setDirectWriteFallback(false);
        if(out.open(QIODevice::WriteOnly) && out.write(bytes)==bytes.size()) out.commit();
    };

    QObject::connect(&library,&Library::dependencyConsentRequested,&app,
        [&](const QString &,const QString &,const QStringList &mods) {
            if(!qa.importOnly) {
                failureRecord("dependency-consent","Requires confirmation: "+mods.join(", "));
                app.exit(104); // never auto-approve or count the timeout/skip path
            }
        });

    QObject::connect(&library,&Library::contentImportFinished,&app,
        [&](const QString &target,int kind,bool ok,const QString &message) {
            if(qa.localMod.isEmpty()) return;
            if(!ok || !modDropSent || target!=id || kind!=1 || !PackFiles::isCanonicalId(otherPack)) {
                failureRecord("mod-drop",message);app.exit(108);return;
            }
            const auto leaf=QFileInfo(qa.localMod).fileName();
            const auto from=QDir(library.ensurePackFolder(id)).filePath("game/mods/"+leaf);
            const auto other=QDir(library.ensurePackFolder(otherPack)).filePath("game/mods/"+leaf);
            const auto expected=digest(qa.localMod,32LL*1024*1024);
            if(library.total()!=2 || expected.isEmpty() || digest(from,32LL*1024*1024)!=expected ||
               QFileInfo::exists(other)) {failureRecord("mod-drop","JAR bytes or pack scope mismatch");app.exit(108);return;}
            localModVerified=true;
            add("local-jar-scope-verified",{{"pack",id},{"otherUntouched",true}});
            writeImportProof(library.previewPack(id).value("archiveFormat").toString(),false);
        });
    QTimer tick;
    tick.setInterval(250);
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        if(clock.elapsed()>13*60*1000) {failureRecord("timeout","TitleScreen was not confirmed");app.exit(95);return;}
        if(!dropped) {
            if(!window->isExposed()) {
                if(clock.elapsed()>12000) {qWarning("Owned QA main window did not become visible");app.exit(89);}
                return;
            }
            window->setProperty("currentPage",QStringLiteral("library"));
            if(!page->property("archiveDropEnabled").toBool()) return;
            QMimeData mime;mime.setUrls({QUrl::fromLocalFile(qa.archive)});
            const QPoint position(window->width()/2,window->height()/2);
            QDragEnterEvent enter(position,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
            QCoreApplication::sendEvent(window,&enter);
            if(!enter.isAccepted()) {app.exit(96);return;}
            dropped=true;add("qt-library-real-drop");
            QDropEvent drop(position,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
            QCoreApplication::sendEvent(window,&drop);
            if(!drop.isAccepted()) app.exit(96);
            return;
        }
        if(!qa.dependencyChoice.isEmpty() && !decidedDependency) {
            auto *button=window->findChild<QObject *>(qa.dependencyChoice=="approve"?
                "ConfirmPackDependencies":"SkipPackDependencies");
            if(button && button->property("visible").toBool() && button->property("enabled").toBool()) {

                if(qa.layoutOnly && !narrowLayoutVerified) {
                    auto *dialog=window->findChild<QObject *>("PackDependencyConsent");
                    if(!dialog || !dialog->property("visible").toBool()) return;
                    auto *title=dialog->findChild<QObject *>("DependencyPackTitle");
                    auto *summary=dialog->findChild<QObject *>("DependencyMissingSummary");
                    auto *ids=dialog->findChild<QObject *>("DependencyModIds");
                    auto *heading=dialog->findChild<QObject *>("witherDialogHeading");
                    auto *approve=dialog->findChild<QObject *>("ConfirmPackDependencies");
                    auto *skip=dialog->findChild<QObject *>("SkipPackDependencies");
                    if(!dialogNarrowed) {
                        dialogNarrowed=true;
                        if(!dialog->setProperty("width",235)) {app.exit(106);return;}
                        return; // Give Qt Quick its next layout pass.
                    }
                    const auto readable=[](QObject *label) {
                        if(!label) return false;
                        const auto t=label->property("text").toString();
                        return !t.isEmpty() && !t.contains(QChar(0x2026)) && !t.contains("...") &&
                            !label->property("truncated").toBool() &&
                            label->property("contentWidth").toDouble()<=label->property("width").toDouble()+1;
                    };
                    auto *positive=approve?approve->findChild<QObject *>("witherPlainButtonCaption"):nullptr;
                    auto *negative=skip?skip->findChild<QObject *>("witherPlainButtonCaption"):nullptr;
                    if(!readable(title) || !readable(summary) || !readable(ids) || !readable(heading) ||
                       !readable(positive) || !readable(negative) ||
                       title->property("text").toString()!=dialog->property("pack").toString() ||
                       title->property("lineCount").toInt()<2 || summary->property("lineCount").toInt()<2 ||
                       positive->property("text").toString()!=approve->property("text").toString() ||
                       negative->property("text").toString()!=skip->property("text").toString()) {
                        failureRecord("layout","Dependency labels or buttons overflowed at 235 px");
                        app.exit(106);return;
                    }
                    narrowLayoutVerified=true;
                    add("dependency-text-wrap-verified",{{"dialogWidth",235},{"titleLines",title->property("lineCount").toInt()},
                                                        {"summaryLines",summary->property("lineCount").toInt()}});
                }
                decidedDependency=true;
                if(!QMetaObject::invokeMethod(button,"clicked")) {app.exit(103);return;}
            }
        }
        if(saved && qa.prepareOnly) {
            if(!client.busy() && client.preparedFiles(id)) {
                add("preparation-verified",{{"pack",id}});
                writeImportProof(library.previewPack(id).value("archiveFormat").toString(),true);
            } else if(!client.busy() && !client.preparationError(id).isEmpty()) {
                failureRecord("prepare-after-consent",client.preparationError(id));
                app.exit(105);
            }
            return; // never interact with the Play button
        }

        if(saved && !qa.localMod.isEmpty() && !modDropSent) {
            if(page->property("selectedKey").toString()!=id) return;
            QMimeData mime;
            mime.setUrls({QUrl::fromLocalFile(qa.localMod)});
            const QPoint position(window->width()/2,window->height()/2);
            QDragEnterEvent enter(position,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
            QCoreApplication::sendEvent(window,&enter);
            if(!enter.isAccepted()) {failureRecord("mod-drop","Library refused the local JAR");app.exit(107);return;}
            modDropSent=true;
            add("qt-library-local-jar-drop",{{"pack",id}});
            QDropEvent drop(position,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
            QCoreApplication::sendEvent(window,&drop);
            if(!drop.isAccepted()) {failureRecord("mod-drop","Library did not accept the drop");app.exit(107);}
            return;
        }
        if(!saved || qa.importOnly) return; // Import-only must never enter a Play path.
        if(!plays && (loader=="Forge" || loader=="NeoForge") &&
           !ForgeClientPrep::supported(game,build,loader)) {
            failureRecord("verified-recipe","No verified loader recipe: "+game+" "+loader+" "+build);
            app.exit(101);return;
        }
        if(plays && !pid && !client.busy() && !client.liveGame()) {
            const auto preparation=client.preparationError(id);
            const auto launch=client.launchError(id);
            if(!preparation.isEmpty() || !launch.isEmpty()) {
                failureRecord(preparation.isEmpty()?"launch":"prepare",preparation.isEmpty()?launch:preparation);
                app.exit(102);return;
            }
        }
        if(!plays) {
            if(form->property("visible").toBool()) return;
            auto *primary=window->findChild<QObject *>("clientPrimaryPackAction");
            if(!primary || !primary->property("visible").toBool() || !primary->property("enabled").toBool() ||
               page->property("selectedKey").toString()!=id || !page->property("offlineProfileReady").toBool()) return;
            ++plays;add("qt-primary-play-click",{{"pack",id}});
            if(!QMetaObject::invokeMethod(primary,"clicked")) app.exit(97);
            return;
        }
        if(!pid && client.liveGame() && client.runningId()==id) {
            pid=ownedJava();
            if(pid) { spawned=clock.elapsed();add("java-game-spawned",{{"pack",id},{"javaPid",qint64(pid)}}); }
        }
        if(pid && proof.isEmpty() && !client.liveGame()) {app.exit(98);return;}

        // A thread dump can repeatedly land on swap buffers. Independently
        // sample both Java and native frames from this exact owned JVM.
        if(pid && proof.isEmpty() && !qa.jfr.isEmpty() && ownedJava()==pid && client.runningId()==id) {
            if(!recording.isEmpty() && clock.elapsed()>=recordingReady &&
               recorder.state()==QProcess::NotRunning && printer.state()==QProcess::NotRunning) {
                const QFileInfo artifact(recording);
                if(artifact.isFile() && artifact.size()>0 && artifact.size()<32*1024*1024 &&
                   !PackFiles::redirected(artifact) && PackFiles::plainDirectoryTree(artifact.absolutePath()))
                    printer.start(qa.jfr,{"print","--events","jdk.ExecutionSample,jdk.NativeMethodSample","--stack-depth","32",recording});
                else {recording.clear();recordingReady=0;}
            }
            if(recording.isEmpty() && recordings<8 && clock.elapsed()>=qMax(spawned+19000,nextRecording) &&
               recorder.state()==QProcess::NotRunning && printer.state()==QProcess::NotRunning && sample.state()==QProcess::NotRunning) {
                recording=QDir(QFileInfo(qa.proof).absolutePath()).filePath(QStringLiteral("owned-render-%1.jfr").arg(++recordings));
                const int seconds=useDefaultJfrPeriods?22:12;
                recordingReady=clock.elapsed()+seconds*1000+3500;nextRecording=recordingReady+4000;
                if(QFileInfo::exists(recording) || !PackFiles::plainDirectoryTree(QFileInfo(recording).absolutePath())) {app.exit(89);return;}
                QStringList arguments{QString::number(pid),"JFR.start","name=witherqa"+QString::number(recordings),
                    "settings=profile","duration="+QString::number(seconds)+"s","disk=true","dumponexit=false","maxsize=16m"};
                if(!useDefaultJfrPeriods) arguments.append({"jdk.ExecutionSample#period=2ms","jdk.NativeMethodSample#period=2ms"});
                arguments.append("filename="+recording);
                recorder.start(qa.jcmd,arguments);
                return;
            }
        }
        if(pid && proof.isEmpty() && sample.state()==QProcess::NotRunning && recorder.state()==QProcess::NotRunning && printer.state()==QProcess::NotRunning && ownedJava()==pid) {
            sample.start(qa.jcmd,{QString::number(pid),QStringLiteral("Thread.print")});
            return;
        }
        if(proof.isEmpty()) return;
        closed=!client.liveGame() && client.runningId().isEmpty() && ownedJava()==0;
        if(!closed) {
            if(clock.elapsed()-heartbeat>10000 && ownedJava()==pid) client.stopForConfirmedUninstall();
            if(clock.elapsed()-heartbeat>20000) app.exit(99);
            return;
        }
        QJsonObject trace{{"schema",1},{"run",qa.nonce},{"archiveSha256",qa.archiveHash},{"adapterSha256",qa.adapterHash},
                          {"loaderPrompts",0},{"playClicks",plays},{"ownedGameClosed",closed},{"events",rows}};
        if(qa.accessibilityTest) trace["schema"]="wither-accessibility-opt-in-1";
        const auto bytes=QJsonDocument(trace).toJson(QJsonDocument::Compact);
        QSaveFile out(qa.proof);out.setDirectWriteFallback(false);
        if(QFileInfo::exists(qa.proof) || !out.open(QIODevice::WriteOnly) || out.write(bytes)!=bytes.size() || !out.commit()) {app.exit(94);return;}
        app.exit(0);
    });
    tick.start();
    return app.exec();
}
}