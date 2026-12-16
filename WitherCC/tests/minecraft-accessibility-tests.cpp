#include "minecraftaccessibilityintro.h"
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    using MinecraftAccessibilityIntro::applyToNewProfile;
    QTemporaryDir main;
    if(!main.isValid()) return 1;
    const auto root=QDir(main.path()).canonicalPath();
    const QDir d(root);
    if(applyToNewProfile(root,"1.21.11",false) || QFileInfo::exists(d.filePath("options.txt")) ||
       applyToNewProfile(root,"1.19.3",true) || applyToNewProfile(root,"1.21.4-pre1",true) ||
       applyToNewProfile(root,"26.1",true) || applyToNewProfile("relative/path","1.21.11",true)) return 2;
    if(!applyToNewProfile(root,"1.21.11",true)) return 3;
    QFile created(d.filePath("options.txt"));
    if(!created.open(QIODevice::ReadOnly) || created.readAll()!="onboardAccessibility:false\n") return 4;
    created.close();
    if(applyToNewProfile(root,"1.21.11",true)) return 5;
    QTemporaryDir author;
    if(!author.isValid()) return 6;
    const auto authorRoot=QDir(author.path()).canonicalPath();
    QDir p(authorRoot);
    if(!p.mkpath("config/yosbr")) return 7;
    QFile options(p.filePath("config/yosbr/options.txt"));
    const QByteArray authored("onboardAccessibility:true\n");
    if(!options.open(QIODevice::WriteOnly) || options.write(authored)!=authored.size()) return 8;
    options.close();
    if(applyToNewProfile(authorRoot,"1.19.4",true) || QFileInfo::exists(p.filePath("options.txt")) ||
       !options.open(QIODevice::ReadOnly) || options.readAll()!=authored) return 9;
    options.close();
    QFile direct(p.filePath("options.txt"));
    if(!direct.open(QIODevice::WriteOnly) || direct.write(authored)!=authored.size()) return 10;
    direct.close();
    if(applyToNewProfile(authorRoot,"1.21.1",true) || !direct.open(QIODevice::ReadOnly) || direct.readAll()!=authored) return 11;
    return 0;
}