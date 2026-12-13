import QtQuick
import "ChatEmoji.js" as Emoji

Text {
    id: view
    required property string message
    readonly property var decoratedText: Emoji.decorated(message,Qt.resolvedUrl("assets/chat-emoji/").toString())
    text: decoratedText===null ? message : decoratedText
    textFormat: decoratedText===null ? Text.PlainText : Text.StyledText
    Accessible.name: message
    wrapMode: Text.Wrap
    font.pixelSize: 13
}
