import QtQuick
import QtQuick.Controls.Basic

Window {
    id: notice
    objectName: "witherMessageNotice"
    required property Window ownerWindow
    required property var service
    required property var prefs
    property bool gameRunning: false
    property bool signedIn: false
    property bool motion: true
    signal openInbox(string peer)
    readonly property bool en: prefs.language === 1
    readonly property bool allowed: signedIn && !!service && prefs.notices && !prefs.dnd &&
        (!prefs.dndGame || !gameRunning)
    function allowedNow(): bool {
        return allowed && (!prefs.dndGame || !service.bedrockActiveForNotice())
    }
    property string ticket: ""
    property string peer: ""
    property string senderLabel: ""
    property string note: ""
    property bool sending: false
    readonly property bool hasDraft: sending || input.text.trim().length > 0
    transientParent: null
    screen: ownerWindow.screen
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.NoDropShadowWindowHint
    color: "transparent"
    width: 280
    height: peer ? 126 : 75
    visible: false
    title: peer ? (en ? "New message" : "Новое сообщение") : (en ? "New messages" : "Новые сообщения")
    function hideAndForget() {
        const old = ticket
        ticket = ""
        visible = false
        if (old && service) service.dismissMessageNotice(old)
        peer = ""
        senderLabel = ""
        note = ""
        sending = false
        input.clear()
        input.focus=false
    }
    function present(animate: bool) {
        if (!service) return
        service.placeMessageNotice(notice,ownerWindow,true)
        show()
        service.placeMessageNotice(notice,ownerWindow,false)
        shell.opacity=1
        if (motion && animate) appearance.restart()
    }
    function takeOffer(id: string, label: string) {
        if (!allowedNow() || hasDraft || (visible && active)) return
        if (!service.messageNoticeMayShow(true)) {
            if (Qt.platform.os === "osx") service.postMacMessageNotice(en, prefs.sound)
            return
        }
        const claimed = service.claimMessageNotice(id)
        if (!claimed) return
        hideAndForget()
        peer=id
        senderLabel=label
        ticket=claimed
        present(true)
        if (prefs.sound) service.playMessageNoticeSound()
    }
    function submit() {
        if (!allowedNow() || !visible || !peer || !ticket || sending || input.inputMethodComposing || !input.text.trim()) return
        sending=service.replyToMessageNotice(ticket,input.text)
        note=sending ? (en ? "Sending…" : "Отправляю…") :
                       (en ? "Delivery not confirmed. Try again." : "Отправка не подтверждена. Повтори.")
    }
    onAllowedChanged: if (!allowed && ticket) hideAndForget()
    onClosing: hideAndForget()
    Connections {
        target: notice.service || null
        function onMessageNoticeOffered(id,label) { notice.takeOffer(id,label) }
        function onChatAccountCleared() { notice.hideAndForget() }
        function onMessageNoticeReplyFinished(t,ok) {
            if (t!==notice.ticket) return
            notice.sending=false
            if (ok) notice.hideAndForget()
            else notice.note=notice.en ? "Delivery not confirmed. Try again." : "Отправка не подтверждена. Повтори."
        }
    }
    Timer {
        interval: notice.peer ? 12000 : 6000
        repeat: true; running: notice.ticket!==""
        onTriggered: if (!mouse.hovered && !notice.active && !notice.hasDraft) notice.hideAndForget()
    }
    Timer {
        interval: 180; repeat: true; running: notice.ticket!==""
        onTriggered: {
            if (!notice.allowedNow()) { notice.hideAndForget(); return }
            if (!notice.service.messageNoticeMayShow(false)) {
                if (notice.hasDraft) notice.visible=false
                else notice.hideAndForget()
            } else if (!notice.visible) notice.present(false)
        }
    }

    Rectangle {
        id: shell
        anchors.fill: parent
        color: "#162020"
        border.color: "#42685b"
        radius: 14
        HoverHandler {id: mouse}
        NumberAnimation {id: appearance; target: shell; property: "opacity"; from: 0; to: 1; duration: 165}
        Button {
            id: open
            objectName: "witherNoticeOpen"
            x: 9; y: 9; width: parent.width-50; height: 54
            Accessible.name: notice.en ? "Open in Wither" : "Открыть в Wither"
            background: Rectangle {radius: 8; color: open.hovered ? "#2a413b" : "#1d2c2a"; border.color: "#304941"}
            contentItem: Item {
                Text {
                    x: 8; y: 5; width: parent.width-12
                    text: notice.senderLabel || notice.title
                    font.pixelSize: 13; font.weight: Font.DemiBold
                    color: "white"; elide: Text.ElideRight; textFormat: Text.PlainText
                }
                Text {
                    x: 8; y: 26
                    text: notice.en ? "Open Wither to read" : "Открыть в Wither"
                    font.pixelSize: 12; color: "#aac5c2"
                }
            }
            onClicked: {
                const target=notice.peer
                notice.hideAndForget()
                notice.openInbox(target)
            }
        }
        Button {
            id: dismiss
            objectName: "witherNoticeDismiss"
            x: parent.width-36; y: 9; width: 26; height: 26
            Accessible.name: notice.en ? "Dismiss notification" : "Закрыть уведомление"
            contentItem: Text {text: "×"; color: "#ffa4aa"; font.pixelSize: 17; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter}
            background: Rectangle {radius: 6; color: dismiss.hovered ? "#58323c" : "#3b212a"; border.color: "#683944"}
            onClicked: notice.hideAndForget()
        }
        TextField {
            id: input
            objectName: "witherNoticeReply"
            x: 9; y: 70; width: parent.width-60; height: 32
            visible: notice.peer!==""
            placeholderText: notice.senderLabel ? (notice.en ? "Reply to " : "Ответить: ")+notice.senderLabel :
                                                 (notice.en ? "Quick reply" : "Быстрый ответ")
            Accessible.name: placeholderText
            maximumLength: 500
            readOnly: notice.sending
            font.pixelSize: 12
            color: "white"; placeholderTextColor: "#aac5c2"; selectionColor: "#42685b"
            leftPadding: 8; rightPadding: 5
            background: Rectangle {radius: 6; color: "#101918"; border.color: input.activeFocus ? "#6f9d8b" : "#42685b"}
            onTextEdited: notice.note=""
            onAccepted: notice.submit()
        }
        Button {
            id: send
            objectName: "witherNoticeSend"
            x: parent.width-45; y: 70; width: 36; height: 32
            visible: input.visible
            enabled: !notice.sending && !input.inputMethodComposing && input.text.trim().length>0
            Accessible.name: notice.en ? "Send reply" : "Отправить ответ"
            background: Rectangle {radius: 6; color: send.hovered ? "#314b40" : "#213831"; border.color: "#42685b"}
            contentItem: Canvas {
                opacity: send.enabled ? 1 : .45
                onPaint: {
                    const ctx=getContext("2d"); ctx.reset()
                    ctx.translate((width-19)/2,(height-17)/2)
                    ctx.fillStyle="#a2e8bf"
                    ctx.beginPath(); ctx.moveTo(2,2); ctx.lineTo(19,9); ctx.lineTo(2,16)
                    ctx.lineTo(5,10); ctx.lineTo(13,9); ctx.lineTo(5,8); ctx.closePath(); ctx.fill()
                }
            }
            onClicked: notice.submit()
        }
        Text {
            objectName: "witherNoticeStatus"
            x: 13; y: 105; width: parent.width-22
            text: notice.note
            color: "#f5aeb2"; font.pixelSize: 11; elide: Text.ElideRight
        }
    }
}
