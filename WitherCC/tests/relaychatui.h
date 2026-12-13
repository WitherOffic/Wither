#pragma once
#include "witherchatui.h"
#include "../src/relayreceive.h"
#include "../src/screenshotgallery.h"
#include <QCryptographicHash>
#include <QTemporaryDir>
#include <QFile>
#include <QQuickItem>
#include "../src/library.h"

inline int testRelayChat(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                         WitherTime &service,WitherTimeFixture &fixture) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    QTemporaryDir storage;
    const auto target=QUrl::fromLocalFile(storage.filePath("received.zip"));
    const QString peer="20200000-0000-4000-8000-000000000001",key="9007199254740993";
    if(!window || !storage.isValid() || !root->setProperty("currentPage",QStringLiteral("profile"))) return 630;
    auto *library=qobject_cast<Library *>(root->property("libraryModel").value<QObject *>());
    if(!library || library->fixtureMode()) return 643;
    const auto previousTotal=library->total();
    QString addedPack;
    QObject::connect(&service,&WitherTime::friendPackImported,&app,[&](const QString &id){addedPack=id;});
    int step=0;
    const auto click=[](QObject *o){return o && o->property("enabled").toBool() && QMetaObject::invokeMethod(o,"clicked");};
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(0,&app,[&]{root->setProperty("currentPage",QStringLiteral("friends"));});
    });
    QTimer tick;
    const auto shots=qEnvironmentVariable("WITHER_RELAY_SHOTS");
    int theme=0;
    const auto find=[](auto self,QQuickItem *item,const QString &name)->QQuickItem * {
        if(!item) return nullptr;
        if(item->objectName()==name) return item;
        for(auto *child:item->childItems()) if(auto *match=self(self,child,name)) return match;
        return nullptr;
    };
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        const auto fail=[&](int code){
            std::fprintf(stderr,"Relay chat step %d code %d config %d chunks %d %s\n",step,code,
                fixture.relayConfigs,fixture.relayChunks,qUtf8Printable(service.relayNotice()));
            app.exit(code);
        };
        auto *center=activeFriends(window);
        if(!center || service.friendsRoster().isEmpty()) return;
        const auto start=[&] {
            return QMetaObject::invokeMethod(center,"finishAttachmentSave",Q_ARG(QString,peer),
                Q_ARG(QString,key),Q_ARG(QUrl,target));
        };
        if(!fixture.valid || fixture.chatSends) {fail(631);return;}
        if(step==0) {
            if(!click(center->findChild<QObject *>("FriendsMessagesTab"))) {fail(632);return;}
        } else if(step==1) {
            if(!service.chatLoaded() || service.chatBusy()) return;
            const auto row=service.chatLines().value(0).toMap();
            auto *action=find(find,window->contentItem(),"WitherFriendChatDownload");
            if(!action) return;
            if(row["attachmentId"]!=key || row.contains("share_code") || row.contains("Ticket") || row.contains("Key") ||
               row["attachment"].toMap()["name"]!="Relay Fixture" ||
               service.saveChatAttachment("20200000-0000-4000-8000-000000000002",key,target) ||
               service.saveChatAttachment(peer,"9007199254740992",target) || fixture.relayConfigs) {fail(633);return;}
            if(!action->property("enabled").toBool()) {fail(634);return;}
            if(!shots.isEmpty() && theme<6) {
                if(theme>0 && !window->grabWindow().save(QDir(shots).filePath("Relay-"+QString::number(theme-1)+".png"))) {fail(635);return;}
                if(theme<5) root->setProperty("currentTheme",theme);
                ++theme;return;
            }
            if(!click(action)) {fail(636);return;}
            auto *confirm=center->findChild<QObject *>("FriendsAttachmentConfirm");
            auto *approve=confirm?confirm->findChild<QObject *>("FriendsAttachmentContinue"):nullptr;
            auto *trust=confirm?confirm->findChild<QObject *>("FriendsAttachmentTrust"):nullptr;
            if(!approve || !trust || approve->property("enabled").toBool() ||
               !trust->setProperty("checked",true) || !approve->property("enabled").toBool() || fixture.relayConfigs ||
               !QMetaObject::invokeMethod(confirm,"reject") || !start() || !service.relayBusy()) {fail(636);return;}
        } else if(step==2) {
            if(service.relayBusy()) return;
            if(fixture.relayChunks!=1 || QFile::exists(target.toLocalFile()) ||
               !service.relayNotice().contains(QStringLiteral("расшифровать")) || !start() || !service.relayBusy()) {fail(637);return;}
        } else if(step==3 || step==4) {
            if(service.relayBusy()) return;
            QFile file(target.toLocalFile());
            if(!file.open(QIODevice::ReadOnly) || QCryptographicHash::hash(file.readAll(),QCryptographicHash::Sha256).toHex()!=
               fixture.relayFixture["sha"].toString().toLatin1() || fixture.relayChunks!=2) {fail(638);return;}
            file.close();
            if(step==3) {
                if(!service.relayNotice().contains(QStringLiteral("ZIP сохранён")) || !start() || !service.relayBusy()) {fail(639);return;}
            } else {
                if(fixture.relayConfigs!=3 || !service.relayNotice().contains(QStringLiteral("не заменяются")) ||
                   !QDir(storage.path()).entryList(QDir::Dirs|QDir::Hidden|QDir::NoDotAndDotDot).isEmpty()) {fail(640);return;}
                if(library->total()!=previousTotal || fixture.relayCompletes!=0) {fail(644);return;}
            }
        } else if(step==5 || step==7) {
            if(step==7 && !service.relayPackReview().isEmpty()) return;
            auto *action=find(find,window->contentItem(),"WitherFriendChatDownload");
            if(!click(action)) {fail(645);return;}
            auto *confirm=center->findChild<QObject *>("FriendsAttachmentConfirm");
            auto *approve=confirm?confirm->findChild<QObject *>("FriendsAttachmentContinue"):nullptr;
            auto *trust=confirm?confirm->findChild<QObject *>("FriendsAttachmentTrust"):nullptr;
            if(!approve || !trust || approve->property("enabled").toBool() ||
               !trust->setProperty("checked",true) || !click(approve)) {fail(646);return;}
        } else if(step==6 || step==8) {
            if(service.relayBusy()) return;
            auto *review=center->findChild<QObject *>("FriendsReceivedPackReview");
            auto *name=review?review->findChild<QObject *>("FriendsReceivedPackName"):nullptr;
            auto *import=review?review->findChild<QObject *>("FriendsReceivedPackImport"):nullptr;
            const auto picked=service.relayPackReview();
            if(picked["peer"]!=peer || picked["id"]!=key || picked["name"].toString().isEmpty() ||
               picked["game"].toString().isEmpty() || picked.contains("raw") || picked.contains("ticket") ||
               !review || !review->property("visible").toBool() || !name || !import ||
               library->total()!=previousTotal || fixture.relayCompletes!=0 ||
               service.importChatPack("20200000-0000-4000-8000-000000000002",key,"Wrong peer",4096)) {fail(647);return;}
            if(step==6) {
                if(!QMetaObject::invokeMethod(review,"reject")) {fail(648);return;}
            } else {
                if(!name->setProperty("text",QStringLiteral("Fixture received pack")) || !click(import)) {fail(649);return;}
            }
        } else if(step==9) {
            if(!fixture.relayCompletes) return;
            const auto pack=library->previewPack(addedPack);
            if(fixture.relayCompletes!=1 || addedPack.isEmpty() || library->total()!=previousTotal+1 ||
               pack.value("name").toString()!="Fixture received pack" || pack.value("prepared").toBool() ||
               !service.relayPackReview().isEmpty()) {fail(650);return;}
            std::puts("Chat relay: ZIP fallback; trust and second review; cancellation/wrong peer leave no pack; commit applies once, never prepares Java, then exactly one read-ticket completion.");
            app.exit(0);return;
        }
        ++step;
    });
    tick.start(100);
    QTimer::singleShot(100,&app,[&]{if(!click(root->findChild<QObject *>("profileMicrosoft"))) app.exit(641);});
    QTimer::singleShot(16000,&app,[&]{std::fprintf(stderr,"Relay chat timeout step=%d history=%d loaded=%d rows=%d\n",step,fixture.chatReads,int(service.chatLoaded()),int(service.chatLines().size()));app.exit(642);});
    return app.exec();
}


