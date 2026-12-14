import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Dialog {
    id: sheet
    objectName: "friendsDialog"
    required property var theme
    required property var social
    required property var libraryModel
    readonly property var packs: { const count=libraryModel.total; return libraryModel.previewPacksExcept("") }
    property string mode: ""
    property string target: ""
    property bool privacyValue: true
    property string error: ""
    property bool lookupAllowed: false
    property string runningClientPack: ""
    property string selectedClientPack: ""
    signal publicNickname(string nickname)
    readonly property bool liveFriendAction: !social.fixtureMode && !!social.service && ["privacy","remove","accept","create"].includes(mode)
    readonly property bool liveGame: mode==="game" && !social.fixtureMode && !!social.service
    readonly property var invitePacks: packs.filter(p=>!p.stage && ["Vanilla","Fabric","Forge","NeoForge"].includes(p.loader)).sort((a,b)=> {
        const score = p => p.id===runningClientPack ? 2 : p.id===selectedClientPack ? 1 : 0
        return score(b)-score(a)
    })
    readonly property string invitePackId: liveGame ? (invitePacks[packChoice.currentIndex]?.id || "") : ""
    Connections {
        target: sheet.social.service || null
        function onFriendsChanged() {
            if (sheet.liveFriendAction && sheet.mode==="create" && sheet.visible)
                field.text=sheet.social.service.friendInviteCode
        }
        function onGameInviteSent(peer, pack) { if (sheet.liveGame && sheet.visible && sheet.target===peer && sheet.invitePackId===pack) sheet.close() }
    }
    readonly property bool liveLookup: mode==="lookup" && !social.fixtureMode && !!social.service
    readonly property bool validLookupInput: /^[A-Za-z0-9_]{3,16}$/.test(field.text.trim())
    readonly property var quota: liveLookup ? (social.service.friendRequests?.quota || null) : null
    readonly property var found: mode!=="lookup" ? null : liveLookup ?
        (social.service.nicknameResult.id ? social.service.nicknameResult : null) : social.searchDirectory(field.text)
    readonly property var miniProfile: liveLookup && social.service.nicknameMini?.nick ? social.service.nicknameMini : null
    readonly property var miniRoster: {
        if (!liveLookup || found?.relationship!=="friend" || !found?.id) return null
        const current=social.friend(found.id)
        return current && current.nick.toLowerCase()===found.nick.toLowerCase() ? current : null
    }
    onLookupAllowedChanged: if ((liveLookup || liveGame) && !lookupAllowed && visible) close()
    onClosed: if (liveLookup) social.service.watchNicknameLookup(false)
    readonly property var person: social.friend(target)
    parent: Overlay.overlay
    anchors.centerIn: parent
    implicitWidth: liveLookup ? 510 : 484
    width: Math.min(implicitWidth,parent.width-30)
    height: Math.min(implicitHeight,parent.height-30)
    modal: true
    padding: 18
    closePolicy: Popup.CloseOnEscape
    background: Rectangle { radius: sheet.liveLookup ? 18 : 14; color: sheet.theme[sheet.liveLookup ? 8 : 3]; border.color: sheet.theme[sheet.liveLookup ? 6 : 7] }

    function showMode(kind: string, id: string) {
        mode = kind; target = id; error = ""; field.text = ""; packChoice.currentIndex = 0
        privacyValue = !social.activityVisible
        if (kind==="create") {
            if (liveFriendAction) social.service.runFriendAction("invite","")
            else { social.createCode(); field.text=social.code }
        }
        if (liveLookup) {
            social.service.watchNicknameLookup(true)
            social.service.editNickname(field.text)
            social.service.refreshRequests()
        }
        open()
        if (kind==="lookup" || kind==="accept") field.forceActiveFocus()
    }
    function submit() {
        if (liveFriendAction) {
            if (mode==="create") { close(); return }
            if (social.service.friendActionBusy) return
            const action=mode==="privacy" ? "share" : mode
            const value=mode==="privacy" ? String(privacyValue) : mode==="accept" ? field.text.trim() : target
            if (social.service.runFriendAction(action,value)) close()
            else error="Не удалось отправить. Проверьте код или обновите список друзей."
            return
        }
        if (liveLookup) {
            if (!lookupAllowed || !validLookupInput || social.service.nicknameBusy) return
            if (!found) social.service.findNickname()
            else if (found.relationship==="none") social.service.sendNicknameRequest()
            return
        }
        if (liveGame) {
            if (lookupAllowed && invitePackId) social.service.sendGameInvitation(target,invitePackId)
            return
        }
        if (mode==="privacy") social.activityVisible=privacyValue
        else if (mode==="remove") social.remove(target)
        else if (mode==="accept" && !social.acceptCode(field.text)) { error="Код недействителен или уже использован."; return }
        else if (mode==="lookup" && (!found || !social.sendRequest(found.id))) { error="Заявку этому игроку отправить нельзя."; return }
        else if (mode==="pack") {
            if (packChoice.currentIndex < 0 || !packs[packChoice.currentIndex]) { error="Выбери сборку."; return }
            social.sendPack(target,packs[packChoice.currentIndex].name)
        } else if (mode==="game") social.sendGameInvite(target)
        else if (mode==="join") social.resolveGame(target,true)
        close()
    }
    header: Item {
        implicitHeight: sheet.liveLookup ? 105 : dialogHeading.implicitHeight
        Rectangle {
            visible: sheet.liveLookup
            x: 19; y: 16; width: 41; height: 41; radius: 10
            color: sheet.theme[13]; border.color: sheet.theme[6]
            LibraryGlyph { anchors.centerIn: parent; width: 19; height: 19; name: "Settings"; ink: sheet.theme[16] }
        }
        WButton {
            visible: sheet.liveLookup
            anchors.right: parent.right; anchors.rightMargin: 19; y: 10; width: 33; height: 29
            padding: 0; theme: sheet.theme; flatRail: true; Accessible.name: "Закрыть окно"
            contentItem: Item { LibraryGlyph { anchors.centerIn: parent; name: "Close"; ink: sheet.theme[15] } }
            onClicked: sheet.close()
        }
        Label {
        id: dialogHeading
        anchors.left: parent.left; anchors.right: parent.right
        y: sheet.liveLookup ? 60 : 0
        color: sheet.theme[14]; font.pixelSize: 22; font.bold: true
        padding: 17; bottomPadding: 8; elide: Text.ElideRight
        text: sheet.mode==="privacy" ? (sheet.privacyValue ? "Показывать активность друзьям?" : "Скрыть активность от друзей?") :
              sheet.mode==="remove" ? "Удалить из друзей?" : sheet.mode==="lookup" ? (sheet.liveLookup ? "Найти по нику" : "Добавить друга") :
              sheet.mode==="accept" ? "Принять приглашение" : sheet.mode==="create" ? "Код приглашения" :
              sheet.mode==="pack" ? "Поделиться с другом" : sheet.mode==="game" ? (sheet.liveGame && sheet.person ? "Пригласить " + sheet.person.nick : "Пригласить в игру") : "Принять приглашение в игру?"
    }
        }
    contentItem: ColumnLayout {
        spacing: 10
        Label {
            Layout.fillWidth: true; color: sheet.theme[15]; wrapMode: Text.Wrap
            text: sheet.mode==="privacy" ? (sheet.privacyValue ? "Друзья увидят статус, общее игровое время и недавние сборки, даже когда ты не в сети." : "Друзья больше не увидят статус, время и недавние сборки.") :
                  sheet.mode==="remove" ? "Ты и " + (sheet.person ? sheet.person.nick : "") + " больше не будете видеть активность друг друга." :
                  sheet.mode==="lookup" ? (sheet.liveLookup ? "Введи полный ник Minecraft. Открытый профиль можно найти сразу после входа, даже без игрового времени." : "Найди игрока по нику. Тестовые игроки: Nova и Cedar.") :
                  sheet.mode==="accept" ? (sheet.liveFriendAction ? "Введите код приглашения друга." : "Введи код приглашения друга. Тестовый код: WITHER-PREVIEW-CEDAR.") :
                  sheet.mode==="create" ? (sheet.liveFriendAction ? "Код можно скопировать и отправить другу." : "Код можно выбрать и скопировать. Это тестовый код.") :
                  sheet.mode==="pack" ? "Выбери сборку. В чат добавится тестовая карточка, файлы не отправляются." :
                  sheet.mode==="game" ? (sheet.liveGame ? (sheet.invitePacks.length ? "Друг получит отдельное приглашение. Файлы мира и адрес сервера не отправляются." : "Сначала добавь сборку в библиотеку.") : "Пригласить " + (sheet.person ? sheet.person.nick : "") + " в тестовую сборку?") :
                  "Подключение в предпросмотре не запускает Minecraft."
        }
        WpfSettingsChoice { theme: sheet.theme
            id: packChoice; objectName: "friendsPackChoice"; visible: sheet.mode==="pack" || (sheet.liveGame && sheet.invitePacks.length>0)
            enabled: !sheet.liveGame || !sheet.social.service.gameInviteSending
            Accessible.name: "Сборка"
            Layout.fillWidth: true; model: sheet.liveGame ? sheet.invitePacks.map(p=>p.name+" · Minecraft Java "+p.game+" · "+p.loader+(p.build?" "+p.build:"")) : sheet.packs.map(p=>p.name)
            palette.button: sheet.theme[4]; palette.buttonText: sheet.theme[14]
        }
        Label {
            visible: sheet.liveLookup; Layout.fillWidth: true; color: sheet.theme[15]
            text: "Точный ник Minecraft"; font.pixelSize: 12; Layout.bottomMargin: -5
        }
        TextField {
            id: field
            objectName: "friendsDialogField"
            visible: sheet.mode==="lookup" || sheet.mode==="accept" || sheet.mode==="create"
            Layout.fillWidth: true
            readOnly: sheet.mode==="create" || (sheet.liveLookup && sheet.social.service.nicknameSending)
            selectByMouse: true; maximumLength: sheet.liveLookup ? 32 : 80
            implicitHeight: sheet.liveLookup ? 35 : Math.max(34, contentHeight+12)
            onTextChanged: if (sheet.liveLookup && sheet.visible) sheet.social.service.editNickname(text)
            color: sheet.theme[14]; placeholderTextColor: sheet.theme[15]
            placeholderText: sheet.mode==="accept" ? "Код приглашения" : sheet.liveLookup ? "" : "Ник игрока"
            Accessible.name: sheet.liveLookup ? "Точный ник Minecraft" : placeholderText
            onAccepted: if (!readOnly) { if (sheet.liveLookup) sheet.social.service.findNickname(); else sheet.submit() }
            onVisibleChanged: if (visible && readOnly && !sheet.liveFriendAction) text=sheet.social.code
            background: Rectangle { color: sheet.theme[4]; radius: 7; border.color: field.activeFocus ? sheet.theme[16] : sheet.theme[5] }
        }
        Flow {
            visible: sheet.liveLookup; Layout.fillWidth: true; spacing: 8
            WButton {
                objectName: "FriendsNicknameSearch"; theme: sheet.theme; text: "Найти"; highlightedAction: true
                implicitHeight: 32; font.pixelSize: 12; font.bold: true; leftPadding: 10; rightPadding: 10
                enabled: sheet.liveLookup && sheet.lookupAllowed && sheet.validLookupInput && !sheet.social.service.nicknameBusy
                onClicked: sheet.social.service.findNickname()
            }
            WButton {
                objectName: "FriendsNicknameSubmit"; theme: sheet.theme; text: "Отправить заявку"; highlightedAction: true
                implicitHeight: 32; font.pixelSize: 12; font.bold: true; leftPadding: 10; rightPadding: 10
                visible: sheet.liveLookup && sheet.found?.relationship==="none"
                enabled: visible && sheet.lookupAllowed && !sheet.social.service.nicknameBusy
                onClicked: sheet.submit()
            }
            WButton {
                objectName: "NicknamePublicProfile"; theme: sheet.theme; text: "Публичный профиль"
                implicitHeight: 32; font.pixelSize: 12; font.bold: true; leftPadding: 10; rightPadding: 10
                visible: sheet.liveLookup && sheet.validLookupInput
                enabled: visible && sheet.lookupAllowed && !sheet.social.service.nicknameBusy
                onClicked: sheet.publicNickname(field.text.trim())
            }
        }
        Label {
            visible: sheet.liveLookup; Layout.fillWidth: true; color: sheet.theme[15]
            text: sheet.quota ? "Осталось заявок: " + sheet.quota.remaining + " из " + sheet.quota.limit : "Остаток заявок: нет данных"
            font.pixelSize: 12; textFormat: Text.PlainText
        }
        Label {
            visible: sheet.liveLookup && field.text.trim()!=="" && !sheet.validLookupInput
            Layout.fillWidth: true; color: sheet.theme[15]; wrapMode: Text.Wrap
            text: "От 3 до 16 символов: латинские буквы, цифры и подчёркивание."
        }
        NicknameMiniCard {
            visible: sheet.liveLookup && (!!sheet.found || !!sheet.miniProfile)
            Layout.fillWidth: true
            theme: sheet.theme
            preview: sheet.miniProfile
            found: sheet.found
            roster: sheet.miniRoster
        }
        Label { visible: !sheet.liveLookup && !!sheet.found; text: sheet.found ? sheet.found.nick : ""; textFormat: Text.PlainText; color: sheet.theme[14] }
        Label {
            objectName: "FriendsNicknameNotice"
            visible: sheet.liveLookup && text!==""
            Layout.fillWidth: true; color: sheet.theme[15]; wrapMode: Text.Wrap; textFormat: Text.PlainText
            text: !sheet.liveLookup ? "" : sheet.miniProfile?.publicOnly ?
                "Профиль открыт. Приём заявок по нику зависит от настроек игрока." :
                sheet.social.service.nicknameNotice ||
                (sheet.social.service.nicknameBusy ? (sheet.social.service.nicknameSending ? "Отправляем заявку…" : "Ищем игрока…") :
                sheet.found?.relationship==="friend" ? "Этот игрок уже у тебя в друзьях." :
                sheet.found?.relationship==="pending" ? "Заявка уже отправлена." :
                sheet.found?.relationship==="none" ? "Найден: " + sheet.found.nick + ". Вы станете друзьями, когда игрок примет заявку." : "")
        }
        Label { visible: sheet.liveGame && text!==""; Layout.fillWidth: true; color: sheet.theme[15]; wrapMode: Text.Wrap;
            text: sheet.liveGame ? sheet.social.service.gameInviteSendNotice : ""; textFormat: Text.PlainText }
        Label {
            visible: sheet.liveFriendAction && sheet.mode==="create" && text!==""
            text: sheet.social.service?.friendActionNotice || ""; color: sheet.theme[15]
        }
        Label { visible: sheet.error !== ""; text: sheet.error; Layout.fillWidth: true; wrapMode: Text.Wrap; color: sheet.theme[18] }
    }
    footer: RowLayout {
        spacing: 8
        Item { Layout.fillWidth: true }
        WButton { visible: sheet.mode!=="create" && !sheet.liveLookup; theme: sheet.theme; text: "Отмена"; onClicked: sheet.close() }
        WButton { visible: sheet.mode==="create"; theme: sheet.theme; text: "Скопировать код"; enabled: !!field.text; onClicked: { field.selectAll(); field.copy() } }
        WButton {
            objectName: "FriendsDialogSubmit"
            visible: !sheet.liveLookup
            theme: sheet.theme; highlightedAction: sheet.mode!=="remove"; dangerAction: sheet.mode==="remove"
            enabled: sheet.liveGame ? (sheet.lookupAllowed && !!sheet.person && !!sheet.invitePackId && !sheet.social.service.gameInviteSending && !sheet.social.service.gameInvitationsBusy) : !sheet.liveLookup || (sheet.lookupAllowed && sheet.validLookupInput && !sheet.social.service.nicknameBusy &&
                     (!sheet.found || sheet.found.relationship==="none"))
            text: sheet.mode==="remove" ? "Удалить" : sheet.mode==="create" ? "Закрыть" : sheet.mode==="lookup" ?
                (sheet.liveLookup ? (sheet.found ? "Отправить заявку" : "Найти") : "Добавить") : sheet.mode==="game" ? (sheet.liveGame ? "Отправить приглашение" : "Пригласить") : sheet.mode==="pack" ? "Отправить" : "Подтвердить"
            onClicked: sheet.submit()
        }
        Item { Layout.preferredWidth: 13; Layout.preferredHeight: sheet.liveLookup ? 12 : 55 }
    }
}
