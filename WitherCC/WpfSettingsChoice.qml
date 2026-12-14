import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ComboBox {
    id: box
    required property var theme
    property int menuMinimumWidth: 201
    readonly property var windowOverlay: Overlay.overlay
    implicitHeight: 32
    leftPadding: 9; rightPadding: 27
    font.pixelSize: 13
    hoverEnabled: true
    readonly property bool hot: hovered || activeFocus || popup.visible
    indicator: LibraryGlyph {
        name: "ChevronDown"
        rotation: box.popup.visible ? 180 : 0
        width: 14; height: 14; x: box.width-22; anchors.verticalCenter: parent.verticalCenter
        ink: box.theme[15]
    }
    contentItem: Text {
        text: box.displayText; textFormat: Text.PlainText; font: box.font; color: box.theme[14]
        opacity: box.enabled ? 1 : .55
        verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
    }
    background: Rectangle {
        radius: 9; color: box.theme[4]
        border.color: box.hot ? box.theme[16] : box.theme[5]
        opacity: box.enabled ? 1 : .60
    }
    delegate: ItemDelegate {
        id: option
        required property int index
        width: ListView.view ? ListView.view.width : box.width
        height: 36
        hoverEnabled: true
        highlighted: box.highlightedIndex === index
        text: box.textAt(index); Accessible.name: text
        leftPadding: 9; rightPadding: 8; topPadding: 0; bottomPadding: 0
        contentItem: Text {
            text: option.text; textFormat: Text.PlainText
            font: box.font; color: box.theme[14]
            verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
        }
        background: Rectangle {
            radius: 7
            color: option.highlighted || option.hovered ? box.theme[12] :
                box.currentIndex===option.index ? box.theme[13] : "transparent"
            border.color: box.currentIndex===option.index ? box.theme[7] : "transparent"
        }
    }
    popup: Popup {
        id: menu; objectName: "wpfSettingsChoicePopup"
        popupType: Popup.Item
        readonly property real gap: 4
        readonly property real safeEdge: 6
        property point mappedAnchor: Qt.point(0, 0)
        readonly property real roomBelow: box.windowOverlay ? box.windowOverlay.height - safeEdge - mappedAnchor.y - box.height - gap : 226
        readonly property real roomAbove: box.windowOverlay ? mappedAnchor.y - safeEdge - gap : 0
        readonly property real desiredHeight: topPadding + bottomPadding + Math.min(216, 36 * box.count)
        readonly property bool openAbove: roomBelow < desiredHeight && roomAbove > roomBelow

        margins: safeEdge; padding: 5
        x: box.windowOverlay ? Math.max(safeEdge, Math.min(mappedAnchor.x, box.windowOverlay.width - safeEdge - width)) - mappedAnchor.x : 0
        y: openAbove ? -height-gap : box.height+gap
        width: Math.min(Math.max(box.width, box.menuMinimumWidth),
                        box.windowOverlay ? Math.max(1, box.windowOverlay.width - 2*safeEdge) : 640)
        implicitHeight: Math.min(desiredHeight, Math.max(topPadding+bottomPadding, openAbove ? roomAbove : roomBelow))
        onAboutToShow: mappedAnchor = box.windowOverlay ? box.mapToItem(box.windowOverlay, 0, 0) : Qt.point(0, 0)
        onOpened: if (box.currentIndex >= 0) menuList.positionViewAtIndex(box.currentIndex, ListView.Contain)
        background: Rectangle {
            radius: 12; color: box.theme[3]; border.color: box.theme[6]
        }
        contentItem: ListView {
            id: menuList; objectName: "witherChoiceRows"
            clip: true; model: menu.visible ? box.delegateModel : null
            currentIndex: box.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            preferredHighlightBegin: 0; preferredHighlightEnd: height
            highlightRangeMode: ListView.ApplyRange
            highlightMoveDuration: 0
            ScrollIndicator.vertical: ScrollIndicator {
                contentItem: Rectangle {
                    implicitWidth: 3; implicitHeight: 18; radius: 2
                    color: box.theme[15]; opacity: parent.active ? .75 : 0
                }
            }
        }
    }
}
