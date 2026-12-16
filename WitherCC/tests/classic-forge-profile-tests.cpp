#include "../src/classicforgeprofile.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>

static QJsonObject read(const QString &path) {
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto a=app.arguments();
    if(a.size()!=4 && a.size()!=6) return 1;
    const auto old=read(a[1]), modernInstaller=read(a[2]), modernProfile=read(a[3]);
    if(old.isEmpty() || modernInstaller.isEmpty() || modernProfile.isEmpty()) return 2;
    using ClassicForgeProfile::parse;
    using ClassicForgeProfile::releaseBuild;
    if(releaseBuild("1.7.10","10.13.4.1614")!="10.13.4.1614-1.7.10" ||
       releaseBuild("1.7.10","1.7.10-10.13.4.1614-1.7.10")!="10.13.4.1614-1.7.10" ||
       releaseBuild("1.12.2","1.12.2-14.23.5.2859")!="14.23.5.2859" ||
       releaseBuild("1.7.10","10.13.4.1613")!="10.13.4.1613") return 10;
    const auto older=parse("1.7.10","10.13.4.1614-1.7.10",old,{});
    const auto newer=parse("1.12.2","14.23.5.2859",modernInstaller,modernProfile);
    if(!older || !newer || older->embeddedJar.isEmpty() || !newer->embeddedJar.isEmpty()) return 3;
    if(older->gameArguments.value(older->gameArguments.indexOf("--tweakClass")+1)!="cpw.mods.fml.common.launcher.FMLTweaker" ||
       newer->gameArguments.value(newer->gameArguments.indexOf("--tweakClass")+1)!="net.minecraftforge.fml.common.launcher.FMLTweaker") return 4;
    if(parse("1.12.2","10.13.4.1614-1.7.10",old,{}) || parse("1.7.10","10.13.4.1614-1.7.10",old,modernProfile)) return 5;
    auto badProfile=modernProfile;
    badProfile["minecraftArguments"]=modernProfile["minecraftArguments"].toString()+" --tweakClass extra";
    if(parse("1.12.2","14.23.5.2859",modernInstaller,badProfile)) return 6;
    badProfile=modernProfile;
    badProfile["mainClass"]="arbitrary.EntryPoint";
    if(parse("1.12.2","14.23.5.2859",modernInstaller,badProfile)) return 7;
    auto badInstall=old;
    auto nested=badInstall["install"].toObject();
    nested["filePath"]="../replacement.jar";
    badInstall["install"]=nested;
    if(parse("1.7.10","10.13.4.1614-1.7.10",badInstall,{})) return 8;
    badProfile=modernProfile;
    badProfile["inheritsFrom"]="1.7.10";
    if(parse("1.12.2","14.23.5.2859",modernInstaller,badProfile)) return 9;
    if(a.size()==6){
        const auto install2860=read(a[4]), version2860=read(a[5]);
        const auto profile2860=parse("1.12.2","14.23.5.2860",install2860,version2860);
        const auto pins=ClassicForgeProfile::librariesFor("1.12.2","14.23.5.2860");
        if(!profile2860 || pins.size()!=22 || pins.first().size!=4466148 ||
           profile2860->gameArguments!=newer->gameArguments ||
           parse("1.12.2","14.23.5.2859",install2860,version2860) ||
           parse("1.12.2","14.23.5.2860",modernInstaller,modernProfile)) return 11;
    }
    return 0;
}