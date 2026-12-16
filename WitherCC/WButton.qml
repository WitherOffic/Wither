import QtQuick
import QtQuick.Controls.Basic
import "LibraryArtwork.js" as Wpf
Button {
    id: b
    required property var theme
    property bool highlightedAction: false
    property bool wrapCaption: false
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
    implicitHeight: b.wrapCaption && b.wpfGlyph === "" ? Math.max(34, contentItem.implicitHeight + topPadding + bottomPadding) : 34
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
            textFormat: Text.PlainText
            text: b.text
            font: b.font
            color: b.labelInk
            opacity: b.enabled ? 1 : .65
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: b.leadingText ? Text.AlignLeft : Text.AlignHCenter
            objectName: "witherPlainButtonCaption"
            wrapMode: b.wrapCaption ? Text.Wrap : Text.NoWrap
            elide: b.wrapCaption ? Text.ElideNone : Text.ElideRight
        }
    }
    Component {
        id: illustrated
        Item {
            id: decorated
            readonly property int iconSize: 15
            readonly property int gap: b.text.length ? 6 : 0
            implicitWidth: iconSize + gap + (b.text.length ? caption.implicitWidth : 0)
            implicitHeight: Math.max(iconSize, caption.implicitHeight)
            opacity: b.enabled ? 1 : .65

            Item {
                id: group
                width: b.leadingText ? decorated.width : Math.min(decorated.width, decorated.implicitWidth)
                height: decorated.height
                x: b.leadingText ? 0 : (decorated.width - width) / 2

                LibraryGlyph {
                    objectName: "witherButtonGlyph"
                    id: glyph
                    name: b.wpfGlyph
                    x: 0
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(decorated.iconSize, group.width)
                    height: Math.min(decorated.iconSize, group.height)
                    ink: b.labelInk
                }
                Text {
                    objectName: "witherButtonCaption"
                    id: caption
                    x: Math.min(group.width, glyph.width + decorated.gap)
                    width: Math.max(0, group.width - x)
                    height: group.height
                    visible: b.text.length > 0 && width > 0
                    text: b.text
                    textFormat: Text.PlainText
                    font: b.font
                    color: b.labelInk
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }
}