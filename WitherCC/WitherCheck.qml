import QtQuick
import QtQuick.Controls.Basic

CheckBox {
    id: control
    required property var theme
    property int markSize: 18

    hoverEnabled: true
    padding: 3
    spacing: 8

    indicator: Rectangle {
        objectName: "witherCheckMark"
        implicitWidth: control.markSize
        implicitHeight: control.markSize
        x: control.mirrored ? control.width - control.rightPadding - width : control.leftPadding
        y: Math.round((control.height - height) / 2)
        radius: 5
        color: control.checkState !== Qt.Unchecked ? control.theme[16] :
               control.down ? control.theme[13] : control.hovered && control.enabled ? control.theme[12] : control.theme[4]
        border.color: control.activeFocus || control.hovered && control.enabled ? control.theme[16] : control.theme[6]
        opacity: control.enabled ? 1 : .53

        Text {
            anchors.centerIn: parent
            visible: control.checkState !== Qt.Unchecked
            text: control.checkState === Qt.PartiallyChecked ? "−" : "✓"
            color: control.theme[17]
            font.bold: true
            font.pixelSize: 13
        }
    }

    contentItem: Label {
        text: control.text
        font: control.font
        textFormat: Text.PlainText
        color: control.enabled ? control.theme[14] : control.theme[15]
        leftPadding: !control.mirrored && !!text ? control.markSize + control.spacing : 0
        rightPadding: control.mirrored && !!text ? control.markSize + control.spacing : 0
        wrapMode: Text.WordWrap
        verticalAlignment: Text.AlignVCenter
    }
}
