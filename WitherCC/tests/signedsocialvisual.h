#pragma once
#include "witherchatui.h"
#include "interfacemotionui.h"
#include "../src/minecraftauthcontroller.h"
#include <QFile>
#include <QQuickItemGrabResult>
#include <QTextStream>
#include <QJSValue>
#include <QTemporaryDir>
#include "../src/library.h"

namespace SignedSocialVisual {
inline QJsonObject load(const QString &path) {
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly) || file.size()>8192) return {};
    auto bytes=file.readAll();
    if(bytes.startsWith("\xef\xbb\xbf")) bytes.remove(0,3);
    const auto scene=QJsonDocument::fromJson(bytes).object();
    const auto own=scene["own"].toObject();
    const auto peer=scene["peer"].toString();
    const auto roster=scene["roster"].toObject()["friends"].toArray();
    const auto history=scene["history"].toObject()["messages"].toArray();
    if(own["name"]!="FixtureOne" || own["id"]!="123456789012345678901234567890ab" ||
       peer!="a5e29009-dc7a-46a1-bc8f-c25485605810") return {};
    const auto state=scene["state"].toString();
    if(state=="Empty") return roster.isEmpty() && scene["roster"].toObject()["friends"].isArray()?scene:QJsonObject{};
    if(roster.size()!=1 || roster[0].toObject()["player_id"]!=peer) return {};
    if(state=="Playing") return roster[0].toObject()["status"]=="playing"?scene:QJsonObject{};
    if(state=="Hidden" || state=="Offline")
        return roster[0].toObject()["status"]==state.toLower()?scene:QJsonObject{};
    if(!state.isEmpty() || history.size()!=3) return {};
    const auto code=RelayCode::parse(history[1].toObject()["share_code"].toString());
    if(!code || code->id!=QByteArray(32,'a') || code->digest!=QByteArray::fromHex(QByteArray(64,'c')) ||
       code->preview["name"]!="Chat preview fixture") return {};
    return scene;
}

