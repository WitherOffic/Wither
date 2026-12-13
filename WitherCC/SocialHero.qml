import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: hero
    required property var theme
    required property url artwork
    required property string heading

    property string eyebrow: "ИГРА / ПРОФИЛЬ"
    property string subtitle
    property string player: "Игрок · пример"
    property string status: "Наиграно 0 ч  ·  Уровень 1"
    property bool showRank: true
    property int rankLevel: 1
    property url face: ""
    property url frame: ""
    property bool founderFrame: false
    property bool creator: false
    property bool founderName: false
    readonly property bool founderArt: artwork.toString().endsWith("/founders-horizon-background.jpg")
    property int portraitSize: 48
    property bool detailedChrome: true
    Layout.fillWidth: true
    implicitHeight: 206
    radius: detailedChrome ? 12 : 13
    color: theme[3]
    border.color: theme[7]
    Image {
        anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom
        anchors.margins: hero.detailedChrome ? 0 : 1
        width: hero.founderArt ? Math.min(parent.width, height*2.5) : parent.width-(hero.detailedChrome ? 0 : 2)
        source: hero.artwork; fillMode: Image.PreserveAspectCrop; sourceSize.width: 1280; asynchronous: true; clip: true
        Rectangle {
            visible: hero.founderArt; anchors.fill: parent
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: hero.theme[3] }
                GradientStop { position: .22; color: Qt.alpha(hero.theme[3],.812) }
                GradientStop { position: .46; color: Qt.alpha(hero.theme[3],.333) }
                GradientStop { position: .72; color: Qt.alpha(hero.theme[3],0) }
                GradientStop { position: 1; color: Qt.alpha(hero.theme[3],0) }
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: parent.radius
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: "#d916121c" }
            GradientStop { position: .45; color: "#8c16121c" }
            GradientStop { position: 1; color: "#1616121c" }
        }
    }
    Rectangle {
        anchors.fill: parent; radius: parent.radius
        gradient: Gradient {
            GradientStop { position: 0; color: "#1116121c" }
            GradientStop { position: .57; color: "#3616121c" }
            GradientStop { position: 1; color: "#d016121c" }
        }
    }
    Canvas {
        anchors.fill: parent
        visible: hero.detailedChrome
        property color surround: hero.theme[0]
        onSurroundChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const c=getContext("2d"), r=hero.radius
            c.reset(); c.clearRect(0,0,width,height); c.fillStyle=surround
            function corner(x,y,sx,sy) {
                c.save(); c.translate(x,y); c.scale(sx,sy)
                c.beginPath(); c.moveTo(0,0); c.lineTo(r,0); c.quadraticCurveTo(0,0,0,r)
                c.closePath(); c.fill(); c.restore()
            }
            corner(0,0,1,1); corner(width,0,-1,1); corner(0,height,1,-1); corner(width,height,-1,-1)
        }
    }
    ColumnLayout {
        id: heroHeading
        transform: HeadingShift { watched: heroHeading }
        anchors.fill: parent
        anchors.margins: 21; anchors.topMargin: 18; anchors.bottomMargin: 17
        spacing: 5
        Label { text: hero.eyebrow; color: "#e7ddef"; font.pixelSize: 10; font.letterSpacing: 1.2; font.bold: true }
        Label { text: hero.heading; color: "#fbf7ff"; font.pixelSize: 34; font.letterSpacing: -2.1; font.weight: Font.Bold; Layout.fillWidth: true; elide: Text.ElideRight
            Layout.topMargin: 3; Layout.bottomMargin: 4 }
        Label { text: hero.subtitle; color: "#e7ddef"; font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.WordWrap }
        Item { Layout.fillHeight: true }
        RowLayout {
            spacing: 10
            Rectangle {
                Layout.preferredWidth: hero.portraitSize
                Layout.preferredHeight: hero.portraitSize
                color: hero.theme[13]
                border.color: hero.theme[5]
                radius: 8
                PlayerPortrait {
                    anchors.fill: parent
                    visible: hero.face.toString()!=="" || hero.frame.toString()!=="" || hero.founderFrame
                    portrait: hero.face; frameArt: hero.frame
                    RankBadge { logicalEdge: hero.portraitSize; anchors.fill: parent; level: 1; creatorFrame: true; visible: hero.founderFrame }
                }
                // PlayerHead.CreatePlaceholder in the reference launcher.
                Canvas {
                    visible: hero.face.toString()==="" && hero.frame.toString()==="" && !hero.founderFrame
                    anchors.fill: parent; anchors.margins: 4
                    onPaint: {
                        const ctx=getContext("2d")
                        const rows=["00111100","01222210","12222221","12222221","12422421","12222221","01333310","00111100"]
                        const palette=["#223930","#365b49","#a3bb9d","#608068","#1f3334"]
                        for(let y=0;y<8;++y) for(let x=0;x<8;++x) {
                            ctx.fillStyle=palette[Number(rows[y][x])]
                            const l=Math.round(x*width/8), t=Math.round(y*height/8)
                            if (hero.detailedChrome) ctx.fillRect(l,t,Math.round((x+1)*width/8)-l,Math.round((y+1)*height/8)-t)
                            else ctx.fillRect(x*width/8,y*height/8,width/8,height/8)
                        }
                    }
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                RowLayout {
                    spacing: 6
                    Label { text: hero.player; textFormat: Text.PlainText; color: hero.founderName ? "#FFCF85" : "#fbf7ff"; font.weight: Font.Bold; font.pixelSize: 19; elide: Text.ElideRight }
                    RankBadge { visible: hero.showRank; level: hero.rankLevel; Layout.preferredWidth: 26.4; Layout.preferredHeight: 26.4 }
                    RankBadge { visible: hero.creator; creator: true; level: 1; Layout.preferredWidth: 24; Layout.preferredHeight: 24 }
                }
                Label { text: hero.status; color: "#e7ddef"; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight }
            }
        }
    }
}
