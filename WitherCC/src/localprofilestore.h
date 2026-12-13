#pragma once
#include "skinpreview.h"
#include "witherscope.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QVariantMap>

class LocalProfileStore final : public QObject {
    Q_OBJECT
public:
    explicit LocalProfileStore(QString path,const SkinPreview &skin,QObject *parent=nullptr)
        :QObject(parent),path_(std::move(path)),skin_(skin){}
    Q_INVOKABLE QVariantMap load() const {
        if(path_.isEmpty()) return {};
        const QFileInfo info(path_);
        if(!info.isAbsolute() || !PackFiles::plainDirectoryTree(info.absolutePath()) || PackFiles::redirected(info) ||
           (info.exists() && !info.isFile())) return {{"error",tr("Недоступен путь локального профиля Wither.")}};
        if(!info.exists()) return {};
        QFile file(path_);
        if(!file.open(QIODevice::ReadOnly) || file.size()>256*1024) return {{"error",tr("Не удалось прочитать локальный профиль Wither.")}};
        const auto bytes=file.read(256*1024+1);
        if(file.error()!=QFileDevice::NoError || bytes.size()>256*1024 || bytes.size()!=file.size())
            return {{"error",tr("Не удалось прочитать локальный профиль Wither.")}};
        QJsonParseError err;
        const auto doc=QJsonDocument::fromJson(bytes,&err);
        if(err.error!=QJsonParseError::NoError || !doc.isObject() || doc.object().value("version").toInt()!=1)
            return {{"error",tr("Файл локального профиля повреждён. Его содержимое не изменено.")}};
        const auto obj=doc.object();
        const auto name=obj.value("nickname").toString();
        if(!name.isEmpty() && !validName(name)) return {{"error",tr("Некорректный ник в файле локального профиля.")}};
        const auto base=obj.value("skin").toString();
        QVariantMap skin;
        if(!base.isEmpty()){
            skin=skin_.fromEncoded(base,obj.value("slim").toBool());
            if(skin.isEmpty()) return {{"error",tr("Не удалось прочитать сохранённый локальный скин.")}};
        }
        return {{"nickname",name},{"active",!name.isEmpty() && obj.value("active").toBool()},{"skin",skin}};
    }
    Q_INVOKABLE bool save(const QString &name,bool active,const QVariantMap &skin) {
        if(!name.isEmpty()&&!validName(name)) return false;
        if(active&&name.isEmpty()) return false;
        if(path_.isEmpty()) return true; // Fixture mode never opens the user's profile.
        const auto base=skin.value("sourcePng").toString();
        const bool slim=skin.value("slim").toBool();
        if(!base.isEmpty() && skin_.fromEncoded(base,slim).isEmpty()) return false;
        if(!skin.isEmpty() && base.isEmpty()) return false;
        const QFileInfo info(path_);
        if(!info.isAbsolute() || !WitherScope::ensureDirectory(info.absolutePath()) ||
           PackFiles::redirected(info) || (info.exists() && !info.isFile())) return false;
        QSaveFile file(path_);
        file.setDirectWriteFallback(false);
        if(!file.open(QIODevice::WriteOnly)) return false;
        const auto bytes=QJsonDocument(QJsonObject{{"version",1},{"nickname",name},{"active",active},{"skin",base},{"slim",slim}}).toJson(QJsonDocument::Compact);
        if(file.write(bytes)!=bytes.size() || !file.commit()) return false;
        emit localModeSaved(active);
        return true;
    }
signals:
    void localModeSaved(bool active);
private:
    static bool validName(const QString &s){
        static const QRegularExpression allowed(QStringLiteral("\\A[A-Za-z0-9_]{3,16}\\z"));
        return allowed.match(s).hasMatch();
    }
    QString path_;
    const SkinPreview &skin_;
};
