import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ComboBox {
    id: box
    required property var theme
    property int menuMinimumWidth: 201
    implicitHeight: 32
    leftPadding: 9; rightPadding: 27
    font.pixelSize: 13
    hoverEnabled: true
    readonly property bool hot: hovered || activeFocus || popup.visible
    indicator: LibraryGlyph {
        name: box.popup.visible ? "Chevron" : "ChevronDown"
        rotation: box.popup.visible ? -90 : 0
        width: 14; height: 14; x: box.width-22; anchors.verticalCenter: parent.verticalCenter
        ink: box.theme[15]
    }
    contentItem: Text {
        text: box.displayText; font: box.font; color: box.theme[14]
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
        required property var modelData
        width: ListView.view ? ListView.view.width : box.width
        height: 36
        hoverEnabled: true
        highlighted: box.highlightedIndex === index
        leftPadding: 9; rightPadding: 8; topPadding: 0; bottomPadding: 0
        contentItem: Text {
            text: typeof option.modelData==="string" ? option.modelData : option.modelData?.[box.textRole] ?? ""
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
        y: box.height-1; margins: 6; padding: 5
        width: Math.max(box.width, box.menuMinimumWidth)
        implicitHeight: padding*2+Math.min(216,36*box.count)
        background: Rectangle {
            radius: 12; color: box.theme[3]; border.color: box.theme[6]
        }
        contentItem: ListView {
            clip: true; model: menu.visible ? box.delegateModel : null
            currentIndex: box.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            preferredHighlightBegin: 0; preferredHighlightEnd: height
            highlightRangeMode: ListView.ApplyRange
            highlightMoveDuration: 0
            ScrollIndicator.vertical: ScrollIndicator {}
        }
    }
}
