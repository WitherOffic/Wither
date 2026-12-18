import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "LibraryArtwork.js" as Wpf

// Shared form chrome: WPF FormDialog's emblem, heading, insets, rim and dismiss button.
Dialog {
    id: form
    required property var theme
    property string emblem: "Settings"
    property bool wrapHeading: false
    property string closeCaption: "Закрыть"
    property bool dismissEnabled: true
    property color surfaceColor: Wpf.tone(theme,"#292235")
    property bool motion: parent && parent.Window.window ? !!parent.Window.window.interfaceMotion : false
    width: Math.min(510, parent ? Math.max(0, parent.width - 26) : 510)
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    padding: 19
    topPadding: 8
    spacing: 8
    palette.window: form.surfaceColor
    palette.windowText: theme[14]
    palette.text: theme[14]
    palette.buttonText: theme[14]
    palette.highlight: theme[16]
    palette.highlightedText: theme[17]
    background: Rectangle {
        objectName: "witherDialogSurface"
        radius: 18
        color: form.surfaceColor
        border.color: Wpf.softRim(form.surfaceColor, form.theme[6], .71)
    }
    header: Item {
        implicitHeight: form.wrapHeading ? Math.max(103, heading.y + heading.height + 5) : 103
        Rectangle {
            x: 19; y: 16; width: 41; height: 41; radius: 10
            color: form.theme[13]; border.color: Wpf.softRim(form.theme[13], form.theme[6], .72)
            LibraryGlyph { anchors.centerIn: parent; width: 19; height: 19; name: form.emblem; ink: form.theme[16] }
        }
        WButton {
            anchors.right: parent.right; anchors.rightMargin: 30; y: 10
            width: 36; height: 32; padding: 0
            theme: form.theme; flatRail: true
            contentItem: Item { LibraryGlyph { anchors.centerIn: parent; name: "Close"; ink: form.theme[15] } }
            enabled: form.dismissEnabled
            Accessible.name: form.closeCaption
            WitherHint { visible: parent.hovered; text: form.closeCaption }
            onClicked: form.reject()
        }
        Label {
            id: heading
            objectName: "witherDialogHeading"
            x: 19; y: 69; width: Math.max(1,parent.width - 38); height: form.wrapHeading ? Math.max(33,implicitHeight) : 33
            text: form.title; textFormat: Text.PlainText
            color: form.theme[14]; font.pixelSize: 22; font.weight: Font.Bold
            wrapMode: form.wrapHeading ? Text.Wrap : Text.NoWrap
            elide: form.wrapHeading ? Text.ElideNone : Text.ElideRight; verticalAlignment: Text.AlignVCenter
            Accessible.role: Accessible.Heading
        }
    }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: .94; to: 1; duration: form.motion ? 200 : 0; easing.type: Easing.OutQuad }
        NumberAnimation { property: "scale"; from: .99; to: 1; duration: form.motion ? 200 : 0; easing.type: Easing.OutQuad }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; to: 0; duration: form.motion ? 125 : 0; easing.type: Easing.InQuad }
        NumberAnimation { property: "scale"; to: .992; duration: form.motion ? 125 : 0; easing.type: Easing.InQuad }
    }
}
