import QtQuick
import QtQuick.Controls.Basic

ToolTip {
    id: tip
    property var theme: parent?.Window.window?.theme
    delay: 500
    timeout: 5000
    padding: 9
    margins: 7
    implicitWidth: Math.min(290, hintText.implicitWidth + leftPadding + rightPadding)
    enabled: false
    background: Rectangle {
        radius: 8
        color: tip.theme?.[3] ?? "#211D2A"
        border.color: tip.theme?.[6] ?? "#645078"
    }
    contentItem: Text {
        id: hintText
        text: tip.text; textFormat: Text.PlainText
        color: tip.theme?.[14] ?? "#F7F0FF"
        font.pixelSize: 12
        wrapMode: Text.Wrap
    }
    enter: Transition {
        enabled: !!tip.parent?.Window.window?.interfaceMotion
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 125; easing.type: Easing.OutSine }
    }
}