inline int testRelayScreenshot(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                               WitherTime &service,WitherTimeFixture &fixture) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    QTemporaryDir storage;
    const bool jpeg=fixture.relayFixture["format"]=="jpeg";
    const auto target=QUrl::fromLocalFile(storage.filePath(jpeg?"received.jpg":"received.png"));
    const QString peer="20200000-0000-4000-8000-000000000001",key="9007199254740993";
    if(!window || !storage.isValid() || !root->setProperty("currentPage",QStringLiteral("profile"))) return 650;
    const auto click=[](QObject *o){return o && o->property("enabled").toBool() && QMetaObject::invokeMethod(o,"clicked");};
    int step=0;
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(0,&app,[&]{root->setProperty("currentPage",QStringLiteral("friends"));});
    });
    QTimer tick;
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        const auto fail=[&](int code){
            std::fprintf(stderr,"Screenshot relay step=%d code=%d config=%d chunks=%d %s\n",step,code,
                         fixture.relayConfigs,fixture.relayChunks,qUtf8Printable(service.relayNotice()));
            app.exit(code);
        };
        auto *center=activeFriends(window);
        if(!center || service.friendsRoster().isEmpty()) return;
        auto *preview=center->findChild<QObject *>("FriendsScreenshotPreview");
        const auto findOpen=[](auto self,QQuickItem *item)->QQuickItem *{
            if(!item || !item->isVisible()) return nullptr;
            if(item->objectName()=="WitherChatScreenshotOpen") return item;
            for(auto *child:item->childItems()) if(auto *found=self(self,child)) return found;
            return nullptr;
        };
        const auto save=[&]{
            return QMetaObject::invokeMethod(center,"finishPictureSave",Q_ARG(QString,peer),Q_ARG(QString,key),Q_ARG(QUrl,target));
        };
        if(!preview || !fixture.valid || fixture.chatSends) {fail(651);return;}
        if(step==0) {
            if(!click(center->findChild<QObject *>("FriendsMessagesTab"))) {fail(652);return;}
        } else if(step==1) {
            if(!service.chatLoaded() || service.chatBusy()) return;
            auto *open=findOpen(findOpen,window->contentItem());
            if(!open) return;
            const auto row=service.chatLines().value(0).toMap();
            if(row["attachmentId"]!=key || row.contains("share_code") || row.contains("Ticket") || row.contains("Key") ||
               !row["attachment"].toMap()["screenshot"].toBool() ||
               service.openChatPicture("20200000-0000-4000-8000-000000000002",key) || fixture.relayConfigs ||
               !click(open) || !service.relayBusy()) {fail(653);return;}
        } else if(step==2) {
            if(service.relayBusy()) return;
            if(!service.relayPicture().isEmpty() || preview->property("visible").toBool() || QFile::exists(target.toLocalFile()) ||
               !service.relayNotice().contains(QStringLiteral("расшифровать")) ||
               !click(findOpen(findOpen,window->contentItem()))) {fail(654);return;}
        } else if(step==3) {
            if(service.relayBusy()) return;
            const auto picture=service.relayPicture();
            auto *image=preview->findChild<QObject *>("FriendsScreenshotImage");
            if(image && image->property("status").toInt()==2) return;
            ContentTransfer rejected;
            auto ambiguous=target;
            ambiguous.setQuery("fixture=1");
            if(RelayReceive::savePicture({"fixture",{},jpeg?"jpeg":"png",{}},ambiguous,rejected).isEmpty() ||
               QFile::exists(target.toLocalFile())) {fail(655);return;}
            if(fixture.relayChunks!=2 || picture.value("id")!=key || picture.value("format")!=(jpeg?"jpeg":"png") ||
               picture.value("name")!=(jpeg?"Fixture shot.jpg":"Fixture shot.png") || picture.contains("original") ||
               !picture.value("source").toString().startsWith("data:image/png;base64,") ||
               !preview->property("visible").toBool() || !image || image->property("status").toInt()!=1 ||
               QFile::exists(target.toLocalFile()) || service.saveChatPicture(peer,"wrong",target) || !save()) {fail(655);return;}
        } else if(step==4) {
            if(!QFile::exists(target.toLocalFile()) || service.relayNotice().isEmpty()) return;
            QFile file(target.toLocalFile());
            if(!file.open(QIODevice::ReadOnly) || QCryptographicHash::hash(file.readAll(),QCryptographicHash::Sha256).toHex()!=
               fixture.relayFixture["sha"].toString().toLatin1() ||
               !service.relayNotice().contains(QStringLiteral("Оригинал сохранён")) || !save()) {fail(656);return;}
        } else if(step==5) {
            if(!service.relayNotice().contains(QStringLiteral("не заменяются"))) return;
            if(!root->setProperty("currentPage",QStringLiteral("profile")) ||
               !service.relayPicture().isEmpty() || service.saveChatPicture(peer,key,target) ||
               !QDir(storage.path()).entryList(QDir::Dirs|QDir::Hidden|QDir::NoDotAndDotDot).isEmpty()) {fail(657);return;}
            std::printf("Screenshot relay (%s): verified chat card, peer guard, tampered chunk refused, internal viewer, byte-exact explicit save, safe no-overwrite, navigation clears image.\n",jpeg?"JPEG":"PNG");
            app.exit(0);
        }
        ++step;
    });
    tick.start(100);
    QTimer::singleShot(100,&app,[&]{if(!click(root->findChild<QObject *>("profileMicrosoft"))) app.exit(658);});
    QTimer::singleShot(16000,&app,[&]{std::fprintf(stderr,"Screenshot relay timeout step=%d\n",step);app.exit(659);});
    return app.exec();
}


