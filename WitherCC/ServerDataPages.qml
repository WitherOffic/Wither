import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs as Native
import "LibraryArtwork.js" as Art

ColumnLayout {
    id: view
    required property var theme
    required property var draft
    property var controller: null
    property var preferences: null
    property var settingsBridge: null
    property string launcherVersion: ""
    property var consoleModel: null
    readonly property string profileId: controller ? controller.selectedProfile : ""
    property var addonSnapshot: ({})
    property var fileSnapshot: ({})
    property var logSnapshot: ({})
    function refreshRealPage() {
        if (!controller || !profileId) return
        if (tab === 2) addonSnapshot = controller.serverAddons(profileId)
        if (tab === 6) fileSnapshot = selectedFile >= 0 ? controller.serverConfigPreview(profileId,fileNames[selectedFile]) : ({})
        if (tab === 9) logSnapshot = controller.serverJournalTail(profileId)
    }
    onProfileIdChanged: { selectedFile = -1; refreshRealPage() }
    onTabChanged: {
        if (tab !== 2 && controller && controller.addonImport.profile) controller.dismissAddonImport()
        refreshRealPage()
    }
    onSelectedFileChanged: refreshRealPage()
    Component.onCompleted: refreshRealPage()
    required property string serverName
    required property int tab
    required property real viewportHeight
    required property var themeNames
    required property int currentTheme
    signal openTab(int tab)
    signal selectTheme(int index)
    signal requestGuide()

    property int sourceIndex: 0
    property int addonFilter: 0
    property string addonQuery: ""
    property var installedAddons: []
    function loadAddonFixture(json: string) { installedAddons = JSON.parse(json) }
    readonly property var allAddons: controller ? (addonSnapshot.items || []) : installedAddons
    readonly property int installedCount: allAddons.length
    readonly property var visibleAddons: {
        const rows = view.allAddons
        const filter = view.addonFilter
        const query = view.addonQuery.trim().toLowerCase()
        const result = []
        for (let i = 0; i < rows.length; i++) {
            const addon = rows[i]
            const matchesKind = filter === 0 || (filter === 1 && addon.enabled) ||
                (filter === 2 && !addon.enabled) || (filter === 3 && addon.kind === "Клиентский") ||
                (filter === 4 && addon.kind === "Плагин")
            if (matchesKind && (query === "" || (addon.name + " " + (addon.file || "")).toLowerCase().indexOf(query) !== -1))
                result.push(addon)
        }
        return result
    }
    property int selectedFile: -1
    readonly property var fileNames: ["eula.txt", "server.properties"]
    readonly property var fileSamples: ["# Тестовый файл\neula=false", "# Тестовый файл\nmotd=Лесная долина\nserver-port=25565\nmax-players=20"]
    property bool restoreExpanded: false
    property int logKind: 0
    property bool importantOnly: false
    property string logQuery: ""
    readonly property var managerLog: [[false, "[INFO] Выбран сервер: Лесная долина"], [true, "[WARN] Не найдена сборка сервера"]]
    readonly property var visibleLog: {
        const result = []
        const query = view.logQuery.trim().toLowerCase()
        const important = view.importantOnly
        const rows = view.controller ? (view.logKind === 0 ? (view.logSnapshot.rows || []) : []) : (view.logKind === 1 ? view.managerLog : [])
        for (let i = 0; i < rows.length; i++) {
            const row = rows[i]
            if ((!important || row[0]) && (query === "" || row[1].toLowerCase().indexOf(query) !== -1))
                result.push(row)
        }
        return result
    }
    property int settingsTab: 0
    readonly property var titles: ["Основные", "Оформление", "О программе"]

    readonly property real tallPanel: Math.max(360, viewportHeight - 243)
    spacing: 10
    Loader {
        objectName: "serverDataTabLoader"
        Layout.fillWidth: true
        sourceComponent: view.tab === 2 ? addons : view.tab === 6 ? files : view.tab === 7 ? backups
                       : view.tab === 8 ? scheduler : view.tab === 9 ? logs : settings
    }

    component Head: Label { color: view.theme[14]; font.weight: Font.DemiBold; Layout.fillWidth: true; elide: Text.ElideRight }
    component Note: Label { color: view.theme[15]; Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 12 }
    component Action: WButton { theme: view.theme }
    component Field: TextField {
        color: view.theme[14]; placeholderTextColor: view.theme[15]; selectByMouse: true
        background: Rectangle { radius: 8; color: view.theme[11]; border.color: parent.activeFocus ? view.theme[16] : view.theme[5] }
    }
    component Select: WpfSettingsChoice { theme: view.theme;
        Layout.fillWidth: true; Layout.minimumWidth: 130; implicitHeight: 32
        palette.button: view.theme[11]; palette.window: view.theme[3]; palette.base: view.theme[3]
        palette.buttonText: view.theme[14]; palette.text: view.theme[14]
        background: Rectangle { radius: 8; color: view.theme[11]; border.color: parent.activeFocus ? view.theme[16] : view.theme[5] }
    }
    component Plate: Rectangle {
        default property alias entries: group.data
        radius: 13; color: view.theme[3]; border.color: view.theme[5]
        Layout.fillWidth: true; Layout.alignment: Qt.AlignTop
        implicitHeight: group.implicitHeight + 24
        ColumnLayout { id: group; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 12; spacing: 8 }
    }
    component Rule: Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: view.theme[5] }
    component Empty: Note { horizontalAlignment: Text.AlignHCenter; topPadding: 8; bottomPadding: 8 }
    component NumberField: ColumnLayout {
        id: numberField
        required property string title
        required property int value
        property int maximum: 9999
        signal edited(int next)
        Layout.fillWidth: true
        Note { text: numberField.title }
        Field {
            id: numberInput
            Layout.fillWidth: true; Accessible.name: numberField.title
            validator: IntValidator { bottom: 0; top: numberField.maximum }
            Binding { target: numberInput; property: "text"; value: String(numberField.value); when: !numberInput.activeFocus; restoreMode: Binding.RestoreNone }
            onTextEdited: { if (acceptableInput) numberField.edited(Number(text)) }
            onActiveFocusChanged: { if (!activeFocus && !acceptableInput) text = String(numberField.value) }
        }
    }
    component BackupFields: RowLayout {
        Layout.fillWidth: true
        NumberField { title: "Интервал копий, ч"; value: view.draft.backupHours; onEdited: next => view.draft.backupHours = next }
        NumberField { title: "Хранить копий"; value: view.draft.retention; onEdited: next => view.draft.retention = next }
    }
    component Toggle: RowLayout {
        id: toggle
        required property string title
        required property bool checked
        signal toggled(bool next)
        Layout.fillWidth: true
        Head { text: toggle.title }
        Switch {
            id: control
            checked: toggle.checked; Accessible.name: toggle.title; onToggled: toggle.toggled(checked)
            implicitWidth: 48; implicitHeight: 30
            indicator: Rectangle {
                x: 3; y: (control.height - height) / 2
                width: 40; height: 22; radius: 11
                color: control.checked ? view.theme[13] : view.theme[11]
                border.color: control.activeFocus || control.checked ? view.theme[16] : view.theme[6]
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    x: control.visualPosition * (parent.width - width - 8) + 4
                    width: 14; height: 14; radius: 7
                    color: control.checked ? view.theme[16] : view.theme[15]
                }
            }
        }
    }
    component SettingsRow: RowLayout {
        id: setting
        required property string title
        property string description: ""
        Layout.fillWidth: true
        ColumnLayout {
            Layout.fillWidth: true; spacing: 3
            Head { text: setting.title }
            Note { text: setting.description; visible: text.length > 0 }
        }
    }

    Component {
        id: addons
        ColumnLayout {
            id: mods
            objectName: "serverAddonsPage"
            spacing: 9
            property int selectedRow: -1
            readonly property alias addonDetailsDialog: details
            readonly property alias addonImportDialog: importForm
            readonly property alias addonCatalogDialog: finder
            readonly property alias curseForgeDialog: curseNotice
            readonly property var catalog: view.controller ? view.controller.addonCatalog : ({})
            property string catalogFeedback: ""
            function openCatalogue() {
                if (!view.controller || !view.profileId || finder.visible) return
                finder.boundProfile = view.profileId
                finder.selection = ""
                findText.text = ""
                finder.open()
            }
            readonly property bool canChange: !!view.profileId && !!view.controller && view.addonSnapshot.ok
                                              && !view.controller.running && !view.controller.busy
            readonly property string versionLabel: {
                if (!view.controller) return "Vanilla 1.21.1"
                const profile = view.controller.profiles.find(row => row.id === view.profileId)
                return profile ? (profile.loader + " " + profile.game).trim() : ""
            }
            Rectangle {
                id: hero
                Layout.fillWidth: true; Layout.preferredHeight: 162; Layout.bottomMargin: 4
                radius: 17; clip: true; color: Art.tone(view.theme,"#292139")
                Image {
                    anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.right: parent.right
                    width: parent.width * 0.67; source: "assets/server/mod-catalogue.png"
                    fillMode: Image.PreserveAspectCrop; horizontalAlignment: Image.AlignRight
                }
                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient { orientation: Gradient.Horizontal
                        GradientStop { position: 0.0; color: hero.color }
                        GradientStop { position: 0.49; color: Qt.alpha(hero.color,.81) }
                        GradientStop { position: 0.78; color: Qt.alpha(hero.color,0) }
                    }
                }
                Canvas {
                    anchors.fill: parent
                    property color surround: view.theme[0]
                    onSurroundChanged: requestPaint()
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                    onPaint: {
                        const ctx=getContext("2d"); const r=17
                        ctx.reset(); ctx.clearRect(0,0,width,height); ctx.fillStyle=surround
                        function corner(x,y,sx,sy) {
                            ctx.save(); ctx.translate(x,y); ctx.scale(sx,sy)
                            ctx.beginPath(); ctx.moveTo(0,0); ctx.lineTo(r,0); ctx.quadraticCurveTo(0,0,0,r)
                            ctx.closePath(); ctx.fill(); ctx.restore()
                        }
                        corner(0,0,1,1); corner(width,0,-1,1); corner(0,height,1,-1); corner(width,height,-1,-1)
                    }
                }
                Rectangle { anchors.fill: parent; radius: 17; color: "transparent"; border.color: view.theme[5] }
                ColumnLayout {
                    anchors.left: parent.left; anchors.leftMargin: 19; anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(parent.width-38,Math.max(240,(parent.width-38)*.48))
                    spacing: 5
                    Note { text: "КАТАЛОГ ДОПОЛНЕНИЙ"; font.letterSpacing: 1.3; color: view.theme[16]; font.bold: true; font.pixelSize: 10 }
                    Head { text: "Собери свой сервер"; font.pixelSize: 26; font.bold: true; font.letterSpacing: -1; Layout.topMargin: 2 }
                    Note { text: "Моды и плагины из Modrinth и CurseForge прямо в менеджере."; Layout.bottomMargin: 3 }
                    Action { text: "Открыть каталог"; highlightedAction: true; wpfGlyph: "Link"; implicitHeight: 32; font.pixelSize: 12; font.bold: true
                        objectName: "ServerModrinthCatalogue"; enabled: !!view.profileId
                        onClicked: mods.openCatalogue() }
                }
            }
            RowLayout {
                Layout.fillWidth: true; spacing: 8; Layout.bottomMargin: 2
                Rectangle {
                    radius: 10; color: "transparent"; border.color: view.theme[5]
                    implicitWidth: sources.implicitWidth+6; implicitHeight: 35
                    RowLayout {
                        id: sources
                        anchors.centerIn: parent; spacing: 2
                        Repeater {
                            model: ["Установлено", "Modrinth", "CurseForge"]
                            Action {
                                required property int index
                                required property string modelData
                                padding: 8; implicitHeight: 29; font.pixelSize: 11; font.bold: true
                                text: modelData; selected: index === view.sourceIndex
                                objectName: "ServerAddonSource" + index
                                enabled: index === 0 || !!view.profileId
                                background: Rectangle {
                                    radius: 9
                                    color: parent.selected ? view.theme[13] : parent.hovered && parent.enabled ? view.theme[12] : "transparent"
                                    border.color: parent.activeFocus ? view.theme[16] : "transparent"
                                }
                                onClicked: {
                                    if (index === 0) { view.sourceIndex = 0; view.addonQuery = "" }
                                    else if (index === 1) mods.openCatalogue()
                                    else curseNotice.open()
                                }
                            }
                        }
                    }
                }
                Item { Layout.fillWidth: true }
                Field { objectName: "ModSearch"; Layout.preferredWidth: mods.width < 700 ? 144 : 205; Layout.minimumWidth: 80
                    implicitHeight: 35; font.pixelSize: 12; placeholderText: "Найти дополнение"; Accessible.name: "Поиск модов"
                    text: view.addonQuery; onTextEdited: view.addonQuery = text
                    background: Rectangle { radius: 10; color: view.theme[1]; border.color: parent.activeFocus ? view.theme[16] : view.theme[5] }
                }
                Action {
                    objectName: "ServerImportJar"
                    text: "Импорт JAR"; wpfGlyph: "Add"; implicitHeight: 32; font.bold: true; font.pixelSize: 12
                    enabled: mods.canChange
                    onClicked: {
                        addPicker.profile = view.profileId
                        addPicker.open()
                    }
                }

            }
            RowLayout {
                Layout.fillWidth: true; spacing: 7; Layout.bottomMargin: 2
                visible: view.sourceIndex === 0
                Rectangle {
                    visible: !!mods.versionLabel; implicitWidth: badge.implicitWidth+14; implicitHeight: 22
                    radius: 10; border.color: view.theme[5]; color: view.theme[11]
                    Label { id: badge; anchors.centerIn: parent; text: mods.versionLabel; textFormat: Text.PlainText
                        font.pixelSize: 10; color: view.theme[15] }
                }
                Select {
                    id: filter
                    Layout.fillWidth: false; Layout.preferredWidth: 140; implicitHeight: 30
                    Accessible.name: "Фильтр дополнений"; model: ["Все файлы", "Включённые", "Отключённые", "Клиентские", "Плагины"]
                    currentIndex: view.addonFilter; onActivated: index => view.addonFilter = index
                    background: Rectangle { radius: 9; color: view.theme[0]; border.color: filter.activeFocus ? view.theme[16] : view.theme[5] }
                    indicator: LibraryGlyph { x: filter.width - width - 8; y: (filter.height - height)/2
                        width: 14; height: 14; name: "ChevronDown"; ink: view.theme[15] }
                }
                Item { Layout.fillWidth: true }
                Action { wpfGlyph: "Refresh"; padding: 2; Layout.preferredWidth: 32; Layout.preferredHeight: 30
                    contentItem: Item { LibraryGlyph { anchors.centerIn: parent; width: 15; height: 15; name: "Refresh"; ink: view.theme[14] } }
                    Accessible.name: "Обновить список модов и плагинов"; enabled: !!view.profileId; onClicked: view.refreshRealPage() }
            }
            RowLayout {
                Layout.fillWidth: true
                Head { text: ["УСТАНОВЛЕНО", "MODRINTH", "CURSEFORGE"][view.sourceIndex]; font.pixelSize: 10; font.bold: true; font.letterSpacing: 1.3; color: view.theme[15] }
                Note { visible: view.sourceIndex === 0; text: String(view.visibleAddons.length); font.pixelSize: 11; Layout.fillWidth: false }
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: list.implicitHeight+2
                radius: 14; border.color: view.theme[5]; color: view.theme[3]; clip: true
                ColumnLayout {
                    id: list
                    anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 1
                    spacing: 0
                    Note {
                        Layout.fillWidth: true; Layout.minimumHeight: 25
                        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                        visible: view.sourceIndex !== 0 || !view.visibleAddons.length
                        text: view.sourceIndex !== 0 ? "Каталог пока не подключён." :
                              view.controller && !view.addonSnapshot.ok ? "Не удалось прочитать список файлов" :
                              view.allAddons.length ? "По этому фильтру ничего не найдено" : "Модов и плагинов пока нет"
                    }
                    Repeater {
                        objectName: "serverAddonRows"
                        model: view.sourceIndex === 0 ? view.visibleAddons : []
                        delegate: Rectangle {
                            id: row
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true; Layout.preferredHeight: 62
                            color: mods.selectedRow === index ? view.theme[13] : pointer.hovered ? Art.tone(view.theme,"#2C2338") : "transparent"
                            HoverHandler { id: pointer }
                            TapHandler { onTapped: mods.selectedRow = row.index }
                            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.theme[5] }
                            RowLayout {
                                anchors.fill: parent; anchors.leftMargin: 13; anchors.rightMargin: 13; spacing: 10
                                Rectangle {
                                    Layout.preferredWidth: 38; Layout.preferredHeight: 38; radius: 10; color: view.theme[11]
                                    LibraryGlyph { anchors.centerIn: parent; width: 18; height: 18; name: "Add"; ink: view.theme[15] }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 4
                                    Head { text: row.modelData.name; textFormat: Text.PlainText }
                                    Note { text: "JAR  ·  " + row.modelData.kind; font.pixelSize: 11; textFormat: Text.PlainText; elide: Text.ElideRight }
                                }
                                Action {
                                    id: stateToggle
                                    objectName: "ServerAddonSwitch" + row.index
                                    enabled: mods.canChange && !!row.modelData.revision
                                    readonly property bool fileEnabled: !!row.modelData.enabled
                                    implicitWidth: 46; implicitHeight: 30; padding: 2
                                    Accessible.name: (fileEnabled ? "Отключить " : "Включить ") + row.modelData.name
                                    background: Item {}
                                    contentItem: Item { Rectangle {
                                        anchors.centerIn: parent; width: 42; height: 22; radius: 11
                                        color: stateToggle.fileEnabled ? view.theme[13] : view.theme[11]
                                        border.color: stateToggle.fileEnabled || stateToggle.activeFocus ? view.theme[16] : view.theme[6]
                                        Rectangle {
                                            width: 14; height: 14; radius: 7; anchors.verticalCenter: parent.verticalCenter
                                            x: stateToggle.fileEnabled ? parent.width-width-4 : 4
                                            color: stateToggle.fileEnabled ? view.theme[16] : view.theme[15]
                                        }
                                    } }
                                    onClicked: {
                                        if (!enabled) return
                                        const item = row.modelData
                                        view.controller.setServerAddonEnabled(view.profileId,item.folder,item.file,item.revision,!item.enabled)
                                        view.refreshRealPage()
                                    }
                                }
                                Action {
                                    objectName: "ServerAddonDetails" + row.index; text: "Подробнее"; Layout.minimumWidth: 96; implicitHeight: 32
                                    onClicked: { mods.selectedRow = row.index; details.addon = row.modelData; details.open() }
                                }
                            }
                        }
                    }
                }
            }
            Native.FileDialog {
                id: addPicker
                title: "Выберите моды или плагины"
                fileMode: Native.FileDialog.OpenFiles
                nameFilters: ["Файлы JAR (*.jar)"]
                property string profile: ""
                onAccepted: if (view.controller && profile === view.profileId)
                    view.controller.prepareAddonImport(profile, selectedFiles)
            }
            function presentImport() {
                if (!view.controller) return
                const state = view.controller.addonImport
                if (state.profile && state.profile === view.profileId && !importForm.visible) {
                    importForm.snapshot = state
                    if (curseNotice.visible && state.provider === "CurseForge") curseNotice.close()
                    allDisabled.checked = !!state.unsupported || !!state.forceDisabled
                    importForm.open()
                } else if (!state.profile) {
                    if (importForm.visible) importForm.close()
                    view.refreshRealPage()
                }
            }
            Connections {
                target: view.controller ?? null
                function onAddonImportChanged() { mods.presentImport() }
            }
            Component.onCompleted: Qt.callLater(mods.presentImport)
            Connections {
                target: view
                function onProfileIdChanged() {
                    if (finder.visible) finder.reject()
                    if (curseNotice.visible) curseNotice.reject()
                }
            }
            Native.FolderDialog {
                id: curseFolder
                title: "Папка со скачанными JAR"
                property string boundProfile: ""
                onAccepted: if (curseNotice.visible && boundProfile === view.profileId) curseNotice.verifyFolder(selectedFolder)
            }
            WDialog {
                id: curseNotice
                objectName: "ServerCurseForgeDialog"
                theme: view.theme; title: "Каталог CurseForge"; emblem: "Layers"; surfaceColor: view.theme[8]
                width: Math.min(780, parent ? Math.max(0,parent.width - 30) : 780)
                readonly property var state: view.controller?.curseForge || ({})
                property bool checking: false
                function verifyFolder(folder: url): bool {
                    if (!view.controller || !visible || !mods.canChange || !view.controller.prepareCurseForge(view.profileId,folder)) return false
                    checking = true
                    return true
                }
                onOpened: { checking=false; curseQuery.clear() }
                onClosed: if (view.controller) view.controller.clearCurseForge()
                Connections {
                    target: view.controller ?? null
                    function onChanged() {
                        if (curseNotice.checking && !view.controller.busy) curseNotice.checking=false
                    }
                }
                contentItem: ColumnLayout {
                    spacing: 7
                    Note {
                        Layout.fillWidth: true
                        text: curseNotice.state.available ?
                            "Minecraft " + (curseNotice.state.game || "") + " · " + (curseNotice.state.loader || "") :
                            "Каталог недоступен. Для поиска нужен разрешённый ключ CurseForge API и совместимый сервер."
                        textFormat: Text.PlainText
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: !!curseNotice.state.available
                        spacing: 8
                        RowLayout {
                            Layout.fillWidth: true
                            Field {
                                id: curseQuery; objectName: "ServerCurseForgeQuery"
                                placeholderText: "Название мода или плагина"; maximumLength: 120
                                Layout.fillWidth: true
                                onAccepted: if (curseSearch.enabled) curseSearch.clicked()
                            }
                            Action {
                                id: curseSearch; objectName: "ServerCurseForgeSearch"; text: "Найти"
                                enabled: !!curseQuery.text.trim() && !curseNotice.state.phase && !curseNotice.checking
                                onClicked: view.controller.queryCurseForge(view.profileId,"search",curseQuery.text,0,0)
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Select {
                                id: curseProjects; objectName: "ServerCurseForgeProjects"
                                displayText: currentIndex<0 ? "Выберите проект" : currentText
                                Layout.fillWidth: true; textRole: "name"; valueRole: "id"
                                model: curseNotice.state.projects || []
                                Accessible.name: "Найденные проекты CurseForge"
                            }
                            Action {
                                objectName: "ServerCurseForgeReleases"; text: "Посмотреть выпуски"
                                enabled: curseProjects.currentIndex>=0 && !curseNotice.state.phase && !curseNotice.checking
                                onClicked: view.controller.queryCurseForge(view.profileId,"releases","",curseProjects.currentValue,0)
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Select {
                                id: curseReleases; objectName: "ServerCurseForgeReleaseChoice"
                                displayText: currentIndex<0 ? "Выберите выпуск" : currentText
                                Layout.fillWidth: true; textRole: "name"; valueRole: "id"
                                model: curseNotice.state.releases || []
                                Accessible.name: "Стабильный выпуск CurseForge"
                            }
                            Action {
                                objectName: "ServerCurseForgePlan"; text: "Проверить зависимости"
                                enabled: curseReleases.currentIndex>=0 && !curseNotice.state.phase && !curseNotice.checking &&
                                    curseNotice.state.releases[curseReleases.currentIndex].project === curseProjects.currentValue
                                onClicked: view.controller.queryCurseForge(view.profileId,"plan","",
                                    curseProjects.currentValue,curseReleases.currentValue)
                            }
                        }
                        Note {
                            text: (curseNotice.state.error || "") || (curseNotice.state.phase ? "Читаю каталог CurseForge…" : "")
                            textFormat: Text.PlainText
                            visible: !!text
                        }
                        ScrollView {
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.min(144,cursePlan.implicitHeight)
                            contentWidth: availableWidth
                            visible: !!(curseNotice.state.plan || []).length
                            Note {
                                id: cursePlan; width: parent.width; textFormat: Text.PlainText
                                text: (curseNotice.state.plan || []).map(x => "• " + x.name +
                                    (x.restricted ? " · только вручную" : "")).join("\n")
                            }
                        }
                        Note {
                            visible: !!(curseNotice.state.plan || []).length
                            text: "Скачайте файлы разрешённым способом и укажите папку. Wither проверит точный размер и SHA-1; ничего не загрузит автоматически."
                        }
                        Note {
                            objectName: "ServerCurseForgeStatus"
                            visible: !!(curseNotice.state.plan || []).length && !!view.controller?.notice
                            text: view.controller?.notice || ""; textFormat: Text.PlainText
                        }
                    }
                    RowLayout {
                        Layout.alignment: Qt.AlignRight
                        Action {
                            text: "Открыть CurseForge"
                            onClicked: Qt.openUrlExternally("https://www.curseforge.com/minecraft")
                        }
                        Action {
                            visible: !curseNotice.state.available && !!mods.canChange
                            text: "Импортировать JAR"
                            onClicked: { curseNotice.close(); addPicker.profile=view.profileId; addPicker.open() }
                        }
                        Action {
                            objectName: "ServerCurseForgeFolder"; text: "Указать папку"
                            visible: !!(curseNotice.state.plan || []).length
                            enabled: mods.canChange && !curseNotice.checking
                            highlightedAction: true
                            onClicked: { curseFolder.boundProfile=view.profileId; curseFolder.open() }
                        }
                        Action {
                            visible: curseNotice.checking
                            text: "Отменить проверку"
                            onClicked: view.controller.cancel()
                        }
                        Action { text: "Закрыть"; enabled: !curseNotice.checking; onClicked: curseNotice.reject() }
                    }
                }
            }
            WDialog {
                id: finder
                objectName: "ServerAddonCatalogDialog"
                theme: view.theme; title: "Каталог Modrinth"; emblem: "Layers"; surfaceColor: view.theme[8]
                width: Math.min(960, parent ? Math.max(0, parent.width-36) : 960)
                property string boundProfile: ""
                property string selection: ""
                readonly property var rows: mods.catalog.rows || []
                readonly property var chosen: rows.find(row => row.id === selection)
                readonly property var plan: mods.catalog.project === selection && selection ? (mods.catalog.plan || []) : []
                property bool awaitingInitial: false
                property int selectedIndex: -1
                function pick(index) {
                    if (index >= 0 && index < rows.length) {
                        selectedIndex = index
                        selection = rows[index].id
                        projects.positionViewAtIndex(index,ListView.Contain)
                    }
                }
                function search() {
                    if (!view.controller || !mods.catalog.supported || mods.catalog.phase) return
                    selection = ""
                    view.controller.searchAddonCatalog(boundProfile,findText.text)
                }
                onOpened: {
                    findText.forceActiveFocus()
                    awaitingInitial = !!mods.catalog.phase && mods.catalog.supported
                    if (!awaitingInitial) search()
                }
                onClosed: {
                    awaitingInitial = false
                    if (view.controller) view.controller.clearAddonCatalog()
                }
                onRowsChanged: if (!selection && rows.length) pick(0)
                Connections {
                    target: view.controller ?? null
                    function onAddonCatalogChanged() {
                        if (finder.visible && finder.awaitingInitial && !mods.catalog.phase) {
                            finder.awaitingInitial = false
                            Qt.callLater(finder.search)
                        }
                    }
                }
                contentItem: ColumnLayout {
                    spacing: 8
                    Note {
                        text: (view.controller ? view.controller.name : "") + " · Minecraft "
                              + (mods.catalog.game || "") + " · " + (mods.catalog.loader || "") + " · "
                              + (mods.catalog.plugin ? "Плагины" : "Моды")
                        textFormat: Text.PlainText
                    }
                    Note {
                        visible: !mods.catalog.supported
                        text: "Для этого ядра и версии нет каталога совместимых дополнений."
                    }
                    RowLayout {
                        visible: !!mods.catalog.supported
                        Layout.fillWidth: true; spacing: 14
                        ColumnLayout {
                            Layout.fillWidth: true; Layout.preferredWidth: finder.width*.34
                            Layout.minimumWidth: Math.min(160, finder.width*.34)
                            Layout.alignment: Qt.AlignTop; spacing: 7
                            RowLayout {
                                Layout.fillWidth: true; spacing: 6
                                Field {
                                    id: findText
                                    objectName: "ServerCatalogQuery"
                                    Layout.fillWidth: true; Layout.minimumWidth: 42; implicitHeight: 34
                                    maximumLength: 100; Accessible.name: "Поиск модов и плагинов"
                                    background: Rectangle {
                                        radius: 8; color: view.theme[4]
                                        border.color: parent.activeFocus ? view.theme[16] : view.theme[5]
                                    }
                                    onAccepted: finder.search()
                                }
                                Action {
                                    objectName: "ServerCatalogSearch"
                                    text: "Найти"; implicitHeight: 34; enabled: !mods.catalog.phase
                                    onClicked: finder.search()
                                }
                            }
                            ListView {
                                id: projects
                                objectName: "ServerCatalogProjects"
                                Layout.fillWidth: true; clip: true
                                Layout.preferredHeight: Math.min(290,Math.max(92,(finder.parent ? finder.parent.height : 530)-270))
                                boundsBehavior: Flickable.StopAtBounds; model: finder.rows
                                activeFocusOnTab: true
                                Accessible.name: "Проекты Modrinth"
                                Keys.onDownPressed: finder.pick(Math.min(finder.selectedIndex+1,count-1))
                                Keys.onUpPressed: finder.pick(Math.max(0,finder.selectedIndex-1))
                                ScrollBar.vertical: ScrollBar {}
                                Rectangle {
                                    parent: projects; anchors.fill: parent; z: -1
                                    color: view.theme[4]; border.color: view.theme[5]
                                }
                                delegate: Action {
                                    id: projectRow
                                    required property var modelData
                                    required property int index
                                    width: ListView.view.width; height: 64
                                    objectName: "ServerCatalogRow"+index
                                    selected: finder.selection === modelData.id
                                    flatRail: true; text: modelData.title
                                    Accessible.name: text
                                    contentItem: RowLayout {
                                        spacing: 6
                                        Rectangle {
                                            Layout.preferredWidth: 34; Layout.preferredHeight: 34
                                            radius: 8; color: view.theme[11]
                                            Rectangle {
                                                anchors.centerIn: parent; rotation: 45
                                                width: 9; height: 9; color: "transparent"; border.color: view.theme[16]
                                            }
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: projectRow.text; textFormat: Text.PlainText
                                            color: view.theme[14]; font.pixelSize: 13; font.weight: Font.DemiBold
                                            elide: Text.ElideRight
                                        }
                                    }
                                    onClicked: { finder.pick(index); projects.forceActiveFocus() }
                                }
                            }
                            Note {
                                visible: !!text; text: mods.catalog.phase === "search" ? "Поиск на Modrinth…" :
                                    (mods.catalog.error && !mods.catalog.project ? mods.catalog.error :
                                    finder.rows.length ? "Найдено в этой выдаче: " + finder.rows.length : "Совместимые проекты не найдены.")
                                textFormat: Text.PlainText
                            }
                        }
                        Plate {
                            Layout.preferredWidth: finder.width*.60
                            Layout.minimumWidth: Math.min(200, finder.width*.52)
                            Layout.fillHeight: true
                            Head {
                                text: finder.chosen ? finder.chosen.title : "Выберите проект"
                                textFormat: Text.PlainText; font.pixelSize: 21
                            }
                            Note {
                                text: finder.chosen ? finder.chosen.summary : "Описание и список файлов появятся здесь. Отдельных окон не будет."
                                textFormat: Text.PlainText; maximumLineCount: 2; elide: Text.ElideRight
                            }
                            Action {
                                objectName: "ServerCatalogPrepare"
                                text: "Проверить версию и зависимости"; implicitHeight: 34; font.pixelSize: 12; font.bold: true
                                background: Rectangle {
                                    radius: 8; color: parent.hovered ? view.theme[12] : view.theme[11]
                                    border.color: parent.activeFocus ? view.theme[16] : view.theme[5]
                                }
                                visible: !!finder.chosen; enabled: !mods.catalog.phase
                                Layout.maximumWidth: parent.width
                                onClicked: view.controller.planAddonCatalog(finder.boundProfile,finder.selection)
                            }
                            ScrollView {
                                id: planScroll
                                visible: planBody.text !== ""
                                Layout.fillWidth: true
                                Layout.preferredHeight: Math.min(105,planBody.implicitHeight)
                                contentWidth: availableWidth; clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                Note {
                                    id: planBody; width: planScroll.availableWidth; textFormat: Text.PlainText
                                    text: mods.catalog.project !== finder.selection || !finder.selection ? "" :
                                        mods.catalog.phase === "plan" ? "Проверяем файлы и обязательные зависимости…" :
                                        mods.catalog.error || finder.plan.map(row => "• " + row.file + (row.client ? " · нужен также игрокам" : "")).join("\n")
                                }
                            }
                            Note {
                                Layout.topMargin: planScroll.visible ? 3 : 32
                                text: view.controller && view.controller.running ?
                                    "Сервер запущен. Можно проверить файлы, но установка доступна только после остановки." :
                                    "Установка добавляет JAR-файлы. Существующие файлы не заменяются. Устанавливайте только доверенные проекты."
                            }
                        }
                    }
                    RowLayout {
                        Layout.alignment: Qt.AlignRight
                        Layout.topMargin: 7
                        Action {
                            text: "Отмена"; font.pixelSize: 12; implicitHeight: 32; font.bold: true
                            leftPadding: 10; rightPadding: 10
                            background: Rectangle {
                                radius: 8; color: parent.hovered ? view.theme[12] : view.theme[11]
                                border.color: parent.activeFocus ? view.theme[16] : view.theme[5]
                            }
                            onClicked: finder.reject()
                        }
                        Action {
                            objectName: "ServerCatalogInstall"; text: "Установить на сервер"; highlightedAction: true
                            font.pixelSize: 12; font.bold: true; implicitHeight: 32; leftPadding: 10; rightPadding: 10
                            enabled: mods.canChange && finder.plan.length > 0 && !mods.catalog.phase
                            onClicked: if (view.controller.installAddonCatalog(finder.boundProfile,finder.selection)) {
                                mods.catalogFeedback = "modrinth"
                                finder.close()
                            }
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: mods.catalogFeedback === "modrinth" && !!view.controller && !!view.controller.notice
                Note { text: view.controller ? view.controller.notice : ""; textFormat: Text.PlainText }
                Action {
                    visible: !!mods.catalog.installing
                    text: "Отмена"; implicitHeight: 32
                    onClicked: view.controller.cancelAddonCatalogInstall()
                }
            }
            WDialog {
                id: importForm
                objectName: "ServerAddonImportDialog"
                theme: view.theme; title: "Добавить моды и плагины"
                property var snapshot: ({})
                onRejected: if (view.controller) view.controller.dismissAddonImport()
                onClosed: if (view.controller && view.controller.addonImport.profile) Qt.callLater(mods.presentImport)
                contentItem: ColumnLayout {
                    spacing: 7
                    ScrollView {
                        id: importScroll
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.min(importNotes.implicitHeight, Math.max(100, (importForm.parent ? importForm.parent.height : 530)-225))
                        contentWidth: availableWidth
                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                        clip: true
                        ColumnLayout {
                            id: importNotes
                            width: importScroll.availableWidth
                            spacing: 7
                    Note {
                        text: "Сервер «" + (importForm.snapshot.name || "") + "». Выбрано файлов: "
                              + (importForm.snapshot.items || []).length + ". Добавляйте JAR из источников, которым доверяете."
                        textFormat: Text.PlainText
                    }
                    Repeater {
                        model: (importForm.snapshot.items || []).slice(0,12)
                        Note {
                            required property var modelData
                            text: modelData.file + " · " + modelData.type + (modelData.format ? " · " + modelData.format : "")
                                  + (modelData.client ? " · только для клиента" : "")
                            textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere
                        }
                    }
                    Note { visible: (importForm.snapshot.items || []).length > 12; text: "Ещё файлов: " + ((importForm.snapshot.items || []).length-12) + "." }
                    Note { visible: !!importForm.snapshot.client; text: "Файлы с пометкой «только для клиента» будут добавлены выключенными." }
                    Note { visible: !!importForm.snapshot.unsupported; text: "Для части файлов нужен совместимый загрузчик." }
                        }
                    }
                    CheckBox {
                        id: allDisabled
                        objectName: "ServerAddonImportDisabled"
                        enabled: !importForm.snapshot.forceDisabled
                        text: importForm.snapshot.forceDisabled ? "Сторона не подтверждена: комплект будет добавлен выключенным" :
                            "Добавить все выключенными"
                        implicitHeight: 28; spacing: 7; padding: 2
                        palette.windowText: view.theme[14]
                        indicator: Rectangle {
                            x: allDisabled.leftPadding; y: (allDisabled.height-height)/2
                            width: 18; height: 18; radius: 5
                            color: allDisabled.checked ? view.theme[13] : view.theme[11]
                            border.color: allDisabled.checked || allDisabled.activeFocus ? view.theme[16] : view.theme[5]
                            LibraryGlyph {
                                visible: allDisabled.checked; anchors.centerIn: parent
                                width: 13; height: 13; name: "Check"; ink: view.theme[16]
                            }
                        }
                    }
                    RowLayout {
                        Layout.alignment: Qt.AlignRight
                        Action { text: "Отмена"; onClicked: importForm.reject() }
                        Action {
                            objectName: "ServerAddonImportConfirm"; text: "Добавить"; highlightedAction: true
                            onClicked: if (view.controller && view.controller.confirmAddonImport(importForm.snapshot.profile,allDisabled.checked))
                                importForm.close()
                        }
                    }
                }
            }
            WDialog {
                id: details
                objectName: "ServerAddonDetailsDialog"
                theme: view.theme; emblem: "Layers"; title: addon.name || ""
                property var addon: ({})
                contentItem: ColumnLayout {
                    Note { text: "JAR · " + (details.addon.kind || ""); textFormat: Text.PlainText }
                    Note { text: "Файл · " + (details.addon.file || details.addon.name || ""); textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere }
                    Note { text: details.addon.enabled ? "Файл включён." : "Файл отключён." }
                    Action { Layout.alignment: Qt.AlignRight; text: "Закрыть"; highlightedAction: true; onClicked: details.close() }
                }
            }
        }
    }
    Component {
        id: files
        ColumnLayout {
            objectName: "serverFilesPage"
            spacing: 10
            Plate {
                RowLayout {
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 3
                        Note { text: "ХРАНИЛИЩЕ"; color: view.theme[16]; font.weight: Font.DemiBold }
                        Head { objectName: "FilesGuideHeader"; text: "Файлы сборки" }
                        Note { text: "Выберите файл слева, чтобы открыть его содержимое и историю." }
                    }
                    Action { text: "Открыть папку"; enabled: false }
                    Action { wpfGlyph: "Refresh"; Accessible.name: "Обновить список файлов"; onClicked: { if (view.controller) view.refreshRealPage(); else view.selectedFile = -1 } }
                }
            }
            GridLayout {
                Layout.fillWidth: true
                columns: width < 550 ? 1 : 2
                columnSpacing: 12; rowSpacing: 10
                Plate {
                    Layout.preferredWidth: 300; Layout.minimumHeight: view.tallPanel
                    Head { text: "Папка сборки" }
                    Rule {}
                    Repeater {
                        model: view.fileNames
                        Action {
                            required property int index
                            required property string modelData
                            Layout.fillWidth: true; text: modelData; wpfGlyph: "File"; leadingText: true; flatRail: true; selected: view.selectedFile === index
                            onClicked: view.selectedFile = index
                        }
                    }
                }
                Plate {
                    Layout.preferredWidth: 700; Layout.minimumHeight: view.tallPanel
                    RowLayout { Head { text: "Редактор" }
                    Action { text: "История файла"; enabled: false } }
                    Rule {}
                    Head { text: view.selectedFile < 0 ? "Выберите файл в дереве." : view.fileNames[view.selectedFile]; font.family: Qt.platform.os === "osx" ? "Menlo" : "monospace" }
                    TextArea {
                        objectName: "serverFilePreview"
                        Layout.fillWidth: true; Layout.preferredHeight: view.tallPanel - 150
                        readOnly: true; selectByMouse: true; color: view.theme[14]; font.family: Qt.platform.os === "osx" ? "Menlo" : "monospace"
                        wrapMode: TextEdit.Wrap; Accessible.name: "Редактор конфигурации"
                        textFormat: TextEdit.PlainText
                        text: view.selectedFile < 0 ? "" : view.controller ? view.fileSnapshot.text || "" : view.fileSamples[view.selectedFile]
                    }
                    Rule {}
                    RowLayout {
                        Note { text: view.controller ? (view.fileSnapshot.ok ? "Только чтение. Игровые параметры меняются в «Мир и сеть»." : "Файл не выбран или недоступен.") : "Доступны тестовые текстовые конфигурации сервера." }
                        Action { text: "Сохранить"; highlightedAction: true; enabled: false }
                    }
                }
            }
        }
    }
    Component {
        id: backups
        ColumnLayout {
            id: copies
            objectName: "serverBackupsPage"
            spacing: 10
            readonly property var control: view.controller
            readonly property string profile: control ? control.selectedProfile : ""
            readonly property var backup: control ? control.serverBackup : ({})
            readonly property var restore: control ? control.serverRestore : ({})
            readonly property bool canRestore: !!control && !!profile && control.installed && !control.running && !control.busy
            readonly property bool canBackup: !!control && !!profile && control.installed && !control.busy
                && (!control.running || !!backup.liveAvailable)
            readonly property var active: backup.busy ? backup : restore.busy ? restore : ({})
            property var archives: ({})
            property var history: ({})
            property string localNotice: ""
            property string lastOperation: ""
            function reload() {
                archives = control && profile ? control.serverBackups(profile) : ({})
                history = control && profile ? control.serverRestoreHistory(profile) : ({})
            }
            function dateLabel(row) { return Qt.formatDateTime(row.created, "dd.MM.yyyy HH:mm:ss") }
            function chooseRestore(row, historyRow) {
                if (!canRestore || !row || !row.restorable) return
                confirmation.target = {profile:profile, name:row.name, sha256:row.sha256, date:dateLabel(row), history:!!historyRow}
                confirmation.open()
            }
            function applyRestore(target) {
                if (!target || !canRestore || target.profile !== profile) return
                localNotice = ""
                lastOperation = "restore"
                if (!control.startServerRestore(target.profile, target.name, target.sha256))
                    localNotice = control.notice
            }
            onProfileChanged: {
                confirmation.close()
                confirmation.target = null
                localNotice = ""
                lastOperation = ""
                view.restoreExpanded = false
                reload()
            }
            onCanRestoreChanged: if (!canRestore && confirmation.visible) confirmation.close()
            Component.onCompleted: reload()
            Connections {
                target: copies.control ?? null
                function onBackupChanged() { if (!copies.backup.busy) copies.reload() }
                function onRestoreChanged() { if (!copies.restore.busy) copies.reload() }
            }
            WDialog {
                id: confirmation
                theme: view.theme
                emblem: "Folder"
                objectName: "ServerCopyRestoreConfirm"
                property var target: null
                title: target && target.history ? "Вернуть состояние" : "Восстановить сервер"
                modal: true
                closePolicy: Popup.CloseOnEscape
                parent: Overlay.overlay
                anchors.centerIn: parent
                width: Math.min(440, parent ? parent.width - 24 : 440)
                palette.window: view.theme[3]; palette.windowText: view.theme[14]
                contentItem: Label {
                    text: confirmation.target ? (confirmation.target.history ? "Вернуть состояние от " : "Применить резервную копию от ") + confirmation.target.date +
                        " для сервера «" + view.serverName + "»? Текущие файлы появятся в истории восстановления." : ""
                    color: view.theme[14]; wrapMode: Text.WordWrap
                }
                footer: DialogButtonBox {
                    Action { text: "Отмена"; DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
                    Action { objectName: "ServerCopyConfirm"; text: confirmation.target && confirmation.target.history ? "Вернуть состояние" : "Восстановить"; highlightedAction: true; DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole }
                }
                onAccepted: copies.applyRestore(target)
                onClosed: target = null
            }
            Plate {
                RowLayout {
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 3
                        Note { text: "РЕЗЕРВИРОВАНИЕ"; color: view.theme[16]; font.weight: Font.DemiBold }
                        Head { text: "Снимки мира" }
                    Note { text: "Копии относятся только к выбранному серверу." }
                    }
                    Action { text: "Настроить расписание"; onClicked: view.openTab(8) }
                }
            }
            GridLayout {
                Layout.fillWidth: true; columns: width < 650 ? 1 : 2; columnSpacing: 10; rowSpacing: 10
                Plate {
                    Layout.preferredWidth: 580
                    RowLayout { Head { text: "Копии мира" }
                    Action {
                        objectName: "CreateBackup"; text: "Создать копию"; highlightedAction: true; enabled: copies.canBackup
                        onClicked: {
                            if (!copies.canBackup) return
                            copies.localNotice = ""
                            copies.lastOperation = "backup"
                            const control = copies.control
                            if (!control.startServerBackup(copies.profile, control.running ? (control.playerAccess.run || "") : ""))
                                copies.localNotice = control.notice
                        }
                    } }
                    Rule {}
                    RowLayout { Note { text: "СНИМОК" }
                    Note { text: "ТИП" }
                    Note { text: "РАЗМЕР" }
                    Note { text: "ДЕЙСТВИЯ"; horizontalAlignment: Text.AlignRight } }
                    Rule {}
                    Empty {
                        visible: !(copies.archives.items && copies.archives.items.length)
                        text: copies.control && copies.profile && !copies.archives.ok ? "Не удалось прочитать резервные копии" : "Резервных копий пока нет"
                    }
                    Repeater {
                        model: copies.archives.items || []
                        RowLayout {
                            required property var modelData
                            Note { text: copies.dateLabel(modelData) }
                            Note { text: "Ручная" }
                            Note { text: (Number(modelData.bytes) / 1048576).toLocaleString(Qt.locale(), "f", 2) + " МБ" }
                            Action {
                                objectName: "ServerCopyRestore"
                                text: "Восстановить"; enabled: copies.canRestore && !!modelData.restorable
                                onClicked: copies.chooseRestore(modelData, false)
                            }
                        }
                    }
                    Note {
                        visible: !!copies.control && copies.control.running && !copies.backup.liveAvailable
                        text: "Остановите сервер, чтобы создать копию. Снимки работающего сервера пока недоступны."
                    }
                    RowLayout {
                        visible: !!copies.active.busy
                        Note { text: copies.active.cancelling ? "Отмена…" : copies.active.phase === "commit" ? "Применение…" :
                            copies.active.phase === "verify" ? "Проверка…" : copies.restore.busy ? "Восстановление…" : "Создание копии…" }
                        ProgressBar {
                            from: 0; to: Math.max(1, Number(copies.active.expected || 0))
                            value: Math.min(to, Number(copies.active.copied || 0))
                            indeterminate: !copies.active.expected || copies.active.phase === "verify" || copies.active.phase === "commit"
                            Layout.fillWidth: true
                        }
                        Action {
                            text: "Отмена"; enabled: !copies.active.cancelling && copies.active.phase !== "commit"
                            onClicked: {
                                if (copies.restore.busy) copies.control.cancelServerRestore()
                                else if (copies.backup.busy) copies.control.cancelServerBackup()
                            }
                        }
                    }
                    Note {
                        readonly property string backupMessage: copies.backup.profile === copies.profile ? (copies.backup.message || "") : ""
                        readonly property string restoreMessage: copies.restore.profile === copies.profile ? (copies.restore.message || "") : ""
                        text: copies.localNotice || (copies.lastOperation === "backup" ? backupMessage : restoreMessage || backupMessage)
                        visible: text !== "" && !copies.active.busy
                    }
                }
                Plate {
                    Layout.preferredWidth: 390
                    Head { text: "Расписание" }
                    Rule {}
                    BackupFields { enabled: !copies.control }
                    Note { text: copies.control ? "Расписание резервных копий пока недоступно." : "0 часов — без расписания. 0 копий — без лимита." }
                    Note { text: Qt.platform.os === "windows"
                        ? "Для копии работающего сервера нужна служба снимков Windows (VSS). Если она недоступна, останови сервер перед копированием."
                        : "Чтобы создать резервную копию, сначала останови сервер." }
                    Toggle { visible: Qt.platform.os === "windows"; title: "Автозапуск при входе в Windows"; enabled: !copies.control; checked: view.draft.autoStart; onToggled: next => view.draft.autoStart = next }
                    Action { text: "Сохранить"; enabled: !copies.control; highlightedAction: true; Layout.alignment: Qt.AlignRight; onClicked: view.draft.saveBackup() }
                }
            }
            Plate { visible: !copies.control; Note { text: "Для записи снимка работающий сервер сохраняет мир и временно останавливается. После записи он запускается снова." } }
            Plate {
                RowLayout {
                    Action { objectName: "ServerHistoryToggle"; text: "До восстановления " + (view.restoreExpanded ? "⌃" : "⌄"); onClicked: view.restoreExpanded = !view.restoreExpanded }
                    Item { Layout.fillWidth: true }
                    Action { text: "Папка копий"; enabled: false }
                }
                Empty {
                    visible: view.restoreExpanded && !(copies.history.items && copies.history.items.length)
                    text: copies.control && copies.profile && !copies.history.ok ? "Не удалось прочитать историю восстановления" : "История восстановления пуста"
                }
                Repeater {
                    model: view.restoreExpanded ? (copies.history.items || []) : []
                    RowLayout {
                        required property var modelData
                        Note { text: copies.dateLabel(modelData) }
                        Action { objectName: "ServerPreviousRestore"; text: "Вернуть состояние"; enabled: copies.canRestore && !!modelData.restorable; onClicked: copies.chooseRestore(modelData, true) }
                    }
                }
            }
        }
    }
    Component {
        id: scheduler
        ColumnLayout {
            objectName: "serverSchedulerPage"
            spacing: 10
            GridLayout {
                Layout.fillWidth: true; columns: width < 650 ? 1 : 2; columnSpacing: 10; rowSpacing: 10
                ColumnLayout {
                    Layout.fillWidth: true; Layout.preferredWidth: 580; Layout.alignment: Qt.AlignTop
                    Plate {
                        Head { text: "Запуск и перезапуск" }
                    Rule {}
                        Toggle { visible: Qt.platform.os === "windows"; enabled: !view.controller; title: "При входе в Windows"; checked: view.draft.autoStart; onToggled: next => view.draft.autoStart = next }
                        Toggle { enabled: !view.controller; title: "Перезапуск после сбоя"; checked: view.draft.restartOnCrash; onToggled: next => view.draft.restartOnCrash = next }
                        RowLayout {
                            NumberField { enabled: !view.controller; title: "Задержка после сбоя, с"; value: view.draft.crashDelay; onEdited: next => view.draft.crashDelay = next }
                            NumberField { enabled: !view.controller; title: "Плановый перезапуск, ч"; value: view.draft.restartHours; onEdited: next => view.draft.restartHours = next }
                        }
                    }
                    Plate { Head { text: "Резервные копии" }
                    Rule {}
                    BackupFields { enabled: !view.controller } }
                }
                Plate {
                    Layout.preferredWidth: 390
                    Head { text: "Сохранённое расписание" }
                    Rule {}
                    Note { text: "Ближайшая копия" }
                    Head { text: view.draft.savedBackupHours ? "Каждые " + view.draft.savedBackupHours + " ч (предпросмотр)" : "Выключено" }
                    Rule {}
                    Note { text: "Плановый перезапуск" }
                    Head { text: view.draft.savedRestartHours ? "Каждые " + view.draft.savedRestartHours + " ч (предпросмотр)" : "Выключен" }
                    Rule {}
                    Note { text: "Последняя копия" }
                    Head { text: "Время неизвестно" }
                    Note { text: view.controller ? "Автозапуск, перезапуск и расписание резервных копий пока не подключены." : "Задачи выполняются, пока открыт Wither. Ноль отключает интервал или лимит хранения." }
                    Action { text: "Открыть копии"; onClicked: view.openTab(7) }
                }
            }
            Item { Layout.preferredHeight: Math.max(0, view.viewportHeight - 565) }
            Plate { Action { text: "Сохранить расписание"; highlightedAction: true; enabled: !view.controller; Layout.alignment: Qt.AlignRight; onClicked: view.draft.saveSchedule() } }
        }
    }
    Component {
        id: logs
        ColumnLayout {
            objectName: "serverLogsPage"
            spacing: 10
            RowLayout {
                Select { Accessible.name: "Источник журнала"; Layout.fillWidth: false; Layout.preferredWidth: 188; model: ["Журнал сервера", "Журнал менеджера"]; currentIndex: view.logKind; onActivated: index => { view.logKind = index; view.logQuery = "" } }
                Select { Accessible.name: "Файл журнала"; Layout.fillWidth: false; Layout.preferredWidth: 220; model: ["Текущий файл"] }
                Item { Layout.fillWidth: true }
                Action { wpfGlyph: "Refresh"; Accessible.name: "Обновить журнал"; onClicked: { view.logQuery = ""; view.importantOnly = false; view.refreshRealPage() } }
                Action { text: "Открыть журнал"; wpfGlyph: "File"; enabled: !!view.controller && view.logKind === 0 && !!view.controller.journal; onClicked: if (enabled) view.controller.openServerJournal() }
            }
            Plate {
                Layout.minimumHeight: view.tallPanel + 40
                RowLayout {
                    ColumnLayout {
                        Layout.fillWidth: true
                        Head { text: view.logKind === 0 ? view.serverName : "Журнал менеджера" }
                        Note { text: view.visibleLog.length ? "Записей: " + view.visibleLog.length : view.controller && view.logKind === 1 ? "Журнал менеджера пока недоступен" : "Записей пока нет" }
                    }
                    Action { text: "Копировать"; enabled: false }
                    Action { text: "Сохранить отчёт"; enabled: false }
                }
                Rule {}
                RowLayout {
                    Action { text: "Всё"; selected: !view.importantOnly; onClicked: view.importantOnly = false }
                    Action { text: "Важное"; selected: view.importantOnly; onClicked: view.importantOnly = true }
                    Field { Layout.preferredWidth: 230; Layout.fillWidth: true; Layout.maximumWidth: 230; text: view.logQuery; placeholderText: "Найти в журнале"; Accessible.name: placeholderText; onTextEdited: view.logQuery = text }
                    Item { Layout.fillWidth: true }
                }
                Repeater {
                    objectName: "serverJournalRows"
                    model: view.visibleLog
                    Note { required property var modelData; text: modelData[1]; textFormat: Text.PlainText; color: modelData[0] ? view.theme[18] : view.theme[14]; font.family: Qt.platform.os === "osx" ? "Menlo" : "monospace" }
                }
            }
        }
    }
    component AppPanel: Rectangle {
        id: panel
        default property alias entries: appEntries.data
        required property string title
        radius: 14; color: view.theme[3]; border.color: view.theme[5]
        Layout.fillWidth: true
        clip: true
        implicitHeight: sectionHeader.height+appEntries.implicitHeight+15
        Rectangle {
            id: sectionHeader
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.margins: 1
            height: 41; color: view.theme[10]; radius: 13
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 14; color: parent.color }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.theme[5] }
            Text { text: panel.title; color: view.theme[14]; font.pixelSize: 13; font.weight: Font.DemiBold
                anchors.left: parent.left; anchors.leftMargin: 13; anchors.verticalCenter: parent.verticalCenter }
        }
        ColumnLayout {
            id: appEntries; spacing: 0
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: sectionHeader.bottom
            anchors.leftMargin: 14; anchors.rightMargin: 14; anchors.topMargin: 5
        }
    }
    component AppRow: Item {
        id: appRow
        required property string title
        required property string glyph
        property string description: ""
        default property alias commands: controls.data
        Layout.fillWidth: true
        implicitHeight: row.implicitHeight + 20
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.theme[5] }
        RowLayout {
            id: row; anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 12
            Rectangle {
                Layout.preferredHeight: 34; Layout.preferredWidth: 34; radius: 8
                color: view.theme[13]; border.color: view.theme[7]
                LibraryGlyph { objectName: "serverSettingsRowGlyph-" + appRow.glyph; name: appRow.glyph; width: 17; height: 17; ink: view.theme[16]; anchors.centerIn: parent }
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.minimumWidth: 80; spacing: 2
                Head { text: appRow.title; font.pixelSize: 13; elide: Text.ElideNone; wrapMode: Text.Wrap }
                Note { visible: !!appRow.description; text: appRow.description; wrapMode: Text.Wrap }
            }
            RowLayout { id: controls; spacing: 7; visible: children.length > 0 }
        }
    }
    component AppAction: WButton {
        theme: view.theme
        objectName: "serverSettingsActionGlyph-" + wpfGlyph
        implicitHeight: 32; font.pixelSize: 12; leftPadding: 11; rightPadding: 11; topPadding: 0; bottomPadding: 0
    }
    component AppSelect: WpfSettingsChoice {
        theme: view.theme
        Layout.fillWidth: false; Layout.preferredWidth: 177
    }
    component AppBadge: Label {
        property bool success: false
        color: success ? (view.currentTheme===3 ? "#205941" : "#A9DEC4") : view.theme[15]
        leftPadding: 8; rightPadding: 8; topPadding: 4; bottomPadding: 4
        font.pixelSize: 11
        background: Rectangle { radius: 9; color: parent.success ? Qt.tint(view.theme[3],Qt.alpha(parent.color,.12)) : view.theme[11]; border.color: view.theme[5] }
    }
    component AppToggle: Switch {
        id: appToggle
        implicitWidth: 48; implicitHeight: 32
        indicator: Rectangle {
            x: 4; anchors.verticalCenter: parent.verticalCenter
            width: 40; height: 22; radius: 11
            color: appToggle.checked ? view.theme[13] : view.theme[11]
            border.color: appToggle.activeFocus || appToggle.checked ? view.theme[16] : view.theme[6]
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                x: appToggle.visualPosition * (parent.width-width-8)+4
                width: 14; height: 14; radius: 7
                color: appToggle.checked ? view.theme[16] : view.theme[15]
            }
        }
    }

    Component {
        id: settings
        ColumnLayout {
            objectName: "serverAppSettingsPage"
            spacing: 10
            Rectangle {
                implicitWidth: sectionTabs.implicitWidth + 4; implicitHeight: sectionTabs.implicitHeight + 4
                color: view.theme[2]; radius: 9; border.color: view.theme[5]
                Row {
                    id: sectionTabs; anchors.centerIn: parent
                    Repeater {
                        model: view.titles
                        WButton {
                            required property int index
                            required property string modelData
                            theme: view.theme; flatRail: true; implicitHeight: 30
                            leftPadding: 11; rightPadding: 11
                            font.pixelSize: 12; font.weight: Font.DemiBold
                            objectName: "serverAppSettingsTab-" + index
                            text: modelData; selected: view.settingsTab === index
                            onClicked: view.settingsTab = index
                        }
                    }
                }
            }
            AppPanel {
                visible: view.settingsTab === 0
                title: "Хранилище и работа приложения"
                AppRow { glyph: "Cube"; title: "Режим работы"; description: "Портативная установка"; AppBadge { text: "Локально" } }
                AppRow { glyph: "World"; title: "Язык Wither"
                    AppSelect {
                        Layout.fillWidth: false; model: ["Русский", "English (beta)"]
                        enabled: !!view.preferences; currentIndex: view.preferences?.committed.language || 0; Accessible.name: "Язык Wither"
                        onActivated: index => { if (!view.preferences.setAppearance("language",index)) currentIndex = view.preferences.committed.language }
                    }
                }
                AppRow { glyph: "File"; title: "Обучение"; description: "Как пользоваться лаунчером и управлять серверами."; AppAction { objectName: "serverGuideAction"; text: "Начать обучение"; wpfGlyph: "Play"; onClicked: view.requestGuide() } }
                AppRow { glyph: "Folder"; title: "Папка данных"; description: view.settingsBridge?.dataDisplayPath || ""; AppAction { text: "Открыть папку"; wpfGlyph: "Folder"; enabled: !!view.settingsBridge; onClicked: view.settingsBridge.openData() } }
                AppRow { glyph: "Terminal"; title: "Журналы"; description: "Локальный журнал менеджера"; AppAction { text: "Открыть журнал"; wpfGlyph: "File"; onClicked: { view.logKind = 1; view.openTab(9) } } }
            }
            AppPanel {
                visible: view.settingsTab === 0
                title: "Игровая библиотека"
                AppRow { glyph: "Download"; title: "Проверка обновлений"; description: "Вручную"; AppAction { text: "Настроить"; enabled: false } }
            }
            AppPanel {
                visible: view.settingsTab === 0
                title: "Журналы и диагностика"
                AppRow { glyph: "Terminal"; title: "Логирование"; description: "data/logs · Без ограничения срока"; AppAction { text: "Настроить"; enabled: false } }
            }
            AppPanel {
                visible: view.settingsTab === 1
                title: "Оформление"
                AppRow { glyph: "Settings"; title: "Тема Wither"
                    AppSelect {
                        objectName: "serverThemeSelect"
                        Accessible.name: "Тема Wither"; model: view.themeNames; currentIndex: view.currentTheme; Layout.fillWidth: false
                        onActivated: index => view.selectTheme(index)
                    }
                }
                AppRow { glyph: "Layers"; title: "Активная тема"; description: view.themeNames[view.currentTheme]; AppBadge { text: "Применена"; success: true } }
                AppRow { glyph: "Settings"; title: "Анимации"
                    AppSelect {
                        Layout.fillWidth: false; model: [Qt.platform.os === "windows" ? "Как в Windows" : "По умолчанию",
                            "Всегда", "Меньше движения"]
                        enabled: !!view.preferences; currentIndex: view.preferences?.committed.motion || 0; Accessible.name: "Анимации"
                        onActivated: index => { if (!view.preferences.setAppearance("motion",index)) currentIndex = view.preferences.committed.motion }
                    }
                }
                AppRow { title: "Зимнее оформление"; glyph: "World"; description: "Снег и зимние эффекты"
                    AppToggle {
                        enabled: !!view.preferences; checked: !!view.preferences?.committed.winter
                        Accessible.name: "Зимнее оформление"
                        onToggled: { if (view.preferences && !view.preferences.setAppearance("winter",checked)) checked=view.preferences.committed.winter }
                    }
                }
                AppRow { glyph: "Sun"; title: "Оформление баннера"; AppSelect { Layout.fillWidth: false; model: ["Автоматически", "Статично"]; enabled: false; Accessible.name: "Оформление баннера" } }
                AppRow { glyph: "World"; title: "Обложка мира"; AppAction { text: "Открыть настройки мира"; wpfGlyph: "Chevron"; onClicked: view.openTab(4) } }
            }
            AppPanel {
                visible: view.settingsTab === 2
                title: "Wither"
                AppRow { glyph: "Cube"; title: "Версия приложения"; description: view.launcherVersion }
                ColumnLayout {
                    objectName: "serverAboutUpdateBlock"
                    Layout.fillWidth: true; Layout.topMargin: 11; Layout.bottomMargin: 10
                    spacing: 6
                    Head { text: "Автопроверка обновлений Wither"; font.pixelSize: 13 }
                    Flow {
                        Layout.fillWidth: true; spacing: 8
                        AppSelect {
                            objectName: "serverAboutCadence"; width: 175; height: 32
                            model: ["Выключено", "Раз в час", "Раз в 6 часов", "Раз в сутки"]
                            enabled: !!view.preferences
                            currentIndex: view.preferences?.committed.cadence || 0
                            Accessible.name: "Автопроверка обновлений Wither"
                            onActivated: index => view.preferences.setCadence(index)
                        }
                        AppAction { text: "Проверить обновления Wither"; wpfGlyph: "Download"; enabled: false }
                    }
                    Note { text: "Проверка обновлений пока недоступна в этой версии." }
                }
                AppRow { glyph: "Link"; title: "Источники загрузки"
                    AppAction { objectName: "serverAboutSources"; wpfGlyph: "Link"; text: "Источники загрузки"; onClicked: aboutInfo.showInfo(false) }
                }
                AppRow { glyph: "File"; title: "Компоненты"; description: "Лицензии используемых компонентов"
                    AppAction { objectName: "serverAboutLicenses"; wpfGlyph: "File"; text: "Лицензии"; onClicked: aboutInfo.showInfo(true) }
                }
            }
            Dialog {
                id: aboutInfo
                objectName: "serverAboutInfo"
                anchors.centerIn: Overlay.overlay
                width: Math.min(540, Math.max(280,(Overlay.overlay?.width || 580)-32)); modal: true; padding: 18
                property bool licenses: false
                function showInfo(isLicenses: bool) { licenses=isLicenses; open() }
                title: licenses ? "Лицензии" : "Источники загрузки"
                background: Rectangle { radius: 14; color: view.theme[3]; border.color: view.theme[6] }
                header: Head { text: aboutInfo.title; font.pixelSize: 17; padding: 16 }
                contentItem: ColumnLayout {
                    spacing: 7
                    Note { text: aboutInfo.licenses ? "Лицензии компонентов лаунчера." : "Minecraft, сборки и загрузчики загружаются из официальных источников." }
                    Repeater {
                        model: aboutInfo.licenses ? [["Qt / Qt Quick","https://www.qt.io/licensing"],["Inter · SIL Open Font License","https://rsms.me/inter/#license"]] :
                            [["Minecraft","https://www.minecraft.net/en-us/download"],["Modrinth","https://modrinth.com/modpacks"],["CurseForge","https://www.curseforge.com/minecraft/modpacks"]]
                        delegate: AppAction { required property var modelData; text: modelData[0]; wpfGlyph: "Link"; onClicked: Qt.openUrlExternally(modelData[1]) }
                    }
                    AppAction { Layout.alignment: Qt.AlignRight; text: "Закрыть"; onClicked: aboutInfo.close() }
                }
            }
        }
    }
}
