import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs as Native
import "LibraryArtwork.js" as Wpf

ScrollView {
    id: view
    property var versionCatalog: null
    required property var theme
    required property bool running
    required property var fixture
    property var vanillaControl: null
    property bool compact: false
    property bool winter: false
    // Uses the local calendar independently of the snow-decoration setting.
    property int localCalendarMonth: new Date().getMonth() + 1
    property int calendarMonthOverride: 0
    readonly property int calendarMonth: calendarMonthOverride > 0 ? calendarMonthOverride : localCalendarMonth
    readonly property string coverSeason: calendarMonth === 12 || calendarMonth <= 2 ? "winter"
        : calendarMonth <= 5 ? "spring" : calendarMonth <= 8 ? "summer" : "autumn"
    readonly property string seasonLabel: coverSeason === "winter" ? "Зима" :
        coverSeason === "spring" ? "Весна" : coverSeason === "summer" ? "Лето" : "Осень"
    function refreshCalendar() { localCalendarMonth = new Date().getMonth() + 1 }
    onVisibleChanged: if (visible) refreshCalendar()
    readonly property int contentMargin: compact ? 20 : 32
    readonly property bool hasProfiles: profiles.length > 0
    readonly property var featured: profiles.find(p => p.selected) || (profiles.length ? profiles[0] : null)
    readonly property bool local: !!vanillaControl
    readonly property bool localInstalled: local && vanillaControl.installed
    readonly property bool localBusy: local && vanillaControl.busy
    readonly property string readiness: !local ? fixture.previewLoader : localInstalled ? vanillaControl.loader + " · только этот компьютер" : "Сервер не подготовлен"
    signal openServer(int tab)
    signal toggleServer()
    signal configureServer(string title)
    property string query: ""
    property int filter: 0
    readonly property string name: fixture.name
    readonly property string status: running ? "В работе" : "Остановлен"
    readonly property var profiles: local ? vanillaControl.profiles : [{id:"", name:name, loader:readiness, game:"", selected:true, running:running}]
    readonly property var matchingProfiles: profiles.filter(function(p) {
        const needle = query.trim().toLowerCase()
        return (filter === 0 || (filter === 1 && p.running) || (filter === 2 && !p.running))
            && (p.name + " " + p.game + " " + p.loader).toLowerCase().indexOf(needle) >= 0
    })
    readonly property bool found: matchingProfiles.length > 0
    function selectTile(id) {
        return !local || id === vanillaControl.selectedProfile || vanillaControl.selectProfile(id)
    }
    property int progress: -1
    property string preparationTitle: ""
    readonly property bool preparing: progress >= 0 && progress < 100
    function resetFilter() { query = ""; filter = 0 }
    function openWizard(mode: string) { if (!preparing && !localBusy && (!local || !vanillaControl.running)) wizard.showMode(mode) }
    function openServerArchiveWizard(archive: url) { if (!preparing && !localBusy && (!local || !vanillaControl.running)) wizard.showServerArchive(archive) }
    function simulate(title) { preparationTitle = title; progress = 0; pulse.restart() }
    function cancelPreparation() { pulse.stop(); progress = -1 }
    function advance() { if (preparing) progress = Math.min(100, progress + 20); if (!preparing) pulse.stop() }

    clip: true
    contentWidth: availableWidth
    ScrollBar.vertical: ScrollBar {
        width: 12; padding: 5; visible: size < 1
        contentItem: Rectangle { implicitWidth: 2; radius: 1; color: view.theme[15] }
    }
    Timer { id: pulse; interval: 600; repeat: true; onTriggered: view.advance() }
    Timer { interval: 60000; repeat: true; running: view.visible; onTriggered: view.refreshCalendar() }

    component Head: Label { color: view.theme[14]; font.weight: Font.DemiBold; Layout.fillWidth: true; elide: Text.ElideRight }
    component Note: Label { color: view.theme[15]; Layout.fillWidth: true; wrapMode: Text.WordWrap }
    component Action: WButton {
        id: action
        theme: view.theme
        property string glyph: ""
        leftPadding: glyph ? 10 : 13
        rightPadding: glyph ? 10 : 13
        font.pixelSize: glyph ? 12 : 13
        font.weight: glyph ? Font.DemiBold : Font.Normal
        implicitHeight: glyph ? 36 : 34; topInset: 0; bottomInset: 0
        contentItem: RowLayout {
            spacing: 6
            Item { Layout.fillWidth: true; visible: !action.leadingText }
            LibraryGlyph { visible: !!action.glyph; name: action.glyph; width: 15; height: 15; ink: caption.color }
            Label { id: caption; text: action.text; font: action.font
                color: action.highlightedAction ? view.theme[17] : view.theme[14]
                opacity: action.enabled ? 1 : .55; elide: Text.ElideRight; Layout.fillWidth: action.leadingText }
            Item { Layout.fillWidth: true; visible: !action.leadingText }
        }
    }
    component StatusPill: Label {
        color: view.theme[14]; font.pixelSize: 12
        leftPadding: 9; rightPadding: 9; topPadding: 7; bottomPadding: 7
        background: Rectangle { radius: 7; color: view.theme[3]; border.color: view.theme[5] }
    }
    component ServerHeading: RowLayout {
        required property string title
        required property string description
        required property bool selected
        spacing: 9
        Rectangle {
            Layout.preferredWidth: 40; Layout.preferredHeight: 40
            color: view.theme[13]; border.color: view.theme[6]; radius: 9
            LibraryGlyph { anchors.centerIn: parent; name: "Cube"; width: 21; height: 21; ink: view.theme[16] }
        }
        ColumnLayout {
            Layout.fillWidth: true; spacing: 2
            Head {
                text: title; textFormat: Text.PlainText
                font.pixelSize: 16; font.weight: Font.Bold; wrapMode: Text.WordWrap
                maximumLineCount: 2; Layout.minimumHeight: 38
            }
            Note { text: description; font.pixelSize: 12; font.bold: true; textFormat: Text.PlainText }
        }
        Label {
            visible: selected; Layout.alignment: Qt.AlignTop
            text: "Выбран"; color: view.theme[14]; font.pixelSize: 10
            leftPadding: 7; rightPadding: 7; topPadding: 3; bottomPadding: 3
            background: Rectangle { radius: 9; color: view.theme[13]; border.color: view.theme[6] }
        }
    }
    component Panel: Rectangle {
        default property alias entries: group.data
        Layout.fillWidth: true
        implicitHeight: group.implicitHeight + 24
        radius: 13; color: view.theme[3]; border.color: view.theme[5]
        ColumnLayout { id: group; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 12; spacing: 8 }
    }
    ColumnLayout {
        x: view.contentMargin; y: view.compact ? 19 : 27
        width: Math.max(0,view.availableWidth - view.contentMargin * 2 - (implicitHeight+y>view.availableHeight ? 12 : 0))
        spacing: 15
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(223,Math.min(430,223 + ((view.Window.window ? view.Window.window.width : view.width) - 1360) * .18))
            radius: 17; clip: true; color: view.theme[3]; border.color: view.theme[5]
            Image {
                objectName: "serverCatalogueArtwork"
                readonly property color backdrop: Qt.colorEqual(view.theme[16],"#d9b8fa") ? "#342a45" :
                    Qt.tint(view.theme[1],Qt.alpha(view.theme[13],.66))
                anchors.fill: parent; anchors.margins: 1
                source: "image://witherbanner/" + (view.fixture.coverId || "mountains") + "/" +
                    backdrop.toString().slice(-6) + "/" + view.coverSeason
                sourceSize: Qt.size(Math.max(32,Math.round(width)),Math.max(32,Math.round(height)))
                // The old frame can stay visible while the size-specific image is
                // composed. Never stretch its proportions during that transition.
                fillMode: Image.PreserveAspectCrop
                horizontalAlignment: Image.AlignRight
                asynchronous: true; retainWhileLoading: true
            }
            WinterTrim { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 12; visible: view.winter }
            Label {
                anchors.bottom: parent.bottom; anchors.right: parent.right
                anchors.bottomMargin: 12; anchors.rightMargin: 13
                visible: view.hasProfiles && parent.width > 510
                text: view.fixture.coverName + " · " + view.seasonLabel
                color: view.theme[14]; font.pixelSize: 10
                topPadding: 5; bottomPadding: 5; leftPadding: 10; rightPadding: 10
                background: Rectangle { radius: 11; color: Qt.alpha(Wpf.tone(view.theme,"#2c2438"),.88); border.color: Wpf.tone(view.theme,"#705e7e") }
            }
            Canvas {
                anchors.fill: parent; z: 2
                property color surround: view.theme[1]
                onSurroundChanged: requestPaint()
                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()
                onPaint: {
                    const c = getContext("2d"); const r = 17
                    c.reset(); c.clearRect(0,0,width,height); c.fillStyle = surround
                    function corner(x,y,sx,sy) {
                        c.save(); c.translate(x,y); c.scale(sx,sy)
                        c.beginPath(); c.moveTo(0,0); c.lineTo(r,0); c.quadraticCurveTo(0,0,0,r); c.closePath(); c.fill()
                        c.restore()
                    }
                    corner(0,0,1,1); corner(width,0,-1,1); corner(0,height,1,-1); corner(width,height,-1,-1)
                }
            }
            ColumnLayout {
                anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: view.compact ? 18 : 27; anchors.rightMargin: view.compact ? 14 : 22; spacing: 8
                Label { text: view.hasProfiles ? "КАТАЛОГ СЕРВЕРОВ / ВЫБРАННЫЙ СЕРВЕР" : "КАТАЛОГ СЕРВЕРОВ"; color: view.theme[16]; font.letterSpacing: 1.9; font.pixelSize: 10; font.bold: true }
                Label { id: catalogueHeading; Layout.fillWidth: true; elide: Text.ElideRight; textFormat: Text.PlainText
                    transform: HeadingShift { watched: catalogueHeading }
                    text: view.featured ? view.featured.name : "Серверы Minecraft"; color: view.theme[14]; font.pixelSize: view.compact ? 30 : 38; font.letterSpacing: view.compact ? -1.29 : -1.634; font.weight: Font.Bold }
                RowLayout {
                    visible: view.hasProfiles; spacing: 8
                    Label {
                        text: (view.running ? "●  В работе" : "●  Остановлен"); color: view.theme[14]; font.pixelSize: 12
                        padding: 6; leftPadding: 9; rightPadding: 9
                        background: Rectangle { radius: 14; color: view.theme[11]; border.color: view.theme[6] }
                    }
                    Label { text: view.featured ? [view.featured.loader,view.featured.game].filter(Boolean).join(" ") : ""; font.pixelSize: 12; color: view.theme[14] }
                }
                Label { visible: !view.hasProfiles; text: "Запуск, консоль и управление сборками в одном окне."; color: "#f4e3ef"; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                Flow {
                    objectName: "CatalogueView"
                    Layout.fillWidth: true; spacing: 8
                    Action { text: "Открыть сервер"; glyph: "Chevron"; visible: view.hasProfiles; enabled: !view.local || view.localInstalled
                        highlightedAction: true; onClicked: view.openServer(0) }
                    Action { objectName: "CreateCatalogueServer"; text: "Создать сервер"; glyph: "Add"; highlightedAction: !view.hasProfiles; enabled: !view.preparing && !view.localBusy && (!view.local || !view.vanillaControl.running); onClicked: view.openWizard("create") }
                    Action { objectName: "PrepareServerFromPrism"; text: qsTr("Из Prism"); visible: view.local; enabled: view.local && !view.localBusy && !view.preparing && !view.vanillaControl.running; onClicked: prismFolder.open() }
                    Action { objectName: "ImportCatalogueServer"; text: "Импортировать сборку"; glyph: "TrayDownload"; enabled: !view.localBusy && !view.preparing && (!view.local || !view.vanillaControl.running); onClicked: view.openWizard("import") }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true; spacing: 10
            Repeater {
                model: ["Всего серверов", "В работе", "Остановлены"]
                Panel {
                    required property int index
                    required property string modelData
                    Layout.preferredWidth: 130; implicitHeight: 63
                    RowLayout {
                        spacing: 11
                        Rectangle {
                            Layout.preferredWidth: 33; Layout.preferredHeight: 33; radius: 8
                            color: view.theme[11]; border.color: view.theme[5]
                            LibraryGlyph { anchors.centerIn: parent; name: ["Grid","Play","Stop"][index]; ink: view.theme[16] }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 3
                            Head { text: String(index === 0 ? view.profiles.length :
                                index === 1 ? Number(view.running) : view.profiles.length - Number(view.running)); font.pixelSize: 17; font.bold: true }
                            Note { text: modelData; font.pixelSize: 12 }
                        }
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: view.hasProfiles
            Layout.topMargin: 7; spacing: 8
            Head { text: "Мои серверы"; font.pixelSize: 21; font.bold: true; Layout.fillWidth: false }
            Note { text: view.matchingProfiles.length + " из " + view.profiles.length; Layout.fillWidth: false
                leftPadding: 11; rightPadding: 11; topPadding: 7; bottomPadding: 7
                background: Rectangle { radius: 15; color: "transparent"; border.color: view.theme[5] }
            }
            Item { Layout.fillWidth: true }
            TextField {
                Layout.preferredWidth: view.compact ? 176 : 216; Layout.minimumWidth: 100
                Layout.preferredHeight: 36; leftPadding: 32
                LibraryGlyph { name: "Search"; ink: view.theme[15]; anchors.left: parent.left; anchors.leftMargin: 9; anchors.verticalCenter: parent.verticalCenter; width: 14; height: 14 }
                text: view.query; onTextEdited: view.query = text
                placeholderText: "Поиск по серверам"; Accessible.name: placeholderText
                color: view.theme[14]; placeholderTextColor: view.theme[15]; selectByMouse: true
                background: Rectangle { color: view.theme[11]; border.color: parent.activeFocus ? view.theme[16] : view.theme[5]; radius: 8 }
            }
            WpfSettingsChoice { theme: view.theme;
                Layout.preferredWidth: view.compact ? 151 : 165; Layout.minimumWidth: 122
                Layout.preferredHeight: 36; rightPadding: 28
                indicator: LibraryGlyph { name: "Chevron"; ink: view.theme[15]; width: 15; height: 15; rotation: 90; x: parent.width-23; anchors.verticalCenter: parent.verticalCenter }
                model: ["Все состояния", "В работе", "Остановлены"]; currentIndex: view.filter
                onActivated: index => view.filter = index
                Accessible.name: "Состояние сервера"; palette.buttonText: view.theme[14]
                palette.window: view.theme[3]; palette.base: view.theme[3]; palette.text: view.theme[14]
                background: Rectangle { color: view.theme[11]; border.color: view.theme[5]; radius: 8 }
            }
        }
        Flow {
            id: cards
            Layout.topMargin: -4
            visible: view.hasProfiles || view.progress >= 0
            Layout.fillWidth: true
            spacing: 10
            readonly property real cardWidth: Math.max(0,(width+10) / Math.min(4,Math.max(1,Math.floor((width+10)/288)))-10)
            Panel {
                objectName: "serverCatalogueTile"; visible: !view.local && view.found
                width: cards.cardWidth; height: Math.max(192,implicitHeight)
                color: Wpf.tone(view.theme,"#30253d"); border.color: view.theme[16]
                ServerHeading { Layout.fillWidth: true; title: view.name; description: view.readiness; selected: true }
                RowLayout {
                    StatusPill { text: "●  " + view.status }
                    Note { text: view.fixture.address + ":" + view.fixture.port; font.family: Qt.platform.os === "windows" ? "Consolas" : (Qt.platform.os === "osx" ? "Menlo" : "monospace"); font.pixelSize: 11; horizontalAlignment: Text.AlignRight; elide: Text.ElideRight; maximumLineCount: 1 }
                }
                Rectangle { Layout.fillWidth: true; Layout.topMargin: 11; Layout.bottomMargin: 2; Layout.preferredHeight: 1; color: view.theme[5] }
                RowLayout {
                    Action { implicitWidth: 103; glyph: view.running ? "Stop" : "Play"; text: view.running ? "Остановить" : "Запустить"; highlightedAction: true; onClicked: view.toggleServer() }
                    Action { glyph: "Terminal"; text: "Консоль"; implicitWidth: 92; onClicked: view.openServer(1) }
                    Action { text: "…"; implicitWidth: 34; leftPadding: 0; rightPadding: 0; Accessible.name: "Действия сервера"; onClicked: previewMenu.open()
                        WMenu { theme: view.theme; id: previewMenu; MenuItem { text: "Открыть сервер"; onTriggered: view.openServer(0) }
                            MenuItem { text: "Настройки"; onTriggered: view.openServer(10) } }
                    }
                }
            }
            Repeater {
                model: view.local ? view.matchingProfiles : []
                Panel {
                    id: card
                    required property var modelData
                    readonly property bool available: !view.localBusy && (!view.local || modelData.selected || !view.vanillaControl.running)
                    objectName: "serverCatalogueTile"
                    width: cards.cardWidth; height: Math.max(192,implicitHeight)
                    color: modelData.selected ? Wpf.tone(view.theme,"#30253d") : view.theme[3]
                    border.color: view.local && modelData.selected ? view.theme[16] : view.theme[5]
                    RowLayout {
                        Action {
                            objectName: "SelectServerTile"
                            implicitHeight: contentItem.implicitHeight
                            contentItem: ServerHeading {
                                title: card.modelData.name
                                description: [card.modelData.loader,card.modelData.game].filter(Boolean).join(" ")
                                selected: card.modelData.selected
                            }
                            font.pixelSize: 16; font.weight: Font.DemiBold
                            leadingText: true; flatRail: true; leftPadding: 0; rightPadding: 0
                            hoverEnabled: true
                            enabled: card.available
                            Layout.fillWidth: true
                            Accessible.name: text
                            text: card.modelData.name
                            WitherHint { visible: parent.hovered; text: parent.text }
                            onClicked: view.selectTile(card.modelData.id)
                        }
                    }
                    RowLayout {
                        StatusPill { text: card.modelData.running ? "●  В работе" : "●  Остановлен" }
                        Note { text: view.fixture.address + ":" + view.fixture.port; font.family: Qt.platform.os === "windows" ? "Consolas" : (Qt.platform.os === "osx" ? "Menlo" : "monospace"); font.pixelSize: 11; horizontalAlignment: Text.AlignRight; elide: Text.ElideRight; maximumLineCount: 1 }
                    }
                    Rectangle { Layout.fillWidth: true; Layout.topMargin: 11; Layout.bottomMargin: 2; Layout.preferredHeight: 1; color: view.theme[5] }
                    RowLayout {
                        Action { implicitWidth: 103; glyph: card.modelData.running ? "Stop" : "Play"; text: card.modelData.running ? "Остановить" : "Запустить"; enabled: card.available; highlightedAction: true
                            onClicked: { if (view.selectTile(card.modelData.id)) view.toggleServer() } }
                        Action { glyph: "Terminal"; text: "Консоль"; implicitWidth: 92; enabled: card.available; onClicked: { if (view.selectTile(card.modelData.id)) view.openServer(1) } }
                        Action { text: "…"; implicitWidth: 34; leftPadding: 0; rightPadding: 0; enabled: card.available; Accessible.name: "Действия сервера"; onClicked: tileMenu.open()
                            WMenu { theme: view.theme; id: tileMenu; MenuItem { text: "Открыть сервер"; onTriggered: { if (view.selectTile(card.modelData.id)) view.openServer(0) } }
                                MenuItem { text: "Настройки"; onTriggered: { if (view.selectTile(card.modelData.id)) view.openServer(10) } } }
                        }
                    }
                }
            }
            Panel {
                objectName: "previewPreparation"; visible: view.progress >= 0; width: cards.cardWidth; height: implicitHeight
                Rectangle {
                    Layout.fillWidth: true; Layout.preferredHeight: 82; radius: 8; clip: true
                    Image { anchors.fill: parent; source: "assets/server/covers/mountains/sunset.jpg"; fillMode: Image.PreserveAspectCrop }
                    Label { anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 7; padding: 6; color: "#fff5ff"; text: view.preparing ? view.progress + "%" : "Готово"
                        background: Rectangle { radius: 8; color: "#e0302440" }
                    }
                    Rectangle { anchors.bottom: parent.bottom; height: 4; width: parent.width * Math.max(0, view.progress) / 100; color: view.theme[16] }
                }
                Head { text: view.preparationTitle }
                Note { text: view.preparing ? "Подготовка · имитация" : "Готов к первичной настройке (предпросмотр)." }
                RowLayout {
                    Action { visible: !view.preparing; text: "Первичная настройка"; highlightedAction: true; onClicked: view.configureServer(view.preparationTitle) }
                    Action { text: view.preparing ? "Отменить" : "Закрыть"; onClicked: view.cancelPreparation() }
                }
            }
        }
        Panel {
            visible: !view.found
            Head { text: "Серверы не найдены"; horizontalAlignment: Text.AlignHCenter }
            Action { text: "Сбросить поиск и фильтр"; Layout.alignment: Qt.AlignHCenter; onClicked: view.resetFilter() }
        }
        Note { visible: view.local && view.vanillaControl.notice !== ""; text: view.local ? view.vanillaControl.notice : "" }
        Action { visible: view.localBusy; text: "Отменить подготовку"; onClicked: view.vanillaControl.cancel() }
        Note { text: view.local ? "У каждого сервера своя папка. Запускать можно по одному на 127.0.0.1:25565. Для запуска нужны подходящая Java и подтверждение EULA." : "Предпросмотр: запуск, подготовка и импорт не меняют файлы сервера." }
        Item { Layout.preferredHeight: 1; Layout.topMargin: -10 }
    }
    Native.FolderDialog {
        id: prismFolder
        title: qsTr("Папка сборки Prism")
        onAccepted: {
            prismPlan.folder = selectedFolder
            prismPlan.preview = view.vanillaControl.inspectPrism(selectedFolder)
            prismName.text = ""
            prismUnknown.checked = false
            prismConfig.checked = false
            prismPlan.open()
        }
    }
    WDialog {
        id: prismPlan
        objectName: "serverPrismPreparationDialog"
        theme: view.theme
        title: qsTr("Подготовить сервер из Prism")
        property url folder
        property var preview: ({})
        contentItem: ColumnLayout {
            spacing: 9
            Note {
                Layout.fillWidth: true
                text: prismPlan.preview.ok ?
                    [prismPlan.preview.loader, prismPlan.preview.game, prismPlan.preview.build].filter(Boolean).join(" ") :
                    qsTr("Папка не содержит поддерживаемую сборку Prism.")
            }
            TextField {
                id: prismName
                Layout.fillWidth: true
                visible: !!prismPlan.preview.ok
                placeholderText: qsTr("Название сервера")
                maximumLength: 60
            }
            CheckBox { id: prismUnknown; visible: !!prismPlan.preview.ok; text: qsTr("Включить моды, сторона которых неизвестна") }
            CheckBox { id: prismConfig; visible: !!prismPlan.preview.ok; text: qsTr("Скопировать конфиги и серверные скрипты") }
            Note {
                Layout.fillWidth: true
                text: qsTr("Клиентские моды не копируются. Это создаёт отдельный сервер, но не запускает его и не принимает EULA.")
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                WButton { theme: view.theme; text: qsTr("Закрыть"); onClicked: prismPlan.close() }
                WButton {
                    theme: view.theme
                    text: qsTr("Подготовить")
                    enabled: !!prismPlan.preview.ok && view.local && !view.localBusy && !view.vanillaControl.running
                    onClicked: {
                        view.vanillaControl.preparePrism(prismPlan.folder, prismName.text, prismUnknown.checked, prismConfig.checked)
                        prismPlan.close()
                    }
                }
            }
        }
    }
    ServerEntryDialog {
        id: wizard
        objectName: "serverEntryDialog"
        theme: view.theme
        officialVanilla: view.local
        serverControl: view.vanillaControl
        versionCatalog: view.versionCatalog
        onOfficialRequested: (title, version, family, build) => view.vanillaControl.prepare(title, version, family, build)
        onArchiveRequested: archive => view.vanillaControl.importModrinth(archive)
        onPrepared: title => view.simulate(title)
    }
}