inline int testRelayOutgoing(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                             WitherTime &service,WitherTimeFixture &fixture,ScreenshotGallery &gallery,const QString &pack) {
    auto *dialog=root->findChild<QObject *>("ShareRecipientDialog");
    auto *actions=root->findChild<QObject *>("packActions");
    if(!dialog || !actions || !root->setProperty("currentPage",QStringLiteral("profile"))) return 665;
    const auto click=[](QObject *o){return o && o->property("enabled").toBool() && QMetaObject::invokeMethod(o,"clicked");};
    int step=0;
    QTimer tick;
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        const auto fail=[&](int code){
            std::fprintf(stderr,"Outgoing fixture step=%d code=%d cfg=%d permit=%d put=%d sends=%d valid=%d %s\n",step,code,
                fixture.relayConfigs,fixture.relayPermits,fixture.relayPuts,fixture.relayOutgoingSends,int(fixture.valid),
                qUtf8Printable(service.outgoingNotice()));
            app.exit(code);
        };
        auto *picker=dialog->findChild<QObject *>("ShareRecipientPicker");
        auto *send=dialog->findChild<QObject *>("ShareRecipientSend");
        const auto choose=[&]{
            return picker && picker->setProperty("currentIndex",0) &&
                   QMetaObject::invokeMethod(picker,"activated",Q_ARG(int,0)) && click(send);
        };
        if(!fixture.valid) {fail(666);return;}
        if(step==0) {
            if(service.data().isEmpty()) return;
            if(!QMetaObject::invokeMethod(actions,"showFor",Q_ARG(QString,QStringLiteral("share")),Q_ARG(QString,pack)) ||
               !click(actions->findChild<QObject *>("SharePackToFriend")) || !dialog->property("visible").toBool()) {fail(667);return;}
        } else if(step==1) {
            if(service.outgoingBusy()) return;
            if(service.shareFriends().size()!=2 || !send || send->property("enabled").toBool() ||
               service.sendPackToFriend("20200000-0000-4000-8000-000000000033",pack) ||
               !choose() || !service.outgoingBusy()) {fail(668);return;}
        } else if(step==2) {
            if(service.outgoingBusy()) return;
            if(!service.canRetryShare() || fixture.relayPermits!=1 || fixture.relayPuts!=1 ||
               fixture.relayOutgoingSends!=1 || !click(send)) {fail(669);return;}
        } else if(step==3) {
            if(service.outgoingBusy() || dialog->property("visible").toBool()) return;
            if(service.canRetryShare() || fixture.relayPermits!=1 || fixture.relayPuts!=1 || fixture.relayOutgoingSends!=2 ||
               !QMetaObject::invokeMethod(actions,"close") ||
               !root->setProperty("currentPage",QStringLiteral("screenshots"))) {fail(670);return;}
        } else if(step==4) {
            if(gallery.busy() || gallery.shots().isEmpty()) return;
            auto *page=root->findChild<QObject *>("screenshotsPage");
            const auto shot=gallery.shots().first().toMap().value("id").toString();
            if(!page || shot.isEmpty() || !QMetaObject::invokeMethod(page,"askShare",Q_ARG(QString,shot)) ||
               !dialog->property("visible").toBool() || !dialog->property("screenshot").toBool()) {fail(671);return;}
        } else if(step==5) {
            if(service.outgoingBusy()) return;
            if(!send || send->property("enabled").toBool() || !choose()) {fail(672);return;}
        } else if(step==6) {
            if(service.outgoingBusy() || dialog->property("visible").toBool()) return;
            if(service.canRetryShare() || fixture.relayPermits!=2 || fixture.relayPuts!=2 ||
               fixture.relayOutgoingSends!=3 || !service.outgoingNotice().contains(QStringLiteral("отправлено"))) {fail(673);return;}
            if(!root->setProperty("currentPage",QStringLiteral("friends"))) {fail(676);return;}
        } else if(step==7) {
            auto *center=activeFriends(qobject_cast<QQuickWindow *>(root));
            if(!center || service.friendsRoster().isEmpty()) return;
            if(!click(center->findChild<QObject *>("FriendsMessagesTab"))) {fail(677);return;}
        } else if(step==8) {
            auto *center=activeFriends(qobject_cast<QQuickWindow *>(root));
            if(!center || !service.chatLoaded()) return;
            auto *attach=center->findChild<QObject *>("FriendsChatAttach");
            auto *popup=center->findChild<QObject *>("FriendsChatPackPicker");
            if(!popup || !click(attach) || !popup->property("visible").toBool() ||
               popup->property("fixedPeer").toString()!="20200000-0000-4000-8000-000000000001") {fail(678);return;}
        } else if(step==9) {
            if(service.outgoingBusy()) return;
            auto *center=activeFriends(qobject_cast<QQuickWindow *>(root));
            auto *popup=center?center->findChild<QObject *>("FriendsChatPackPicker"):nullptr;
            auto *options=popup?popup->findChild<QObject *>("FriendsChatPackOptions"):nullptr;
            auto *sendPack=popup?popup->findChild<QObject *>("FriendsChatPackSend"):nullptr;
            if(!options || !sendPack || sendPack->property("enabled").toBool() ||
               !options->setProperty("currentIndex",0) || !QMetaObject::invokeMethod(options,"activated",Q_ARG(int,0)) ||
               !sendPack->property("enabled").toBool() || !QMetaObject::invokeMethod(popup,"reject") ||
               fixture.relayPermits!=2 || fixture.relayPuts!=2 || fixture.relayOutgoingSends!=3) {fail(679);return;}
            std::printf("Outgoing share UI: ZIP and actual gallery %s, scoped encrypted transfer, matching file digest, retry without re-upload, and chat attachment picker bound to the active peer.\n",
                        fixture.relayFixture["format"]=="jpeg"?"JPEG":"PNG");
            app.exit(0);
        }
        ++step;
    });
    tick.start(100);
    QTimer::singleShot(100,&app,[&]{if(!click(root->findChild<QObject *>("profileMicrosoft"))) app.exit(674);});
    QTimer::singleShot(18000,&app,[&]{std::fprintf(stderr,"Outgoing fixture timeout step=%d %s\n",step,qUtf8Printable(service.outgoingNotice()));app.exit(675);});
    return app.exec();
}


