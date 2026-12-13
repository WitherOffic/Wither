import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

WDialog {
    id: inbox
    objectName: "NicknameRequestsDialog"
    required property var friendsView
    theme: friendsView.theme
    surfaceColor: theme[8]
    title: "Заявки от игроков"
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    property bool sent: false
    readonly property bool busy: friendsView.requestsOpen && friendsView.social.service.friendRequestsBusy
    readonly property bool loaded: friendsView.actionsAvailable || friendsView.requestSnapshot.incoming!==undefined
    readonly property int pending: friendsView.outgoingRows.filter(row => !row.status || row.status==="pending").length
    readonly property string notice: {
        if (friendsView.requestsOpen && friendsView.social.service.friendRequestsNotice)
            return friendsView.social.service.friendRequestsNotice
        if (!loaded) return "Проверяю заявки…"
        if (!sent) return friendsView.incomingRows.length ? "" : "Входящих заявок нет."
        if (friendsView.requestSnapshot.hasOutgoing===false) return "Сервер пока не показывает отправленные заявки."
        return friendsView.outgoingRows.length ? "" : "Отправленных заявок нет."
    }
    function selectSent(value: bool) {
        if (sent===value) return
        sent=value
        scroll.contentItem.contentY=0
        if (friendsView.requestsOpen && !busy) friendsView.social.service.refreshRequests()
    }
    onAboutToShow: { sent=false; scroll.contentItem.contentY=0 }
    onOpened: body.forceActiveFocus(Qt.PopupFocusReason)
    topPadding: 8
    spacing: 0
    contentHeight: Math.min(fields.implicitHeight+47, Math.max(100, parent.height-154))
    component ActionButton: WButton {
        theme: inbox.theme
        gameStyle: true
        leftPadding: 10; rightPadding: 10
        implicitHeight: 32
        font.pixelSize: 12; font.weight: Font.Bold
    }
    contentItem: Item {
        id: body
        objectName: "RequestsBody"
        Keys.onReturnPressed: inbox.accept()
        Keys.onEnterPressed: inbox.accept()
        ScrollView {
            id: scroll
            anchors.fill: parent; anchors.bottomMargin: 47
            clip: true
            contentWidth: availableWidth
            contentHeight: fields.implicitHeight
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            Column {
                id: fields
                width: scroll.availableWidth
                Label {
                    width: parent.width; height: Math.max(27,implicitHeight+9)
                    text: "Игрок станет другом только после твоего подтверждения."
                    font.pixelSize: 13; color: inbox.theme[15]; wrapMode: Text.Wrap
                }
                Flow {
                    width: parent.width; spacing: 7
                    ActionButton {
                        objectName: "NicknameRequestsIncoming"
                        text: "Входящие · "+inbox.friendsView.incomingRows.length
                        Accessible.selected: !inbox.sent
                        onClicked: inbox.selectSent(false)
                    }
                    ActionButton {
                        objectName: "NicknameRequestsOutgoing"
                        text: "Отправленные"+(inbox.pending ? " · "+inbox.pending : "")
                        Accessible.selected: inbox.sent
                        onClicked: inbox.selectSent(true)
                    }
                }
                Item { width: 1; height: 8 }
                Label {
                    width: parent.width; height: Math.max(19,implicitHeight)
                    text: inbox.notice; textFormat: Text.PlainText
                    font.pixelSize: 14; color: inbox.theme[14]; wrapMode: Text.Wrap
                }
                Repeater {
                    objectName: "FriendsIncomingRequests"
                    model: inbox.sent ? [] : inbox.friendsView.incomingRows
                    delegate: Item {
                        id: incoming
                        required property var modelData
                        width: fields.width; height: mini.height+10
                        enabled: !inbox.busy && (inbox.friendsView.actionsAvailable || inbox.friendsView.requestsOpen)
                        NicknameMiniCard {
                            id: mini
                            y: 7; width: parent.width
                            theme: inbox.theme
                            requestCard: true
                            found: ({nick:incoming.modelData.nick || "Игрок"})
                            roster: inbox.friendsView.social.friend(incoming.modelData.peer || incoming.modelData.id)
                            extraHeight: actions.implicitHeight+10
                            Flow {
                                id: actions
                                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                                anchors.margins: 13; spacing: 7
                                ActionButton {
                                    objectName: "FriendAccept-"+incoming.modelData.id
                                    highlightedAction: true; text: "Принять"
                                    onClicked: inbox.friendsView.actionsAvailable ? inbox.friendsView.social.acceptIncoming(incoming.modelData.id)
                                        : inbox.friendsView.social.service.replyRequest(incoming.modelData.id,true)
                                }
                                ActionButton {
                                    objectName: "FriendDecline-"+incoming.modelData.id
                                    text: "Отклонить"
                                    onClicked: inbox.friendsView.actionsAvailable ? inbox.friendsView.social.declineIncoming(incoming.modelData.id)
                                        : inbox.friendsView.social.service.replyRequest(incoming.modelData.id,false)
                                }
                                ActionButton {
                                    objectName: "FriendProfile-"+incoming.modelData.id
                                    text: "Профиль"; enabled: !!incoming.modelData.nick
                                    onClicked: inbox.friendsView.actionsAvailable ? inbox.friendsView.publicProfile(incoming.modelData.nick,incoming.modelData.id)
                                        : inbox.friendsView.requestProfile(incoming.modelData.id)
                                }
                            }
                        }
                    }
                }
                Repeater {
                    objectName: "FriendsOutgoingRequests"
                    model: inbox.sent ? inbox.friendsView.outgoingRows : []
                    delegate: Column {
                        id: outgoing
                        required property var modelData
                        width: fields.width; bottomPadding: 12
                        Label {
                            height: Math.max(20,implicitHeight)
                            text: outgoing.modelData.nick || "Игрок"; textFormat: Text.PlainText
                            color: inbox.theme[14]; font.pixelSize: 15; font.weight: Font.DemiBold
                        }
                        Label {
                            objectName: "FriendSentDate"
                            height: Math.max(19,implicitHeight)
                            width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                            text: inbox.friendsView.requestStatus(outgoing.modelData.status || "")+
                                (outgoing.modelData.created ? "  ·  "+Qt.formatDateTime(new Date(outgoing.modelData.created*1000),"dd.MM.yyyy hh:mm") : "")
                            color: inbox.theme[14]; font.pixelSize: 14
                        }
                        ActionButton {
                            visible: inbox.friendsView.actionsAvailable; text: "Отменить"
                            onClicked: inbox.friendsView.social.cancelRequest(outgoing.modelData.id)
                        }
                    }
                }
                ActionButton {
                    width: parent.width-7; text: "Обновить список"
                    enabled: inbox.friendsView.requestsOpen && !inbox.busy
                    onClicked: inbox.friendsView.social.service.refreshRequests()
                }
            }
        }
        ActionButton {
            objectName: "RequestsClose"
            anchors.right: parent.right; anchors.bottom: parent.bottom
            text: "Закрыть"; highlightedAction: true; leftPadding: 11; rightPadding: 11
            onClicked: inbox.accept()
        }
    }
}
