import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "LibraryArtwork.js" as Wpf
Button {
    id: b
    required property var theme
    property bool highlightedAction: false
    property string wpfGlyph: ""
    property bool softDanger: false
    readonly property color labelInk: softDanger ? (Qt.colorEqual(theme[16],"#00695E") ? "#8b2735" : "#f6bec3") :
        dangerAction ? "#341927" : gamePrimaryStyle ? Wpf.tone(theme,"#251732") : highlightedAction ? theme[17] : theme[14]
    property bool dangerAction: false
    property bool selected: false
    property bool leadingText: false
    property bool flatRail: false
    property bool gameStyle: false
    // Opt in for WPF GamePrimary controls with a uniform disabled treatment.
    property bool gamePrimaryStyle: false
    implicitHeight: 34
    leftPadding: 13
    rightPadding: 13
    hoverEnabled: true
    readonly property bool animateControl: visible && !!b.Window.window?.interfaceMotion
    background: Rectangle {
        readonly property color restingColor: b.softDanger ? Qt.tint(b.theme[11],b.hovered ? "#44DB697C" : "#28D75A71") : b.dangerAction ? (b.hovered ? "#ffb9cf" : "#f1a4bb") : b.gamePrimaryStyle ? Wpf.tone(b.theme,"#d8b8ff") : b.highlightedAction ? b.theme[16] :
               b.selected ? b.theme[13] : b.hovered && b.enabled ? b.theme[12] : b.flatRail ? "transparent" :
               b.gameStyle ? Wpf.tone(b.theme,"#2B2537") : b.theme[3]
        radius: b.gameStyle ? 10 : 8
        color: b.down && b.enabled ? Qt.tint(Qt.colorEqual(restingColor,"transparent") ? b.theme[12] : restingColor,
                  Qt.alpha(b.highlightedAction || b.dangerAction ? b.theme[17] : b.theme[16], .18)) : restingColor
        border.color: b.activeFocus ? b.theme[16] : b.flatRail ? (b.selected ? Wpf.softRim(b.theme[13],b.theme[6],.69) : "transparent") :
                      b.gamePrimaryStyle ? restingColor : b.gameStyle ? Wpf.tone(b.theme,"#50445E") : Wpf.softRim(b.theme[3],b.theme[5],.72)
        opacity: b.enabled ? 1 : b.gamePrimaryStyle ? 0.42 : 0.6
        Behavior on color { enabled: b.animateControl && b.enabled; ColorAnimation { duration: b.down ? 95 : 145; easing.type: Easing.OutQuad } }
    }
    contentItem: Loader {
        sourceComponent: b.wpfGlyph === "" ? plain : illustrated
    }
    Component {
        id: plain
        Text {
            text: b.text
            font: b.font
            color: b.labelInk
            opacity: b.enabled ? 1 : .65
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: b.leadingText ? Text.AlignLeft : Text.AlignHCenter
            elide: Text.ElideRight
        }
    }
    Component {
        id: illustrated
        RowLayout {
            spacing: 6
            opacity: b.enabled ? 1 : .65
            Item { Layout.fillWidth: true; visible: !b.leadingText }
            LibraryGlyph { name: b.wpfGlyph; implicitWidth: 15; implicitHeight: 15; ink: b.labelInk }
            Text {
                visible: b.text !== ""
                Layout.fillWidth: b.leadingText
                text: b.text; textFormat: Text.PlainText
                font: b.font; color: b.labelInk; elide: Text.ElideRight
            }
            Item { Layout.fillWidth: true; visible: !b.leadingText }
        }
    }
}
