#pragma once
#include "javagamepath.h"
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <memory>

namespace ForgeInstallerTemp {
class Scratch final {
    std::unique_ptr<QTemporaryDir> dir_;
    QString parent_;
    bool valid_=false;

    bool ownedDirectory() const {
        if(!dir_ || !dir_->isValid()) return false;
        const QFileInfo target(dir_->path());
        return target.absolutePath()==parent_ && target.fileName().startsWith(".forge-jvm-") &&
               PackFiles::plainDirectoryTree(target.absoluteFilePath());
    }
    bool canRemove() const {
        if(!ownedDirectory()) return false;
        QStringList pending{dir_->path()};
        qsizetype visited=0;
        while(!pending.isEmpty()) {
            const QDir folder(pending.takeLast());
            for(const auto &item:folder.entryInfoList(QDir::AllEntries|QDir::Hidden|QDir::System|QDir::NoDotAndDotDot)) {
                if(++visited>32768 || PackFiles::redirected(item)) return false;
                if(item.isDir()) pending.append(item.absoluteFilePath());
            }
        }
        return true;
    }
public:
    explicit Scratch(const QString &parent) : parent_(QDir::cleanPath(parent)) {
        if(!QDir::isAbsolutePath(parent_) || parent_.startsWith("//") ||
           !PackFiles::plainDirectoryTree(parent_)) return;
        dir_=std::make_unique<QTemporaryDir>(QDir(parent_).filePath(".forge-jvm-XXXXXX"));
        dir_->setAutoRemove(false); // Do not let generic recursive cleanup cross an unverified root.
        valid_=ownedDirectory();
    }
    ~Scratch() {
        if(!valid_) return;
        if(!canRemove() || !dir_->remove())
            qWarning("A Forge JVM scratch directory could not be safely removed.");
    }
    bool configure(QProcessEnvironment &env,QStringList &args,const QString &workingDirectory={}) const {
        if(!valid_ || !ownedDirectory()) return false;
        const auto scratch=QDir::toNativeSeparators(dir_->path());
        const auto property=workingDirectory.isEmpty()?scratch:
            QDir::toNativeSeparators(JavaGamePath::argument(workingDirectory,dir_->path()));
        if(property.isEmpty()) return false;
        for(const auto &key:env.keys()) {
            const auto upper=key.toUpper();
            if(upper=="TEMP" || upper=="TMP" || upper=="TMPDIR") env.remove(key);
        }
        env.insert("TEMP",scratch);
        env.insert("TMP",scratch);
        env.insert("TMPDIR",scratch);
        args.append("-Djava.io.tmpdir="+property);
        return true;
    }
};
}
