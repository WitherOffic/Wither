#pragma once
#include "skinpreview.h"
#include "friendpublicprofile.h"
#include "localprofilestore.h"
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QQuickWindow>
#include <QQuickItem>
#include <QTemporaryDir>
#include <QTimer>

inline QObject *activeProfile(QQuickWindow *window) {
    auto *page = window->findChild<QObject *>("otherPage");
    auto *section = page ? page->findChild<QObject *>("previewSection") : nullptr;
    auto *item = section ? section->property("item").value<QObject *>() : nullptr;
    return item && item->objectName() == QStringLiteral("ownProfile") ? item : nullptr;
}
inline int checkProfile(QQuickWindow *window, const SkinPreview &skin) {
    const auto wait=[](int ms){ QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec(); };
    const auto call=[](QObject *o,const char *fn){return o && QMetaObject::invokeMethod(o,fn);};
    const auto sarg=[](QObject *o,const char *fn,const QString &arg){return o && QMetaObject::invokeMethod(o,fn,Q_ARG(QString,arg));};
    // The test owns its fixtures. Resolve an OS temp-directory alias (for
    // example, macOS /var -> /private/var) before creating them; keep the
    // production PNG reader's redirected-directory rejection intact.
    const QFileInfo systemTemp(QDir::tempPath());
    const auto junction = systemTemp.isJunction() ? systemTemp.junctionTarget() : QString{};
    const auto tempBase = QFileInfo(junction.isEmpty() ? systemTemp.absoluteFilePath() : junction).canonicalFilePath();
    if (tempBase.isEmpty()) return 203;
    QTemporaryDir tmp(QDir(tempBase).filePath("wither-profile-check-XXXXXX"));
    if (!tmp.isValid()) return 203;
    const auto png = tmp.filePath("legacy.png");
    QImage legacy(64,32,QImage::Format_ARGB32);
    legacy.fill(Qt::transparent);
    legacy.setPixelColor(8,8,Qt::red);
    legacy.setPixelColor(24,8,Qt::blue);
    const auto decode=[](const QVariant &v){return QImage::fromData(QByteArray::fromBase64(v.toString().section(',',1).toLatin1()),"PNG");};
    if (!legacy.save(png,"PNG")) return 204;
    auto ambiguous=QUrl::fromLocalFile(png);
    ambiguous.setQuery("fixture=1");
    if(!skin.fromPng(ambiguous,false).isEmpty()) return 204;
    const auto images=skin.fromPng(QUrl::fromLocalFile(png),true);
    if (images.value("modern").toBool() || decode(images.value("front")).size()!=QSize(16,32) ||
        decode(images.value("front")).pixelColor(4,0)!=QColor(Qt::red) ||
        decode(images.value("back")).pixelColor(4,0)!=QColor(Qt::blue) ||
        !skin.fromPng(QUrl("https://example.invalid/skin.png"),false).isEmpty()) return 205;
    QImage invalid(64,63,QImage::Format_RGB32);
    invalid.fill(Qt::red);
    const auto bad=tmp.filePath("bad.png");
    if (!invalid.save(bad) || !skin.fromPng(QUrl::fromLocalFile(bad),false).isEmpty())
        return 206;
    const auto localFile=tmp.filePath("local-profile.json");
    LocalProfileStore blocked(tmp.filePath("legacy.png/local-profile.json"),skin);
    if(blocked.save("Test",true,{}) || !blocked.load().contains("error")) return 223;
    LocalProfileStore disk(localFile,skin);
    if(!disk.load().isEmpty() || disk.save("invalid nick",true,{}) || !disk.save("Restart_26",true,images)) return 223;
    LocalProfileStore restart(localFile,skin);
    const auto loaded=restart.load();
    if(loaded.value("nickname").toString()!="Restart_26" || !loaded.value("active").toBool() ||
       decode(loaded.value("skin").toMap().value("face")).pixelColor(0,0)!=QColor(Qt::red)) return 224;
    if(!restart.save({},false,{}) || !disk.load().value("nickname").toString().isEmpty() ||
       !disk.load().value("skin").toMap().isEmpty()) return 225;
    QFile raw(localFile);
    if(!raw.open(QIODevice::ReadOnly) || raw.readAll().contains("Restart_26")) return 226;
    raw.close();
    if(!raw.open(QIODevice::WriteOnly) || raw.write("{broken")!=7) return 227;
    raw.close();
    if(disk.load().value("error").toString().isEmpty()) return 228;
    auto *state=window->findChild<QObject *>("profileState");
    if (!state || !window->setProperty("currentPage",QStringLiteral("profile"))) return 207;
    wait(50);
    auto *profile=activeProfile(window);
    auto *form=profile?profile->findChild<QObject *>("accountDialogs"):nullptr;
    auto *nick=form?form->findChild<QObject *>("profileLocalNicknameInput"):nullptr;
    auto *activate=form?form->findChild<QObject *>("profileMakeLocalActive"):nullptr;
    if (!form || !nick || !activate) return 210;
    for (int theme=0;theme<5;++theme) {
        window->setProperty("currentTheme",theme);
        window->resize(theme%2?800:1280,theme%2?530:790);
        wait(30);
        auto *hero=profile->findChild<QQuickItem *>("profileHero");
        auto *plate=profile->findChild<QQuickItem *>("profileIdentityPlate");
        auto *header=profile->findChild<QQuickItem *>("profileHeaderActions");
        if(!hero || !plate || !header || !hero->boundingRect().contains(plate->mapRectToItem(hero,plate->boundingRect())) ||
           header->x()+header->width()>profile->property("width").toDouble()+1) return 222;
        if (!call(profile->findChild<QObject *>("profileOffline"),"clicked")) return 211;
        wait(30);
        if (!form->property("visible").toBool() || form->property("height").toInt() > window->height() ||
            !nick->setProperty("text",QStringLiteral("BAD NICK!")) || !call(form,"submit") ||
            !form->property("visible").toBool() || form->property("error").toString().isEmpty() ||
            !call(form,"close") || !state->property("offlineName").toString().isEmpty()) return 212;
    }
    if (!sarg(profile,"openForm","local") || !activate->setProperty("checked",false) || !nick->setProperty("text",QStringLiteral("Offline_22")) ||
        !call(form,"submit") || !state->property("online").toBool() ||
        state->property("offlineName").toString()!=QStringLiteral("Offline_22")) return 213;
    if (!sarg(profile,"openForm","local") || !activate->setProperty("checked",true) || !call(form,"submit") ||
        !state->property("offline").toBool()) return 214;
    if (!sarg(state,"beginAccount","") || !call(state,"cancelAccount") || state->property("busy").toBool() ||
        state->property("nickname").toString()!=QStringLiteral("Offline_22")) return 215;
    if (!sarg(profile,"openForm","skin") || !QMetaObject::invokeMethod(form,"choosePng",Q_ARG(QUrl,QUrl::fromLocalFile(png)))) return 216;
    wait(90);
    const auto findVisual = [](auto &self,QQuickItem *root, const QString &name)->QQuickItem* {
        if (!root || root->objectName()==name) return root;
        for (auto *child : root->childItems()) if (auto *match=self(self,child,name)) return match;
        return nullptr;
    };
    auto *formItems=qobject_cast<QQuickItem *>(form->property("contentItem").value<QObject *>());
    auto *front=findVisual(findVisual,formItems,"skinPreviewFront");
    auto *back=findVisual(findVisual,formItems,"skinPreviewBack");
    if (!front || !back || front->property("status").toInt()!=1 || back->property("status").toInt()!=1) return 221;
    if (
        !call(form,"submit") || !call(state,"exitOffline") || !state->property("offlineName").toString().isEmpty() ||
        state->property("online").toBool()) return 217;
    if (!sarg(profile,"openForm","local") || !nick->property("text").toString().isEmpty() || !call(form,"close")) return 218;
    if (!sarg(state,"beginAccount",QString::fromUtf8("Игрок Java")) || !call(state,"finishAccount") ||
        !state->property("online").toBool()) return 219;
    const auto testPlayer=QUuid::createUuid(), differentPlayer=QUuid::createUuid();
    QJsonArray week;
    for(int i=1;i<=7;++i) week.append(QJsonObject{{"date",QString("2026-12-0%1").arg(i)},{"seconds",i*60}});
    QJsonObject payload{{"nickname","Player_26"},{"player_id",testPlayer.toString(QUuid::WithoutBraces)},{"joined_date","2026-12-01"},
        {"level",2},{"total_xp",500},{"total_seconds",432000},{"week",week},
        {"favorite",QJsonObject{{"name","Сборка с другого ПК"},{"seconds",4200}}},
        {"cosmetics",QJsonObject{{"background","founders-horizon-background"},{"frame","../../wrong"},{"nickname","nick-founder"}}}};
    const auto snapshot=parseFriendPublicProfile(payload,"Player_26",testPlayer);
    if(!snapshot || parseFriendPublicProfile(payload,"DifferentNick",testPlayer) ||
       parseFriendPublicProfile(payload,"Player_26",differentPlayer) ||
       snapshot->value("cosmetics").toMap().size()!=2 || snapshot->value("totalSeconds").toLongLong()!=432000 ||
       snapshot->value("weekSeconds").toList().size()!=7 || snapshot->value("weekTotal").toString()!=QStringLiteral("28 мин")) return 233;
    auto *preview=window->findChild<QObject *>("otherPage");
    if(!preview || !preview->setProperty("ownOverview",QVariant(*snapshot)) ||
       !preview->setProperty("backgroundOverride","assets/cosmetics/founders-horizon-background.jpg")) return 234;
    wait(60);
    auto *weekSummary=profile->findChild<QObject *>("profileWeekSummary");
    auto *favorite=profile->findChild<QObject *>("profileFavoriteName");
    if(!weekSummary || !favorite || !weekSummary->property("text").toString().startsWith(QStringLiteral("28 мин за 7 дней")) ||
       favorite->property("text").toString()!=QStringLiteral("Сборка с другого ПК") || !profile->property("founderArt").toBool()) return 235;
    preview->setProperty("ownOverview",QVariant(QVariantMap{}));
    preview->setProperty("backgroundOverride",QString{});
    window->setProperty("currentPage",QStringLiteral("library"));
    wait(70);
    window->setProperty("currentPage",QStringLiteral("profile"));
    wait(70);
    if (!activeProfile(window) || state->property("nickname").toString()!=QString::fromUtf8("Игрок Java") ||
        !state->property("offlineName").toString().isEmpty() || !call(state,"signOut") ||
        state->property("online").toBool()) return 220;
    LocalProfileStore uiDisk(tmp.filePath("ui-profile.json"),skin);
    if(!state->setProperty("storage",QVariant::fromValue(static_cast<QObject *>(&uiDisk))) ||
       !state->setProperty("fixtureMode",false) || !state->setProperty("saved",QStringList{}) ||
       !call(state,"restoreLocal") || !sarg(state,"beginAccount","") ||
       state->property("busy").toBool() || state->property("online").toBool()) return 229;
    profile=activeProfile(window);
    form=profile?profile->findChild<QObject *>("accountDialogs"):nullptr;
    nick=form?form->findChild<QObject *>("profileLocalNicknameInput"):nullptr;
    if(!nick || !call(profile->findChild<QObject *>("profileOffline"),"clicked") ||
       !nick->setProperty("text",QStringLiteral("LocalUi_26")) || !call(form,"submit") ||
       !state->property("offline").toBool() || uiDisk.load().value("nickname").toString()!="LocalUi_26") return 230;
    auto *exitLocal=profile->findChild<QObject *>("ExitOfflineAccount");
    if(!call(exitLocal,"clicked") || state->property("offline").toBool() ||
       !uiDisk.load().value("nickname").toString().isEmpty()) return 231;
    auto *library=window->findChild<QObject *>("libraryPage");
    auto *search=window->findChild<QObject *>("librarySearch");
    const auto pack=QStringLiteral("267aa26e-0057-43cb-bce1-56e7bc6c429b");
    if(!library || !search || !library->setProperty("edition",2) || !search->setProperty("text",QStringLiteral("absent-fixture")) ||
       !QMetaObject::invokeMethod(window,"showPreview",Q_ARG(QString,pack),Q_ARG(QString,QStringLiteral("profile-pack"))) ||
       window->property("currentPage").toString()!="library" || library->property("edition").toInt()!=0 ||
       !search->property("text").toString().isEmpty() || library->property("selectedKey").toString()!=pack) return 232;
    return 0;
}
