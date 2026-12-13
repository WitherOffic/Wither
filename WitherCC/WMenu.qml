import QtQuick
import QtQuick.Controls.Basic
import "LibraryArtwork.js" as Wpf

Menu {
    id: menu
    required property var theme
    readonly property bool motion: !!menu.parent?.Window.window?.interfaceMotion
    // Keep Qt's keyboard routing, indicators and disabled actions. Basic's default
    // highlighted and pressed menu rows use palette.light and palette.midlight.
    popupType: Popup.Item
    padding: 5
    palette.window: theme[10]
    palette.base: theme[10]
    palette.button: theme[10]
    palette.windowText: theme[14]
    palette.text: theme[14]
    palette.buttonText: theme[14]
    palette.disabled.windowText: theme[15]
    palette.light: theme[12]
    palette.midlight: theme[13]
    palette.dark: theme[6]
    palette.highlight: theme[16]
    palette.highlightedText: theme[17]
    enter: Transition {
        NumberAnimation { property: "opacity"; from: .92; to: 1; duration: menu.motion ? 120 : 0; easing.type: Easing.OutQuad }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; to: 0; duration: menu.motion ? 85 : 0; easing.type: Easing.InQuad }
    }
    background: Rectangle {
        objectName: "witherMenuSurface"
        implicitWidth: 200
        implicitHeight: 40
        radius: 9
        color: menu.theme[10]
        border.color: Wpf.softRim(menu.theme[10], menu.theme[6], .7)
    }
}
