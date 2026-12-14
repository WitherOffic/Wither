import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "LibraryArtwork.js" as Wpf

Item {
    id: card
    required property var theme
    required property string title
    required property string minecraft
    required property string loader
    required property string loaderVersion
    required property string provider
    required property string cover
    required property bool prepared
    required property double playedSeconds
    required property bool selected
    property bool winter: false
    property bool checkLocal: false
    property bool installLocal: false
    property bool clientBlocked: false
    property bool playLocal: false
    property bool gameRunning: false
    required property bool motion
    required property int jobStage
    required property int jobProgress
    required property string jobText
    required property string jobBadge
    signal prepare()
    signal cancelJob()
    signal choose()
    signal settings()
    signal action(string title, string kind)
    signal packAction(string kind)
    signal openMenu(Item anchor)
    objectName: "libraryCard"
    readonly property string source: provider.toLowerCase() === "modrinth" ? "Modrinth" :
                                     provider.toLowerCase() === "curseforge" ? "CurseForge" : ""
    readonly property string runtimeMetadata: [minecraft, [loader, loaderVersion].filter(s => s.length).join(" ")].filter(s => s.length).join(" \u00b7 ")
    ItemDelegate {
        id: tile
        anchors.fill: parent
        padding: 0
        hoverEnabled: true
        text: card.title
        Accessible.description: card.runtimeMetadata
        onClicked: card.choose()
        onPressAndHold: { if (card.jobStage === 0 && !card.gameRunning) card.openMenu(tile) }
        readonly property bool animateCard: card.motion && visible && !!tile.Window.window?.interfaceMotion
        background: Rectangle {
            Behavior on color { enabled: tile.animateCard; ColorAnimation { duration: 145; easing.type: Easing.OutQuad } }
            Behavior on border.color { enabled: tile.animateCard; ColorAnimation { duration: 145; easing.type: Easing.OutQuad } }
            radius: 12; color: card.selected ? Wpf.tone(card.theme,"#30253d") : tile.hovered ? card.theme[12] : card.theme[3]
            border.color: tile.activeFocus || card.selected ? card.theme[16] : card.theme[5]
        }
        contentItem: ColumnLayout {
            spacing: 0
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: footer.stacked ? 66 : 82
                color: card.theme[11]
                radius: 11; topLeftRadius: 11; topRightRadius: 11; bottomLeftRadius: 0; bottomRightRadius: 0
                clip: true
                Image {
                    // Same focal point as LibraryCoverCrop.Convert in WPF.
                    width: Math.max(parent.width,parent.height*implicitWidth/Math.max(1,implicitHeight))
                    height: Math.max(parent.height,parent.width*implicitHeight/Math.max(1,implicitWidth))
                    x: (parent.width-width)*.72; y: (parent.height-height)*.54
                    // Both WPF client cover paths use the original panorama, even in winter.
                    source: card.cover ? "assets/server/covers/" + card.cover + "/summer/sunset.jpg" : "assets/java.jpg"; asynchronous: true; sourceSize.width: 480
                    fillMode: Image.Stretch
                    scale: tile.hovered && tile.animateCard ? 1.045 : 1
                    Behavior on scale { enabled: tile.animateCard; NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
                }
                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient { GradientStop { position: .59; color: "transparent" } GradientStop { position: .78; color: Qt.alpha(card.selected ? Wpf.tone(card.theme,"#30253d") : card.theme[3],.15) } GradientStop { position: 1; color: card.selected ? card.theme[11] : card.theme[3] } }
                }
                WinterTrim { visible: card.winter; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.leftMargin: 4; anchors.rightMargin: 4; height: 9 }
                Rectangle {
                    visible: !!card.source
                    anchors.left: parent.left; anchors.top: parent.top; anchors.margins: 8
                    color: "#ee1c1922"; border.color: "#78747b"; width: 26; height: 26; radius: 7
                    LibraryGlyph { anchors.centerIn: parent; width: 15; height: 15; name: card.source ? card.source + "Mark" : "" }
                    Accessible.name: card.source
                }
                WButton {
                    id: gear
                    objectName: "libraryPackSettings"
                    visible: card.jobStage === 0 && !card.gameRunning
                    anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 7
                    width: 31; height: 31; theme: card.theme
                    Accessible.name: "Настройки сборки " + card.title
                    WitherHint { visible: parent.hovered; text: "Настройки сборки" }
                    contentItem: Item { LibraryGlyph { anchors.centerIn: parent; name: "Gear"; ink: card.theme[14] } }
                    onClicked: card.settings()
                }
                Label {
                    visible: card.selected && card.jobStage === 0
                    anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 7
                    color: card.theme[14]; leftPadding: 8; rightPadding: 8; topPadding: 3; bottomPadding: 3
                    text: "Выбрана"; font.pixelSize: 10
                    background: Rectangle { radius: 7; color: card.theme[13]; border.color: card.theme[6] }
                }
                Rectangle {
                    visible: card.jobStage === 2
                    anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                    height: 4; color: card.theme[11]
                    Rectangle {
                        id: jobFill
                        width: parent.width*Math.max(0,Math.min(100,card.jobProgress))/100
                        height: parent.height; color: card.theme[16]
                        Behavior on width { enabled: tile.animateCard && jobFill.visible; NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                    }
                }
                Label {
                    visible: card.jobStage !== 0
                    anchors.top: parent.top; anchors.right: parent.right; anchors.margins: 7
                    text: card.jobBadge; color: card.theme[14]; padding: 6; font.pixelSize: 11
                    background: Rectangle { radius: 8; color: card.theme[13]; border.color: card.theme[6] }
                }
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.margins: 9; spacing: 5
                RowLayout {
                    Layout.fillWidth: true; Layout.preferredHeight: 52; spacing: 8
                    WButton {
                        Layout.preferredWidth: 36; Layout.preferredHeight: 36
                        theme: card.theme; flatRail: true; Accessible.name: "Значок сборки"
                        contentItem: Item { LibraryGlyph { anchors.centerIn: parent; name: "Cube"; ink: card.theme[16] } }
                        onClicked: card.action("Значок сборки","details")
                    }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 1

                        WitherDisplayTitle {
                            objectName: "libraryPackCardTitle"
                            text: card.title
        Accessible.description: card.runtimeMetadata; font.pixelSize: 13; color: card.theme[14]
                            Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredHeight: Math.max(34, implicitHeight)
                            maximumLineCount: 2; elide: Text.ElideRight
                            WitherHint { visible: titleHover.hovered && parent.truncated; text: card.title }
                            HoverHandler { id: titleHover }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                id: runtimeMeta
                                objectName: "libraryPackCardRuntime"
                                text: card.runtimeMetadata; textFormat: Text.PlainText
                                font.pixelSize: 11; color: card.theme[15]
                                Layout.fillWidth: true; Layout.minimumWidth: 0
                                elide: Text.ElideRight
                                WitherHint { visible: runtimeHover.hovered && runtimeMeta.truncated; text: runtimeMeta.text }
                                HoverHandler { id: runtimeHover }
                            }
                            Label {
                                visible: card.playedSeconds > 0
                                text: (card.playedSeconds >= 3600 ? Math.floor(card.playedSeconds/3600) + " ч " : "") + Math.floor(card.playedSeconds%3600/60) + " мин"
                                color: card.theme[15]; font.pixelSize: 10
                            }
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true; Layout.topMargin: 2; spacing: 5; visible: card.jobStage === 0 && !card.gameRunning
                    WButton { text: "Обложка"; theme: card.theme; implicitHeight: 27; font.pixelSize: 11; font.weight: Font.DemiBold; leftPadding: 7; rightPadding: 7; onClicked: card.packAction("cover") }
                    WButton { text: "Удалить"; theme: card.theme; implicitHeight: 27; font.pixelSize: 11; font.weight: Font.DemiBold; leftPadding: 7; rightPadding: 7; onClicked: card.packAction("remove") }
                }
                Item {
                    id: footer
                    Layout.fillWidth: true; Layout.minimumWidth: 0; visible: card.jobStage === 0
                    Layout.preferredHeight: stacked ? buttonHeight + 3 + packStatus.implicitHeight : buttonHeight
                    readonly property real buttonHeight: 34
                    // Preserve the usual row when it fits. On narrow cards give the
                    // status its own line without widening the grid or shrinking the button.
                    readonly property bool stacked: visible && primary.visible && primary.width + 8 + packStatus.implicitWidth > width
                    WButton {
                        id: primary
                        objectName: "libraryPackCardPrimary"
                        theme: card.theme; text: card.checkLocal ? (card.gameRunning ? "Игра идёт" : card.playLocal ? "Играть" : card.installLocal ? "Подготовить" : "Проверить") : card.prepared ? "Играть" : "Подготовить"
                        wpfGlyph: !card.checkLocal ? "Play" : ""
                        highlightedAction: true; visible: !card.selected || card.prepared || card.playLocal; enabled: !card.gameRunning && !card.clientBlocked
                        readonly property real fullCaptionWidth: Math.ceil(primaryMetrics.advanceWidth(text)) +
                            leftPadding + rightPadding + (wpfGlyph ? 22 : 0)
                        width: Math.min(footer.width, Math.max(108, fullCaptionWidth))
                        height: footer.buttonHeight
                        FontMetrics { id: primaryMetrics; font: primary.font }
                        onClicked: { if (card.checkLocal || !card.prepared) card.prepare(); else { card.choose(); card.action(text,"details") } }
                    }
                    Label {
                        id: packStatus
                        objectName: "libraryPackCardStatus"
                        text: (card.checkLocal ? card.playLocal : card.prepared) ? "● Готова к запуску" : "● К установке"; font.pixelSize: 11; color: card.prepared ? card.theme[15] : card.theme[18];  
                        x: primary.visible && !footer.stacked ? primary.width + 8 : 0
                        y: footer.stacked ? primary.height + 3 : (footer.height - height) / 2
                        width: Math.max(0, footer.width - x)
                        elide: Text.ElideRight
                        WitherHint { visible: packStatus.truncated && packStatusHover.hovered; text: packStatus.text }
                        HoverHandler { id: packStatusHover }
                    }
                }
                RowLayout {
                    visible: card.jobStage !== 0
                    Layout.fillWidth: true; Layout.minimumHeight: 39; spacing: 5
                    Label {
                        Layout.fillWidth: true; text: card.jobText; textFormat: Text.PlainText; color: card.theme[14]
                        font.pixelSize: 11; wrapMode: Text.WordWrap
                    }
                    WButton {
                        objectName: "libraryCancelInstall"
                        theme: card.theme; text: "×"; implicitHeight: 27; width: 31
                        enabled: card.jobStage === 1 || card.jobStage === 2
                        Accessible.name: "Отменить установку " + card.title
                        onClicked: card.cancelJob()
                    }
                }
            }
            Item { Layout.fillHeight: true }
        }
        TapHandler { acceptedButtons: Qt.RightButton; onTapped: { if (card.jobStage === 0 && !card.gameRunning) card.openMenu(tile) } }
    }
}
