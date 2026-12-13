#include "../src/forgeinstallertemp.h"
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
    ForgeInstallerTemp::Scratch untrusted(owner.filePath("missing"));
    if(untrusted.configure(env,args) || !args.isEmpty() || env.contains("TEMP")) return 11;
    std::puts("Forge attempt TEMP/TMP/TMPDIR and java.io.tmpdir verified. Success, installer error and forced cancellation cleaned up; foreign sentinel and parent environment unchanged.");
    return 0;
}
