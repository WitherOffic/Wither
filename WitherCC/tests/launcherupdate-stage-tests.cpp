#include "../src/launcherupdatestage.h"
#include "../src/contenttransfer.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QUrl>
#include <QtEndian>
#include <cstdio>
#include <utility>
#include <zlib.h>

namespace {
struct Entry {QByteArray name,data;quint32 attrs=0;bool badCrc=false;};
void put16(QByteArray &b,quint16 v) {char x[2];qToLittleEndian(v,x);b.append(x,2);}
void put32(QByteArray &b,quint32 v) {char x[4];qToLittleEndian(v,x);b.append(x,4);}
QByteArray stored(const QList<Entry> &entries) {
    QByteArray bytes,cd;
    for(const auto &row:entries) {
        const auto start=quint32(bytes.size()),n=quint32(row.data.size());
        const auto sum=quint32(crc32(0,reinterpret_cast<const Bytef*>(row.data.constData()),n))^quint32(row.badCrc);
        put32(bytes,0x04034b50);put16(bytes,20);put16(bytes,0x800);
        put16(bytes,0);put16(bytes,0);put16(bytes,0);
        put32(bytes,sum);put32(bytes,n);put32(bytes,n);
        put16(bytes,quint16(row.name.size()));put16(bytes,0);
        bytes+=row.name;bytes+=row.data;
        put32(cd,0x02014b50);put16(cd,20);put16(cd,20);put16(cd,0x800);
        put16(cd,0);put16(cd,0);put16(cd,0);
        put32(cd,sum);put32(cd,n);put32(cd,n);
        put16(cd,quint16(row.name.size()));put16(cd,0);put16(cd,0);put16(cd,0);put16(cd,0);
        put32(cd,row.attrs);put32(cd,start);cd+=row.name;
    }
    const auto offset=quint32(bytes.size());
    bytes+=cd;
    put32(bytes,0x06054b50);put16(bytes,0);put16(bytes,0);
    put16(bytes,quint16(entries.size()));put16(bytes,quint16(entries.size()));
    put32(bytes,quint32(cd.size()));put32(bytes,offset);put16(bytes,0);
    return bytes;
}
QByteArray read(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
}
bool write(const QString &path,const QByteArray &bytes) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly|QIODevice::Truncate) && f.write(bytes)==bytes.size() && f.flush();
}
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    using namespace LauncherUpdateTrust;
    using namespace LauncherUpdateStage;
    if(args.size()==6 && args[1]=="--signed-runtime") {
        const Policy policy{read(args[4]),QUrl("https://wither-update.test/release.json"),
                            "windows-x64","portable-zip",args[5]};
        const auto verified=check(read(args[3]),policy);
        if(verified.status!=Status::Available) return 7;
        ContentTransfer transfer;
        auto stage=prepare(QUrl::fromLocalFile(args[2]),verified.release,policy.platform,transfer);
        if(!stage || !intact(*stage)) return 8;
        const QString root=runtimePath(*stage);
        if(!QFileInfo::exists(QDir(root).filePath("plugins/platforms/qwindows.dll"))) return 9;
        std::printf("PASS real Qt runtime: signed ZIP staged, PE version/architecture verified, full tree intact.\n");
        stage.reset();
        if(QFileInfo::exists(root)) return 10;
        std::puts("PASS real runtime temporary directory removed; archive left untouched.");
        return 0;
    }
    if(args.size()!=3) return 2;
    const auto exe=read(args[1]);
    if(exe.size()<512) return 3;
    auto dll=exe;
    const auto pe=qFromLittleEndian<quint32>(dll.constData()+0x3c);
    if(pe+26>quint32(dll.size())) return 4;
    qToLittleEndian(quint16(qFromLittleEndian<quint16>(dll.constData()+pe+22)|0x2000),dll.data()+pe+22);
    const QList<Entry> base{
        {"bin/Wither.exe",exe},{"bin/qt.conf","[Paths]\nPrefix = ..\n"},
        {"bin/Qt6Core.dll",dll},{"bin/Qt6Gui.dll",dll},{"bin/Qt6Network.dll",dll},
        {"bin/Qt6Qml.dll",dll},{"bin/Qt6Quick.dll",dll},{"bin/Qt6QuickControls2.dll",dll},
        {"plugins/platforms/qwindows.dll",dll},{"qml/QtQuick/qmldir","module QtQuick"},
        {"qml/QtQuick/Controls/Basic/qmldir","module QtQuick.Controls.Basic"},
        {"translations/qt_en.qm","fixture sample"}
    };
    QTemporaryDir test;
    if(!test.isValid()) return 5;
    const auto native=QDir::toNativeSeparators(test.path()).toLocal8Bit();
    qputenv("TEMP",native);qputenv("TMP",native);
    const QDir root(test.path());
    const auto archive=root.filePath("local.zip");
    const auto sentinel=root.filePath("untouched.txt");
    if(!write(sentinel,"old-runtime-data")) return 6;
    int total=0,passed=0;
    const auto testResult=[&](const char *name,bool condition) {
        ++total;passed+=condition;
        std::printf("%s %s\n",condition?"PASS":"FAIL",name);
    };
    const auto make=[&](const QList<Entry> &rows,const QString &version=QString{}, bool corruptPin=false,bool cancel=false,
                        const QString &platform=QStringLiteral("windows-x64")) {
        const auto bytes=stored(rows);
        if(!write(archive,bytes)) return std::shared_ptr<const Prepared>{};
        auto sha=QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);
        if(corruptPin) sha[0]^=1;
        ContentTransfer transfer;
        if(cancel) transfer.cancel();
        return prepare(QUrl::fromLocalFile(archive),{version.isEmpty()?args[2]:version,{},bytes.size(),sha},platform,transfer);
    };
    auto stage=make(base);
    testResult("Full runtime only stages into a new temporary directory",stage && intact(*stage) &&
         QFileInfo::exists(QDir(runtimePath(*stage)).filePath("bin/Wither.exe")) && QDir::isAbsolutePath(runtimePath(*stage)));
    const auto full=stage?runtimePath(*stage):QString{};
    if(stage) {
        const auto extra=QDir(full).filePath("bin/extra.dll");
        const auto wrote=write(extra,"unexpected");
        testResult("Unexpected staged file invalidates the receipt",wrote && !intact(*stage));
        QFile::remove(extra);
        const auto core=QDir(full).filePath("bin/Qt6Core.dll");
        auto different=read(core);
        if(!different.isEmpty()) different[different.size()-1]^=1;
        testResult("Same-size staged mutation invalidates the receipt",!different.isEmpty() && write(core,different) && !intact(*stage));
    } else {
        testResult("Unexpected staged file invalidates the receipt",false);
        testResult("Same-size staged mutation invalidates the receipt",false);
    }
    stage.reset();
    testResult("Discard removes only the prepared runtime",!full.isEmpty() && !QFileInfo::exists(full) && QFileInfo::exists(archive) && read(sentinel)=="old-runtime-data");
    const auto reject=[&](const char *label,QList<Entry> rows) {testResult(label,!make(rows));};
    auto entries=base;entries.append(Entry{"../not-allowed.txt","no"});reject("Reject parent archive paths",entries);
    entries=base;entries.append(Entry{"bin/Qt6core.dll",dll});reject("Reject case-fold collisions",entries);
    entries=base;entries.append(Entry{"bin/Qt6Core.dll",dll});reject("Reject repeated names",entries);
    entries=base;entries.append(Entry{QByteArray("bin/extra.dll")+char(0xc3),dll});reject("Reject incomplete UTF-8 path",entries);
    entries=base;entries.append(Entry{QByteArray::fromHex("efbbbf")+"bin/extra.dll",dll});reject("Reject non-roundtripping ZIP name",entries);
    entries=base;entries.append(Entry{QStringLiteral("bin/Локальная.dll").toUtf8(),dll});
    testResult("Complete UTF-8 name retained",bool(make(entries)));
    entries=base;entries.append(Entry{"qml/QtQuick/link", "elsewhere",0xa0000000U});reject("Reject link entries",entries);
    entries=base;entries.removeAt(8);reject("Reject missing Qt platform plugin",entries);
    entries=base;entries.append(Entry{"bin/Extra.exe",exe});reject("Reject extra executables",entries);
    entries=base;entries.append(Entry{"accounts.json","not a runtime file"});reject("Reject unexpected data folders",entries);
    entries=base;entries[1].data="[Paths]\nPrefix = ../foreign\n";reject("Reject redirected Qt prefix",entries);
    entries=base;entries[0].data="not a portable executable";reject("Reject invalid executable",entries);
    entries=base;qToLittleEndian(quint16(0xaa64),entries[8].data.data()+pe+4);reject("Reject wrong architecture plugin",entries);
    entries=base;entries.back().badCrc=true;reject("Reject bad entry CRC even for a pinned archive",entries);
    testResult("Reject archive which fails signed SHA-256",!make(base,{},true));
    testResult("Reject manifest and PE version mismatch",!make(base,"99.1.2"));
    testResult("Reject unsupported staging platform",!make(base,{},false,false,"linux-x64"));
    testResult("Cancellation produces no stage",!make(base,{},false,true));
    testResult("All rejections leave no staging directories or user changes",root.entryList({"WitherCC-stage-*"},QDir::Dirs).isEmpty() &&
               read(sentinel)=="old-runtime-data");
    std::printf("%d/%d isolated stage checks passed.\n",passed,total);
    return passed==total?0:1;
}
