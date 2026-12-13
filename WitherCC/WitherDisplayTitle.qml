import QtQuick
import QtQuick.Controls

Label {
    font.family: WitherDisplayFont.status === FontLoader.Ready ? WitherDisplayFont.name : Qt.application.font.family
    font.weight: Font.ExtraBold
    font.variableAxes: WitherDisplayFont.status === FontLoader.Ready ? ({ "wght": 800 }) : ({})
    textFormat: Text.PlainText
    wrapMode: Text.Wrap
}
