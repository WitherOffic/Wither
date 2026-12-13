import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "WorkshopCatalog.js" as Cosmetics

Rectangle {
    id: card
    objectName: "NicknameMiniProfile"
    required property var theme
    property var preview: null
    property var found: null
    property var roster: null
    property bool requestCard: false
    property real extraHeight: 0
    readonly property string nickname: preview?.nick || found?.nick || ""
    readonly property string played: preview?.total || roster?.total || ""
    readonly property string state: roster?.status==="playing" ? "Играет" :
                                   roster?.status==="online" ? "В сети" :
                                   roster?.status==="offline" ? "Не в сети" : "Статус скрыт"
    readonly property string nicknameRelation: found?.relationship==="friend" ? "У тебя в друзьях" :
                                               found?.relationship==="pending" ? "Заявка уже есть" : ""
    readonly property bool active: roster?.status==="online" || roster?.status==="playing"
    readonly property string backgroundArt: art("background",2)
    readonly property string frameArt: art("frame",1)
    function art(kind: string, slot: int): string {
        const id=preview?.cosmetics?.[kind]
        return id ? (Cosmetics.items.find(item => item.id===id && item.slot===slot)?.art || "") : ""
    }
    implicitHeight: Math.max(100,body.implicitHeight+(requestCard ? 26 : 24)+extraHeight)
    radius: 11; border.color: requestCard ? theme[7] : theme[5]; color: theme[3]; clip: true
    Image {
        anchors.fill: parent; asynchronous: true; fillMode: Image.PreserveAspectCrop
        source: card.backgroundArt; visible: status===Image.Ready
    }
    Rectangle {
        anchors.fill: parent; visible: card.backgroundArt!==""
        gradient: Gradient { orientation: Gradient.Horizontal
            GradientStop { position: 0; color: card.theme[3] }
            GradientStop { position: 0.39; color: Qt.alpha(card.theme[3],.95) }
            GradientStop { position: 1; color: Qt.alpha(card.theme[3],.08) }
        }
    }
    Canvas {
        anchors.fill: parent
        visible: card.backgroundArt!==""
        property color surrounding: card.theme[8]
        onSurroundingChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onVisibleChanged: if (visible) requestPaint()
        onPaint: {
            const ctx=getContext("2d"); const r=card.radius
            ctx.reset(); ctx.clearRect(0,0,width,height); ctx.fillStyle=surrounding
            function corner(x,y,sx,sy) {
                ctx.save(); ctx.translate(x,y); ctx.scale(sx,sy)
                ctx.beginPath(); ctx.moveTo(0,0); ctx.lineTo(r,0); ctx.quadraticCurveTo(0,0,0,r)
                ctx.closePath(); ctx.fill(); ctx.restore()
            }
            corner(0,0,1,1); corner(width,0,-1,1); corner(0,height,1,-1); corner(width,height,-1,-1)
        }
    }
    Rectangle { anchors.fill: parent; radius: card.radius; color: "transparent"; border.color: card.border.color }
    ColumnLayout {
        id: body
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        anchors.margins: card.requestCard ? 13 : 12; spacing: card.requestCard ? 8 : 7
        Label {
            text: card.requestCard ? "Хочет добавить тебя" : card.preview?.publicOnly ? "Публичный профиль" : "Результат поиска"
            Layout.preferredHeight: card.requestCard ? 14 : implicitHeight
            font.pixelSize: 11; font.weight: Font.DemiBold; color: card.theme[14]
        }
        RowLayout {
            Layout.fillWidth: true; spacing: card.requestCard ? 10 : 9
            Layout.minimumHeight: card.requestCard ? 54 : 48
            PlayerPortrait {
                objectName: "NicknameMiniAvatar"
                Layout.preferredWidth: 48; Layout.preferredHeight: 48
                portrait: card.preview?.portrait || ""; frameArt: card.frameArt
            }
            ColumnLayout {
                Layout.fillWidth: true; spacing: 4
                RowLayout {
                    Layout.fillWidth: true; spacing: 6
                    Label {
                        objectName: "NicknameMiniName"
                        text: card.nickname; textFormat: Text.PlainText
                        font.pixelSize: 17; font.bold: true; color: card.theme[14]
                        Layout.maximumWidth: Math.max(110, parent.width-28)
                        elide: Text.ElideRight
                    }
                    RankBadge {
                        objectName: "NicknameMiniRank"
                        visible: !!card.preview?.level; level: card.preview?.level || 1
                        Layout.preferredWidth: 19; Layout.preferredHeight: 19
                    }
                    Label {
                        visible: !card.preview?.level
                        text: "Уровень скрыт"; font.pixelSize: 11; color: card.requestCard ? card.theme[14] : card.theme[15]
                    }
                    Item { Layout.fillWidth: true }
                }
                Flow {
                    Layout.fillWidth: true; spacing: 4
                    Repeater {
                        model: [
                            {key:"Status",text:card.state,positive:card.active},
                            {key:"Hours",text:card.played ? "Наиграно: "+card.played : "Часы скрыты"},
                            {key:"Joined",text:card.preview?.last || ""},
                            {key:"Relationship",text:card.nicknameRelation}
                        ].filter(chip => !!chip.text)
                        Label {
                            required property var modelData
                            objectName: "NicknameMini"+modelData.key
                            text: modelData.text; textFormat: Text.PlainText
                            font.pixelSize: 11; color: modelData.positive ? card.theme[16] : card.theme[14]
                            leftPadding: 6; rightPadding: 6; topPadding: 3; bottomPadding: 3
                            height: card.requestCard ? Math.max(23,implicitHeight) : implicitHeight
                            verticalAlignment: Text.AlignVCenter
                            background: Rectangle { radius: 7; color: card.theme[3]; border.color: card.border.color }
                        }
                    }
                }
            }
        }
    }
}

