import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Shapes

ItemDelegate {
    id: tile
    objectName: "libraryPackCardSurface"
    required property var card
    padding: 1
    hoverEnabled: true
    text: card.title
    readonly property alias fullTitleHint: fullTitleTip
    Accessible.name: card.title
    Accessible.description: card.atlasInfo
    onClicked: card.jobStage === 0 ? card.settings() : card.choose()
    onPressAndHold: if (card.jobStage === 0 && !card.gameRunning) card.openMenu(tile)
    Keys.onPressed: event => {
        if (card.jobStage === 0 && !card.gameRunning &&
            (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier)))) {
            card.openMenu(tile)
            event.accepted = true
        }
    }
    TapHandler { acceptedButtons: Qt.RightButton; onTapped: if (card.jobStage === 0 && !card.gameRunning) card.openMenu(tile) }
    readonly property var tones: card.atlasPalette ?? ({
        panel: card.theme[4], card: card.theme[3], ink: card.theme[14], accent: card.theme[16],
        field: card.theme[11], button: card.theme[10], hover: card.theme[12], active: card.theme[13],
        selected: card.theme[8], muted: card.theme[15], buttonInk: card.theme[15], activeInk: card.theme[14],
        rim: card.theme[6], activeRim: card.theme[6], divider: card.theme[5], focus: card.theme[16],
        onAccent: card.theme[17], onAccentHover: card.theme[17], onAccentPress: card.theme[17],
        accentHover: card.theme[16], accentPress: card.theme[16], badge: card.theme[4], badgeInk: card.theme[14],
        warning: card.theme[18]
    })
    readonly property bool compact: card.atlasMode === 0
    readonly property bool shortWindow: (Window.window?.height ?? 640) <= 610
    readonly property bool wide: (Window.window?.width ?? 950) > 1100
    readonly property int coverHeight: compact ? (shortWindow ? 55 : wide ? 67 : 64) : 108
    readonly property int actionSize: shortWindow ? 32 : 34
    readonly property bool list: card.atlasMode === 2
    readonly property bool ready: !card.missingArchiveFiles && (card.checkLocal ? card.playLocal : card.prepared)
    readonly property bool needsInstall: !ready && !card.missingArchiveFiles && (card.installLocal || !card.checkLocal)
    readonly property bool busy: card.jobStage !== 0
    readonly property bool warn: !ready && !needsInstall
    readonly property bool motion: card.motion && visible && !!tile.Window.window?.interfaceMotion
    // Keep distinct right-hand action targets even when localized labels grow.
    // Below their measured width the install/check action keeps its icon, accessible name and tooltip.
    // Reserve room for each square icon button, the gaps and the footer
    // padding before deciding whether a localized primary label can fit.
    readonly property real primaryBudget: Math.max(tile.actionSize, tile.width -
        (tile.list ? 220 : 27) - (card.canRemove ? 2 : 1) * (tile.actionSize + 4))
    readonly property string playText: card.atlasWords("Играть","Play")
    readonly property string primaryLabel: card.missingArchiveFiles ? card.atlasWords("Файлы","Files") :
        ready ? playText : needsInstall ? card.atlasWords("Установить","Install") : card.atlasWords("Проверить","Check")
    readonly property string phase: busy ? (card.jobBadge || card.atlasWords("В работе","Working")) :
        card.gameRunning ? card.atlasWords("Запущена","Running") :
        card.missingArchiveFiles ? card.atlasWords("Нет файлов","Missing files") :
        ready ? card.atlasWords("Готова","Ready") :
        needsInstall ? card.atlasWords("К установке","To install") : card.atlasWords("К проверке","To check")
    background: Rectangle {
        radius: 13
        color: tile.hovered ? tile.tones.hover : tile.tones.card
        border.width: tile.visualFocus ? 2 : 1
        border.color: tile.visualFocus ? tile.tones.focus : card.selected ? tile.tones.accent :
                      tile.hovered ? tile.tones.activeRim : tile.tones.divider
        Behavior on border.color { enabled: tile.motion; ColorAnimation { duration: 130 } }
        Behavior on color { enabled: tile.motion; ColorAnimation { duration: 130 } }
    }
    contentItem: GridLayout {
        columns: tile.list ? 3 : 1
        rows: tile.list ? 1 : 3
        rowSpacing: 0; columnSpacing: 0
        Rectangle {
            Layout.fillWidth: !tile.list
            Layout.preferredWidth: tile.list ? 97 : -1
            Layout.preferredHeight: tile.list ? 54 : tile.coverHeight
            Layout.maximumHeight: Layout.preferredHeight
            Layout.minimumHeight: Layout.preferredHeight
            Layout.leftMargin: tile.list ? 7 : 0
            color: tile.tones.field; clip: true
            Image {
                objectName: "atlasCoverArt"
                anchors.fill: parent
                source: card.atlasCover
                fillMode: Image.PreserveAspectCrop
                asynchronous: true; smooth: true
                sourceSize.width: tile.list ? 220 : 480
            }
            // The image stays cropped by the item. These two corners accept no input.
            Repeater {
                model: tile.list ? 0 : 2
                Shape {
                    id: corner
                    // Keep software-rendered paths inside the scrolling viewport.
                    layer.enabled: GraphicsInfo.api === GraphicsInfo.Software
                    required property int index
                    x: index ? parent.width - width : 0
                    width: 12; height: 12
                    ShapePath {
                        fillColor: tile.tones.panel; strokeWidth: -1
                        PathSvg { path: corner.index ? "M0 0 Q12 0 12 12 L12 0 Z" : "M0 12 Q0 0 12 0 L0 0 Z" }
                    }
                }
            }
            Rectangle {
                visible: !tile.list && !!tile.phase
                x: 8; y: 8; radius: 6
                width: badgeRow.implicitWidth + 14; height: 20
                color: "#e613111e"
                Row {
                    id: badgeRow
                    anchors.centerIn: parent; spacing: 5
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter; width: 6; height: 6; radius: 3
                        color: tile.warn ? "#ffbf7e" : tile.ready && !tile.busy ? "#6edaab" : "#b9b4c6"
                    }
                    Label {
                        text: tile.phase
                        color: "white"; font.pixelSize: 10; font.weight: Font.DemiBold
                        textFormat: Text.PlainText
                        width: Math.max(0, Math.min(tile.width - 46, implicitWidth))
                        elide: Text.ElideRight
                    }
                }
            }
            Rectangle {
                visible: card.jobStage === 2 && card.coverProgress
                anchors.bottom: parent.bottom; height: 4
                width: parent.width * Math.min(1,Math.max(0,card.jobProgress/100))
                color: tile.tones.accent
            }
        }
        ColumnLayout {
            Layout.fillWidth: true; Layout.minimumWidth: 0
            Layout.leftMargin: tile.wide ? 12 : 10; Layout.rightMargin: Layout.leftMargin
            Layout.topMargin: tile.list ? 0 : tile.shortWindow ? 5 : 7
            Layout.fillHeight: !tile.list
            Layout.alignment: tile.list ? Qt.AlignVCenter : Qt.AlignTop
            spacing: 1
            Label {
                objectName: "libraryPackCardTitle"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                id: nameLabel
                text: card.title; textFormat: Text.PlainText
                wrapMode: Text.Wrap
                elide: Text.ElideRight
                maximumLineCount: 2
                lineHeight: 17; lineHeightMode: Text.FixedHeight
                font.family: WitherDisplayFont.status === FontLoader.Ready ? WitherDisplayFont.name : Qt.application.font.family
                font.pixelSize: 14; font.weight: Font.ExtraBold; font.letterSpacing: -0.15
                WitherHint {
                    id: fullTitleTip
                    visible: (tile.hovered || tile.visualFocus) &&
                             (nameLabel.truncated || nameLabel.lineCount >= nameLabel.maximumLineCount)
                    text: card.title
                }
                color: tile.tones.ink
            }
            Label {
                id: runtimeLabel
                objectName: "libraryPackCardRuntime"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: tile.busy ? card.jobText || tile.phase : tile.list ? card.atlasInfo : (card.atlasVersion ?? card.atlasInfo)
                Accessible.name: tile.busy ? text : card.atlasInfo
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                maximumLineCount: tile.busy ? 2 : 1
                elide: Text.ElideRight
                color: tile.tones.muted; font.pixelSize: 11
                WitherHint {
                    visible: tile.busy && (tile.hovered || tile.visualFocus) &&
                             (runtimeLabel.truncated || (tile.compact && runtimeLabel.lineCount >= runtimeLabel.maximumLineCount))
                    text: runtimeLabel.text
                }
            }
            Label {
                objectName: "atlasPackActivity"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                visible: !tile.list && !tile.busy && !!text
                text: card.atlasActivity ?? ""
                textFormat: Text.PlainText; wrapMode: Text.Wrap
                elide: Text.ElideRight; maximumLineCount: 1
                color: tile.tones.muted; font.pixelSize: 10
            }
            Item { Layout.fillHeight: true; Layout.preferredHeight: 0; visible: !tile.list }
        }
        Item {
            id: footer
            objectName: "atlasPackFooter"
            Layout.fillWidth: !tile.list
            Layout.alignment: tile.list ? Qt.AlignRight | Qt.AlignVCenter : Qt.AlignBottom
            Layout.preferredWidth: tile.list ? actionRow.implicitWidth + 13 : -1
            Layout.preferredHeight: tile.actionSize + (tile.list ? 0 : 8)
            Layout.minimumHeight: Layout.preferredHeight
            Layout.maximumHeight: Layout.preferredHeight
            RowLayout {
                id: actionRow
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                anchors.leftMargin: tile.list ? 0 : 9; anchors.rightMargin: 8
                anchors.bottomMargin: tile.list ? 0 : 8
                spacing: 4
                AtlasButton {
                    id: primary
                    objectName: "libraryPackCardPrimary"
                    label: tile.primaryLabel
                    symbol: tile.ready ? "Play" : tile.needsInstall || card.missingArchiveFiles ? "TrayDownload" : "Check"
                    plainCaption: tile.compact && tile.needsInstall
                    iconOnly: (tile.compact && !plainCaption) || fullWidth > tile.primaryBudget
                    circle: tile.compact && iconOnly && (tile.ready || tile.needsInstall || card.missingArchiveFiles)
                    mint: tile.ready
                    visible: !tile.busy && !card.gameRunning
                    enabled: !card.clientBlocked
                    onClicked: card.runAtlasPrimary()
                }
                AtlasButton {
                    objectName: "libraryCancelInstall"
                    label: card.cancelJobLabel; symbol: "Close"; iconOnly: true
                    visible: card.jobStage === 1 || card.jobStage === 2
                    enabled: card.allowJobCancel
                    onClicked: card.cancelJob()
                }
                Item { Layout.fillWidth: !tile.list; Layout.preferredWidth: 0; visible: !tile.list }
                AtlasButton {
                    objectName: "atlasPackTrash"
                    label: card.atlasWords("Удалить сборку","Remove pack") + ": " + card.title
                    symbol: "Trash"; iconOnly: true; bare: true; accent: hovered || down ? tile.tones.warning : tile.tones.buttonInk
                    visible: !tile.busy && card.canRemove; enabled: !card.gameRunning
                    onClicked: card.packAction("remove")
                }
                AtlasButton {
                    id: atlasGear
                    objectName: "atlasPackSettings"
                    label: card.atlasWords("Настройки сборки","Pack settings")
                    symbol: "Gear"; iconOnly: true; bare: true
                    visible: !tile.busy; enabled: !card.gameRunning
                    onClicked: card.settings()
                }
            }
        }
    }
    component AtlasButton: Button {
        id: action
        property string label
        property string symbol
        property bool iconOnly: false
        property bool plainCaption: false
        readonly property bool textOnly: plainCaption && !iconOnly
        property bool bare: false
        property bool mint: false
        property bool circle: false
        readonly property bool cleanGlyph: tile.compact && (symbol === "Play" || symbol === "TrayDownload")
        property color accent: mint ? (down ? tile.tones.onAccentPress : hovered ? tile.tones.onAccentHover : tile.tones.onAccent)
            : hovered || down ? tile.tones.activeInk : tile.tones.buttonInk
        Accessible.name: label
        padding: 4
        readonly property real fullWidth: Math.max(50, Math.ceil(caption.advanceWidth) + (plainCaption ? 12 : 28))
        implicitWidth: iconOnly ? tile.actionSize : fullWidth
        Layout.minimumWidth: implicitWidth
        TextMetrics { id: caption; text: action.label; font.pixelSize: 10; font.weight: Font.DemiBold }
        implicitHeight: tile.actionSize
        hoverEnabled: true
        contentItem: Item {
            Row {
                id: inner
                anchors.centerIn: parent; spacing: 4
                Loader {
                    active: action.cleanGlyph && !action.textOnly
                    visible: active
                    width: 18; height: 18
                    anchors.verticalCenter: parent.verticalCenter
                    sourceComponent: Shape {
                        layer.enabled: GraphicsInfo.api === GraphicsInfo.Software
                        antialiasing: true
                        ShapePath {
                            strokeColor: action.symbol === "Play" ? "transparent" : action.accent
                            strokeWidth: 1.5
                            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                            fillColor: action.symbol === "Play" ? action.accent : "transparent"
                            PathSvg {
                                path: action.symbol === "Play" ? "M 5 3 L 15 9 L 5 15 Z"
                                    : "M 9 2 L 9 11 M 5 8 L 9 12 L 13 8 M 3 11 L 3 15 L 15 15 L 15 11"
                            }
                        }
                    }
                }
                LibraryGlyph { visible: !action.cleanGlyph && !action.textOnly; name: action.symbol; ink: action.accent; width: 16; height: 16; anchors.verticalCenter: parent.verticalCenter }
                Label { objectName: "compactActionCaption"; visible: !action.iconOnly; text: action.label; font.pixelSize: 10; font.weight: Font.DemiBold; color: action.accent }
            }
        }
        background: Rectangle {
            objectName: action.circle ? "atlasCircleSurface" : ""
            radius: action.circle ? width/2 : 8
            color: action.down ? (action.mint ? tile.tones.accentPress : tile.tones.active) :
                action.hovered ? (action.mint ? tile.tones.accentHover : tile.tones.hover) :
                action.mint ? tile.tones.accent : action.bare ? "transparent" : tile.tones.button
            border.width: action.visualFocus ? 2 : 1
            border.color: action.visualFocus ? (action.mint ? action.accent : tile.tones.focus) : action.mint || action.bare ? "transparent" : tile.tones.divider
            Behavior on color { enabled: tile.motion; ColorAnimation { duration: 130 } }
            opacity: action.enabled ? 1 : .55
        }
        WitherHint { objectName: "compactActionHint"; visible: (action.hovered || action.visualFocus) && action.iconOnly; text: action.label }
    }
}