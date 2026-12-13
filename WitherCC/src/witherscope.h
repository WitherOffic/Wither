#pragma once
#include "packfiles.h"
#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QStandardPaths>

// The old preview's private identity is not the display name. Preserve settings,
// local profiles and instances, and never fall through to the WPF data directory.
struct WitherScope {
    QString root;
    bool portable=false;
    static QString legacyRoot() {
        QCoreApplication::setOrganizationName("WitherCC");
        QCoreApplication::setApplicationName("WitherCC");
        return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    }
    QString path(const QString &name) const { return root.isEmpty()?QString{}:QDir(root).filePath(name); }
    // Validate existing ancestors before creating even the first missing folder.
    static bool ensureDirectory(const QString &path) {
        const auto local=PackFiles::localSelection(QUrl::fromLocalFile(path));
        if(local.isEmpty()) return false;
        QStringList chain;
        for(auto node=local; ; ) {
            if(chain.size()>=128) return false;
            chain.prepend(node);
            const auto parent=QFileInfo(node).absolutePath();
            if(parent==node) break;
            node=parent;
        }
        for(const auto &node:chain) {
            QFileInfo info(node);
            if(PackFiles::redirected(info)) return false;
            if(!info.exists()) {
                if(!QDir().mkdir(node)) return false;
                info.refresh();
            }
            if(PackFiles::redirected(info) || !info.isDir()) return false;
        }
        return true;
    }
    bool settingsAllowed() const {
        if(!portable) return true;
        if(root.isEmpty() || !PackFiles::plainDirectoryTree(root)) return false;
        for(const auto *name:{"settings.ini","settings.ini.lock"}) {
            const QFileInfo file(path(name));
            if(PackFiles::redirected(file) || (file.exists() && !file.isFile())) return false;
        }
        return true;
    }
    QSettings settings() const {
        if(portable) return QSettings(path("settings.ini"),QSettings::IniFormat);
        return QSettings(QSettings::NativeFormat,QSettings::UserScope,"WitherCC","WitherCC");
    }
};
