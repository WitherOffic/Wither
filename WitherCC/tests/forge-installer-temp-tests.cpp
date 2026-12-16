#include "../src/forgeinstallertemp.h"
#include "../src/forgeclientcache.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QThread>
#include <cstdio>

static bool write(const QString &path,QByteArray bytes) {
    QFile f(path);
    return f.open(QIODevice::NewOnly|QIODevice::WriteOnly) && f.write(bytes)==bytes.size() && f.flush();
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto a=app.arguments();
    if(a.size()==3 && a[1].startsWith("-Djava.io.tmpdir=")) {
        const auto expected=a[1].mid(QString("-Djava.io.tmpdir=").size());
        for(const auto &key:{"TMP","TEMP","TMPDIR"}) if(qEnvironmentVariable(key)!=expected) return 20;
        const QDir temp(expected);
        if(!temp.mkpath("forge_installer-fixture/data") ||
           !write(temp.filePath("forge_installer-fixture/data/server.lzma"),"fixtures only") ||
           !write(temp.filePath("ready"),"ready")) return 21;
        if(a[2]=="cancel") QThread::sleep(20);
        return a[2]=="nonzero"?23:0;
    }
    const QTemporaryDir owner;
    if(!owner.isValid()) return 1;
    ContentTransfer cacheTransfer;
    const auto verifiedRoot=QFileInfo(owner.path()).canonicalFilePath();
    if(verifiedRoot.isEmpty()) return 30;
    for(const auto &family:{QString("Forge"),QString("NeoForge")}) {
        const auto path=ForgeClientCache::archivePath(verifiedRoot,family);
        const QByteArray known=family.toUtf8()+" exact local fixture";
        const ForgeClientCache::Pin recipe{known.size(),QCryptographicHash::hash(known,QCryptographicHash::Sha256).toHex()};
        int network=0;
        const auto fetch=[&]{++network;return known;};
        if(!ForgeClientCache::obtain(path,recipe,cacheTransfer,false,fetch).isEmpty() || network ||
           ForgeClientCache::obtain(path,recipe,cacheTransfer,true,fetch)!=known || network!=1 ||
           ForgeClientCache::obtain(path,recipe,cacheTransfer,false,fetch)!=known || network!=1 ||
           ForgeClientCache::obtain(path,recipe,cacheTransfer,true,fetch)!=known || network!=1) return 31;
        QFile tampered(path);
        QByteArray spoiled=known;spoiled[0]='X';
        if(!tampered.open(QIODevice::WriteOnly|QIODevice::Truncate) || tampered.write(spoiled)!=spoiled.size() || !tampered.flush()) return 32;
        tampered.close();
        if(!ForgeClientCache::obtain(path,recipe,cacheTransfer,false,fetch).isEmpty() || network!=1 ||
           !ForgeClientCache::obtain(path,recipe,cacheTransfer,true,[&]{++network;return spoiled;}).isEmpty() || network!=2 ||
           ForgeClientCache::obtain(path,recipe,cacheTransfer,true,fetch)!=known || network!=3) return 33;
        const auto fresh=path+".stage", corruptCopy=path+".corrupt";
        if(!write(corruptCopy,spoiled) ||
           ForgeClientCache::prepare(fresh,path,recipe,cacheTransfer,fetch)!=known || network!=3 ||
           ForgeClientCache::readVerified(fresh,recipe,cacheTransfer)!=known ||
           ForgeClientCache::prepare(path+".retry",corruptCopy,recipe,cacheTransfer,fetch)!=known || network!=4)
            return 38;
    }
    if(ForgeClientCache::pin("1.20.1","47.4.13","NeoForge").size ||
       ForgeClientCache::pin("1.21.1","21.1.209","Forge").size ||
       ForgeClientCache::pin("1.20.1","47.4.15","Forge").size) return 34;
    const auto neo268=ForgeClientCache::pin("1.21.1","21.1.268","NeoForge");
    if(neo268.size!=6992416 || neo268.sha256!="6e9da1f350ab34b303ebdec2d446389bd176632d84b61f7ba52eb5a80086c8ff" ||
       ForgeClientCache::pin("1.21.1","21.1.268","Forge").size ||
       ForgeClientCache::pin("1.21.1","21.1.267","NeoForge").size ||
       ForgeClientCache::pin("1.21.2","21.1.268","NeoForge").size) return 41;
    const auto client119=ForgeClientCache::pin("1.19.2","43.2.21","Forge");
    if(client119.size!=7088658 || client119.sha256!="2f9852a9d0d3a9e1aecd2f32f04f4576038611e09bd05a55986699483197e833" ||
       ForgeClientCache::pin("1.19.2","43.4.0","Forge").size ||
       ForgeClientCache::pin("1.19.2","43.2.21","NeoForge").size ||
       ForgeClientCache::pin("1.19.4","43.2.21","Forge").size) return 40;
    const auto client118=ForgeClientCache::pin("1.18.2","40.2.21","Forge");
    if(client118.size!=5019922 || client118.sha256!="099f3aa2740b4976dd8e5359f566671149dac87796dbc8fb60ad5f94da19ee9a" ||
       ForgeClientCache::pin("1.18.2","40.3.9","Forge").size!=5063498 ||
       ForgeClientCache::pin("1.18.2","40.2.22","Forge").size ||
       ForgeClientCache::pin("1.18.2","40.2.21","NeoForge").size ||
       ForgeClientCache::pin("1.20.1","40.2.21","Forge").size) return 39;
    // Optional QA corpus: exact downloaded official archives, not committed to source.
    if(a.size()==2) {
        const QDir corpus(a[1]);
        for(const auto &family:{QString("Forge"),QString("NeoForge")}) {
            const bool neo=family=="NeoForge";
            const auto builds=neo ? QStringList{"21.1.65","21.1.133","21.1.168","21.1.209"} : QStringList{"47.3.0","47.4.0","47.4.6","47.4.13"};
            for(const auto &build:builds) {
                const auto p=ForgeClientCache::pin(neo?"1.21.1":"1.20.1",build,family);
                const auto file=corpus.filePath(family+"-"+build+".jar");
                int network=0;
                if(ForgeClientCache::obtain(file,p,cacheTransfer,false,[&]{++network;return QByteArray{};}).size()!=p.size || network)
                    return 35;
                QByteArray wrong=ForgeClientCache::readVerified(file,p,cacheTransfer);
                if(wrong.isEmpty()) return 36;
                wrong[0]='X';
                if(ForgeClientCache::verifies(wrong,p)) return 37;
            }
        }
        std::puts("Eight official Forge/NeoForge archive pins verified from disk, one-byte modifications refused, no fetches.");
    }
    std::puts("Forge and NeoForge warm caches resolve independently with zero HTTP calls; missing/tampered bytes are disallowed offline and only exact trusted bytes can refresh online.");
    const auto foreign=owner.filePath("foreign");
    if(!QDir().mkdir(foreign) || !write(QDir(foreign).filePath("sentinel"),"other attempt")) return 2;
    const auto originalTemp=qEnvironmentVariable("TEMP");
    const auto originalTmp=qEnvironmentVariable("TMP");
    QString previous;
    for(const auto &mode:{QString("success"),QString("nonzero"),QString("cancel")}) {
        QString scoped;
        {
            ForgeInstallerTemp::Scratch scratch(owner.path());
            QProcess child;
            auto env=QProcessEnvironment::systemEnvironment();
            env.insert("TMP",foreign);env.insert("TEMP",foreign);env.insert("TMPDIR",foreign);
            QStringList args;
            if(!scratch.configure(env,args) || args.size()!=1) return 3;
            scoped=env.value("TEMP");
            if(scoped==previous || QFileInfo(scoped).absolutePath()!=owner.path() || scoped==foreign ||
               env.value("TMP")!=scoped || env.value("TMPDIR")!=scoped) return 4;
            if(qEnvironmentVariable("TEMP")!=originalTemp || qEnvironmentVariable("TMP")!=originalTmp) return 5;
            child.setProcessEnvironment(env);
            child.start(app.applicationFilePath(),args+QStringList{mode});
            if(!child.waitForStarted(4000)) return 6;
            if(mode=="cancel") {
                QElapsedTimer clock; clock.start();
                while(clock.elapsed()<4000 && !QFileInfo::exists(QDir(scoped).filePath("ready"))) QThread::msleep(20);
                if(!QFileInfo::exists(QDir(scoped).filePath("ready"))) return 7;
                child.kill();
            }
            if(!child.waitForFinished(4000) || !QFileInfo::exists(QDir(scoped).filePath("forge_installer-fixture/data/server.lzma")))
                return 8;
            if(mode=="cancel" ? child.exitStatus()!=QProcess::CrashExit :
                               child.exitStatus()!=QProcess::NormalExit || child.exitCode()!=(mode=="nonzero"?23:0)) return 9;
        }
        if(QFileInfo::exists(scoped) || !QFileInfo::exists(QDir(foreign).filePath("sentinel")) ||
           QDir(foreign).entryList(QDir::AllEntries|QDir::NoDotAndDotDot).size()!=1) return 10;
        previous=scoped;
    }
    QStringList args;
    QProcessEnvironment env;
#ifdef Q_OS_WIN
    {
        const auto unicode=owner.filePath(QStringLiteral("\u0421\u0431\u043e\u0440\u043a\u0430"));
        const auto cwd=QDir(unicode).filePath("game");
        if(!QDir().mkpath(cwd)) return 31;
        QString subtree;
        {
            ForgeInstallerTemp::Scratch scratch(unicode);
            QProcessEnvironment ownEnv;
            QStringList ownArgs;
            if(!scratch.configure(ownEnv,ownArgs,cwd) || ownArgs.size()!=1) return 32;
            subtree=QDir::fromNativeSeparators(ownEnv.value("TEMP"));
            const auto arg=QDir::fromNativeSeparators(ownArgs.value(0).section('=',1));
            if(!arg.startsWith("../.forge-jvm-") ||
               QDir::cleanPath(QDir(cwd).absoluteFilePath(arg))!=subtree ||
               ownEnv.value("TEMP")!=ownEnv.value("TMP") || ownEnv.value("TEMP")!=ownEnv.value("TMPDIR")) return 33;
        }
        if(QFileInfo::exists(subtree) || !QFileInfo::exists(cwd)) return 34;
    }
#endif
    ForgeInstallerTemp::Scratch untrusted(owner.filePath("missing"));
    if(untrusted.configure(env,args) || !args.isEmpty() || env.contains("TEMP")) return 11;
    std::puts("Forge attempt TEMP/TMP/TMPDIR and java.io.tmpdir verified. Success, installer error and forced cancellation cleaned up; foreign sentinel and parent environment unchanged.");
    return 0;
}
