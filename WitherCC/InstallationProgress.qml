import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "LibraryArtwork.js" as Wpf

Popup {
    id: pane
    objectName: "installationProgressPane"
    required property var theme
    required property Item launcher
    required property Item anchorButton
    required property bool motion
    required property bool english
    required property var rows
    readonly property int rowCount: rows.count
    // Popup.Item positions x/y relative to its visual parent. Keeping the badge
    // as that parent makes vertical placement follow the footer on every layout.
    parent: anchorButton
    popupType: Popup.Item
    width: Math.min(374, Math.max(220, launcher.width - 24))
    padding: 14
    x: Math.max(12 - anchorButton.x, anchorButton.width - width)
    y: -height - 7
    focus: false
    closePolicy: Popup.NoAutoClose

    function updateHover() {
        if (anchorButton.containsMouse) {
            dismiss.stop()
            if (!visible) reveal.restart()
        } else {
            reveal.stop()
            if (visible && !surfaceHover.hovered) dismiss.restart()
        }
    }
    Timer {
        id: reveal; interval: 380
        onTriggered: if (pane.anchorButton.containsMouse && pane.launcher.visible) pane.open()
    }
    Timer {
        id: dismiss; interval: 180
        onTriggered: if (!pane.anchorButton.containsMouse && !surfaceHover.hovered) pane.close()
    }
    Connections {
        target: pane.launcher.Window.window
        function onActiveChanged() {
            if (!pane.launcher.Window.window.active) {
                reveal.stop()
                dismiss.stop()
                pane.close()
            }
        }
    }
    transformOrigin: Item.BottomRight

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: pane.motion ? 165 : 0; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: .955; to: 1; duration: pane.motion ? 195 : 0; easing.type: Easing.OutCubic }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; to: 0; duration: pane.motion ? 105 : 0; easing.type: Easing.InQuad }
            NumberAnimation { property: "scale"; to: .98; duration: pane.motion ? 105 : 0; easing.type: Easing.InQuad }
        }
    }
    background: Rectangle {
        color: pane.theme[10]; radius: 15
        border.color: Wpf.softRim(pane.theme[10],pane.theme[6],.78)
    }
    contentItem: ColumnLayout {
        objectName: "installationProgressSurface"
        spacing: 10
        HoverHandler {
            id: surfaceHover
            onHoveredChanged: pane.updateHover()
        }
        Label {
            text: pane.english ? "Installation progress" : "Ход установок"
            color: pane.theme[14]; font.pixelSize: 14; font.weight: Font.ExtraBold
            Layout.fillWidth: true
        }
        Label {
            visible: pane.rowCount === 0
            text: pane.english ? "There are no active installations." : "Сейчас установок нет."
            color: pane.theme[15]
            Layout.fillWidth: true; wrapMode: Text.Wrap
        }
        ListView {
            id: list
            objectName: "installationProgressList"
            visible: pane.rowCount > 0
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(Math.max(72, contentHeight), Math.max(72, Math.min(320, pane.launcher.height - 180)))
            clip: true
            spacing: 7
            model: pane.rows
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            delegate: Rectangle {
                id: card
                required property string title
                required property string phase
                required property real fraction
                required property bool active
                readonly property bool measured: fraction >= 0
                objectName: "installationProgressRow"
                width: list.width - (list.contentHeight > list.height + 1 ? 12 : 0)
                implicitHeight: rowBody.implicitHeight + 20
                color: pane.theme[11]; radius: 10
                border.color: Wpf.softRim(pane.theme[11],pane.theme[5],.41)
                ColumnLayout {
                    id: rowBody
                    anchors.fill: parent; anchors.margins: 10; spacing: 5
                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: card.title
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: pane.theme[14]; font.pixelSize: 12; font.weight: Font.DemiBold
                        }
                        Label {
                            objectName: "installationProgressPercent"
                            visible: card.measured
                            text: card.measured ? Math.floor(card.fraction * 100) + "%" : ""
                            color: pane.theme[14]; font.pixelSize: 12; font.weight: Font.Bold
                            Layout.alignment: Qt.AlignTop
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: card.phase
                        textFormat: Text.PlainText; wrapMode: Text.Wrap
                        color: pane.theme[15]; font.pixelSize: 11
                    }
                    Rectangle {
                        id: track
                        Layout.fillWidth: true; Layout.preferredHeight: 6
                        color: pane.theme[12]; radius: height / 2; clip: true
                        Rectangle {
                            id: fill
                            height: track.height; radius: height / 2
                            width: card.measured ? track.width * card.fraction :
                                   card.active && pane.motion ? Math.max(16,track.width * .27) : 0
                            x: 0
                            color: pane.theme[16]
                            Behavior on width {
                                enabled: pane.motion && card.measured
                                NumberAnimation { duration: 190; easing.type: Easing.OutCubic }
                            }
                            NumberAnimation on x {
                                running: pane.visible && pane.motion && card.active && !card.measured
                                loops: Animation.Infinite
                                from: -track.width * .27
                                to: track.width
                                duration: 1150
                                easing.type: Easing.InOutSine
                                onStopped: fill.x = 0
                            }
                        }
                    }
                    Accessible.role: Accessible.ProgressBar
                    Accessible.name: card.title
                    Accessible.description: card.phase + (card.measured ? " " + Math.floor(card.fraction * 100) + "%" : "")
                }
            }
        }
    }
}
