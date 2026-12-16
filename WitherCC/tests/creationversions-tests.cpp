#include "creationversions.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QThread>
#include <cstdio>

namespace {
bool settle(CreationVersions &catalogue) {
    QElapsedTimer clock;
    clock.start();
    while(catalogue.busy() && clock.elapsed()<5000) {
        QCoreApplication::processEvents();
        QThread::msleep(3);
    }
    return !catalogue.busy();
}
QByteArray mojangFixture() {
    return R"({"versions":[
      {"type":"release","id":"1.21.1","sha1":"0000000000000000000000000000000000000000","url":"https://piston-meta.mojang.com/a"},
      {"type":"snapshot","id":"99.99","sha1":"0000000000000000000000000000000000000000","url":"https://piston-meta.mojang.com/c"},
      {"type":"release","id":"1.20.1","sha1":"0000000000000000000000000000000000000000","url":"https://launchermeta.mojang.com/b"},
      {"type":"release","id":"0.0.0","sha1":"0000000000000000000000000000000000000000","url":"https://example.test/x"}]})";
}
int fake() {
    CreationVersions c(false,true,nullptr,[](const QUrl &url,qint64,ContentTransfer &task)->QByteArray {
        if(url.host()=="piston-meta.mojang.com") return mojangFixture();
        if(url.host()!="meta.fabricmc.net") return {};
        if(url.path()=="/v2/versions/game")
            return R"([{"version":"1.20.1"},{"version":"1.21.1"},{"version":"99.99"}])";
        if(url.path().endsWith("/1.21.1")) {
            for(int i=0;i<60 && !task.cancelled();++i) QThread::msleep(3);
            return R"([{"loader":{"version":"0.21.1","stable":true}}])";
        }
        if(url.path().endsWith("/1.20.1"))
            return R"([{"loader":{"version":"0.14.2","stable":true}},{"loader":{"version":"0.15.0-beta.1","stable":false}},
                       {"loader":{"version":"0.14.21","stable":true}},{"loader":{"version":"../bad"}},
                       {"loader":{"version":"0.14.2","stable":true}}])";
        return {};
    });
    c.load("Vanilla","1.20.1");
    if(!settle(c) || c.game()!="1.20.1" || c.games()!=QStringList({"1.21.1","1.20.1"})) return 1;
    c.load("Fabric","1.20.1");
    if(!settle(c) || c.builds()!=QStringList({"0.14.21","0.14.2","0.15.0-beta.1"})) return 2;
    c.selectGame("1.21.1");
    if(!c.busy() || !c.builds().isEmpty()) return 3;
    c.selectGame("1.20.1");
    if(!settle(c) || c.game()!="1.20.1" || c.builds().value(0)!="0.14.21") return 4;
    c.selectGame("99.99");
    if(c.game()!="1.20.1") return 5;
    c.selectGame("1.21.1"); c.cancel();
    if(c.busy() || !c.builds().isEmpty()) return 6;
    c.load("Paper","1.21.1");
    if(!settle(c) || !c.loader().isEmpty() || c.notice().isEmpty()) return 7;
    CreationVersions quilt(true,true,nullptr,[](const QUrl &url,qint64,ContentTransfer &)->QByteArray {
        return url.host()=="piston-meta.mojang.com"?mojangFixture():QByteArray{};
    });
    quilt.load("Quilt","1.21.1");
    if(!settle(quilt) || !quilt.games().isEmpty() || quilt.notice().isEmpty()) return 8;
    CreationVersions imports(false,true,nullptr,[](const QUrl &url,qint64,ContentTransfer &)->QByteArray {
        if(url.host()=="maven.minecraftforge.net") return R"(<metadata><versioning><versions>
          <version>1.20.1-47.4.0</version><version>1.19.2-43.4.0</version><version>1.12.2-14.23.5.2860</version>
          <version>1.21-pre1-99.0.0</version></versions></versioning></metadata>)";
        if(url.host()=="maven.neoforged.net") return R"(<metadata><versioning><versions>
          <version>21.1.209</version><version>21.0.10-beta</version><version>26.1.0.5-beta</version>
          <version>26.1.1.2</version><version>26.1.0.0-alpha.2+snapshot-1</version></versions></versioning></metadata>)";
        return {};
    });
    imports.loadForImport("Forge","1.19.2");
    if(!settle(imports) || imports.game()!="1.19.2" || imports.games()!=QStringList({"1.20.1","1.19.2","1.12.2"}) || !imports.builds().contains("43.4.0") || imports.canInstallBuild("43.4.0")) return 9;
    // Selecting a listed but unsupported combination must not offer an installer.
    imports.selectGame("1.20.1");
    if(!settle(imports) || !imports.canInstallBuild("47.4.0")) return 10;
    imports.selectGame("1.19.2");
    if(!settle(imports) || !imports.builds().contains("43.4.0") || imports.canInstallBuild("43.4.0")) return 11;
    imports.load("Forge","1.19.2");
    if(!settle(imports) || imports.games().contains("1.19.2")) return 12;
    imports.loadForImport("NeoForge","26.1");
    if(!settle(imports) || imports.game()!="26.1" || imports.games()!=QStringList({"26.1.1","26.1","1.21.1","1.21"}) || !imports.builds().contains("26.1.0.5-beta") || imports.canInstallBuild("26.1.0.5-beta")) return 13;
    imports.selectGame("1.21.1");
    if(!settle(imports) || imports.builds()!=QStringList({"21.1.209"}) || !imports.canInstallBuild("21.1.209")) return 14;
    return 0;
}
int officialSamples(const QString &folder) {
    const auto source=[dir=QDir(folder)](const QUrl &u,qint64 max,ContentTransfer &)->QByteArray {
        const auto host=u.host(), path=u.path();
        int n=-1;
        if(host=="piston-meta.mojang.com") n=0;
        else if(host=="meta.fabricmc.net") n=path.endsWith("/game")?1:2;
        else if(host=="meta.quiltmc.org") n=path.endsWith("/game")?3:4;
        else if(host=="maven.minecraftforge.net") n=5;
        else if(host=="maven.neoforged.net") n=6;
        else if(host=="fill.papermc.io") {
            if(path=="/v3/projects/paper") n=7;
            else if(path=="/v3/projects/folia") n=8;
            else if(path=="/v3/projects/paper/versions/1.21.1/builds") n=9;
            else if(path=="/v3/projects/folia/versions/1.21.11/builds") n=10;
        }
        QFile f(dir.filePath("sample-"+QString::number(n)+".txt"));
        if(n<0 || !f.open(QIODevice::ReadOnly)) return {};
        return f.read(max+1);
    };
    CreationVersions server(true,true,nullptr,source);
    CreationVersions client(false,true,nullptr,source);
    struct Scenario { CreationVersions *versions; const char *loader,*game,*build; };
    const Scenario set[]={
        {&server,"Vanilla","1.20.1",""},{&server,"Fabric","1.20.1","0.16.10"},
        {&server,"Quilt","1.20.1","0.28.1"},{&server,"Forge","1.20.1","47.4.13"},
        {&server,"NeoForge","1.21.1","21.1.209"},{&server,"Paper","1.21.1","133"},
        {&server,"Folia","1.21.11",""},
        {&client,"Vanilla","1.20.1",""},{&client,"Fabric","1.20.1","0.16.10"},
        {&client,"Quilt","1.20.1","0.28.1"},{&client,"Forge","1.20.1","47.4.0"},
        {&client,"NeoForge","1.21.1","21.1.168"}
    };
    int index=0;
    for(const auto &item:set) {
        const auto v=item.versions;
        v->load(item.loader,item.game);
        const QByteArray first=v->builds().value(0).toUtf8();
        if(!settle(*v) || v->game()!=item.game ||
           (QByteArray(item.loader)!="Vanilla" && v->builds().isEmpty()) ||
           (*item.build && !v->builds().contains(item.build))) {
            std::fprintf(stderr,"%s / %s: %lld rows, first %s, expected %s, %s\n",item.loader,item.game,
                static_cast<long long>(v->builds().size()),first.constData(),item.build,qPrintable(v->notice()));
            return 20+index;
        }
        std::printf("%s / %s / %s: %lld Minecraft, %lld exact builds\n",v==&server?"server":"client",item.loader,item.game,
            static_cast<long long>(v->games().size()),static_cast<long long>(v->builds().size()));
        ++index;
    }
    return 0;
}
}

int main(int argc,char **argv) {
    const QCoreApplication app(argc,argv);
    if(const int error=fake()) return error;
    if(argc==2) return officialSamples(QString::fromLocal8Bit(argv[1]));
    return 0;
}