inline int localZipRoundtrip(QQuickWindow *window,QQuickItem *center,WitherTimeFixture &fixture) {
    using InterfaceMotionUi::wait;
    const auto find=[&](const char *name){return window->findChild<QObject *>(QString::fromLatin1(name));};
    const auto click=[](QObject *o){return o && o->property("enabled").toBool() && QMetaObject::invokeMethod(o,"clicked");};
    QTemporaryDir output;
    auto *library=qobject_cast<Library *>(window->property("libraryModel").value<QObject *>());
    if(!library || library->fixtureMode() || !output.isValid()) return 197;
    const auto count=library->total();
    const auto id=library->createPackWithMemory("ZIP fixture source","1.20.1","Vanilla","",2048,false);
    const auto folder=library->ensurePackFolder(id);
    const auto write=[](const QString &path,const QByteArray &bytes) {
        QFile f(path);
        return f.open(QIODevice::NewOnly|QIODevice::WriteOnly) && f.write(bytes)==bytes.size();
    };
    if(id.isEmpty() || folder.isEmpty() || !QDir(folder).mkpath("game/config") ||
       !QDir(folder).mkpath("game/saves/test") || !write(folder+"/game/config/sample.txt","local ZIP contents") ||
       !write(folder+"/game/saves/test/private.txt","excluded world")) return 198;
    wait(40);
    auto *exportButton=center->findChild<QObject *>("FriendsExportZip");
    auto *importButton=center->findChild<QObject *>("FriendsImportZip");
    auto *choose=find("FriendsZipPackChoice"), *save=find("FriendsZipSavePicker"), *form=find("FriendsZipExportForm");
    if(!choose || !save || !form || !click(exportButton) || !form->property("visible").toBool()) return 199;
    const auto qmlValue=[](const QVariant &v){return v.metaType()==QMetaType::fromType<QJSValue>()?v.value<QJSValue>().toVariant():v;};
    const auto choices=qmlValue(window->property("friendsZipPacks")).toList();
    int index=0;
    while(index<choices.size() && choices[index].toMap()["id"]!=id) ++index;
    if(index>=choices.size() || !choose->setProperty("currentIndex",index) ||
       !click(find("FriendsZipChooseDestination")) || !save->property("visible").toBool() ||
       save->property("packId").toString()!=id) return 200;
    const auto target=QUrl::fromLocalFile(output.filePath("local.zip"));
    if(!save->setProperty("selectedFile",target) || !QMetaObject::invokeMethod(save,"accepted") ||
       !library->packExportBusy() || !QMetaObject::invokeMethod(save,"close")) return 201;
    for(int i=0;i<100 && library->packExportBusy();++i) wait(30);
    if(library->packExportBusy() || !QFile::exists(target.toLocalFile()) ||
       !window->property("friendsZipStatus").toString().contains(QStringLiteral("ZIP сохранён")) ||
       !click(importButton)) return 202;
    auto *entry=find("packEntry"), *importPicker=find("packEntryArchivePicker"), *submit=find("packEntrySubmit");
    if(!entry || !importPicker || !submit || !entry->property("friendZipOnly").toBool() ||
       !importPicker->property("visible").toBool() || !QMetaObject::invokeMethod(importPicker,"reject")) return 203;
    wait(220);
    if(entry->property("visible").toBool() || library->sharedImportBusy() || library->total()!=count+1 ||
       !click(importButton)) return 204;
    if(!importPicker->setProperty("selectedFile",target) || !QMetaObject::invokeMethod(importPicker,"accepted") ||
       !QMetaObject::invokeMethod(importPicker,"close")) return 205;
    for(int i=0;i<100 && library->archiveInspectBusy();++i) wait(30);
    auto *trust=find("packEntryArchiveTrust");
    if(!trust || !trust->property("visible").toBool() || qmlValue(entry->property("archivePreview")).toMap()["fingerprint"].toString().isEmpty() ||
       submit->property("enabled").toBool() || !QMetaObject::invokeMethod(entry,"submit") ||
       library->sharedImportBusy() || library->total()!=count+1) return 206;
    QString imported;
    const auto previousPage=window->property("currentPage");
    QMetaObject::Connection connected=QObject::connect(library,&Library::sharedImportFinished,window,
        [&](const QString &value,const QString &){imported=value;});
    constexpr int selectedMemory=3072;
    const bool reviewed=entry->setProperty("packName","ZIP fixture restored") &&
        QMetaObject::invokeMethod(trust,"click") && click(submit) &&
        entry->property("stage")=="memory" && !library->sharedImportBusy() && library->total()==count+1 &&
        QMetaObject::invokeMethod(entry,"selectRam",Q_ARG(int,selectedMemory)) &&
        entry->property("selectedRamMiB").toInt()==selectedMemory;
    const bool ready=reviewed && click(submit);
    auto *libraryPage=find("libraryPage");
    const auto background=libraryPage?qmlValue(libraryPage->property("backgroundArchive")).toMap():QVariantMap{};
    const bool dispatched=library->sharedImportBusy() && libraryPage &&
        libraryPage->property("backgroundArchiveActive").toBool() &&
        background.value("title").toString()=="ZIP fixture restored" &&
        window->property("currentPage")==previousPage;
    for(int i=0;ready && i<100 && (library->sharedImportBusy() || entry->property("visible").toBool());++i) wait(30);
    QObject::disconnect(connected);
    if(!ready || !dispatched || library->sharedImportBusy() || imported.isEmpty() || imported==id || library->total()!=count+2 ||
       library->previewPack(imported).value("memory").toInt()!=selectedMemory ||
       !fixture.valid || fixture.chatSends || fixture.relayChunks || fixture.relayCompletes) return 207;
    const auto restored=library->ensurePackFolder(imported);
    QFile config(restored+"/game/config/sample.txt");
    if(restored.isEmpty() || !config.open(QIODevice::ReadOnly) || config.readAll()!="local ZIP contents" ||
       QFile::exists(restored+"/game/saves/test/private.txt") || window->property("currentPage")!=previousPage ||
       entry->property("visible").toBool()) return 208;
    std::puts("Friends ZIP: real activity buttons, cancel, trust gate, local export/import, preserved config, excluded world; no relay writes.");
    return 0;
}

