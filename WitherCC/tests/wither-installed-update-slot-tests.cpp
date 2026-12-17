#include "../src/witherinstalledupdateslot.h"
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    using namespace WitherInstalledUpdate;
    QTemporaryDir tmp(QStringLiteral("D:/WitherDev/Audit/wither-0403-windows-updater-20261216/╤ü╨╗╨╛╤é ╨┐╤Ç╨╛╨▓╨╡╤Ç╨║╨╕-XXXXXX"));
    if(!tmp.isValid()) return 1;
    const auto home=QDir(tmp.path()).filePath(QStringLiteral("launcher"));
    const auto profile=QDir(tmp.path()).filePath(QStringLiteral("profile"));
    if(!QDir().mkpath(home) || !QDir().mkpath(profile)) return 2;
    const auto marker=home+QStringLiteral("/.wither-install-v1");
    const auto id=QStringLiteral("0123456789abcdef0123456789abcdef");
    QFile f(marker);
    if(!f.open(QIODevice::WriteOnly) || f.write(QByteArrayLiteral("Wither.Install.v1:")+id.toLatin1())!=50) return 3;
    f.close();
    {
        Slot fixture{};
        if(!Detail::pinTree(home,fixture.pins) ||
           !Detail::pinTree(profile,fixture.pins) ||
           !Detail::exactInstallMarker(marker,id,fixture.pins)) return 4;
        if(Detail::exactInstallMarker(marker,QString(32,u'a'),fixture.pins)) return 5;
        if(QFile::remove(marker)||QDir(tmp.path()).rename(QStringLiteral("launcher"),QStringLiteral("changed"))) return 6;
        if(Detail::pinTree(home+QStringLiteral("/../profile"),fixture.pins) ||
           Detail::pinTree(QStringLiteral("//host/share/test"),fixture.pins) ||
           Detail::pinTree(home+QStringLiteral("/absent"),fixture.pins)) return 7;
        if(WitherInstalledUpdate::open(home+QStringLiteral("/Wither.exe"))) return 8;
    }
    if(!QFile::remove(marker)) return 9;
    if(Detail::knownLocalAppData().isEmpty()) return 10;
    qInfo("PASS verified marker, unregistered scope, pinned anti-rename/removal, relative/network/refused scope");
    return 0;
}
