import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "ChatEmoji.js" as Emoji

Popup {
    id: view
    objectName: "FriendsChatEmojiPicker"
    required property var theme
    required property Item anchorButton
    required property var editor
    required property string peer
    property bool english: false
    property bool available: true
    readonly property int limit: 500
    property string capturedPeer: ""
    property string draft: ""
    property int start: 0
    property int finish: 0
    property Item firstTile: null
    parent: anchorButton
    focus: true
    modal: false
    width: 292
    padding: 9
    margins: 7
    y: -height-6
    x: Math.min(0, (anchorButton.Window.window?.width || 292) -
        anchorButton.mapToItem(null,0,0).x - width - margins)
    closePolicy: Popup.CloseOnPressOutside | Popup.CloseOnEscape
    onPeerChanged: if (visible && peer!==capturedPeer) close()
    onAvailableChanged: if (!available) close()
    onOpened: if (firstTile) firstTile.forceActiveFocus()
    enter: Transition {
        enabled: !!view.anchorButton.Window.window?.interfaceMotion
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 140; easing.type: Easing.OutCubic }
    }
    function toggle() {
        if (opened) { close(); return }
        if (!available || !editor || !peer) return
        capturedPeer=peer
        start=editor.selectionStart
        finish=editor.selectionEnd
        draft=editor.text
        open()
    }
    function choose(icon: string): bool {
        close()
        if (!editor || !available || capturedPeer!==peer || editor.text!==draft) return false
        editor.forceActiveFocus()
        const text=Emoji.replacement(draft,start,finish,icon,limit)
        if (text===null) return false
        if (finish>start) editor.remove(start,finish)
        editor.insert(start,icon)
        editor.cursorPosition=start+icon.length
        return true
    }
    background: Rectangle { radius: 10; color: view.theme[3]; border.color: view.theme[6] }
    contentItem: ColumnLayout {
        spacing: 5
        Keys.priority: Keys.BeforeItem
        Keys.onEscapePressed: event => {
            view.close()
            if (view.available && view.capturedPeer===view.peer) view.editor.forceActiveFocus()
            event.accepted=true
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(294,sections.implicitHeight)
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            clip: true
            ColumnLayout {
                id: sections
                width: parent.width
                spacing: 5
                Text { text: view.english ? "Emoji" : "Эмодзи"; font.pixelSize: 14; font.weight: Font.DemiBold; color: view.theme[14] }
                Repeater {
                    model: Emoji.groups
                    delegate: ColumnLayout {
                        id: group
                        required property int index
                        required property var modelData
                        Layout.fillWidth: true; spacing: 3
                        Text { text: Emoji.labels[group.index][view.english?1:0]; font.pixelSize: 11; color: view.theme[15] }
                        GridLayout {
                            Layout.fillWidth: true; rows: 2; columns: 7; rowSpacing: 2; columnSpacing: 2
                            Repeater {
                                model: group.modelData
                                delegate: WButton {
                                    id: tile
                                    required property int index
                                    required property var modelData
                                    theme: view.theme
                                    flatRail: true; padding: 0
                                    Layout.fillWidth: true; Layout.preferredWidth: 34; Layout.preferredHeight: 34
                                    readonly property string title: modelData[view.english?2:1]
                                    objectName: "FriendsEmoji-" + Emoji.art(modelData[0]).slice(0,-4)
                                    Accessible.name: title + " " + modelData[0]
                                    Component.onCompleted: if (group.index===0 && index===0) view.firstTile=tile
                                    contentItem: Item {
                                        Image {
                                            id: png; width: 23; height: 23; anchors.centerIn: parent
                                            source: Qt.resolvedUrl("assets/chat-emoji/"+Emoji.art(tile.modelData[0]))
                                            fillMode: Image.PreserveAspectFit
                                        }
                                        Text {
                                            anchors.centerIn: parent; visible: png.status!==Image.Ready
                                            text: tile.modelData[0]; font.pixelSize: 19; color: view.theme[14]
                                        }
                                    }
                                    WitherHint { visible: tile.hovered; text: tile.title; theme: view.theme }
                                    onClicked: view.choose(modelData[0])
                                }
                            }
                        }
                    }
                }
            }
        }
        Text {
            visible: Qt.platform.os==="windows"
            Layout.fillWidth: true; wrapMode: Text.Wrap
            text: view.english ? "More emoji: Win + . in the message field" : "Больше эмодзи: Win + . в поле сообщения"
            font.pixelSize: 10; color: view.theme[15]
        }
    }
}
