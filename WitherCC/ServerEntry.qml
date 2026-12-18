import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Dialogs as Native
import "LibraryArtwork.js" as Wpf
import "ServerCoverData.js" as Covers

ScrollView {
    id: view
    property var versionCatalog: null
    required property var theme
    required property bool running
    required property var fixture
    property var vanillaControl: null
    property bool compact: false
    property bool english: false
    function words(ru: string, en: string): string { return english ? en : ru }
    readonly property int runningProfiles: profiles.filter(profile => profile.running).length
    function stateLabel(online: bool): string { return online ? words("В работе","Running") : words("Остановлен","Stopped") }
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
    readonly property int contentMargin: compact ? 13 : 17
    readonly property bool dark: Qt.colorEqual(theme[16], "#D9B8FA")
    readonly property bool light: Qt.colorEqual(theme[16], "#00695E")
    readonly property color surface: dark ? "#25232f" : light ? "#ffffff" : theme[3]
    readonly property color edge: dark ? "#393644" : light ? "#cdded7" : theme[5]
    readonly property color control: dark ? "#302d3c" : light ? "#f7fbf9" : theme[10]
    readonly property color soft: dark ? "#433354" : light ? "#c2e3d9" : theme[13]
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
    readonly property string status: stateLabel(running)
    readonly property var profiles: local ? vanillaControl.profiles : [{id:"", name:name, loader:readiness, game:"", selected:true, running:running}]
    readonly property var matchingProfiles: profiles.filter(function(p) {
        const needle = query.trim().toLowerCase()
        return (filter === 0 || (filter === 1 && p.running) || (filter === 2 && !p.running))
            && (p.name + " " + p.game + " " + p.loader).toLowerCase().indexOf(needle) >= 0
    })
    readonly property bool found: matchingProfiles.length > 0
    function selectTile(id) {
        if (!local) return true
        if (!id || localBusy) return false
        // A running server cannot be switched, but its own controls remain usable.
        // Stopped profiles are read again, even if they were already selected.
        return vanillaControl.running ? id === vanillaControl.selectedProfile : vanillaControl.selectProfile(id)
    }
    function routeTile(id, tab) {
        if (!selectTile(id)) return
        if (tab < 0) toggleServer()
        else openServer(tab)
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
    background: Rectangle { color: view.dark ? "#15141c" : view.light ? "#eff5f2" : view.theme[4] }
    contentWidth: availableWidth
    ScrollBar.vertical: ScrollBar {
        width: 12; padding: 5; visible: size < 1
        contentItem: Rectangle { implicitWidth: 2; radius: 1; color: view.theme[15] }
    }
    Timer { id: pulse; interval: 600; repeat: true; onTriggered: view.advance() }
    Timer { interval: 60000; repeat: true; running: view.visible; onTriggered: view.refreshCalendar() }

    component Head: Label { color: view.theme[14]; font.weight: Font.DemiBold; Layout.fillWidth: true; Layout.minimumWidth: 0; wrapMode: Text.WordWrap; elide: Text.ElideNone }
    component Note: Label { color: view.theme[15]; Layout.fillWidth: true; wrapMode: Text.WordWrap }
    component Action: WButton {
        id: action
        theme: view.theme
        property string glyph: ""
        property bool secondary: false
        leftPadding: 8; rightPadding: 8
        font.pixelSize: 11; font.weight: highlightedAction ? Font.Bold : Font.DemiBold
        implicitHeight: 32; topInset: 0; bottomInset: 0
        topPadding: 0; bottomPadding: 0
        background: Rectangle {
            radius: 8
            readonly property color base: action.secondary ? view.soft : action.highlightedAction ? view.theme[16] :
                action.flatRail ? "transparent" : view.control
            color: action.enabled && (action.hovered || action.down) ?
                Qt.tint(base, Qt.alpha(action.highlightedAction && !action.secondary ? view.theme[17] : view.theme[16], action.down ? .2 : .09)) : base
            border.color: action.visualFocus ? (action.highlightedAction && !action.secondary ? view.theme[17] : view.theme[16]) :
                action.highlightedAction || action.flatRail ? "transparent" : view.edge
            border.width: action.visualFocus ? 2 : 1
            opacity: action.enabled ? 1 : .55
            Behavior on color { enabled: action.animateControl; ColorAnimation { duration: 130 } }
        }
        contentItem: RowLayout {
            spacing: 6
            Item { Layout.fillWidth: true; visible: !action.leadingText }
            LibraryGlyph { visible: !!action.glyph; name: action.glyph; width: 15; height: 15; ink: caption.color }
            Label { id: caption; text: action.text; font: action.font
                color: action.secondary ? view.theme[16] : action.highlightedAction ? view.theme[17] : view.theme[14]
                opacity: action.enabled ? 1 : .55; wrapMode: Text.NoWrap; elide: Text.ElideNone; Layout.fillWidth: action.leadingText }
            Item { Layout.fillWidth: true; visible: !action.leadingText }
        }
    }
    component StatusPill: Label {
        objectName: "serverCatalogueState"
        property bool online: false
        color: view.theme[14]; font.pixelSize: 11
        leftPadding: 13; topPadding: 5; bottomPadding: 5
        Rectangle { width: 6; height: 6; radius: 3; anchors.verticalCenter: parent.verticalCenter; color: parent.online ? view.theme[16] : view.theme[15] }
    }
    component ServerHeading: RowLayout {
        required property string title
        required property string description
        required property bool selected
        id: heading
        property string profileId: ""
        spacing: 9
        Image {
            objectName: "serverTileCover"
            Layout.preferredWidth: 62; Layout.preferredHeight: 47
            Shape {
                layer.enabled: GraphicsInfo.api === GraphicsInfo.Software
                anchors.fill: parent
                ShapePath {
                    fillColor: view.surface; strokeWidth: -1
                    PathSvg { path: "M0 8 Q0 0 8 0 L0 0 Z M54 0 Q62 0 62 8 L62 0 Z M62 39 Q62 47 54 47 L62 47 Z M8 47 Q0 47 0 39 L0 47 Z" }
                }
            }
            sourceSize: Qt.size(124,94); fillMode: Image.PreserveAspectCrop; clip: true
            asynchronous: true; retainWhileLoading: true
            source: {
                // Local profiles have no individual artwork. Keep the fallback stable across renames.
                const ids = Covers.covers
                let index = 0
                for (let i=0; i<heading.profileId.length; ++i)
                    index = (31*index + heading.profileId.charCodeAt(i)) % ids.length
                const cover = heading.profileId ? ids[index].id : (view.fixture.coverId || "mountains")
                return "assets/server/covers/" + cover + "/summer/sunset.jpg"
            }
        }
        ColumnLayout {
            Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 3
            Head {
                text: title; textFormat: Text.PlainText
                font.pixelSize: 14; font.weight: Font.Bold; wrapMode: Text.Wrap
            }
            Note { text: description; font.pixelSize: 11; textFormat: Text.PlainText; Layout.minimumWidth: 0; wrapMode: Text.Wrap }
        }
        Label {
            visible: selected
            text: view.words("Выбран","Selected"); color: view.theme[16]; font.pixelSize: 10; font.weight: Font.DemiBold
        }
    }
    component Panel: Rectangle {
        default property alias entries: group.data
        Layout.fillWidth: true
        implicitHeight: group.implicitHeight + 24
        radius: 13; color: view.surface; border.color: view.edge
        ColumnLayout { id: group; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 12; spacing: 9 }
    }
    ColumnLayout {
        x: view.contentMargin; y: view.contentMargin
        width: Math.max(0,view.availableWidth - view.contentMargin * 2 - (implicitHeight+y>view.availableHeight ? 12 : 0))
        spacing: view.compact ? 11 : 15
        GridLayout {
            id: header
            objectName: "serverCatalogueHeader"
            columns: width >= 900 ? 2 : 1
            Layout.fillWidth: true; rowSpacing: 8; columnSpacing: 10
            RowLayout {
                Layout.fillWidth: true; spacing: 10
                Rectangle {
                    visible: view.hasProfiles
                    Layout.preferredWidth: 83; Layout.preferredHeight: 49
                    color: view.theme[11]; border.color: view.theme[5]; radius: 8; clip: true
                    Image {
                        objectName: "serverCatalogueArtwork"
                        anchors.fill: parent; anchors.margins: 1
                        readonly property color backdrop: Qt.tint(view.theme[1],Qt.alpha(view.theme[13],.66))
                        source: view.hasProfiles ? "image://witherbanner/" + (view.fixture.coverId || "mountains") + "/" +
                            backdrop.toString().slice(-6) + "/" + view.coverSeason : ""
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true; retainWhileLoading: true
                        sourceSize: Qt.size(88,50)
                        Accessible.name: view.fixture.coverName
                    }
                    HoverHandler { id: coverHover }
                    WitherHint { visible: coverHover.hovered; text: view.fixture.coverName }
                }
                ColumnLayout {
                    Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 3
                    Head {
                        objectName: "serverCatalogueTitle"
                        text: view.words("Мои серверы","My servers")
                        font.pixelSize: 23; font.weight: Font.Bold
                    }
                    Note {
                        objectName: "serverCatalogueCounts"
                        text: view.hasProfiles ? view.words("Всего: %1   ·   В работе: %2   ·   Остановлены: %3",
                              "Total: %1   ·   Running: %2   ·   Stopped: %3").arg(view.profiles.length)
                              .arg(view.runningProfiles).arg(view.profiles.length - view.runningProfiles)
                            : view.words("Создайте сервер или импортируйте готовую сборку.","Create a server or import a server pack.")
                        font.pixelSize: 11
                    }
                }
            }
            Flow {
                objectName: "CatalogueView"
                Layout.fillWidth: header.columns === 1
                Layout.preferredWidth: header.columns === 2 ? implicitWidth : 0
                spacing: 6
                Action { objectName: "OpenCatalogueServer"; text: view.words("Открыть сервер","Open server"); glyph: "Chevron"
                    visible: view.hasProfiles; enabled: !view.local || view.localInstalled
                    highlightedAction: true
                    onClicked: {
                        // Keep the overview available during preparation, without changing profiles.
                        if (view.localBusy) view.openServer(0)
                        else view.routeTile(view.local ? view.vanillaControl.selectedProfile : "",0)
                    }
                }
                Action { objectName: "CreateCatalogueServer"; text: view.words("Создать сервер","Create server"); glyph: "Add"
                    highlightedAction: !view.hasProfiles; enabled: !view.preparing && !view.localBusy && (!view.local || !view.vanillaControl.running)
                    onClicked: view.openWizard("create") }
                Action { objectName: "PrepareServerFromPrism"; text: view.words("Из Prism","From Prism")
                    visible: view.local; enabled: view.local && !view.localBusy && !view.preparing && !view.vanillaControl.running
                    onClicked: prismFolder.open() }
                Action { objectName: "ImportCatalogueServer"; text: view.words("Импортировать сборку","Import pack"); glyph: "TrayDownload"
                    enabled: !view.localBusy && !view.preparing && (!view.local || !view.vanillaControl.running)
                    onClicked: view.openWizard("import") }
            }
        }

        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: view.edge }
        RowLayout {
            Layout.fillWidth: true
            visible: view.hasProfiles
            spacing: 8
            ColumnLayout {
                Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 4
                RowLayout {
                    Head { text: view.words("Список","Profiles"); font.pixelSize: 15; font.bold: true; Layout.fillWidth: false }
                    Note { text: view.matchingProfiles.length + view.words(" из "," of ") + view.profiles.length; font.pixelSize: 11 }
                }
                Note {
                    visible: !!view.featured
                    text: view.featured ? view.words("Выбран: %1","Selected: %1").arg(view.featured.name) : ""
                    textFormat: Text.PlainText; font.pixelSize: 11; wrapMode: Text.Wrap; Layout.minimumWidth: 0
                }
            }
            TextField {
                Layout.preferredWidth: view.compact ? 180 : 245; Layout.minimumWidth: 150; font.pixelSize: 12
                Layout.preferredHeight: 36; leftPadding: 32
                LibraryGlyph { name: "Search"; ink: view.theme[15]; anchors.left: parent.left; anchors.leftMargin: 9; anchors.verticalCenter: parent.verticalCenter; width: 14; height: 14 }
                text: view.query; onTextEdited: view.query = text
                objectName: "serverCatalogueSearch"; placeholderText: view.words("Поиск по серверам","Search servers"); Accessible.name: placeholderText
                color: view.theme[14]; placeholderTextColor: view.theme[15]; selectByMouse: true
                background: Rectangle { color: view.surface; border.color: parent.activeFocus ? view.theme[16] : view.edge; radius: 8 }
            }
            WpfSettingsChoice { theme: view.theme;
                Layout.preferredWidth: 146; Layout.minimumWidth: 135; font.pixelSize: 11
                Layout.preferredHeight: 36; rightPadding: 28
                indicator: LibraryGlyph { name: "Chevron"; ink: view.theme[15]; width: 15; height: 15; rotation: 90; x: parent.width-23; anchors.verticalCenter: parent.verticalCenter }
                objectName: "serverCatalogueFilter"; model: [view.words("Все состояния","All states"),view.words("В работе","Running"),view.words("Остановлены","Stopped")]; currentIndex: view.filter
                onActivated: index => view.filter = index
                Accessible.name: view.words("Состояние сервера","Server state"); palette.buttonText: view.theme[14]
                palette.window: view.theme[3]; palette.base: view.theme[3]; palette.text: view.theme[14]
                background: Rectangle { color: view.surface; border.color: parent.activeFocus ? view.theme[16] : view.edge; radius: 8 }
            }
        }
        Flow {
            id: cards
            Layout.topMargin: 0
            visible: view.hasProfiles || view.progress >= 0
            Layout.fillWidth: true
            spacing: 10
            readonly property real cardWidth: Math.floor((width + spacing) / Math.min(3, Math.max(1, Math.floor((width + spacing) / 270))) - spacing)
            Panel {
                objectName: "serverCatalogueTile"; visible: !view.local && view.found
                width: cards.cardWidth; height: Math.max(131,implicitHeight)
                border.color: view.theme[16]
                ServerHeading { Layout.fillWidth: true; title: view.name; description: view.readiness; selected: true }
                RowLayout {
                    Layout.fillWidth: true
                    StatusPill { text: view.status; online: view.running }
                    Note { text: view.fixture.address + ":" + view.fixture.port; font.family: Qt.platform.os === "windows" ? "Consolas" : (Qt.platform.os === "osx" ? "Menlo" : "monospace"); font.pixelSize: 11; horizontalAlignment: Text.AlignRight; elide: Text.ElideRight; maximumLineCount: 1 }
                }
                Rectangle { Layout.fillWidth: true; Layout.topMargin: 3; Layout.bottomMargin: 0; Layout.preferredHeight: 1; color: view.edge }
                RowLayout {
                    Layout.fillWidth: true
                    Action { Layout.fillWidth: true; implicitWidth: 103; leftPadding: 7; rightPadding: 7; font.pixelSize: 11; glyph: view.running ? "Stop" : "Play"; text: view.running ? view.words("Остановить","Stop") : view.words("Запустить","Start"); highlightedAction: true; onClicked: view.toggleServer() }
                    Action { glyph: "Terminal"; text: view.words("Консоль","Console"); Layout.fillWidth: true; implicitWidth: 103; leftPadding: 7; rightPadding: 7; font.pixelSize: 11; onClicked: view.openServer(1) }
                    Action { glyph: "More"; implicitWidth: 34; leftPadding: 0; rightPadding: 0; Accessible.name: view.words("Действия сервера","Server actions"); onClicked: previewMenu.open()
                        WMenu { theme: view.theme; id: previewMenu; MenuItem { text: view.words("Открыть сервер","Open server"); onTriggered: view.openServer(0) }
                            MenuItem { text: view.words("Настройки","Settings"); onTriggered: view.openServer(10) } }
                    }
                }
            }
            Repeater {
                model: view.local ? view.matchingProfiles : []
                Panel {
                    id: card
                    required property var modelData
                    readonly property string profileId: modelData.id
                    readonly property bool available: !view.localBusy && (!view.local || modelData.selected || !view.vanillaControl.running)
                    objectName: "serverCatalogueTile"
                    width: cards.cardWidth; height: Math.max(131,implicitHeight)
                    border.color: view.local && modelData.selected ? view.theme[16] : view.edge
                    RowLayout {
                        Layout.fillWidth: true
                        Action {
                            objectName: "SelectServerTile"
                            implicitHeight: Math.max(52, profileHeading.implicitHeight)
                            Layout.minimumHeight: implicitHeight
                            contentItem: ServerHeading {
                                id: profileHeading
                                title: card.modelData.name; profileId: card.modelData.id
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
                        Layout.fillWidth: true
                        StatusPill { text: view.stateLabel(card.modelData.running); online: card.modelData.running }
                        Note { visible: card.modelData.selected; text: view.fixture.address + ":" + view.fixture.port; font.family: Qt.platform.os === "windows" ? "Consolas" : (Qt.platform.os === "osx" ? "Menlo" : "monospace"); font.pixelSize: 11; horizontalAlignment: Text.AlignRight; elide: Text.ElideRight; maximumLineCount: 1 }
                    }
                    Rectangle { Layout.fillWidth: true; Layout.topMargin: 3; Layout.bottomMargin: 0; Layout.preferredHeight: 1; color: view.edge }
                    RowLayout {
                        Layout.fillWidth: true
                        Action {
                            objectName: "ServerTilePower"; Layout.fillWidth: true; implicitWidth: 103
                            leftPadding: 7; rightPadding: 7; glyph: card.modelData.running ? "Stop" : "Play"
                            text: card.modelData.running ? view.words("Остановить","Stop") : view.words("Запустить","Start")
                            Accessible.name: text + ": " + card.modelData.name
                            secondary: !card.modelData.selected; enabled: card.available; highlightedAction: true
                            onClicked: view.routeTile(card.profileId,-1)
                        }
                        Action {
                            objectName: "ServerTileConsole"; glyph: "Terminal"; text: view.words("Консоль","Console")
                            Layout.fillWidth: true; implicitWidth: 103; leftPadding: 7; rightPadding: 7
                            Accessible.name: text + ": " + card.modelData.name
                            enabled: card.available; onClicked: view.routeTile(card.profileId,1)
                        }
                        Action {
                            objectName: "ServerTileMenu"; glyph: "More"; implicitWidth: 34
                            leftPadding: 0; rightPadding: 0; enabled: card.available
                            Accessible.name: view.words("Действия сервера","Server actions") + ": " + card.modelData.name
                            onClicked: tileMenu.open()
                            WMenu {
                                id: tileMenu; theme: view.theme
                                MenuItem {
                                    objectName: "ServerTileOpenItem"; text: view.words("Открыть сервер","Open server")
                                    enabled: card.available; onTriggered: view.routeTile(card.profileId,0)
                                }
                                MenuItem {
                                    objectName: "ServerTileSettingsItem"; text: view.words("Настройки","Settings")
                                    enabled: card.available; onTriggered: view.routeTile(card.profileId,10)
                                }
                            }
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
            Head { text: view.hasProfiles ? view.words("Серверы не найдены","No matching servers") : view.words("Пока нет серверов","No servers yet"); horizontalAlignment: Text.AlignHCenter }
            Action { visible: view.hasProfiles; text: view.words("Сбросить поиск и фильтр","Clear search and filter"); Layout.alignment: Qt.AlignHCenter; onClicked: view.resetFilter() }
        }
        Note { visible: view.local && view.vanillaControl.notice !== ""; text: view.local ? view.vanillaControl.notice : "" }
        Action { visible: view.localBusy; text: "Отменить подготовку"; onClicked: view.vanillaControl.cancel() }
        Note { font.pixelSize: 11; text: view.local ? "У каждого сервера своя папка. Запускать можно по одному на 127.0.0.1:25565. Для запуска нужны подходящая Java и подтверждение EULA." : view.words("Предпросмотр: запуск, подготовка и импорт не меняют файлы сервера.","Preview: start, setup, and import do not modify server files.") }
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