inline int testRelayCode(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                         WitherTime &service,WitherTimeFixture &fixture) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    auto *library=qobject_cast<Library *>(root->property("libraryModel").value<QObject *>());
    if(!window || !library || library->fixtureMode()) return 730;
    const auto previousTotal=library->total();
    const QByteArray id="0123456789abcdef0123456789abcdef";
    const auto raw=[&](qint64 expiry,bool picture) {
        fixture.relayTicket=id+'.'+QByteArray::number(fixture.relayFixture["bytes"].toInteger())+
            '.'+QByteArray::number(expiry)+".r."+QByteArray(64,'a');
        const auto data=QJsonDocument(QJsonObject{{"Key",fixture.relayFixture["key"]},{"Digest",fixture.relayFixture["sha"]},
            {"Ticket",QString::fromLatin1(fixture.relayTicket)},{"Preview",QJsonObject{{"Name","Relay Fixture"},
            {"Kind",picture?"screenshot":"pack"},{"ModCount",1}}}}).toJson(QJsonDocument::Compact);
        return "wither-share:"+QString::fromLatin1(data.toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals));
    };
    const auto now=QDateTime::currentSecsSinceEpoch();
    const auto expired=raw(now-1,false), screenshot=raw(now+600,true), code=raw(now+600,false);
    const auto direct=[&](qint64 expiry) {
        const auto body=QJsonDocument(QJsonObject{{"Ip","2606:4700::1111"},{"Port",47123},{"Size",712},
            {"Internet",true},{"Expires",expiry},{"Key",QString(64,'c')},{"Digest",QString(64,'d')},
            {"Cert",QString(64,'e')}}).toJson(QJsonDocument::Compact);
        return "wither-net:"+QString::fromLatin1(body.toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals));
    };
    const auto liveDirect=direct(now+600),expiredDirect=direct(now-2);
    if(service.preparePackCode(code,true)) return 731;
    root->setProperty("currentPage",QStringLiteral("profile"));
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(0,&app,[&]{root->setProperty("currentPage",QStringLiteral("friends"));});
    });
    int step=0;
    QTimer tick;
    const auto click=[](QObject *o){return o && o->property("enabled").toBool() && QMetaObject::invokeMethod(o,"clicked");};
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        auto fail=[&](int rc){std::fprintf(stderr,"Code receive step=%d err=%d cfg=%d chunks=%d notice=%s\n",
            step,rc,fixture.relayConfigs,fixture.relayChunks,qUtf8Printable(service.relayNotice()));app.exit(rc);};
        auto *center=activeFriends(window);
        if(!center || service.friendsRoster().isEmpty() || !center->property("liveCodeOpen").toBool()) return;
        if(!fixture.valid || fixture.chatSends || fixture.chatReads) {fail(732);return;}
        if(step==0 || step==2 || step==4) {
            if(service.relayBusy()) return;
            auto *open=center->findChild<QObject *>("FriendsOpenPackCode");
            auto *form=center->findChild<QObject *>("FriendsPackCodeDialog");
            auto *input=form?form->findChild<QObject *>("FriendsPackCodeInput"):nullptr;
            auto *trust=form?form->findChild<QObject *>("FriendsPackCodeTrust"):nullptr;
            auto *submit=form?form->findChild<QObject *>("FriendsPackCodeDownload"):nullptr;
            if(!form || !input || !trust || !submit || !click(open)) {fail(733);return;}
            if(step==0) {
                if(!service.inspectPackCode(expired).isEmpty() || !service.inspectPackCode(screenshot).isEmpty() ||
                   service.preparePackCode(expired,true) || service.preparePackCode(screenshot,true) ||
                   service.preparePackCode(code,false) || fixture.relayConfigs) {fail(734);return;}
                // Changing the text discards prior consent. Never connect to the displayed sample address.
                auto *directNotice=form->findChild<QObject *>("FriendsPackCodeDirectNotice");
                if(!directNotice || !service.inspectPackCode(liveDirect).value("internetDirect").toBool() ||
                   !service.inspectPackCode(expiredDirect).isEmpty() || service.preparePackCode(expiredDirect,true) ||
                   !input->setProperty("text",liveDirect) || !directNotice->property("visible").toBool() ||
                   submit->property("enabled").toBool() || !trust->setProperty("checked",true) ||
                   !submit->property("enabled").toBool() || !input->setProperty("text",expiredDirect) ||
                   trust->property("checked").toBool() || directNotice->property("visible").toBool() ||
                   submit->property("enabled").toBool() || service.relayBusy() || fixture.relayConfigs) {fail(742);return;}
                std::puts("Direct code: valid preview, IP warning, no implicit consent; expired code refused.");
            }
            if(!input->setProperty("text",code) || submit->property("enabled").toBool() ||
               !trust->setProperty("checked",true) || !click(submit) || !service.relayBusy()) {fail(735);return;}
        } else if(step==1) {
            if(service.relayBusy()) return;
            if(fixture.relayChunks!=1 || !service.relayPackReview().isEmpty() ||
               library->total()!=previousTotal || fixture.relayCompletes) {fail(736);return;}
        } else if(step==3 || step==5) {
            if(service.relayBusy()) return;
            const auto review=service.relayPackReview();
            auto *popup=center->findChild<QObject *>("FriendsReceivedPackReview");
            auto *name=popup?popup->findChild<QObject *>("FriendsReceivedPackName"):nullptr;
            auto *commit=popup?popup->findChild<QObject *>("FriendsReceivedPackImport"):nullptr;
            if(!review.value("byCode").toBool() || !popup || !popup->property("visible").toBool() ||
               review.contains("raw") || review.value("id").toString()!=QString::fromLatin1(id) ||
               library->total()!=previousTotal || fixture.relayCompletes ||
               service.importChatPack({},QString::fromLatin1(id),"Incorrect scope",2048) ||
               service.importPackCode("wrong-id","Incorrect ticket",2048)) {fail(737);return;}
            if(step==3) {
                if(!QMetaObject::invokeMethod(popup,"reject")) {fail(738);return;}
            } else if(!name || !name->setProperty("text",QStringLiteral("Manual fixture pack")) || !click(commit)) {fail(739);return;}
        } else if(step==6) {
            if(!fixture.relayCompletes) return;
            if(library->total()!=previousTotal+1 || fixture.relayCompletes!=1 || fixture.relayChunks!=3 ||
               !service.relayPackReview().isEmpty() || !fixture.valid) {fail(740);return;}
            std::puts("Manual relay: malformed scope, expired and screenshot refused; consent, integrity failure, review cancellation, and one explicit import/completion with no chat history or writes.");
            app.exit(0);
        }
        ++step;
    });
    tick.start(100);
    QTimer::singleShot(80,&app,[&]{if(auto *b=root->findChild<QObject *>("profileMicrosoft")) QMetaObject::invokeMethod(b,"clicked");});
    QTimer::singleShot(15000,&app,[&]{std::fprintf(stderr,"Code receive timeout at step %d\n",step);app.exit(741);});
    return app.exec();
}
inline int testLanCode(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                       WitherTime &service,WitherTimeFixture &fixture) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    auto *library=qobject_cast<Library *>(root->property("libraryModel").value<QObject *>());
    QFile source(qEnvironmentVariable("WITHER_LAN_CODE_FILE"));
    if(!window || !library || library->fixtureMode() || source.size()>1026 || !source.open(QIODevice::ReadOnly)) return 750;
    const auto code=QString::fromUtf8(source.readAll()).trimmed();
    source.close();
    const auto broken=[&](const QString &field,const QJsonValue &value) {
        auto body=QJsonDocument::fromJson(QByteArray::fromBase64(code.mid(12).toLatin1(),QByteArray::Base64UrlEncoding)).object();
        body.insert(field,value);
        return "wither-pack:"+QString::fromLatin1(QJsonDocument(body).toJson(QJsonDocument::Compact)
            .toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals));
    };
    const auto badPin=broken("Cert",QString(64,'f')),badDigest=broken("Digest",QString(64,'f'));
    const auto publicIp=broken("Ip","8.8.8.8");
    if(!service.inspectPackCode(publicIp).isEmpty() || service.inspectPackCode(code).isEmpty()) return 751;
    const auto total=library->total();
    QString added;
    QObject::connect(&service,&WitherTime::friendPackImported,&app,[&](const QString &id){added=id;});
    root->setProperty("currentPage",QStringLiteral("profile"));
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(0,&app,[&]{root->setProperty("currentPage",QStringLiteral("friends"));});
    });
    int step=0;
    QTimer tick;
    const auto click=[](QObject *o){return o && o->property("enabled").toBool() && QMetaObject::invokeMethod(o,"clicked");};
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        auto fail=[&](int rc){std::fprintf(stderr,"LAN receive step=%d err=%d notice=%s\n",
            step,rc,qUtf8Printable(service.relayNotice()));app.exit(rc);};
        auto *center=activeFriends(window);
        if(!center || service.friendsRoster().isEmpty() || !center->property("liveCodeOpen").toBool()) return;
        if(!fixture.valid || fixture.relayConfigs || fixture.relayChunks || fixture.relayCompletes ||
           fixture.chatSends || fixture.chatReads) {fail(752);return;}
        if(service.relayBusy()) return;
        if(step==0 || step==2 || step==4) {
            auto *open=center->findChild<QObject *>("FriendsOpenPackCode");
            auto *form=center->findChild<QObject *>("FriendsPackCodeDialog");
            auto *input=form?form->findChild<QObject *>("FriendsPackCodeInput"):nullptr;
            auto *trust=form?form->findChild<QObject *>("FriendsPackCodeTrust"):nullptr;
            auto *submit=form?form->findChild<QObject *>("FriendsPackCodeDownload"):nullptr;
            if(!form || !input || !trust || !submit || !click(open)) {fail(753);return;}
            if(!input->setProperty("text",step==0?badPin:step==2?badDigest:code) || submit->property("enabled").toBool() ||
               !trust->setProperty("checked",true) || !click(submit) || !service.relayBusy()) {fail(754);return;}
        } else if(step==1 || step==3) {
            if(library->total()!=total || !service.relayPackReview().isEmpty() ||
               !service.relayNotice().contains(step==1?QStringLiteral("Сертификат"):QStringLiteral("Контрольная сумма"))) {
                fail(755);return;
            }
        } else if(step==5) {
            const auto review=service.relayPackReview();
            auto *popup=center->findChild<QObject *>("FriendsReceivedPackReview");
            auto *name=popup?popup->findChild<QObject *>("FriendsReceivedPackName"):nullptr;
            auto *commit=popup?popup->findChild<QObject *>("FriendsReceivedPackImport"):nullptr;
            if(!review.value("byCode").toBool() || !popup || !popup->property("visible").toBool() ||
               library->total()!=total || !name || !name->setProperty("text",QStringLiteral("LAN fixture pack")) || !click(commit)) {
               fail(756);return;
            }
        } else {
            const auto installed=library->previewPack(added);
            const auto base=library->friendPackRoot();
            QFile bytes(QDir(base).filePath("instances/"+added+"/game/config/tuning.toml"));
            if(library->total()!=total+1 || added.isEmpty() || installed.value("prepared").toBool() ||
               installed.value("name").toString()!="LAN fixture pack" ||
               !bytes.open(QIODevice::ReadOnly) || bytes.readAll()!="custom settings") {fail(757);return;}
            std::puts("WPF LAN sender to Qt: wrong certificate and wrong digest rejected, no relay or chat calls, verified archive added once after consent, config preserved.");
            app.exit(0);
        }
        ++step;
    });
    tick.start(100);
    QTimer::singleShot(80,&app,[&]{if(auto *b=root->findChild<QObject *>("profileMicrosoft")) QMetaObject::invokeMethod(b,"clicked");});
    QTimer::singleShot(35000,&app,[&]{std::fprintf(stderr,"LAN receive timeout at step %d\n",step);app.exit(758);});
    return app.exec();
}
inline int testLanOffer(QGuiApplication &app,QObject *root,MinecraftAuthController &auth,
                       WitherTime &service,WitherTimeFixture &fixture,const QString &pack) {
    auto *window=qobject_cast<QQuickWindow *>(root);
    const auto path=qEnvironmentVariable("WITHER_LAN_OFFER_FILE");
    if(!window || path.isEmpty() || service.lanAddresses().isEmpty() || service.startLanShare(pack,service.lanAddresses().first())) return 760;
    root->setProperty("currentPage",QStringLiteral("profile"));
    QObject::connect(&auth,&MinecraftAuthController::authenticated,&app,[&]{
        QTimer::singleShot(0,&app,[&]{root->setProperty("currentPage",QStringLiteral("friends"));});
    });
    int step=0;
    QTimer tick;
    const auto click=[](QObject *o){return o && o->property("enabled").toBool() && QMetaObject::invokeMethod(o,"clicked");};
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{
        auto fail=[&](int rc){std::fprintf(stderr,"LAN offer step=%d err=%d notice=%s\n",
            step,rc,qUtf8Printable(service.lanSendNotice()));app.exit(rc);};
        auto *center=activeFriends(window);
        if(!center || service.friendsRoster().isEmpty() || !center->property("liveCodeOpen").toBool()) return;
        if(!fixture.valid || fixture.relayConfigs || fixture.relayChunks || fixture.relayCompletes ||
           fixture.chatSends || fixture.chatReads) {fail(761);return;}
        auto *form=center->findChild<QObject *>("FriendsLanShareDialog");
        if(step==0) {
            auto *open=center->findChild<QObject *>("FriendsLanOpen");
            auto *packs=form?form->findChild<QObject *>("FriendsLanPack"):nullptr;
            auto *address=form?form->findChild<QObject *>("FriendsLanAddress"):nullptr;
            auto *start=form?form->findChild<QObject *>("FriendsLanStart"):nullptr;
            if(!form || !packs || !address || !start || !click(open) ||
               service.startLanShare(pack,"8.8.8.8") || !packs->setProperty("currentIndex",0) ||
               !address->setProperty("currentIndex",0) || !click(start)) {fail(762);return;}
        } else if(step==1) {
            const auto code=service.lanSendCode();
            if(code.isEmpty()) {
                if(!service.lanSendBusy()) fail(763);
                return;
            }
            QSaveFile offer(path);
            auto *background=form?form->findChild<QObject *>("FriendsLanBackground"):nullptr;
            if(!click(background) || !offer.open(QIODevice::WriteOnly) || offer.write(code.toUtf8())<1 || !offer.commit()) {fail(764);return;}
        } else if(step==2) {
            if(!QFileInfo::exists(path+".stop")) return;
            auto *stop=center->findChild<QObject *>("FriendsLanStopBackground");
            if(!click(stop)) {fail(765);return;}
        } else {
            if(service.lanSendBusy()) return;
            if(!service.lanSendCode().isEmpty()) {fail(766);return;}
            QFile done(path+".closed");
            if(!done.open(QIODevice::WriteOnly|QIODevice::NewOnly)) {fail(767);return;}
            done.close();
            std::puts("Qt LAN offer used an explicit local interface and stopped. No relay calls or chat activity.");
            app.exit(0);
        }
        ++step;
    });
    tick.start(100);
    QTimer::singleShot(80,&app,[&]{if(auto *b=root->findChild<QObject *>("profileMicrosoft")) QMetaObject::invokeMethod(b,"clicked");});
    QTimer::singleShot(40000,&app,[&]{std::fprintf(stderr,"LAN offer timeout at step %d\n",step);app.exit(768);});
    return app.exec();
}
