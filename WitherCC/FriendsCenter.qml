import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs as Native
import "LibraryArtwork.js" as Wpf
import "WorkshopCatalog.js" as Cosmetics
import "ChatEmoji.js" as ChatEmoji

ColumnLayout {
    id: center
    objectName: "friendsCenter"
    readonly property bool hasUnsentInput: !!compose && (compose.text.length > 0 || compose.inputMethodComposing)
    required property var theme
    required property var social
    required property var profile
    required property var libraryModel
    required property int tab
    property string artwork: ""
    readonly property bool english: center.Window.window?.footerEnglish || false
    function words(ru: string, en: string): string { return english ? en : ru }
    readonly property bool tightChat: tab === 2 && width < 650
    property url ownFrame: ""
    property url ownFace: ""
    property Flickable rosterViewport: null
    property var ownRank: null
    readonly property var ownEquipped: profile.online && !social.fixtureMode ? (social.service?.shopState?.equipped || ({})) : ({})
    readonly property bool ownSeal: ownEquipped["1"]==="founder-frame" || ownEquipped["5"]==="nick-founder"
    function artFor(friend: var, kind: string, slot: int): string {
        if (!friend || friend.status==="hidden") return ""
        const key=friend.cosmetics?.[kind]
        return Cosmetics.artwork(key,slot)
    }
    function founderFace(friend: var): bool {
        return !!friend && friend.status!=="hidden" && friend.cosmetics?.frame==="founder-frame"
    }
    function creatorName(friend: var): bool {
        return !!friend && friend.status!=="hidden" && friend.cosmetics?.nickname==="nick-founder"
    }
    function faceFor(friend: var): string {
        if (!friend || friend.status==="hidden" || !social.service) return ""
        const revision=social.service.rosterPortraitRevision
        return social.service.rosterPortrait(friend.id) ||
            (social.service.publicFriend?.nick?.toLowerCase()===friend.nick.toLowerCase() ? (social.service.publicPortrait || "") : "")
    }
    function isPlaying(friend: var): bool {
        return !!friend && (friend.status==="playing" || (friend.status===undefined && !!friend.game))
    }
    readonly property var orderedFriends: available ? social.filtered : []
    readonly property color presenceInk: Qt.colorEqual(theme[16],"#00695E") ? "#215F4D" : "#A1DAC4"
    property string runningClientPack: ""
    property string selectedClientPack: ""
    readonly property var selected: social.selected
    readonly property string activeFriend: selected ? selected.id : ""
    // The roster and friend header stay on screen on Activity and Messages too.
    readonly property bool watchPortraits: visible && tab>=0 && tab<=2 && profile.online &&
        !social.fixtureMode && !!social.service
    function requestRosterPortraits() {
        if (!watchPortraits || !rosterViewport) return
        const ids = []
        if (selected && selected.status!=="hidden") ids.push(selected.id)
        // The delegates are laid out inside PreviewPage's outer Flickable. Preload
        // a few rows above and below it, not the whole account roster.
        for (let i=0; i<rosterEntries.count && ids.length<16; ++i) {
            const row = rosterEntries.itemAt(i)
            if (!row || row.height<=0 || row.modelData.status==="hidden" || ids.includes(row.modelData.id)) continue
            const top = row.mapToItem(rosterViewport,0,0).y
            if (top + row.height >= -175 && top <= rosterViewport.height + 175) ids.push(row.modelData.id)
        }
        social.service.watchRosterPortraits(ids)
    }
    Timer { id: portraitLayout; interval: 35; onTriggered: center.requestRosterPortraits() }
    onWatchPortraitsChanged: {
        if (watchPortraits) portraitLayout.restart()
        else {
            portraitLayout.stop()
            social.service?.watchRosterPortraits([])
        }
    }
    onHeightChanged: if(watchPortraits) portraitLayout.restart()
    Component.onDestruction: social.service?.watchRosterPortraits([])
    Connections {
        target: center.rosterViewport
        function onContentYChanged() { if(center.watchPortraits && !portraitLayout.running) portraitLayout.start() }
        function onHeightChanged() { if(center.watchPortraits) portraitLayout.restart() }
    }
    function attachmentSize(bytes: real): string {
        if (bytes>=1000000000) return (bytes/1000000000).toFixed(2)+" ГБ"
        if (bytes>=1000000) return (bytes/1000000).toFixed(1)+" МБ"
        return Math.ceil(bytes/1000)+" КБ"
    }
    readonly property bool liveCodeOpen: !social.fixtureMode && !!social.service && visible && (tab===0 || tab===1) && profile.online
    onLiveCodeOpenChanged: {
        social.service?.watchPackCode(liveCodeOpen)
        if (!liveCodeOpen && packCodeDialog?.visible) packCodeDialog.reject()
        if (!liveCodeOpen && lanDialog?.visible) lanDialog.reject()
    }
    readonly property var receivedPack: liveChatOpen || liveCodeOpen ? (social.service?.relayPackReview || ({})) : ({})
    readonly property bool matchingPackReview: !!receivedPack.id &&
        (receivedPack.byCode ? liveCodeOpen : liveChatOpen && receivedPack.peer===activeFriend)
    WDialog {
        id: packCodeDialog
        objectName: "FriendsPackCodeDialog"
        title: "Скачать сборку друга"
        theme: center.theme; emblem: "Settings"; surfaceColor: center.theme[8]
        readonly property var preview: visible ? center.social.service?.inspectPackCode(codeInput.text) || ({}) : ({})
        onClosed: { codeInput.clear(); codeTrust.checked=false }
        contentHeight: Math.min(codeForm.implicitHeight+48,Math.max(170,parent.height-154))
        contentItem: Item {
            ScrollView {
                id: codeScroll
                anchors.fill: parent; anchors.bottomMargin: 46
                contentWidth: availableWidth; clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ColumnLayout {
                    id: codeForm
                    width: codeScroll.availableWidth; spacing: 9
            Label {
                Layout.fillWidth: true; color: center.theme[15]; wrapMode: Text.Wrap
                text: "Вставь код, полученный лично от друга. Моды из архива запустятся только после импорта и запуска игры."
            }
            Rectangle {
                Layout.fillWidth: true; implicitHeight: 88; radius: 10; clip: true
                color: Wpf.tone(center.theme,"#2e223c")
                Image { anchors.fill: parent; opacity: .38; source: "assets/social/friend-pack.jpg"; fillMode: Image.PreserveAspectCrop; horizontalAlignment: Image.AlignRight }
                Rectangle {
                    anchors.left: parent.left; anchors.leftMargin: 13; anchors.verticalCenter: parent.verticalCenter
                    width: 62; height: 62; radius: 8; clip: true
                    Image {
                        anchors.fill: parent; fillMode: Image.PreserveAspectCrop
                        readonly property string cover: packCodeDialog.preview.builtinCover || ""
                        source: cover ? "assets/server/covers/"+cover+"/summer/sunset.jpg" : "assets/social/friend-pack.jpg"
                    }
                    Rectangle { anchors.fill: parent; radius: 8; color: "transparent"; border.color: center.theme[6] }
                }
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 13; anchors.leftMargin: 87; spacing: 1
                    Label { text: "ПЕРЕДАЧА СБОРКИ"; font.pixelSize: 10; font.bold: true; color: "white" }
                    Label { Layout.fillWidth: true; text: packCodeDialog.preview.name || "Сборка друга"; color: "white"; elide: Text.ElideRight; font.pixelSize: 19; font.bold: true; textFormat: Text.PlainText }
                    Label {
                        Layout.fillWidth: true; color: "white"; font.pixelSize: 12; elide: Text.ElideRight
                        text: packCodeDialog.preview.hasPreview ? "По коду: модов "+packCodeDialog.preview.modCount+" · архив ещё не проверен" :
                            "Подключение по коду · интернет или локальная сеть"
                    }
                }
            }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: center.theme[15]; text: "① Скачать напрямую   ② Проверить архив   ③ Добавить отдельную сборку" }
            Label { color: center.theme[15]; text: "Код передачи" }
            TextField {
                id: codeInput
                objectName: "FriendsPackCodeInput"
                Accessible.name: "Код передачи"
                Layout.fillWidth: true; maximumLength: 1024; selectByMouse: true
                echoMode: TextInput.PasswordEchoOnEdit
                color: center.theme[14]
                onTextChanged: codeTrust.checked=false
                background: Rectangle { radius: 8; color: center.theme[4]; border.color: codeInput.activeFocus ? center.theme[16] : center.theme[5] }
            }
            Label {
                Layout.fillWidth: true; color: center.theme[18]; wrapMode: Text.Wrap
                visible: !!codeInput.text.trim() && !packCodeDialog.preview.bytes
                text: "Нужен действующий код сборки. Коды скриншотов здесь не поддерживаются."
            }
            Label {
                Layout.fillWidth: true; color: center.theme[15]; wrapMode: Text.Wrap
                readonly property var folders: packCodeDialog.preview.folders || []
                readonly property var mods: packCodeDialog.preview.mods || []
                visible: !!folders.length || !!mods.length
                textFormat: Text.PlainText
                text: (folders.length ? "Папки: "+Array.from(folders).join(" · ") : "")+
                    (folders.length && mods.length ? "\n" : "")+
                    (mods.length ? "Моды: "+Array.from(mods).slice(0,4).join(" · ")+(packCodeDialog.preview.modCount>Math.min(4,mods.length) ? " …" : "") : "")
            }
            Label {
                objectName: "FriendsPackCodeDirectNotice"
                Layout.fillWidth: true; wrapMode: Text.Wrap; color: center.theme[15]
                text: "Прямое соединение через интернет. Отправитель увидит твой IP-адрес. Продолжай, только если доверяешь ему."
                visible: !!packCodeDialog.preview.internetDirect
            }
            Rectangle {
                objectName: "FriendsPackCodeRisk"
                Layout.fillWidth: true; implicitHeight: codeRisk.implicitHeight+20; radius: 8
                color: Wpf.tone(center.theme,"#451b28"); border.color: Wpf.tone(center.theme,"#894052")
                ColumnLayout {
                    id: codeRisk
                    anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
                    anchors.margins: 10; spacing: 5
                    Label {
                        Layout.fillWidth: true; font.bold: true; font.pixelSize: 13
                        color: Qt.colorEqual(center.theme[16],"#00695E") ? "#802135" : "#FFA1AE"
                        text: "ВНИМАНИЕ: СТОРОННИЕ ФАЙЛЫ"
                    }
                    Label {
                        Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 13
                        color: Qt.colorEqual(center.theme[16],"#00695E") ? "#57252e" : "#FFDCDD"
                        text: "Моды и скрипты могут содержать вирусы или вредоносный код. Wither не проверяет их на вирусы, не гарантирует безопасность и не отвечает за вред от сторонних файлов. Скачивай и запускай сборки только от людей, которым доверяешь."
                    }
                }
            }
            WitherCheck { theme: center.theme;
                id: codeTrust
                objectName: "FriendsPackCodeTrust"
                Layout.fillWidth: true
                text: "Понимаю риск и согласен продолжить"
                palette.text: center.theme[14]; palette.windowText: center.theme[14]
            }
                }
            }
            RowLayout {
                anchors.right: parent.right; anchors.bottom: parent.bottom
                WButton { theme: center.theme; text: "Отмена"; onClicked: packCodeDialog.reject() }
                WButton {
                    objectName: "FriendsPackCodeDownload"
                    theme: center.theme; text: "Скачать"; highlightedAction: true; gameStyle: true
                    enabled: center.liveCodeOpen && codeTrust.checked && !!packCodeDialog.preview.bytes && !center.social.service.relayBusy
                    onClicked: if (center.social.service.preparePackCode(codeInput.text,codeTrust.checked)) packCodeDialog.accept()
                }
            }
        }
    }
    WDialog {
        id: lanDialog
        objectName: "FriendsLanShareDialog"
        title: internet ? "Поделиться сборкой по интернету" : "Передать сборку по локальной сети"
        theme: center.theme; emblem: "Settings"; surfaceColor: center.theme[8]
        property bool keepSharing: false
        property bool internet: false
        function openFor(direct: bool) {
            internet=direct
            open()
        }
        onAboutToShow: {
            keepSharing=false
            lanPack.currentIndex=-1
            publicIp.text=""
            listenPort.text=""
            publicPort.text=""
            shareApproval.checked=false
            lanAddress.model=(internet ? center.social.service?.internetShareAddresses() : center.social.service?.lanAddresses()) || []
            lanAddress.currentIndex=lanAddress.count===1 ? 0 : -1
        }
        onClosed: if (!keepSharing) center.social.service?.stopLanShare()
        contentItem: ColumnLayout {
            spacing: 9
            Label {
                Layout.fillWidth: true; color: center.theme[15]; wrapMode: Text.Wrap
                text: lanDialog.internet ? "Код раскрывает твой публичный IP и действует до часа. Проверь конфиги сборки на личные данные и отправь код только доверенному другу. Нужен доступный входящий порт. Не закрывай раздел «Друзья», пока друг скачивает." : "Передавай только доверенному другу. Проверь конфиги сборки на личные данные. Код даёт доступ к одному ZIP максимум на час. Wither не меняет роутер и брандмауэр."
            }
            Label { color: center.theme[15]; text: "Сборка" }
            WpfSettingsChoice { theme: center.theme
                id: lanPack
                objectName: "FriendsLanPack"
                Layout.fillWidth: true
                model: center.chatShareTargets
                textRole: "name"; valueRole: "id"
                enabled: !center.social.service?.lanSendBusy
                displayText: currentIndex<0 ? "Выбери сборку" : currentText
            }
            Label { color: center.theme[15]; text: "Адрес локальной сети" }
            WpfSettingsChoice { theme: center.theme
                id: lanAddress
                objectName: "FriendsLanAddress"
                Layout.fillWidth: true
                enabled: !center.social.service?.lanSendBusy
                displayText: currentIndex<0 ? "Выбери адрес" : currentText
            }
            ColumnLayout {
                visible: lanDialog.internet
                Layout.fillWidth: true
                enabled: !center.social.service?.lanSendBusy
                spacing: 6
                TextField {
                    id: publicIp
                    objectName: "FriendsInternetPublicIp"
                    Layout.fillWidth: true; maximumLength: 45
                    placeholderText: "Публичный IPv4 или IPv6"
                    Accessible.name: placeholderText
                }
                RowLayout {
                    Layout.fillWidth: true
                    TextField {
                        id: listenPort
                        objectName: "FriendsInternetListenPort"
                        Layout.fillWidth: true; maximumLength: 5
                        placeholderText: "Локальный порт"; Accessible.name: placeholderText
                        validator: IntValidator { bottom: 1024; top: 65535 }
                        inputMethodHints: Qt.ImhDigitsOnly
                    }
                    TextField {
                        id: publicPort
                        objectName: "FriendsInternetPublicPort"
                        Layout.fillWidth: true; maximumLength: 5
                        placeholderText: "Публичный порт"; Accessible.name: placeholderText
                        validator: IntValidator { bottom: 1024; top: 65535 }
                        inputMethodHints: Qt.ImhDigitsOnly
                    }
                }
                WitherCheck { theme: center.theme;
                    id: shareApproval
                    objectName: "FriendsInternetShareApproval"
                    text: "Разрешаю передачу файла и раскрытие IP"
                    palette.windowText: center.theme[14]
                }
            }
            TextField {
                id: lanCode
                objectName: "FriendsLanOfferCode"
                Layout.fillWidth: true; readOnly: true; selectByMouse: true
                text: center.social.service?.lanSendCode || ""
                visible: text !== ""
                Accessible.name: "Код передачи сборки"
            }
            Label {
                Layout.fillWidth: true; color: center.theme[15]; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: center.social.service?.lanSendNotice || ""
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                WButton {
                    theme: center.theme; text: center.social.service?.lanSendBusy ? "Остановить" : "Закрыть"
                    objectName: "FriendsLanStop"
                    onClicked: lanDialog.reject()
                }
                WButton {
                    theme: center.theme; text: "Скопировать код"; visible: lanCode.visible
                    onClicked: { lanCode.selectAll(); lanCode.copy(); lanCode.deselect() }
                }
                WButton {
                    objectName: "FriendsLanBackground"
                    theme: center.theme; text: "В фон"; highlightedAction: true; visible: lanCode.visible
                    onClicked: { lanDialog.keepSharing=true; lanDialog.accept() }
                }
                WButton {
                    objectName: "FriendsLanStart"
                    theme: center.theme; text: "Создать код"; highlightedAction: true
                    visible: !center.social.service?.lanSendBusy
                    enabled: lanPack.currentIndex>=0 && lanAddress.currentIndex>=0 &&
                             (!lanDialog.internet || (shareApproval.checked && publicIp.text.trim()!=="" &&
                                                      listenPort.acceptableInput && publicPort.acceptableInput))
                    onClicked: {
                        if (lanDialog.internet)
                            center.social.service.startInternetShare(String(lanPack.currentValue),lanAddress.currentText,
                                publicIp.text,Number(listenPort.text),Number(publicPort.text),shareApproval.checked)
                        else center.social.service.startLanShare(String(lanPack.currentValue),lanAddress.currentText)
                    }
                }
            }
        }
    }
    onMatchingPackReviewChanged: {
        if (matchingPackReview && !receivedPackDialog.visible) {
            receivedPackName.text=receivedPack.name
            receivedPackRam.value=receivedPack.loader==="Vanilla" ? 2048 : 4096
            receivedPackDialog.open()
        }
        if (!matchingPackReview && receivedPackDialog.visible) receivedPackDialog.close()
    }
    WDialog {
        id: receivedPackDialog
        objectName: "FriendsReceivedPackReview"
        title: "Импорт сборки друга"
        theme: center.theme; emblem: "Archive"; surfaceColor: center.theme[8]
        // Finish closing before another verified archive can reuse this dialog.
        exit: Transition {}
        onClosed: if (center.matchingPackReview && center.social.service) center.social.service.discardChatPack()
        contentItem: ColumnLayout {
            spacing: 9
            Label {
                Layout.fillWidth: true; color: center.theme[16]; wrapMode: Text.Wrap
                text: "Архив проверен · Minecraft " + (center.receivedPack.game || "") +
                    " · " + (center.receivedPack.loader || "") + (center.receivedPack.build ? " " + center.receivedPack.build : "")
                textFormat: Text.PlainText
            }
            Label { color: center.theme[15]; text: "Название сборки" }
            TextField {
                id: receivedPackName
                objectName: "FriendsReceivedPackName"
                Layout.fillWidth: true; maximumLength: 84; selectByMouse: true
                Accessible.name: "Название сборки"
                color: center.theme[14]
                background: Rectangle { radius: 8; color: center.theme[4]; border.color: receivedPackName.activeFocus ? center.theme[16] : center.theme[5] }
            }
            RowLayout {
                Layout.fillWidth: true; spacing: 8
                Label { Layout.fillWidth: true; color: center.theme[15]; text: "Оперативная память, МБ" }
                SpinBox {
                    id: receivedPackRam; objectName: "FriendsReceivedPackRam"
                    from: 512; to: 32768; stepSize: 512; editable: false
                    palette.text: center.theme[14]; palette.base: center.theme[4]
                    Accessible.name: "Объём памяти в МБ"
                }
            }
            Label {
                Layout.fillWidth: true; color: center.theme[15]; wrapMode: Text.Wrap
                text: "Wither добавит отдельную сборку. Игра и загрузчик не запустятся автоматически."
            }
            Label {
                Layout.fillWidth: true; color: center.theme[18]; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: center.social.service?.relayNotice || ""
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                WButton { theme: center.theme; text: "Отмена"; onClicked: receivedPackDialog.reject() }
                WButton {
                    objectName: "FriendsReceivedPackImport"
                    theme: center.theme; text: "Добавить в библиотеку"; highlightedAction: true
                    enabled: !!receivedPackName.text.trim() && center.matchingPackReview
                    onClicked: {
                        if (center.receivedPack.byCode) center.social.service.importPackCode(center.receivedPack.id,receivedPackName.text,receivedPackRam.value)
                        else center.social.service.importChatPack(center.activeFriend,center.receivedPack.id,receivedPackName.text,receivedPackRam.value)
                    }
                }
            }
        }
    }
    function saveAttachment(key: string, title: string) {
        if (!center.liveChatOpen || !key || center.social.service.relayBusy || center.receivedPack.id) return
        attachmentConfirm.peer = activeFriend
        attachmentConfirm.key = key
        attachmentConfirm.packName = title
        trustArchive.checked=false
        attachmentConfirm.open()
    }
    WDialog {
        id: attachmentConfirm
        objectName: "FriendsAttachmentConfirm"
        title: "Скачать сборку друга"
        theme: center.theme; emblem: "Archive"; surfaceColor: center.theme[8]
        property string key: ""
        property string peer: ""
        property string packName: ""
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                Layout.fillWidth: true; color: center.theme[14]; font.bold: true; textFormat: Text.PlainText
                text: attachmentConfirm.packName; wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true; color: center.theme[15]; wrapMode: Text.Wrap
                text: "В сборке могут быть моды, которые выполняют код. Скачивай только от того, кому доверяешь. Wither сначала скачает и проверит архив, затем покажет параметры импорта. Сборка не запустится автоматически."
            }
            WitherCheck { theme: center.theme;
                id: trustArchive
                objectName: "FriendsAttachmentTrust"
                Layout.fillWidth: true
                text: "Я доверяю отправителю"; palette.windowText: center.theme[14]
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                WButton { theme: center.theme; text: "Отмена"; onClicked: attachmentConfirm.reject() }
                WButton {
                    objectName: "FriendsAttachmentSaveZip"; theme: center.theme; text: "Сохранить ZIP"
                    enabled: trustArchive.checked && center.liveChatOpen && center.activeFriend===attachmentConfirm.peer
                    onClicked: {
                        attachmentSave.peer=attachmentConfirm.peer
                        attachmentSave.key=attachmentConfirm.key
                        attachmentConfirm.close()
                        attachmentSave.open()
                    }
                }
                WButton {
                    objectName: "FriendsAttachmentContinue"; theme: center.theme; text: "Скачать"
                    highlightedAction: true; enabled: trustArchive.checked && center.liveChatOpen && center.activeFriend===attachmentConfirm.peer
                    onClicked: {
                        const started=center.social.service.prepareChatPack(attachmentConfirm.peer,attachmentConfirm.key)
                        if (started) attachmentConfirm.close()
                    }
                }
            }
        }
        onClosed: { trustArchive.checked=false; key=""; peer=""; packName="" }
    }
    function finishAttachmentSave(peer: string,key: string,destination: url) {
        if (center.liveChatOpen && center.activeFriend===peer && !!key)
            center.social.service.saveChatAttachment(peer,key,destination)
    }
    Native.FileDialog {
        id: attachmentSave
        objectName: "FriendsAttachmentSaveDialog"
        fileMode: Native.FileDialog.SaveFile
        title: "Сохранить сборку как ZIP"
        nameFilters: ["Архив сборки (*.zip)"]
        defaultSuffix: "zip"
        property string key: ""
        property string peer: ""
        onAccepted: center.finishAttachmentSave(peer,key,selectedFile)
        onVisibleChanged: if (!visible) Qt.callLater(() => { if (!visible) { key=""; peer="" } })
    }
    readonly property var receivedPicture: liveChatOpen ? (social.service?.relayPicture || ({})) : ({})
    onReceivedPictureChanged: {
        if (receivedPicture.id && receivedPicture.peer===activeFriend && !pictureDialog.visible) pictureDialog.open()
        if (!receivedPicture.id && pictureDialog.visible) pictureDialog.close()
    }
    function finishPictureSave(peer: string,key: string,destination: url) {
        if (center.liveChatOpen && center.activeFriend===peer && receivedPicture.id===key)
            center.social.service.saveChatPicture(peer,key,destination)
    }
    WDialog {
        id: pictureDialog
        objectName: "FriendsScreenshotPreview"
        title: "Скриншот от друга"
        theme: center.theme; emblem: "Folder"; surfaceColor: center.theme[8]
        width: Math.min(820, parent ? Math.max(0,parent.width - 26) : 820)
        onClosed: center.social.service?.closeChatPicture()
        contentItem: ColumnLayout {
            Label {
                Layout.fillWidth: true; color: center.theme[15]
                text: center.receivedPicture.name || "Изображение проверено"
                textFormat: Text.PlainText; wrapMode: Text.Wrap
            }
            Image {
                objectName: "FriendsScreenshotImage"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(510, Math.max(110,pictureDialog.parent.height-250))
                source: center.receivedPicture.source || ""
                fillMode: Image.PreserveAspectFit; cache: false
            }
            Label {
                objectName: "FriendsScreenshotNotice"
                Layout.fillWidth: true; color: center.theme[15]
                text: center.social.service?.relayNotice || ""
                textFormat: Text.PlainText; wrapMode: Text.Wrap; visible: !!text
            }
            RowLayout {
                Layout.fillWidth: true
                WButton {
                    objectName: "FriendsScreenshotSaveOriginal"; theme: center.theme; text: "Сохранить оригинал…"
                    enabled: !!center.receivedPicture.id
                    onClicked: {
                        pictureSave.peer=center.activeFriend
                        pictureSave.key=center.receivedPicture.id
                        pictureSave.png=center.receivedPicture.format==="png"
                        pictureSave.currentFile="Wither-screenshot." + pictureSave.defaultSuffix
                        pictureSave.open()
                    }
                }
                Item { Layout.fillWidth: true }
                WButton { theme: center.theme; text: "Закрыть"; highlightedAction: true; onClicked: pictureDialog.close() }
            }
        }
    }
    Native.FileDialog {
        id: pictureSave
        objectName: "FriendsScreenshotSaveDialog"
        fileMode: Native.FileDialog.SaveFile
        title: "Сохранить оригинал"
        property bool png: true
        property string key: ""
        property string peer: ""
        nameFilters: png ? ["PNG (*.png)"] : ["JPEG (*.jpg *.jpeg)"]
        defaultSuffix: png ? "png" : "jpg"
        onAccepted: center.finishPictureSave(peer,key,selectedFile)
        onVisibleChanged: if (!visible) Qt.callLater(() => { if (!visible) { key=""; peer="" } })
    }
    readonly property var chatShareTargets: {
        const refresh = libraryModel.total + libraryModel.runningJobs + libraryModel.queuedJobs + libraryModel.cleaningJobs
        return libraryModel.previewPacksExcept("").filter(p=>p.id && !p.stage && p.id!==center.runningClientPack)
    }
    function openLiveChatShare() {
        if (social.fixtureMode || !available || !activeFriend || !social.service || social.service.outgoingBusy || !chatShareTargets.length) return
        chatPackPicker.fixedPeer=activeFriend
        chatPackPicker.friendName=selected?.nick || ""
        chatPackPicker.chosenPack=""
        chatPackPicker.open()
        social.service.loadShareFriends()
    }
    WDialog {
        id: chatPackPicker
        objectName: "FriendsChatPackPicker"
        title: "Поделиться через интернет"
        theme: center.theme; emblem: "TrayDownload"; surfaceColor: center.theme[8]
        width: Math.min(540,parent ? parent.width-28 : 540)
        property string fixedPeer: ""
        property string friendName: ""
        property string chosenPack: ""
        readonly property bool sending: !!center.social.service?.outgoingBusy
        readonly property bool peerReady: center.activeFriend===fixedPeer && !!center.social.service?.shareFriends?.some(p=>p.id===fixedPeer)
        closePolicy: sending ? Popup.NoAutoClose : Popup.CloseOnEscape
        onRejected: if (sending) center.social.service?.cancelOutgoingShare()
        onClosed: if (center.social.service?.canRetryShare) center.social.service.cancelOutgoingShare()
        Connections {
            target: center.social.service || null
            function onOutgoingDelivered() { if (chatPackPicker.visible) chatPackPicker.close() }
        }
        contentItem: ColumnLayout {
            spacing: 9
            Label {
                Layout.fillWidth: true; color: center.theme[15]
                text: "Wither зашифрует сборку и временно загрузит её в хранилище обмена. Предел архива 2 ГБ. Миры не отправляются. Проверь конфиги на личные данные."
                wrapMode: Text.Wrap
            }
            WpfSettingsChoice {
                id: chatPackOptions
                objectName: "FriendsChatPackOptions"
                theme: center.theme; Layout.fillWidth: true
                model: center.chatShareTargets
                textRole: "name"; valueRole: "id"
                enabled: !chatPackPicker.sending && !center.social.service?.canRetryShare
                displayText: chatPackPicker.chosenPack ? currentText : "Выбери сборку"
                onActivated: chatPackPicker.chosenPack=String(currentValue || "")
            }
            Label {
                Layout.fillWidth: true; color: center.theme[15]; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: center.social.service?.outgoingNotice || ""
                visible: !!text
            }
            ProgressBar { Layout.fillWidth: true; visible: chatPackPicker.sending; indeterminate: true }
            Flow {
                Layout.fillWidth: true; spacing: 7
                WButton {
                    theme: center.theme; text: chatPackPicker.sending ? "Остановить" : "Отмена"
                    onClicked: {
                        if (chatPackPicker.sending) center.social.service?.cancelOutgoingShare()
                        else chatPackPicker.reject()
                    }
                }
                WButton {
                    objectName: "FriendsChatPackSend"
                    theme: center.theme; highlightedAction: true
                    text: center.social.service?.canRetryShare ? "Повторить отправку" : "Отправить: "+chatPackPicker.friendName
                    enabled: !chatPackPicker.sending && chatPackPicker.peerReady &&
                             (!!center.social.service?.canRetryShare || !!chatPackPicker.chosenPack)
                    onClicked: {
                        if (center.social.service.canRetryShare) center.social.service.retryShare()
                        else center.social.service.sendPackToFriend(chatPackPicker.fixedPeer,chatPackPicker.chosenPack)
                    }
                }
            }
        }
    }
    readonly property bool actionsAvailable: profile.onlineData
    readonly property bool liveFriendActions: !social.fixtureMode && profile.online && social.liveReady && !social.service.friendActionBusy
    readonly property bool available: actionsAvailable || (profile.online && social.liveReady)
    readonly property bool liveChatOpen: !social.fixtureMode && !!social.service && visible && tab===2 && available && !!activeFriend
    readonly property bool receiptViewport: liveChatOpen && !!center.Window.window && center.Window.window.active &&
        !!chatBody && !!chatBody.contentItem && chatBody.contentHeight-chatBody.availableHeight-Math.max(0,chatBody.contentItem.contentY)<50
    readonly property var displayedMessages: liveChatOpen ? social.service.chatLines : (social.chats[activeFriend] || [])
    property real chatPreviousHeight: -1
    property real chatPreviousY: 0
    property bool chatFollowOnNextUpdate: true
    readonly property bool chatNearEnd: chatBody.contentHeight-chatBody.availableHeight-Math.max(0,chatBody.contentItem?.contentY || 0)<50
    function refreshChat() {
        if (!liveChatOpen || social.service.chatBusy) return
        chatFollowOnNextUpdate=chatNearEnd
        social.service.loadChat(false)
    }
    property int beforeRequests: 0
    readonly property bool showRequests: visible && tab===3 && (actionsAvailable || liveLookupAllowed)
    readonly property bool requestsOpen: liveLookupAllowed && showRequests && inbox.visible
    onShowRequestsChanged: Qt.callLater(syncRequests)
    function syncRequests() {
        if (showRequests && !inbox.visible) inbox.open()
        else if (!showRequests && inbox.visible) inbox.close()
    }
    readonly property bool liveInvitesOpen: liveLookupAllowed && visible && tab===4
    readonly property var gameInvitationRows: social.fixtureMode ? social.gameInvites : (liveLookupAllowed ? social.service.gameInvitations : [])
    onLiveInvitesOpenChanged: if (social && social.service && !social.fixtureMode) social.service.watchGameInvitations(liveInvitesOpen)
    readonly property var requestSnapshot: liveLookupAllowed ? social.service.friendRequests : ({})
    readonly property var incomingRows: social.fixtureMode ? social.incoming.map(id=>({id:id,nick:social.candidate(id)?.nick || ""})) :
        (requestSnapshot.incoming || [])
    readonly property var outgoingRows: social.fixtureMode ? social.outgoing.map(id=>({id:id,nick:social.candidate(id)?.nick || ""})) :
        (requestSnapshot.outgoing || [])
    onRequestsOpenChanged: if (social && social.service && !social.fixtureMode) social.service.watchRequests(requestsOpen)
    function requestStatus(status: string): string {
        if (status==="accepted") return "Принята"
        if (status==="declined") return "Отклонена"
        if (status==="expired") return "Истекла"
        return "Ожидает ответа"
    }
    readonly property bool liveLookupAllowed: !social.fixtureMode && profile.online && !!social.service
    readonly property bool canRefresh: actionsAvailable || (profile.online && !!social.service && !social.liveBusy)
    property string localZipNotice: ""
    signal exportLocalZip()
    signal importLocalZip()
    signal navigate(int tab)
    signal publicProfile(string nickname, string playerId)
    signal requestProfile(string requestId)
    signal publicNickname(string nickname)
    spacing: 10

    function openAction(kind: string, id: string) { if (actionsAvailable || ((kind==="lookup" || kind==="game") && liveLookupAllowed) ||
        (liveFriendActions && ["privacy","remove","accept","create"].includes(kind))) dialogs.showMode(kind,id) }
    function sendCurrent() {
        if (compose.inputMethodComposing || !compose.text.trim()) return
        if (liveChatOpen) {
            if (social.service.chatCanSend && social.service.sendChat(compose.text)) chatFollowOnNextUpdate=true
        } else if (actionsAvailable && tab===2 && social.sendMessage(activeFriend,compose.text)) {
            compose.clear()
            Qt.callLater(chatBody.scrollToEnd)
        }
    }
    function loadDraft() {
        compose.shownId=""
        compose.text=social.drafts[activeFriend] || ""
        compose.shownId=activeFriend
        compose.cursorPosition=compose.text.length
        Qt.callLater(chatBody.scrollToEnd)
    }
    function updateLiveChat() {
        chatPreviousHeight=-1
        chatFollowOnNextUpdate=true
        if (!social.fixtureMode && social.service) {
            social.service.openChat(liveChatOpen ? activeFriend : "")
            syncChatViewing()
        }
    }
    function syncChatViewing() {
        if (!social.fixtureMode && social.service) social.service.setChatViewing(activeFriend,receiptViewport)
    }
    onReceiptViewportChanged: syncChatViewing()
    function loadEarlier() {
        if (!liveChatOpen) { social.showOlder(activeFriend); return }
        chatPreviousHeight=chatBody.contentHeight
        chatPreviousY=chatBody.contentItem.contentY
        social.service.loadChat(true)
    }
    onActiveFriendChanged: {
        if(watchPortraits) portraitLayout.restart()
        if (chatPackPicker && chatPackPicker.visible && chatPackPicker.fixedPeer!==activeFriend) chatPackPicker.reject()
        if (compose) loadDraft()
        if (liveChatOpen) updateLiveChat()
    }
    onLiveChatOpenChanged: updateLiveChat()
    onDisplayedMessagesChanged: if (liveChatOpen && chatBody) Qt.callLater(() => {
        if (!liveChatOpen || !chatBody.contentItem) return
        if (chatPreviousHeight>=0) chatBody.contentItem.contentY=Math.max(0,chatPreviousY+chatBody.contentHeight-chatPreviousHeight)
        else if (chatFollowOnNextUpdate) chatBody.scrollToEnd()
        chatPreviousHeight=-1
    })
    onTabChanged: {
        if (tab!==3) beforeRequests=tab
        if (tab===2 && compose) loadDraft()
        else if (chatEmoji) chatEmoji.close()
    }
    Component.onCompleted: { loadDraft(); Qt.callLater(syncRequests) }

    Connections {
        target: center.social.fixtureMode ? null : (center.social.service || null)
        function onChatLiveRefreshing() {
            if (center.liveChatOpen) center.chatFollowOnNextUpdate=center.chatNearEnd
        }
        function onChatSent(peer, text) {
            if (peer===center.activeFriend && compose.text.trim()===text) compose.clear()
            else if ((center.social.drafts[peer] || "").trim()===text) center.social.setDraft(peer,"")
        }
        function onChatAccountCleared() {
            center.social.drafts=({})
            if (compose) center.loadDraft()
        }
    }

    FriendsDialog {
        id: dialogs; theme: center.theme; social: center.social; libraryModel: center.libraryModel
        lookupAllowed: center.liveLookupAllowed; runningClientPack: center.runningClientPack; selectedClientPack: center.selectedClientPack
        onPublicNickname: nick => center.publicNickname(nick)
    }

    Card {
        id: friendsHeader
        objectName: "FriendsStatus"
        horizontalInset: 11; verticalInset: 10; gap: 6
        color: center.theme[10]
        RowLayout {
            Layout.fillWidth: true; spacing: 8
            ColumnLayout {
                Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 2
                Title { text: center.words("Центр друзей","Friends"); font.pixelSize: 23 }
                Quiet { visible: !center.tightChat; text: center.words("Общение и обмен сборками","Chat and share modpacks"); font.pixelSize: 11 }
            }
            WButton {
                objectName: "friendsPrivacy"
                theme: center.theme; enabled: center.actionsAvailable || center.liveFriendActions
                leftPadding: 8; rightPadding: 8; implicitHeight: 30
                font.pixelSize: 11; font.weight: Font.DemiBold; wrapCaption: true
                text: center.available && center.social.activityVisible ? center.words("Активность видна друзьям","Activity visible to friends") :
                    center.words("Активность скрыта","Activity hidden")
                WitherHint { theme: center.theme; text: center.social.activityVisible ?
                    center.words("Скрыть активность","Hide activity") : center.words("Показывать друзьям","Show to friends")
                    visible: parent.hovered }
                onClicked: center.openAction("privacy","")
            }
        }
        RowLayout {
            visible: !center.tightChat
            Layout.fillWidth: true; spacing: 7
            PlayerPortrait {
                visible: center.profile.online
                Layout.preferredWidth: 30; Layout.preferredHeight: 30
                portrait: center.ownFace; frameArt: center.ownFrame
                RankBadge { logicalEdge: 30; anchors.fill: parent; visible: center.profile.online && center.ownEquipped["1"]==="founder-frame"; level: 1; creatorFrame: true }
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 1
                Quiet {
                    visible: center.available
                    text: center.profile.nickname
                    textFormat: Text.PlainText
                    color: center.ownEquipped["5"]==="nick-founder" ? "#FFCF85" : center.theme[14]
                    font.pixelSize: 12; font.weight: Font.DemiBold
                }
                Quiet {
                    text: center.available ? (center.runningClientPack ? center.words("В игре","In game") :
                        center.words("В лаунчере","In the launcher")) :
                        center.profile.online ? (center.social.liveNotice || center.words("Загрузка списка друзей.","Loading friends.")) :
                        center.words("Войдите через Microsoft, чтобы подключить друзей.","Sign in with Microsoft to connect with friends.")
                    textFormat: Text.PlainText; font.pixelSize: 11
                }
            }
            RankBadge { visible: center.available && !!center.ownRank; level: center.ownRank?.level || 1; Layout.preferredWidth: 18; Layout.preferredHeight: 18 }
            RankBadge { visible: center.available && center.ownSeal; creator: true; level: 1; Layout.preferredWidth: 18; Layout.preferredHeight: 18 }
            Rectangle {
                visible: center.available && !!center.artwork
                Layout.preferredWidth: 57; Layout.preferredHeight: 30
                radius: 5; clip: true; color: center.theme[11]
                Image { anchors.fill: parent; source: parent.visible ? center.artwork : ""; fillMode: Image.PreserveAspectCrop; sourceSize.width: 140; asynchronous: true }
            }
        }
    }

    Card {
        id: friendsTools
        objectName: "FriendsHeaderActions"; verticalInset: 5; horizontalInset: 8
        Layout.topMargin: -1; Layout.bottomMargin: 2
        color: center.theme[3]
        GridLayout {
            id: friendTools
            objectName: "FriendsToolbarGrid"
            readonly property bool stack: width < findAction.implicitWidth + requestAction.implicitWidth +
                (invitesAction.visible ? invitesAction.implicitWidth + 8 : 0) + acceptAction.implicitWidth + codeAction.implicitWidth + 48
            Layout.fillWidth: true; columns: 2; columnSpacing: 8; rowSpacing: 6
            Flow {
                objectName: "FriendsToolbarPublic"
                Layout.row: 0; Layout.column: 0; Layout.columnSpan: friendTools.stack ? 2 : 1
                Layout.fillWidth: true; Layout.topMargin: friendTools.stack ? 2 : 0
                Layout.leftMargin: friendTools.stack ? 0 : 10; spacing: 8
            WButton { id: findAction; gameStyle: true; implicitHeight: 36; font.pixelSize: 12; font.weight: Font.Bold; objectName: "FriendsFindPlayer"; theme: center.theme; text: center.words("Найти игрока","Find player"); highlightedAction: true; enabled: center.actionsAvailable || center.liveLookupAllowed; onClicked: center.openAction("lookup","") }
            WButton {
                id: requestAction; gameStyle: true; implicitHeight: 36; font.pixelSize: 12; font.weight: Font.Bold; objectName: "FriendsRequestsTab"; theme: center.theme; enabled: center.actionsAvailable || center.liveLookupAllowed
                text: center.words("Заявки от игроков","Friend requests") + (center.available && center.incomingRows.length ? " · " + center.incomingRows.length : "")
                onClicked: center.navigate(center.tab===3?0:3)
            }
            WButton {
                id: invitesAction; gameStyle: true
                objectName: "FriendsGameInvitesTab"; visible: center.profile.online; theme: center.theme
                implicitHeight: 36; font.pixelSize: 12; font.weight: Font.Bold
                text: center.words("В игру","Game invites") + (center.gameInvitationRows.length ? " · " + center.gameInvitationRows.length : "")
                enabled: center.actionsAvailable || center.liveLookupAllowed; selected: center.tab===4; onClicked: center.navigate(center.tab===4?0:4)
            }
            }
            RowLayout {
                objectName: "FriendsToolbarCodes"
                Layout.row: friendTools.stack ? 1 : 0; Layout.column: friendTools.stack ? 0 : 1
                Layout.columnSpan: friendTools.stack ? 2 : 1; Layout.alignment: Qt.AlignRight
                spacing: 6
                WButton { id: acceptAction; gameStyle: true; implicitHeight: 36; font.pixelSize: 12; font.weight: Font.Bold; theme: center.theme; text: center.words("Ввести код","Enter code"); enabled: center.actionsAvailable || center.liveFriendActions; onClicked: center.openAction("accept","") }
                WButton { id: codeAction; gameStyle: true; implicitHeight: 36; font.pixelSize: 12; font.weight: Font.Bold; theme: center.theme; text: center.words("Мой код","My code"); enabled: center.actionsAvailable || center.liveFriendActions; onClicked: center.openAction("create","") }
            }
        }
        Quiet { visible: center.available && center.social.notice!==""; text: center.social.notice }
        Quiet { visible: !center.social.fixtureMode && text!==""; text: center.social.service?.friendActionNotice || ""; textFormat: Text.PlainText }
        Quiet { visible: center.liveLookupAllowed && text!==""; text: center.liveLookupAllowed ? center.social.service.gameInviteSendNotice : ""; textFormat: Text.PlainText }
    }

    FriendRequestsDialog {
        id: inbox
        friendsView: center
        onAboutToHide: if (center.tab===3 && center.visible) center.navigate(center.beforeRequests)
        onClosed: if (center.visible && requestAction.enabled) requestAction.forceActiveFocus(Qt.PopupFocusReason)
    }
    Card {
        visible: (center.actionsAvailable || center.liveLookupAllowed) && center.tab===4
        Title { text: "Приглашения в игру" }
        Quiet { visible: center.liveInvitesOpen && text!==""; text: center.liveInvitesOpen ?
                (center.social.service.gameInvitationsNotice || (center.social.service.gameInvitationsBusy ? "Обновляем игровые приглашения…" : "")) : "" }
        WButton { visible: center.liveInvitesOpen && center.social.service.installingGameInvite; theme: center.theme;
            text: "Отменить"; onClicked: center.social.service.cancelPinnedInvitation() }
        Quiet { visible: !center.gameInvitationRows.length && (center.actionsAvailable ||
                    (center.liveInvitesOpen && center.social.service.gameInvitationsLoaded)); text: "Нет новых приглашений." }
        Repeater {
            model: center.gameInvitationRows
            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                ColumnLayout {
                    Layout.fillWidth: true
                    Title { text: modelData.sender || center.social.friend(modelData.friendId)?.nick || ""; textFormat: Text.PlainText }
                    Quiet { text: modelData.pack; textFormat: Text.PlainText }
                    Quiet { visible: center.liveInvitesOpen; textFormat: Text.PlainText; text: "Minecraft Java " + (modelData.game || "") +
                              " · " + (modelData.loader || "") + (modelData.build ? " " + modelData.build : "") +
                              (modelData.version ? " · Сборка " + modelData.version : "") }
                    Quiet { visible: center.liveInvitesOpen; text: modelData.pinned ?
                           (center.social.service.canInstallGameInvite ? "Можно проверить и установить точный выпуск Modrinth. Автоподключения к миру нет." : "Установка точного выпуска из приглашения пока недоступна.") :
                           "Ссылка на точный выпуск не приложена. Попроси друга отдельно поделиться сборкой." }
                }
                WButton {
                    objectName: "GameInviteDecline-" + modelData.id; theme: center.theme; text: "Отклонить"
                    enabled: center.actionsAvailable || (center.liveInvitesOpen && !center.social.service.gameInvitationsBusy)
                    onClicked: center.actionsAvailable ? center.social.resolveGame(modelData.id,false) :
                                                         center.social.service.replyToGameInvitation(modelData.id,false)
                }
                WButton {
                    objectName: "GameInviteAccept-" + modelData.id; theme: center.theme
                    text: modelData.pinned ? "Проверить и установить" : "Принять"; highlightedAction: true
                    enabled: center.actionsAvailable || (center.liveInvitesOpen && (!modelData.pinned || center.social.service.canInstallGameInvite) && !center.social.service.gameInvitationsBusy)
                    onClicked: center.actionsAvailable ? center.openAction("join",modelData.id) :
                                                         center.social.service.replyToGameInvitation(modelData.id,true)
                }
            }
        }
    }

    GridLayout {
        id: dashboard
        Layout.fillWidth: true
        columns: center.width >= 575 ? 2 : 1
        columnSpacing: 12; rowSpacing: 12
        Card {
            horizontalInset: 14
            verticalInset: 16
            Layout.preferredWidth: dashboard.columns===1 ? center.width : center.width/2.95
            Layout.alignment: Qt.AlignTop
            RowLayout {
                Layout.fillWidth: true
                Layout.bottomMargin: 2
                Title { text: center.words("Друзья","Friends") }
                Label { text: center.available ? String(center.social.friends.length) : "0"; font.pixelSize: 11; leftPadding: 6; rightPadding: 6; topPadding: 3; bottomPadding: 3; color: center.theme[14]; background: Rectangle { radius: 7; color: center.theme[11]; border.color: center.theme[5] } }
            }
            TextField {
                id: search
                objectName: "FriendsSearch"; Layout.preferredHeight: 33; leftPadding: 29; font.pixelSize: 12
                LibraryGlyph { name: "Search"; width: 13; height: 13; ink: center.theme[15]; anchors.left: parent.left; anchors.leftMargin: 9; anchors.verticalCenter: parent.verticalCenter }
                Layout.fillWidth: true
                enabled: center.available
                placeholderText: center.words("Поиск по имени","Search by name"); Accessible.name: center.words("Поиск друзей по имени","Search friends by name")
                text: center.social.query; onTextEdited: center.social.query=text
                color: center.theme[14]; placeholderTextColor: center.theme[15]
                background: Rectangle { radius: 7; color: center.theme[4]; border.color: search.activeFocus ? center.theme[16] : center.theme[5] }
            }
            RowLayout {
                enabled: center.available
                WButton { theme: center.theme; gameStyle: true; font.pixelSize: 12; font.weight: Font.Bold; leftPadding: 9; rightPadding: 9; implicitHeight: 25; text: center.words("Все","All"); selected: !center.social.onlineOnly; onClicked: center.social.onlineOnly=false }
                WButton { theme: center.theme; gameStyle: true; font.pixelSize: 12; font.weight: Font.Bold; leftPadding: 9; rightPadding: 9; implicitHeight: 25; text: center.words("В сети","Online") + " · " + (center.available ? center.social.onlineCount : 0); selected: center.social.onlineOnly; onClicked: center.social.onlineOnly=true }
            }
            Repeater {
                id: rosterEntries
                model: center.orderedFriends
                onModelChanged: if(center.watchPortraits) portraitLayout.restart()
                onItemAdded: if(center.watchPortraits) portraitLayout.restart()
                onItemRemoved: if(center.watchPortraits) portraitLayout.restart()
                delegate: ColumnLayout {
                    id: entry
                    required property int index
                    required property var modelData
                    Layout.fillWidth: true; spacing: 5
                    readonly property int stateGroup: center.social.group(entry.modelData)
                    readonly property bool groupStart: entry.index===0 ||
                        center.social.group(center.orderedFriends[entry.index-1])!==stateGroup
                    Layout.topMargin: groupStart ? 10 : 0
                    Layout.bottomMargin: entry.index === center.orderedFriends.length-1 ? 3 : 0
                    Quiet {
                        objectName: "FriendsRosterGroup"
                        visible: entry.groupStart
                        text: (center.english ? ["PLAYING NOW","IN THE LAUNCHER","OFFLINE","OTHER"] : ["СЕЙЧАС ИГРАЮТ","В ЛАУНЧЕРЕ","НЕ В СЕТИ","ДРУГИЕ"])[entry.stateGroup]
                        color: center.theme[16]; font.pixelSize: 10; font.bold: true; font.letterSpacing: 1.1
                    }
                    WButton {
                        id: friendRow
                        readonly property var person: entry.modelData
                        Layout.fillWidth: true; Layout.preferredHeight: Math.max(59,friendRowBody.implicitHeight+14)
                        theme: center.theme; selected: center.selected?.id===person.id
                        text: person.nick
                        leftPadding: 8; rightPadding: 8; topPadding: 7; bottomPadding: 7
                        onClicked: { center.social.select(person.id); if(center.tab>2) center.navigate(0) }
                        background: Rectangle {
                            radius: 8
                            color: friendRow.selected ? center.theme[13] : friendRow.hovered ? center.theme[12] : center.theme[4]
                            border.color: friendRow.activeFocus ? center.theme[16] : friendRow.selected ? center.theme[7] : center.theme[5]
                        }
                        contentItem: RowLayout {
                            id: friendRowBody
                            spacing: 12
                            PlayerPortrait {
                                objectName: "FriendsRosterPortrait-" + friendRow.person.id
                                portrait: center.faceFor(friendRow.person); frameArt: center.artFor(friendRow.person,"frame",1)
                                Rectangle { anchors.fill: parent; z: -1; radius: 8; color: center.theme[11]; border.color: center.theme[6] }
                                Layout.preferredWidth: 43; Layout.preferredHeight: 43
                                RankBadge { logicalEdge: 43; anchors.fill: parent; visible: center.founderFace(friendRow.person); level: 1; creatorFrame: true }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 2
                                RowLayout {
                                    Layout.fillWidth: true; spacing: 5
                                    Label { text: friendRow.person.nick; textFormat: Text.PlainText; color: center.creatorName(friendRow.person) ? "#FFCF85" : center.theme[14]; font.pixelSize: 14; font.weight: Font.DemiBold; elide: Text.ElideRight }
                                    RankBadge { visible: !!friendRow.person.level; level: friendRow.person.level || 1; Layout.preferredWidth: 18; Layout.preferredHeight: 18 }
                                    RankBadge { visible: center.founderFace(friendRow.person) || center.creatorName(friendRow.person); creator: true; level: 1; Layout.preferredWidth: 18; Layout.preferredHeight: 18 }
                                    Item { Layout.fillWidth: true }
                                }
                                RowLayout {
                                    Layout.fillWidth: true; spacing: 5
                                    Rectangle { width: 6; height: 6; radius: 3; color: friendRow.person.online ? "#62BC94" : center.theme[15] }
                                    Label {
                                        objectName: "FriendsRosterActivity"
                                        text: center.isPlaying(friendRow.person) ? (friendRow.person.game ?
                                            "Играет в «"+friendRow.person.game+"»" : "Играет в Minecraft")
                                            : (friendRow.person.activity || (friendRow.person.online ? center.words("В сети · в лаунчере","Online · in the launcher") : center.words("Не в сети","Offline")))
                                        textFormat: Text.PlainText; color: friendRow.person.online ? center.presenceInk : center.theme[15]
                                        font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.Wrap
                                        lineHeight: 16; lineHeightMode: Text.FixedHeight
                                        HoverHandler { id: rowHover }
                                        WitherHint { visible: rowHover.hovered; text: parent.text }
                                    }
                                }
                            }
                            Label {
                                objectName: "friendUnreadBadge"
                                readonly property int unread: center.social.unreadFor(friendRow.person.id)
                                visible: unread>0
                                text: center.social.unreadLabel(unread)
                                color: center.theme[14]; leftPadding: 5; rightPadding: 5; font.bold: true; font.pixelSize: 10
                                Accessible.name: friendRow.person.nick + ": " + unread + " непрочитанных"
                                background: Rectangle { radius: 6; color: center.theme[11] }
                            }
                        }
                    }
                }
            }
            Quiet {
                objectName: "FriendsRosterEmpty"
                visible: !center.available || !center.social.filtered.length
                padding: 12
                lineHeight: dashboard.columns > 1 ? 1.12 : 1
                background: Rectangle { radius: 14; color: "transparent"; border.color: center.theme[5] }
                text: !center.available ? (center.profile.online ? (center.social.liveNotice || "Загрузка списка друзей…") :
                      "После входа можно обменяться с другом одноразовым кодом.") :
                      center.social.friends.length ? "Никого не нашли" :
                      "Друзей пока нет. Создай код и отправь его другу или введи его код."
            }
        }
        Card {
            horizontalInset: 0; verticalInset: 0; gap: 0
            objectName: "FriendsDetailPanel"
            Layout.preferredWidth: dashboard.columns===1 ? center.width : center.width*1.95/2.95-dashboard.columnSpacing
            Layout.alignment: Qt.AlignTop
            visible: true
            Rectangle {
                id: selectedHeading
                objectName: "FriendsDetailsHeader"
                Layout.fillWidth: true; Layout.preferredHeight: Math.max(50, detailHeaderRow.implicitHeight+12)
                color: center.theme[10]; topLeftRadius: 12; topRightRadius: 12; clip: true
                ActivityArt { opacity: .30; source: center.available ? center.artFor(center.selected,"background",2) || center.selected?.art || "" : "" }
                RowLayout {
                    id: detailHeaderRow
                    anchors.fill: parent; anchors.margins: 7; anchors.leftMargin: 11; anchors.rightMargin: 11; spacing: 7
                    WButton {
                        visible: center.available && !!center.selected; enabled: center.available; theme: center.theme; Accessible.name: "Открыть профиль"
                        flatRail: true; padding: 0; leftPadding: 0; rightPadding: 0
                        Layout.preferredWidth: 36; Layout.preferredHeight: 36; Layout.rightMargin: 1
                        Accessible.description: center.selected ? "Открыть профиль " + center.selected.nick : ""
                        WitherHint { visible: parent.hovered; text: parent.Accessible.description }
                        contentItem: PlayerPortrait {
                            objectName: "FriendsSelectedPortrait"
                            portrait: center.faceFor(center.selected); frameArt: center.artFor(center.selected,"frame",1)
                            RankBadge { logicalEdge: 36; anchors.fill: parent; visible: center.founderFace(center.selected); level: 1; creatorFrame: true }
                        }
                        onClicked: if(center.selected) center.publicProfile(center.selected.nick,center.selected.id)
                    }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 2
                        Layout.alignment: Qt.AlignVCenter
                        Label { text: !center.available || !center.selected ? center.words("Обмен сборками","Share modpacks") : center.isPlaying(center.selected) ? center.words("Друг в игре","Playing now") : center.words("Профиль друга","Friend profile"); font.bold: true; font.pixelSize: 10; font.letterSpacing: .8; color: center.theme[16] }
                        RowLayout {
                            id: titleLane
                            Layout.fillWidth: true; spacing: 5
                            Label { text: (center.available ? center.selected?.nick : "") || center.words("Обмен сборками","Share modpacks"); textFormat: Text.PlainText; color: center.creatorName(center.selected) ? "#FFCF85" : center.theme[14]; font.bold: true; font.pixelSize: 19; Layout.maximumWidth: Math.max(0,titleLane.width-46); wrapMode: Text.Wrap; maximumLineCount: 2; clip: true }
                            RankBadge { visible: center.available && !!center.selected?.level; level: center.selected?.level || 1; Layout.preferredWidth: 19; Layout.preferredHeight: 19 }
                            RankBadge { visible: center.available && (center.founderFace(center.selected) || center.creatorName(center.selected)); creator: true; level: 1; Layout.preferredWidth: 19; Layout.preferredHeight: 19 }
                            Item { Layout.fillWidth: true }
                        }
                        Label { objectName: "FriendsDetailTotal"; visible: text !== ""; text: center.available && center.selected?.status!=="hidden" && center.selected?.total ? center.words("Всего в Minecraft: ","Total Minecraft time: ") + center.selected.total : ""; color: center.theme[15]; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight }
                        Label { visible: !center.tightChat && text !== ""; text: center.available ? (center.selected?.last || "") : ""; color: center.theme[15]; font.pixelSize: 11; Layout.fillWidth: true; wrapMode: Text.WordWrap; elide: Text.ElideNone }
                    }
                    Label {
                        objectName: "FriendsSessionBadge"
                        visible: center.available && !!center.selected?.online && detailHeaderRow.width >= 364
                        text: center.isPlaying(center.selected) ? center.words("В игре","In game") + (center.selected.sessionLabel ? " "+center.selected.sessionLabel : "") : center.words("В сети","Online")
                        color: center.presenceInk; font.pixelSize: 11; leftPadding: 8; rightPadding: 8; topPadding: 5; bottomPadding: 5
                        background: Rectangle { radius: 8; color: Qt.alpha(center.presenceInk,.12); border.color: Qt.alpha(center.presenceInk,.45) }
                    }
                    WButton {
                        visible: center.available && !!center.selected; theme: center.theme; enabled: center.actionsAvailable || center.liveFriendActions
                        Accessible.name: "Удалить из друзей"; softDanger: true
                        contentItem: Item { LibraryGlyph { anchors.centerIn: parent; name: "Close"; width: 20; height: 20; ink: parent.parent.labelInk } }
                        background: Rectangle {
                            radius: 10; border.color: parent.activeFocus ? center.theme[16] : Wpf.tone(center.theme,"#704352")
                            color: parent.hovered ? Qt.tint(center.theme[11],"#44DB697C") : Wpf.tone(center.theme,"#392633")
                        }
                        Layout.preferredWidth: 42; Layout.preferredHeight: 36; padding: 0; leftPadding: 0; rightPadding: 0
                        font.pixelSize: 20
                        WitherHint { visible: parent.hovered; text: parent.Accessible.name }
                        onClicked: center.openAction("remove",center.activeFriend)
                    }
                }
            }
            Rectangle { Layout.fillWidth: true; height: 1; color: Wpf.tone(center.theme,"#3B3048") }
            Flow {
                id: messageTabs
                objectName: "FriendsTabs"
                Layout.fillWidth: true; Layout.leftMargin: 10; Layout.rightMargin: 10
                Layout.topMargin: 5; Layout.bottomMargin: 5; spacing: 5
                DetailTab {
                    objectName: "FriendsProfileButton"; theme: center.theme; text: center.words("Профиль","Profile"); wpfGlyph: "Players"; visible: center.available && !!center.selected; enabled: center.available
                    onClicked: if(center.selected) center.publicProfile(center.selected.nick,center.selected.id)
                }
                DetailTab { theme: center.theme; text: center.words("Активность","Activity"); selected: center.tab!==2; onClicked: center.navigate(1) }
                DetailTab { objectName: "FriendsMessagesTab"; theme: center.theme; text: center.words("Сообщения","Messages"); enabled: center.available && !!center.selected; selected: center.tab===2; onClicked: center.navigate(2) }
                DetailTab { objectName: "FriendsRefresh"; theme: center.theme; text: center.words("Обновить","Refresh"); enabled: center.liveChatOpen ? !center.social.service.chatBusy : center.canRefresh; onClicked: {
                    if (center.requestsOpen) center.social.service.refreshRequests()
                    else if (center.liveInvitesOpen) center.social.service.refreshGameInvitations()
                    else if (center.liveChatOpen) {
                        center.chatPreviousHeight=-1
                        center.refreshChat()
                    } else center.social.refresh()
                } }
            }
            Rectangle { Layout.fillWidth: true; height: 1; color: Wpf.tone(center.theme,"#3B3048") }
            ColumnLayout {
                visible: center.tab!==2 || !center.available || !center.selected
                Layout.fillWidth: true; Layout.leftMargin: 17; Layout.rightMargin: 17
                Layout.topMargin: 14; Layout.bottomMargin: 20; spacing: 10
                Rectangle {
                    Layout.fillWidth: true
                    visible: center.available && !!center.selected
                    Layout.preferredHeight: Math.max(72, activityCopy.implicitHeight + 18)
                    color: center.theme[11]; radius: 9; clip: true
                    ActivityArt { source: center.available ? center.artFor(center.selected,"background",2) || center.selected?.art || "" : "" }
                    ColumnLayout {
                        id: activityCopy
                        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                        anchors.leftMargin: 10; anchors.rightMargin: 10; anchors.bottomMargin: 8
                        spacing: 1
                        Quiet { text: center.isPlaying(center.selected) ? "ТЕКУЩАЯ ИГРА" : "АКТИВНОСТЬ"; color: center.theme[16]; font.pixelSize: 10; font.bold: true; font.letterSpacing: 1.1 }
                        Title { objectName: "FriendsActivityTitle"; text: center.available && center.selected ? (center.isPlaying(center.selected) ? (center.selected.game || "Minecraft") : center.selected.nick) : "Wither"; textFormat: Text.PlainText; font.pixelSize: 17; Layout.topMargin: 2; Layout.bottomMargin: 2
                            id: activityTitle
                            lineHeightMode: Text.FixedHeight; lineHeight: 21
                            HoverHandler { id: titleHover }
                            WitherHint { visible: titleHover.hovered; text: parent.text }
                        }
                        Quiet {
                            objectName: "FriendsActivityStatus"
                            text: !center.available || !center.selected ? "Выбери друга в списке, чтобы увидеть его активность."
                                : center.selected.status==="hidden" ? "Активность недоступна"
                                : center.isPlaying(center.selected) ? (center.selected.game ? "Minecraft · версия не указана" : "Сейчас играет в Minecraft")
                                : center.selected.online ? "Не в мире, в лаунчере" : "Не в сети"
                        }
                    }
                }
                Quiet {
                    visible: !center.available || !center.selected
                    text: center.profile.online ? center.words("Выберите друга, чтобы открыть профиль или переписку.","Choose a friend to open their profile or chat.") :
                        center.words("Войдите в аккаунт для переписки. Импорт и экспорт ZIP доступны без входа.","Sign in to chat. ZIP import and export are available without signing in.")
                }
                RowLayout {
                    visible: center.available && !!center.selected
                    Layout.fillWidth: true; spacing: 8
                    InfoCell { caption: "Подключение"; description: "Подключение к миру не настроено" }
                    InfoCell { caption: "Совместимость"; description: "Проверяется при импорте" }
                }
                Flow {
                    visible: center.profile.online
                    Layout.fillWidth: true; Layout.rightMargin: 7; spacing: 6
                    ActivityAction {
                        objectName: "FriendsOpenPackCode"
                        highlightedAction: true; text: center.words("Скачать сборку","Download modpack")
                        enabled: center.liveCodeOpen ? !!center.social.service.relayAvailable && !center.social.service.relayBusy && !center.receivedPack.id && !center.libraryModel.readOnly :
                            center.actionsAvailable && !!center.selected?.game
                        onClicked: if (center.liveCodeOpen) packCodeDialog.open()
                            else center.social.notice="Скачивание не выполняется в предпросмотре."
                    }
                    ActivityAction { highlightedAction: true; text: "Поделиться с другом"; enabled: (center.actionsAvailable || center.liveFriendActions && !!center.chatShareTargets.length) && !!center.selected; onClicked: center.actionsAvailable ? center.openAction("pack",center.activeFriend) : center.openLiveChatShare() }
                    ActivityAction {
                        objectName: "FriendsLanOpen"
                        text: "По локальной сети"
                        enabled: center.liveCodeOpen && !!center.social.service?.lanSendAvailable && !!center.chatShareTargets.length && !center.social.service?.lanSendBusy
                        onClicked: lanDialog.openFor(false)
                    }
                    ActivityAction {
                        objectName: "FriendsInternetShareOpen"
                        text: "Создать код для друга"
                        enabled: center.liveCodeOpen && !!center.social.service?.lanSendAvailable && !!center.chatShareTargets.length && !center.social.service?.lanSendBusy
                        onClicked: lanDialog.openFor(true)
                    }
                ActivityAction {
                    highlightedAction: true; visible: center.available && !!center.selected
                    objectName: "FriendsGameInviteSend"
                    text: center.social.sentGame.includes(center.activeFriend) ? "Приглашение отправлено" : "Пригласить в игру"
                    enabled: (center.actionsAvailable && !!center.selected?.online && !center.social.sentGame.includes(center.activeFriend)) ||
                        (center.liveLookupAllowed && !!center.selected && !center.social.service.gameInviteSending && !center.social.service.gameInvitationsBusy)
                    onClicked: center.openAction("game", center.activeFriend)
                }
                ActivityAction {
                    objectName: "FriendsWriteFromActivity"; text: "Написать"
                    enabled: center.available && !!center.selected; onClicked: center.navigate(2)
                }
                }
                Flow {
                    Layout.fillWidth: true; Layout.topMargin: -4; spacing: 7
                    WButton {
                        objectName: "FriendsExportZip"; theme: center.theme; text: center.words("Экспорт ZIP","Export ZIP")
                        implicitHeight: 26; leftPadding: 7; rightPadding: 7; topPadding: 2; bottomPadding: 2
                        font.pixelSize: 12; font.weight: Font.Bold
                        enabled: !center.libraryModel.readOnly && !center.libraryModel.packExportBusy
                        onClicked: center.exportLocalZip()
                    }
                    WButton {
                        objectName: "FriendsImportZip"; theme: center.theme; text: center.words("Импорт ZIP","Import ZIP")
                        implicitHeight: 26; leftPadding: 7; rightPadding: 7; topPadding: 2; bottomPadding: 2
                        font.pixelSize: 12; font.weight: Font.Bold
                        enabled: !center.libraryModel.readOnly && !center.libraryModel.archiveInspectBusy
                        onClicked: center.importLocalZip()
                    }
                }
                Quiet {
                    objectName: "FriendsTransferMode"
                    text: "Передача в чате не требует настройки роутера. Для прямого кода нужен доступный входящий порт. ZIP тоже доступен."
                }
                Quiet {
                    objectName: "FriendsTransferStatus"
                    Layout.topMargin: -7; Layout.minimumHeight: 16
                    text: center.liveCodeOpen && center.social.service.relayNotice ? center.social.service.relayNotice : center.localZipNotice
                    textFormat: Text.PlainText
                }
            }
            WButton {
                objectName: "FriendsPackCodeCancel"
                visible: center.liveCodeOpen && !!center.social.service?.relayBusy
                theme: center.theme; text: "Остановить"
                Layout.leftMargin: 17
                onClicked: center.social.service.cancelChatAttachment()
            }
            WButton {
                objectName: "FriendsLanStopBackground"
                visible: center.liveCodeOpen && !!center.social.service?.lanSendBusy && !lanDialog.visible
                theme: center.theme; text: "Остановить раздачу"
                Layout.leftMargin: 17
                onClicked: center.social.service.stopLanShare()
            }
            Card {
                objectName: "FriendsChatPanel"
                visible: center.available && !!center.selected && center.tab===2
                Layout.fillWidth: true; Layout.leftMargin: 10; Layout.rightMargin: 10
                Layout.topMargin: 5; Layout.bottomMargin: 8
                horizontalInset: 8; verticalInset: 7; gap: 5
                RowLayout {
                    id: messageToolbar
                    Layout.fillWidth: true
                    Quiet { text: center.words("Переписка хранится 30 дней.","Chat history is kept for 30 days."); font.pixelSize: 11 }
                    WButton {
                        objectName: "FriendsOlderMessages"; theme: center.theme; text: center.words("Показать ещё","Show earlier")
                        visible: center.liveChatOpen ? center.social.service.chatOlder :
                                 center.actionsAvailable && center.activeFriend==="atlas" && !center.social.olderShown[center.activeFriend]
                        enabled: !center.liveChatOpen || !center.social.service.chatBusy
                        onClicked: center.loadEarlier()
                    }
                }
                Quiet {
                    objectName: "FriendsChatNotice"
                    visible: center.liveChatOpen && center.social.service.chatNotice!==""
                    text: center.liveChatOpen ? center.social.service.chatNotice : ""
                }
                ScrollView {
                    id: chatBody
                    Layout.fillWidth: true
                    objectName: "FriendsChatViewport"
                    Layout.topMargin: 2
                    readonly property real room: Math.max(62, (center.rosterViewport?.height || 540) -
                        friendsHeader.height - friendsTools.height - selectedHeading.height - messageTabs.height -
                        messageToolbar.height - composerRow.height - 94)
                    Layout.preferredHeight: Math.min(310, room, Math.max(36, messageContents.implicitHeight))
                    clip: true
                    contentWidth: availableWidth
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    function scrollToEnd() {
                        if (contentItem) contentItem.contentY = Math.max(0, contentHeight-height)
                    }
                    ColumnLayout {
                        id: messageContents
                        width: chatBody.availableWidth; spacing: 5
                        Quiet {
                            visible: !center.displayedMessages.length &&
                                     (!center.liveChatOpen || center.social.service.chatLoaded || center.social.service.chatBusy)
                            text: center.liveChatOpen && center.social.service.chatBusy ? "Загрузка сообщений…" : "Сообщений пока нет."
                        }
                        Repeater {
                            objectName: "FriendsHistoryMessages"
                            model: center.displayedMessages
                            delegate: Rectangle {
                                objectName: "FriendsChatBubble"
                                required property var modelData
                                Layout.preferredWidth: Math.min(480, Math.max(1,chatBody.availableWidth-2), Math.max(80,message.implicitWidth+20))
                                Layout.alignment: modelData.mine ? Qt.AlignRight : Qt.AlignLeft
                                Layout.leftMargin: 1; Layout.rightMargin: 1
                                implicitHeight: message.implicitHeight+11; radius: 9
                                color: modelData.mine ? center.theme[13] : center.theme[11]
                                ColumnLayout {
                                    id: message
                                    anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
                                    anchors.leftMargin: 10; anchors.rightMargin: 10; anchors.topMargin: 6
                                    spacing: 2
                                    ChatText {
                                        visible: !modelData.sharedPack
                                        Layout.fillWidth: true
                                        message: modelData.text || ""
                                        color: center.theme[14]
                                    }
                                    Image {
                                        visible: !!modelData.screenshot
                                        Layout.fillWidth: true; Layout.preferredHeight: visible ? 95 : 0
                                        source: modelData.screenshot || ""; fillMode: Image.PreserveAspectFit; asynchronous: true; sourceSize.width: 360
                                    }
                                    RowLayout {
                                        visible: !!modelData.sharedPack && center.liveChatOpen
                                        Layout.fillWidth: true; spacing: 11; Layout.topMargin: 3; Layout.bottomMargin: 5
                                        Rectangle {
                                            Layout.preferredWidth: 54; Layout.preferredHeight: 54
                                            radius: 9; color: center.theme[11]; clip: true
                                            Image {
                                                anchors.fill: parent; anchors.margins: 1
                                                visible: !modelData.attachment?.screenshot
                                                readonly property string cover: modelData.attachment?.builtinCover || ""
                                                source: !visible ? "" : cover ? "assets/server/covers/"+cover+"/summer/sunset.jpg" :
                                                    "assets/social/friend-pack.jpg"
                                                fillMode: Image.PreserveAspectCrop; sourceSize.width: 216
                                            }
                                            Rectangle { anchors.fill: parent; radius: 9; color: "transparent"; border.color: center.theme[6] }
                                            LibraryGlyph { visible: !!modelData.attachment?.screenshot; anchors.centerIn: parent; name: "File"; ink: center.theme[16] }
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true; spacing: 3
                                            Quiet {
                                                text: modelData.attachment?.screenshot ? "СКРИНШОТ" :
                                                    modelData.mine ? "ТЫ ПОДЕЛИЛСЯ СБОРКОЙ" : "СБОРКА ОТ ДРУГА"
                                                font.bold: true; font.pixelSize: 9
                                            }
                                            Title {
                                                text: modelData.attachment?.name || modelData.text
                                                textFormat: Text.PlainText; font.pixelSize: 14
                                            }
                                            Quiet {
                                                visible: !!modelData.attachment?.bytes
                                                text: (modelData.attachment?.hasPreview && !modelData.attachment?.screenshot ?
                                                    "Модов: "+modelData.attachment.modCount+" · " : "") +
                                                    center.attachmentSize(modelData.attachment?.bytes || 0)
                                                font.pixelSize: 10
                                            }
                                        }
                                    }
                                    WButton {
                                        objectName: "WitherFriendChatDownload"
                                        visible: center.liveChatOpen && !modelData.mine && !modelData.attachment?.screenshot &&
                                                 !!modelData.attachmentId && !!center.social.service?.relayAvailable
                                        enabled: visible && !center.social.service.relayBusy
                                        theme: center.theme; text: center.words("Скачать сборку","Download modpack"); highlightedAction: true
                                        gameStyle: true; gamePrimaryStyle: true
                                        implicitHeight: 36; font.pixelSize: 12; font.weight: Font.Bold
                                        Layout.bottomMargin: 4
                                        onClicked: center.saveAttachment(modelData.attachmentId,modelData.attachment?.name || modelData.text)
                                    }
                                    WButton {
                                        objectName: "WitherChatScreenshotOpen"
                                        visible: center.liveChatOpen && !!modelData.attachment?.screenshot &&
                                                 !!modelData.attachmentId && !!center.social.service?.relayAvailable
                                        enabled: visible && !center.social.service.relayBusy
                                        theme: center.theme; text: "Открыть скриншот"; highlightedAction: true
                                        gameStyle: true; gamePrimaryStyle: true; implicitHeight: 36
                                        onClicked: center.social.service.openChatPicture(center.activeFriend,modelData.attachmentId)
                                    }
                                    Quiet {
                                        visible: center.liveChatOpen && !!modelData.sharedPack && (!modelData.mine || !!modelData.attachment?.screenshot) &&
                                                 (!modelData.attachmentId || !center.social.service?.relayAvailable)
                                        text: modelData.attachment?.screenshot ? "Файл больше недоступен" :
                                            modelData.attachmentId ? "Скачивание недоступно в этой сборке." : "Архив больше недоступен. Попроси друга отправить его снова."
                                        font.pixelSize: 11; Layout.bottomMargin: 4
                                    }
                                    Title { visible: !modelData.sharedPack && !!modelData.pack; text: modelData.pack || ""; font.pixelSize: 14 }
                                    WButton {
                                        visible: !!modelData.pack && !modelData.mine
                                        theme: center.theme; text: center.words("Скачать сборку","Download modpack")
                                        onClicked: center.social.notice="Скачивание не выполняется в предпросмотре."
                                    }
                                    RowLayout {
                                        objectName: "FriendsChatMetadata"
                                        Layout.fillWidth: false; Layout.alignment: Qt.AlignRight; spacing: 6
                                        Quiet { Layout.fillWidth: false; text: modelData.time; font.pixelSize: 10 }
                                        Label {
                                            objectName: "FriendsChatReadMark"
                                            visible: center.liveChatOpen && !!modelData.mine
                                            text: modelData.read ? "✓✓" : "✓"
                                            color: modelData.read ? (Qt.colorEqual(center.theme[16],"#00695E") ? "#205941" : "#A9DEC4") : center.theme[15]
                                            font.pixelSize: 11
                                            Accessible.name: modelData.read ? "Прочитано" : "Принято сервером"
                                            WitherHint { visible: tip.hovered; text: parent.Accessible.name; theme: center.theme }
                                            HoverHandler { id: tip }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                RowLayout {
                    id: composerRow
                    objectName: "FriendsComposerRow"
                    Layout.fillWidth: true; spacing: 5; Layout.topMargin: 1
                    enabled: center.actionsAvailable || (center.liveChatOpen && center.social.service.chatLoaded)
                    ScrollView {
                        Layout.fillWidth: true; Layout.preferredHeight: Math.max(38,Math.min(90,compose.contentHeight+12))
                        clip: true
                        TextArea {
                            id: compose
                            objectName: "friendsChatInput"
                            property string shownId: ""
                            color: center.theme[14]; wrapMode: Text.Wrap
                            placeholderText: center.words("Сообщение","Message")
                            placeholderTextColor: center.theme[15]
                            Accessible.name: placeholderText; selectByMouse: true
                            onTextChanged: {
                                if (text.length>500) { text=ChatEmoji.truncate(text,500); return }
                                if (shownId===center.activeFriend && shownId) center.social.setDraft(shownId,text)
                            }
                            Keys.onReturnPressed: event => {
                                if (!(event.modifiers & Qt.ShiftModifier) && !compose.inputMethodComposing) {
                                    event.accepted=true
                                    if (!event.isAutoRepeat) center.sendCurrent()
                                } else event.accepted=false
                            }
                            Keys.onEnterPressed: event => {
                                if (!(event.modifiers & Qt.ShiftModifier) && !compose.inputMethodComposing) {
                                    event.accepted=true
                                    if (!event.isAutoRepeat) center.sendCurrent()
                                } else event.accepted=false
                            }
                            background: Rectangle { radius: 8; color: center.theme[4]; border.color: compose.activeFocus ? center.theme[16] : center.theme[5] }
                        }
                    }
                    WButton {
                        id: emojiButton
                        objectName: "FriendsChatEmoji"
                        theme: center.theme
                        implicitHeight: 38; implicitWidth: 40; padding: 0
                        Accessible.name: (center.Window.window?.footerEnglish || false) ? "Insert an emoji" : "Добавить эмодзи"
                        contentItem: Item {
                            LibraryGlyph { anchors.centerIn: parent; name: "EmojiSmile"; width: 18; height: 18; ink: center.theme[14] }
                        }
                        WitherHint { visible: emojiButton.hovered; text: emojiButton.Accessible.name; theme: center.theme }
                        onClicked: chatEmoji.toggle()
                        ChatEmojiPicker {
                            id: chatEmoji
                            theme: center.theme
                            anchorButton: emojiButton
                            editor: compose
                            english: center.Window.window?.footerEnglish || false
                            peer: center.activeFriend
                            available: center.tab===2 && center.visible && compose.enabled
                        }
                    }
                    Item {
                        id: attachmentCell; objectName: "FriendsChatAttachCell"
                        Layout.preferredHeight: 38; Layout.preferredWidth: 30
                        readonly property bool en: center.Window.window?.footerEnglish || false
                        readonly property string label: en ? "Share a modpack" : "Поделиться сборкой"
                        readonly property string hint: attachButton.enabled ? label :
                            center.chatShareTargets.length===0 ? (en ? "No modpacks are available to share." : "Нет сборок, которыми можно поделиться.") :
                            center.social.service?.outgoingBusy ? (en ? "Wait for the current attachment to finish sending." : "Дождись отправки текущего вложения.") : label
                        // An enabled parent sees hover even when the action itself is disabled.
                        HoverHandler { id: attachmentHover; blocking: false }
                        WitherHint { objectName: "FriendsChatAttachHint"; visible: attachmentHover.hovered; text: attachmentCell.hint; theme: center.theme }
                        WButton {
                            id: attachButton; anchors.fill: parent
                            objectName: "FriendsChatAttach"; theme: center.theme; text: "+"
                            Accessible.name: attachmentCell.label; Accessible.description: attachmentCell.hint
                            padding: 0; leftPadding: 0; rightPadding: 0
                            enabled: center.actionsAvailable || center.liveChatOpen && !!center.chatShareTargets.length && !center.social.service?.outgoingBusy
                            onClicked: if (center.actionsAvailable) center.openAction("pack",center.activeFriend); else center.openLiveChatShare()
                        }
                    }
                    WButton { objectName: "FriendsSendMessage"; theme: center.theme; text: center.words("Отправить","Send"); highlightedAction: true
                        leftPadding: 8; rightPadding: 8; wrapCaption: true
                        implicitHeight: 38; font.pixelSize: 12; font.weight: Font.Bold; enabled: compose.text.trim()!=="" && (!center.liveChatOpen || center.social.service.chatCanSend)
                        onClicked: center.sendCurrent() }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: center.liveChatOpen && (!!center.social.service.relayNotice || center.social.service.relayBusy)
                    Quiet { objectName: "FriendsAttachmentNotice"; Layout.fillWidth: true; text: center.social.service?.relayNotice || ""; textFormat: Text.PlainText }
                    WButton {
                        visible: center.liveChatOpen && !!center.social.service?.relayBusy
                        theme: center.theme; text: "Отмена"; onClicked: center.social.service.cancelChatAttachment()
                    }
                }
                Item {
                    visible: center.liveChatOpen && !center.social.service.chatSending &&
                             !center.social.service.relayNotice && !center.social.service.relayBusy
                    Layout.preferredHeight: 14
                }
                Quiet {
                    visible: center.actionsAvailable || (center.liveChatOpen && center.social.service.chatSending)
                    text: center.liveChatOpen ? center.words("Отправка сообщения…","Sending message…") : center.words("Сообщения не отправляются в сеть.","Offline preview. Nothing is sent.")
                    font.pixelSize: 11
                }
            }
        }
    }

    component ActivityArt: Item {
        id: artworkLane
        property url source: ""
        anchors.fill: parent
        visible: source.toString() !== ""
        Image {
            anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom
            width: Math.min(parent.width,height*(artworkLane.source.toString().endsWith("/founders-horizon-background.jpg") ? 2.5 : 2.7))
            source: artworkLane.source; fillMode: Image.PreserveAspectCrop
            sourceSize.width: 864; asynchronous: true
            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: artworkLane.parent.color }
                    GradientStop { position: .22; color: Qt.alpha(artworkLane.parent.color,.812) }
                    GradientStop { position: .46; color: Qt.alpha(artworkLane.parent.color,.333) }
                    GradientStop { position: .72; color: Qt.alpha(artworkLane.parent.color,0) }
                    GradientStop { position: 1; color: Qt.alpha(artworkLane.parent.color,0) }
                }
            }
        }
    }
    component ActivityAction: WButton {
        gameStyle: true
        theme: center.theme
        font.pixelSize: 12; font.weight: Font.Bold
        implicitHeight: 36
    }
    component DetailTab: WButton {
        gameStyle: true
        implicitHeight: 28
        leftPadding: center.tightChat ? 7 : 10; rightPadding: center.tightChat ? 7 : 10
        font.pixelSize: 12; font.weight: Font.Bold
    }
    component InfoCell: Rectangle {
        required property string caption
        required property string description
        Layout.fillWidth: true; Layout.preferredWidth: 200
        implicitHeight: Math.max(71,info.implicitHeight+18); radius: 12; color: Wpf.tone(center.theme,"#272134"); border.color: center.theme[5]
        ColumnLayout {
            id: info; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.margins: 11; anchors.topMargin: 9; spacing: 0
            Quiet { text: parent.parent.caption; lineHeightMode: Text.FixedHeight; lineHeight: 16 }
            Title { text: parent.parent.description; font.weight: Font.DemiBold; font.pixelSize: 14; lineHeightMode: Text.FixedHeight; lineHeight: 18 }
        }
    }
    component Card: Rectangle {
        default property alias content: body.data
        Layout.fillWidth: true
        property int verticalInset: 12
        property int horizontalInset: 12
        property int gap: 8
        implicitHeight: body.implicitHeight + 2*verticalInset
        color: center.theme[3]; border.color: center.theme[5]; radius: 12
        ColumnLayout { id: body; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.leftMargin: horizontalInset; anchors.rightMargin: horizontalInset; anchors.topMargin: verticalInset; spacing: gap }
    }
    component Title: Label { Layout.fillWidth: true; color: center.theme[14]; font.bold: true; font.pixelSize: 16; wrapMode: Text.Wrap }
    component Quiet: Label { Layout.fillWidth: true; font.pixelSize: 12; color: center.theme[15]; wrapMode: Text.Wrap }
}