inline int capture(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                   WitherTime &service,WitherTimeFixture &fixture,const QString &output) {
    using InterfaceMotionUi::wait;
    auto *window=qobject_cast<QQuickWindow *>(root);
    QDir dir(output);
    if(!window || !dir.mkpath(".") || !window->setProperty("currentPage",QStringLiteral("profile"))) return 181;
    const auto dpr=window->devicePixelRatio();
    const bool narrow=qEnvironmentVariableIntValue("WITHER_SOCIAL_VISUAL_NARROW")==1;
    const int sceneWidth=narrow ? 578 : 836;
    const auto sceneName=fixture.signedVisualFixture["state"].toString();
    const bool chatScene=sceneName.isEmpty();
    const bool inbox=!chatScene && qEnvironmentVariableIntValue("WITHER_VISUAL_INBOX")==1;
    if(inbox) service.enableRequestPolling(true);
    if(qAbs(dpr-1)>0.001 && qAbs(dpr-1.25)>0.001) return 181;
    window->setProperty("winter",false);
    window->setProperty("guideMotion",false);
    if(narrow) window->setMinimumWidth(720);
    window->resize(narrow?800:1090,1250);
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(0,&app,[window]{window->setProperty("currentPage",QStringLiteral("friends"));});
    });
    QTimer::singleShot(100,&app,[&]{
        int code=[&]() {
            const auto click=[](QObject *o){return o && o->property("enabled").toBool() && QMetaObject::invokeMethod(o,"clicked");};
            const auto find=[&](){return qobject_cast<QQuickItem *>(activeFriends(window));};
            if(!click(window->findChild<QObject *>("profileMicrosoft"))) return 182;
            QQuickItem *center=nullptr;
            for(int i=0;i<100 && (!center || service.friendsBusy() || service.friendsRoster().isEmpty());++i) {
                wait(40);
                center=find();
            }
            if(!center || service.friendsRoster().isEmpty()) return 183;
            if(inbox) {
                for(int i=0;i<100 && (service.friendRequestsBusy() || service.friendRequests().isEmpty());++i) wait(30);
                if(service.friendRequests().value("incoming").toList().size()!=2 ||
                   service.openRequestProfile("50500000-0000-4000-8000-000000000001")) return 209;
            }
            if(chatScene) {
                if(!click(center->findChild<QObject *>("FriendsMessagesTab"))) return 183;
                for(int i=0;i<100 && (service.chatBusy() || !service.chatLoaded() || service.chatLines().size()!=3);++i) wait(40);
                const auto lines=service.chatLines();
                if(!fixture.valid || lines.size()!=3 || lines[0].toMap()["text"]!="Expired fixture" ||
                   !lines[0].toMap()["sharedPack"].toBool() || !lines[0].toMap()["attachment"].toMap().isEmpty() ||
                   lines[1].toMap()["attachment"].toMap()["name"]!="Chat preview fixture" ||
                   !lines[2].toMap()["mine"].toBool()) return 184;
            }
            for(int i=0;i<6 && qAbs(center->width()-sceneWidth)>0.51;++i) {
                window->resize(window->width()+qRound(sceneWidth-center->width()),window->height());
                wait(150);
            }
            if(qAbs(center->width()-sceneWidth)>0.51) {
                std::fprintf(stderr,"Visual viewport %.2f expected %d at outer width %d\n",
                             double(center->width()),sceneWidth,window->width());
                return 185;
            }
            QFile layouts(dir.filePath("qt-layout.csv"));
            if(!layouts.open(QIODevice::WriteOnly|QIODevice::Truncate)) return 186;
            QTextStream meta(&layouts);
            meta<<"theme,width,height,logical_width,logical_height,scale,chat_rows,friend_reads,history_reads\n";
            const QStringList themes{"Twilight","Glacier","Pine","Tide","Obsidian"};
            for(int t=0;t<themes.size();++t) {
                if(!window->setProperty("currentTheme",t)) return 187;
                wait(180);
                auto *tools=InterfaceMotionUi::visual(center,QStringLiteral("FriendsToolbarGrid"));
                auto *pub=InterfaceMotionUi::visual(center,QStringLiteral("FriendsToolbarPublic"));
                auto *codes=InterfaceMotionUi::visual(center,QStringLiteral("FriendsToolbarCodes"));
                if(!tools || !pub || !codes || tools->property("stack").toBool()!=narrow ||
                   qAbs(codes->mapToScene({codes->width(),0}).x()-tools->mapToScene({tools->width(),0}).x())>1 ||
                   (narrow ? codes->mapToScene({0,0}).y()<pub->mapToScene({0,pub->height()}).y()+5
                           : qAbs(codes->mapToScene({0,0}).y()-pub->mapToScene({0,0}).y())>1.5))
                    return 193;
                if(!chatScene) {
                    const auto get=[&](const QString &name){return InterfaceMotionUi::visual(center,name);};
                    const auto playing=sceneName=="Playing";
                    auto *rail=window->findChild<QObject *>("railFriendsPlayingCount");
                    auto *title=get(QStringLiteral("FriendsActivityTitle"));
                    auto *message=get(QStringLiteral("FriendsWriteFromActivity"));
                    if(!rail || rail->property("text").toString()!=(playing?"1":"0") || !title || !message ||
                       message->property("enabled").toBool()!=(sceneName!="Empty") || fixture.chatReads) return 194;
                    if(playing) {
                        auto *row=get(QStringLiteral("FriendsRosterActivity"));
                        auto *group=get(QStringLiteral("FriendsRosterGroup"));
                        auto *badge=get(QStringLiteral("FriendsSessionBadge"));
                        const auto packs=fixture.signedVisualFixture["roster"].toObject()["friends"].toArray();
                        const auto expected=packs.first().toObject()["pack_title"].toString();
                        if(!row || !group || !badge || expected.isEmpty() ||
                           title->property("text").toString()!=expected || !row->property("text").toString().contains(expected) ||
                           group->property("text").toString()!=QStringLiteral("СЕЙЧАС ИГРАЮТ") ||
                           badge->property("text").toString()!=QStringLiteral("В игре 0 сек") ||
                           title->property("contentHeight").toDouble()>title->height()+1 ||
                           row->property("contentHeight").toDouble()>row->height()+1) {
                            std::fprintf(stderr,"Playing fixture: title=%s row=%s group=%s badge=%s expected=%s; heights %.2f/%.2f %.2f/%.2f\n",
                                qPrintable(title->property("text").toString()),
                                row?qPrintable(row->property("text").toString()):"<missing>",
                                group?qPrintable(group->property("text").toString()):"<missing>",
                                badge?qPrintable(badge->property("text").toString()):"<missing>", qPrintable(expected),
                                title->property("contentHeight").toDouble(),title->height(),
                                row?row->property("contentHeight").toDouble():-1.,row?row->height():-1.);
                            return 195;
                        }
                    } else if(sceneName=="Hidden" || sceneName=="Offline") {
                        const bool hidden=sceneName=="Hidden";
                        auto *row=get(QStringLiteral("FriendsRosterActivity"));
                        auto *status=get(QStringLiteral("FriendsActivityStatus"));
                        if(!row || !status || get(QStringLiteral("FriendsSessionBadge")) ||
                           title->property("text")!="Fixture_Friend" ||
                           row->property("text").toString()!=(hidden?QStringLiteral("Активность скрыта"):QStringLiteral("Не в сети")) ||
                           status->property("text").toString()!=(hidden?QStringLiteral("Активность недоступна"):QStringLiteral("Не в сети")) ||
                           bool(get(QStringLiteral("FriendsDetailTotal")))==hidden) return 210;
                    } else {
                        auto *empty=get(QStringLiteral("FriendsRosterEmpty"));
                        if(!empty || !empty->property("text").toString().contains(QStringLiteral("Создай код")) ||
                           title->property("text").toString()!="Wither") return 196;
                    }
                }
                if(chatScene) {
                auto *viewport=InterfaceMotionUi::visual(center,QStringLiteral("FriendsChatViewport"));
                if(!viewport || viewport->height()<250 || viewport->height()>310.1) return 190;
                const QRectF lane=viewport->mapRectToScene({0,0,viewport->width(),viewport->height()});
                QList<QQuickItem *> bubbles;
                const auto inspect=[&](auto self,QQuickItem *item)->void {
                    if(item->objectName()==QStringLiteral("FriendsChatBubble")) bubbles.append(item);
                    for(auto *child:item->childItems()) self(self,child);
                };
                inspect(inspect,viewport);
                if(bubbles.size()!=3) return 191;
                for(auto *bubble:bubbles) {
                    const auto box=bubble->mapRectToScene({0,0,bubble->width(),bubble->height()});
                    auto *meta=InterfaceMotionUi::visual(bubble,QStringLiteral("FriendsChatMetadata"));
                    if(box.top()<lane.top()-1 || box.bottom()>lane.bottom()+1 || !meta ||
                       qAbs(box.right()-meta->mapRectToScene({0,0,meta->width(),meta->height()}).right()-10)>1.5)
                        return 192;
                }
                }
                auto frame=center->grabToImage();
                if(!frame) return 188;
                QEventLoop capture;
                QObject::connect(frame.data(),&QQuickItemGrabResult::ready,&capture,&QEventLoop::quit);
                QTimer::singleShot(2200,&capture,&QEventLoop::quit);
                capture.exec();
                if(qAbs(frame->image().width()-qCeil(sceneWidth*dpr))>1 || frame->image().isNull()) {
                    std::fprintf(stderr,"Returned image %dx%d at scale %.2f for logical width %d\n",
                                 frame->image().width(),frame->image().height(),double(dpr),sceneWidth);
                    return 189;
                }
                const auto prefix=chatScene ? QStringLiteral("Qt-Matched-Chat-") : "Qt-"+sceneName+"-";
                if(!frame->saveToFile(dir.filePath(prefix+themes[t]+".png"))
                   || !fixture.valid || fixture.chatSends || fixture.relayChunks || fixture.relayCompletes) return 189;
                meta<<themes[t]<<","<<frame->image().width()<<","<<frame->image().height()<<","
                    <<center->width()<<","<<center->height()<<","<<dpr<<","
                    <<service.chatLines().size()<<","<<fixture.friendsReads<<","<<fixture.chatReads<<"\n";
            }
            if(inbox && sceneName=="Hidden") {
                auto *open=center->findChild<QObject *>("FriendsRequestsTab");
                const auto item=[&](const QString &key){return InterfaceMotionUi::visual(window->contentItem(),key);};
                if(!click(open)) return 211;
                for(const QString &key:{QStringLiteral("Incoming"),QStringLiteral("Sent")}) {
                    if(key=="Sent" && !click(item("NicknameRequestsOutgoing"))) return 212;
                    wait(320);
                    for(int i=0;i<100 && service.friendRequestsBusy();++i) wait(30);
                    auto *area=item("RequestsBody");
                    if(!area || !item("NicknameRequestsIncoming") || !item("NicknameRequestsOutgoing") ||
                       !area->parentItem() || !area->parentItem()->hasActiveFocus() ||
                       (key=="Incoming")!=bool(item("FriendAccept-50500000-0000-4000-8000-000000000001")) ||
                       (key=="Sent")!=bool(item("FriendSentDate")) ||
                       service.openRequestProfile("50500000-0000-4000-8000-000000000003")) return 213;
                    for(int t=0;t<themes.size();++t) {
                        if(!window->setProperty("currentTheme",t)) return 187;
                        wait(180);
                        auto shot=area->parentItem()->grabToImage();
                        if(!shot) return 214;
                        QEventLoop loop;
                        QObject::connect(shot.data(),&QQuickItemGrabResult::ready,&loop,&QEventLoop::quit);
                        QTimer::singleShot(2200,&loop,&QEventLoop::quit);
                        loop.exec();
                        if(!shot->saveToFile(dir.filePath("Qt-"+key+"-"+themes[t]+".png"))) return 215;
                    }
                    if(key=="Incoming") {
                        auto *dialog=window->findChild<QObject *>("profileDialog");
                        if(!dialog || !click(item("FriendProfile-50500000-0000-4000-8000-000000000001"))) return 218;
                        for(int i=0;i<80 && !service.publicFriendNotice().contains(QStringLiteral("закрыт"));++i) wait(30);
                        if(!dialog->property("visible").toBool() || fixture.publicReads!=1 ||
                           !service.publicFriendNotice().contains(QStringLiteral("закрыт")) ||
                           !QMetaObject::invokeMethod(dialog,"close")) return 219;
                        wait(260);
                    }
                }
                if(!click(item("RequestsClose"))) return 216;
                wait(300);
                if(item("RequestsBody") || fixture.requestReplies || fixture.chatSends || !fixture.valid ||
                   !open->property("activeFocus").toBool() || center->property("tab").toInt()==3) return 217;
            }
            if (qEnvironmentVariableIntValue("WITHER_SOCIAL_LOCAL_ZIP")==1 && sceneName=="Playing")
                return localZipRoundtrip(window,center,fixture);
            return 0;
        }();
        std::fprintf(stderr,"Matched synthetic chat exit=%d, friends=%d history=%d writes=%d width=%d\n",
                     code,fixture.friendsReads,fixture.chatReads,fixture.readWrites,window->width());
        app.exit(code);
    });
    return app.exec();
}
}
