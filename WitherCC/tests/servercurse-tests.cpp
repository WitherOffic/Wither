#include "servercursefixture.h"
#include <QCoreApplication>
#include <cstdio>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    using namespace ServerCurseForge;
    using S=ServerCurseFixture::Sources;
    const Target fabric{"1.20.1","fabric"};
    ContentTransfer metadata;
    const auto searchResult=ServerCurseForge::search(fabric,QStringLiteral("лес & мох"),S{}.reader(),metadata);
    if(!searchResult.error.isEmpty() || searchResult.projects.size()!=1) {std::puts(qUtf8Printable(searchResult.error));return 1;}
    const auto picks=releases(fabric,1101,S{}.reader(),metadata);
    if(!picks.error.isEmpty() || picks.files.size()!=1 || picks.files.front().id!=2101 || !picks.files.front().restricted) return 2;
    const auto bundle=plan(fabric,1101,2101,S{}.reader(),metadata);
    if(!bundle.error.isEmpty() || bundle.files.size()!=2 || bundle.files.front().id!=2102) return 3;
    for(const auto scenario:{S::Missing,S::Cycle,S::Conflict,S::BadGame,S::NoHash}) {
        if(auto resolved=plan(fabric,1101,2101,S{scenario}.reader(),metadata);!resolved.files.isEmpty() || resolved.error.isEmpty()) return 4;
    }
    if(!plan(fabric,1101,9999,S{}.reader(),metadata).files.isEmpty()) return 5;

    int passed=0;
    for(int mode=0;mode<9;++mode) {
        QTemporaryDir root(QDir::temp().filePath("Wither-curse-test-XXXXXX"));
        QDir p(root.path());
        if(!root.isValid() || !p.mkdir("downloads") || !p.mkdir("server")) return 6;
        const QDir folder(p.filePath("downloads")), server(p.filePath("server"));
        const QUrl selected=QUrl::fromLocalFile(folder.path());
        const auto requirement=mode==4?S::ClientOnly:mode==5?S::Unknown:mode==8?S::WrongFamily:S::Normal;
        const S samples{requirement};
        const auto releasePlan=plan(fabric,1101,2101,samples.reader(),metadata);
        if(!releasePlan.error.isEmpty() || !samples.write(folder,mode!=3)) return 7;
        if(mode==0 || mode==1 || mode==2) {
            if(!server.mkdir("mods") || !S::put(server.filePath("mods/forest-api.jar"),
                mode==2?QByteArray("different installed bytes"):samples.jar(false))) return 8;
        }
        if(mode==7) {
            QFile f(folder.filePath(S::name(true)));
            const auto wrong=ServerCurseFixture::archive(R"({"id":"bogus_","environment":"*"})");
            if(wrong.size()!=samples.jar(true).size() ||
               !f.open(QIODevice::WriteOnly|QIODevice::Truncate) || f.write(wrong)!=wrong.size()) return 9;
        }
        ContentTransfer prepareTask;
        if(mode==6) prepareTask.cancel();
        auto checked=prepare(root.path(),"fixture",server.path(),"Fabric",fabric,releasePlan.files,selected,prepareTask);
        if(mode==2 || mode==3 || mode==4 || mode==6 || mode==7 || mode==8) {
            if(checked.error.isEmpty() || checked.batch || QFileInfo::exists(server.filePath("mods/forest.jar"))) return 10+mode;
            if(mode==7 && !checked.error.contains("SHA-1")) return 21;
            std::printf("PASS refusal %d: %s\n",mode,qUtf8Printable(checked.error));
            ++passed; continue;
        }
        if(!checked.batch || checked.batch->files.isEmpty() || (mode==5)!=checked.batch->forceDisabled) return 20+mode;
        if(mode==1) {
            QFile f(server.filePath("mods/forest-api.jar"));
            if(!f.open(QIODevice::WriteOnly|QIODevice::Truncate) || f.write("changed after review")!=20) return 23;
        }
        ContentTransfer commit;
        const auto installed=ServerAddonImport::install(root.path(),*checked.batch,false,commit);
        if(mode==1) {
            if(installed.error.isEmpty() || QFileInfo::exists(server.filePath("mods/forest.jar"))) return 25;
        } else if(mode==5) {
            if(!installed.error.isEmpty() || installed.disabled!=2 || installed.enabled ||
               !QFileInfo::exists(server.filePath("mods/forest.jar.disabled"))) return 26;
        } else {
            if(!installed.error.isEmpty() || installed.enabled!=1 || !QFileInfo::exists(server.filePath("mods/forest.jar"))) return 27;
            checked.batch.reset();
            ContentTransfer reopened;
            const auto duplicate=prepare(root.path(),"fixture",server.path(),"Fabric",fabric,releasePlan.files,selected,reopened);
            if(duplicate.batch || !duplicate.error.contains(QStringLiteral("уже установлены"))) return 28;
        }
        std::printf("PASS verified batch %d\n",mode);++passed;
    }
    std::printf("9/%d local server install cases; 9 metadata cases, no network or JAR execution.\n",passed);
    return passed==9?0:30;
}

