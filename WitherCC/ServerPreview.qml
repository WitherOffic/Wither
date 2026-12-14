import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "LibraryArtwork.js" as Wpf

ColumnLayout {
    id: view
    required property var theme
    property int tab: 0
    property bool winter: false
    property var preferences: null
    property var settingsBridge: null
    property string launcherVersion: ""
    readonly property int shellWidth: view.Window.window?.width || 1280
    readonly property bool compact: shellWidth <= 1100
    readonly property bool narrow: shellWidth <= 870
    readonly property var observedServer: liveServer ? vanillaControl.localStatus : ({})
    readonly property string onlineMetric: !running ? "0" : observedServer.kind === "minecraft" && observedServer.online !== undefined
        ? String(observedServer.online) : playerAccess.online !== undefined ? playerCount("online") : "—"
    readonly property string serverStatus: liveServer && vanillaControl.busy ? "Подготовка" :
        running ? liveServer && !vanillaControl.ready ? "Запускается" : "Запущен" : "Остановлен"
    required property var consoleModel
    required property var fixture
    property var vanillaControl: null
    property var joinServer: vanillaControl
    property var joinController: null
    readonly property string joinProfile: joinServer ? joinServer.selectedProfile : ""
    readonly property bool canOpenJoin: !!joinController && !!joinProfile && !!joinServer.running && !!joinServer.ready
        && joinServer.localStatus.kind === "minecraft" && !joinController.busy && !joinController.runningId
    property string joinPack: ""
    property string joinNotice: ""
    readonly property bool preparingJoin: !!joinPack && !!joinController && joinController.busy && joinController.activeId === joinPack
    onJoinProfileChanged: { joinNotice = ""; joinPack = "" }
    Connections {
        target: view.joinController ?? null
        function onChanged() {
            if (view.joinPack && (view.joinController.activeId === view.joinPack || !view.joinController.busy))
                view.joinNotice = view.joinController.notice
            if (view.joinPack && !view.joinController.busy && !view.joinController.runningId)
                view.joinPack = ""
        }
    }
    readonly property string serverName: fixture.name
    signal requestPower()
    signal requestCover()
    signal requestGuide()
    readonly property bool running: view.consoleModel.running
    property int metric: 0
    readonly property bool liveServer: !!vanillaControl
    readonly property var usage: liveServer ? consoleModel.processMetrics : ({})
    readonly property string cpuLabel: usage.cpu >= 0 ? Number(usage.cpu).toLocaleString(Qt.locale(), "f", 1) + " %" : "—"
    readonly property string ramLabel: usage.ramMiB >= 0 ? Math.round(usage.ramMiB) + " МБ" : "—"
    readonly property string elapsedLabel: usage.seconds >= 0 ? formatUptime(usage.seconds) : "—"
    function formatUptime(seconds) {
        const s = Math.floor(seconds)
        if (s >= 3600) return Math.floor(s/3600) + " ч " + Math.floor(s%3600/60) + " мин"
        if (s >= 60) return Math.floor(s/60) + " мин " + s%60 + " с"
        return s + " с"
    }
    property int launchMemory: 4096
    property int java: 21
    property bool followConsole: true
    readonly property var sections: ["Обзор","Консоль","Моды и плагины","Запуск и Java","Мир и сеть","Игроки","Файлы","Копии","Планировщик","Журналы","Настройки"]
    property int renderDistance: 10
    property int simulationDistance: 8
    property bool hardcore: false
    property int previewSpawn: 16
    readonly property string worldProfile: vanillaControl ? vanillaControl.selectedProfile : ""
    property var worldSnapshot: ({})
    property var worldDraft: ({})
    readonly property bool worldEditable: !!vanillaControl && worldSnapshot.profile === worldProfile
        && !vanillaControl.running && !vanillaControl.busy
    readonly property bool worldChanged: Object.keys(worldDraft).length > 0
    onWorldProfileChanged: refreshWorldSettings()
    function refreshWorldSettings() {
        worldDraft = ({})
        worldSnapshot = vanillaControl ? vanillaControl.worldSettings() : ({})
    }
    function worldValue(key, fallback) {
        if (worldDraft[key] !== undefined) return worldDraft[key]
        return worldSnapshot.values && worldSnapshot.values[key] !== undefined ? worldSnapshot.values[key] : fallback
    }
    function changeWorld(key, value) {
        if (!worldEditable || !worldSnapshot.values || worldSnapshot.values[key] === undefined) return
        const update = Object.assign({}, worldDraft)
        if (worldSnapshot.values[key] === value) delete update[key]
        else update[key] = value
        worldDraft = update
    }
    function saveWorld() {
        if (!worldEditable || !worldChanged) return
        if (vanillaControl.saveWorldSettings(worldSnapshot.profile, worldSnapshot.revision, worldDraft))
            refreshWorldSettings()
    }
    required property var playersModel
    required property var themeNames
    required property int currentTheme
    required property real viewportHeight
    signal selectTheme(int index)
    QtObject {
        id: schedule
        objectName: "serverScheduleDraft"
        property int backupHours: 0
        property int retention: 0
        property bool autoStart: false
        property bool restartOnCrash: false
        property int crashDelay: 30
        property int restartHours: 0
        property int savedBackupHours: 0
        property int savedRetention: 0
        property bool savedAutoStart: false
        property bool savedRestartOnCrash: false
        property int savedCrashDelay: 30
        property int savedRestartHours: 0
        function saveBackup() { savedBackupHours = backupHours; savedRetention = retention; savedAutoStart = autoStart }
        function saveSchedule() { saveBackup(); savedRestartHours = restartHours; savedCrashDelay = crashDelay; savedRestartOnCrash = restartOnCrash }
    }
    property string selectedPlayer: ""
    readonly property var playerAccess: vanillaControl ? vanillaControl.playerAccess : ({})
    readonly property bool canManagePlayers: !!vanillaControl && !!playerAccess.available && !playerAccess.busy && !vanillaControl.busy
    readonly property string playerSession: (playerAccess.profile || "") + ":" + (playerAccess.run || "")
    property string playerError: ""
    property string playerOperationId: ""
    readonly property var playerOperation: {
        const op = playerAccess.operation
        return op && op.id === playerOperationId ? op : ({})
    }
    readonly property string playerMessage: playerError || (playerOperation.state === "sent" ? "Команда отправлена. Ждём ответа сервера."
        : (playerOperation.message || ""))
    onPlayerSessionChanged: { selectedPlayer = ""; playerError = ""; playerOperationId = "" }
    function trackPlayer(result) {
        if (!result || !result.state) return
        playerError = result.state === "rejected" ? (result.message || "Действие недоступно.") : ""
        playerOperationId = result.state === "sent" ? result.id : ""
    }
    function playerCount(key) {
        const value = playerAccess[key]
        return value === undefined ? "—" : String(value.length)
    }
    function membership(key, name) {
        const values = playerAccess[key]
        if (values === undefined) return undefined
        return values.some(value => value.toLowerCase() === name.toLowerCase())
    }
    function resetWorld() { view.fixture.port = 25565; view.fixture.gameMode = 0; view.fixture.difficulty = 2; view.renderDistance = 10; view.simulationDistance = 8; view.fixture.pvp = true; view.hardcore = false }
    signal openTab(int index)
    spacing: 10
    RowLayout {
        Layout.fillWidth: true
        Layout.bottomMargin: 8
        spacing: 8
        ColumnLayout {
            id: serverHeading
            transform: HeadingShift { watched: serverHeading; scopeKey: String(view.tab) }
            Layout.fillWidth: true
            spacing: 4
            Note { text: view.tab === 10 ? "WITHER  /  ПРИЛОЖЕНИЕ" : view.serverName.toUpperCase() + (view.tab >= 6 ? "  /  ДАННЫЕ" : view.tab === 2 || view.tab === 5 ? "  /  УПРАВЛЕНИЕ" : view.tab === 3 || view.tab === 4 ? "  /  КОНФИГУРАЦИЯ" : "  /  СЕРВЕР"); color: view.theme[16]; font.letterSpacing: 1.1; font.pixelSize: 10; font.bold: true; elide: Text.ElideRight }
            Head { text: view.tab === 10 ? "Настройки приложения" : view.sections[view.tab]; font.pixelSize: view.compact ? 29 : 33; font.bold: true; Layout.topMargin: 8; Layout.bottomMargin: 3 }
            Note {
                text: ["Состояние сервера, игроки и последние события.", "Журнал процесса и команды Minecraft.", "Моды, плагины и зависимости этой сборки.", "Java, память и параметры запуска", "Правила мира и параметры подключения.", "Игроки, доступ и управление.", "Настройки сервера, конфиги модов и история файлов.", "Резервные копии и восстановление сервера.", "Расписание копий, автозапуска и перезапуска.", "Локальные журналы сервера и Wither.", "Папка данных, журналы и сведения о программе."][view.tab]
            }
        }
        Rectangle {
            visible: view.tab !== 10; Layout.alignment: Qt.AlignBottom; Layout.bottomMargin: 5
            implicitWidth: statusRow.implicitWidth + 18; implicitHeight: 27; radius: 13
            color: view.theme[11]; border.color: view.theme[5]
            RowLayout {
                id: statusRow; anchors.centerIn: parent; spacing: 7
                Rectangle { width: 6; height: 6; radius: 3; color: view.running ? "#74b891" : view.theme[15] }
                Label { objectName: "ServerHeaderStatus"; text: view.serverStatus; color: view.theme[14]; font.pixelSize: 11 }
            }
        }
        WButton {
            objectName: "ServerPower"; visible: view.tab !== 10; theme: view.theme
            text: view.running ? "Остановить" : view.liveServer && !view.vanillaControl.installed ? "Подготовить" : "Запустить"
            wpfGlyph: view.running ? "Stop" : view.liveServer && !view.vanillaControl.installed ? "Gear" : "Play"
            highlightedAction: !view.running; softDanger: view.running
            enabled: !view.liveServer || !view.vanillaControl.busy
            Layout.alignment: Qt.AlignBottom; Layout.minimumWidth: 116; Layout.preferredHeight: 36
            font.pixelSize: 12; font.weight: Font.DemiBold
            onClicked: if (enabled) view.requestPower()
        }
        WButton {
            id: serverActionsButton
            visible: view.tab !== 10; theme: view.theme; wpfGlyph: "More"
            Accessible.name: "Действия сервера"; onClicked: serverActions.open()
            Layout.alignment: Qt.AlignBottom; Layout.preferredWidth: 36; Layout.preferredHeight: 36
            padding: 0
            WMenu { theme: view.theme;
                id: serverActions; y: serverActionsButton.height
                palette.window: view.theme[3]; palette.base: view.theme[3]; palette.text: view.theme[14]; palette.buttonText: view.theme[14]
                MenuItem { text: "Открыть папку"; enabled: view.liveServer && view.vanillaControl.installed
                    onTriggered: if (enabled) view.vanillaControl.openServerFolder() }
                MenuItem { text: "Сменить обложку"; enabled: !view.liveServer || !view.vanillaControl.busy; onTriggered: if (enabled) view.requestCover() }
                MenuItem { text: "Настройки запуска"; onTriggered: view.openTab(3) }
                MenuItem { text: "Открыть консоль"; onTriggered: view.openTab(1) }
            }
        }
    }
    Note {
        visible: view.liveServer && view.tab !== 0 && view.tab !== 10 && text !== ""
        text: view.liveServer ? view.vanillaControl.notice : ""
        textFormat: Text.PlainText
    }
    Loader {
        id: pane
        objectName: "serverTabLoader"
        Layout.fillWidth: true
        sourceComponent: view.tab === 0 ? overview : view.tab === 1 ? serverConsolePage : view.tab === 3 ? launch : view.tab === 4 ? world : view.tab === 5 ? players : dataPages
    }

    component Head: Label { color: view.theme[14]; Layout.fillWidth: true; font.weight: Font.DemiBold; elide: Text.ElideRight }
    component Note: Label { color: view.theme[15]; Layout.fillWidth: true; wrapMode: Text.WordWrap }
    component Field: TextField { Layout.fillWidth: true; color: view.theme[14]; placeholderTextColor: view.theme[15]; background: Rectangle { radius: 8; color: view.theme[11]; border.color: parent.activeFocus ? view.theme[16] : view.theme[5] } }
    component Select: WpfSettingsChoice { theme: view.theme; Layout.fillWidth: true; palette.buttonText: view.theme[14]; background: Rectangle { radius: 8; color: view.theme[11]; border.color: view.theme[5] } }
    component Plate: Rectangle {
        id: panel
        default property alias entries: group.data
        Layout.fillWidth: true
        implicitHeight: group.implicitHeight + 24
        border.color: view.theme[5]
        color: Wpf.tone(view.theme,"#201C2B")
        radius: 12
        ColumnLayout { id: group; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 12; spacing: 7 }
    }
    component WorldBanner: Rectangle {
        id: banner
        property bool passportOnly: false
        Layout.fillWidth: true
        implicitHeight: 155
        color: Wpf.tone(view.theme,"#282135")
        radius: 12
        clip: true
        Image {
            anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom
            width: parent.width * (banner.passportOnly ? .60 : .64)
            source: view.fixture.coverSource
            asynchronous: true; fillMode: banner.passportOnly ? Image.PreserveAspectFit : Image.PreserveAspectCrop
            horizontalAlignment: Image.AlignRight
            sourceSize.width: 1450
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient { orientation: Gradient.Horizontal
                GradientStop { position: 0; color: banner.color }
                GradientStop { position: banner.passportOnly ? .40 : .36; color: banner.color }
                GradientStop { position: banner.passportOnly ? .874 : .706; color: Qt.alpha(banner.color,banner.passportOnly ? .11 : 0) }
            }
        }
        WinterTrim { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 11; visible: view.winter }
        Canvas {
            anchors.fill: parent; z: 2
            property color surround: view.theme[0]
            onSurroundChanged: requestPaint()
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                const c = getContext("2d"); const r = 12
                c.reset(); c.clearRect(0,0,width,height); c.fillStyle = surround
                function corner(x,y,sx,sy) {
                    c.save(); c.translate(x,y); c.scale(sx,sy)
                    c.beginPath(); c.moveTo(0,0); c.lineTo(r,0); c.quadraticCurveTo(0,0,0,r); c.closePath(); c.fill(); c.restore()
                }
                corner(0,0,1,1); corner(width,0,-1,1); corner(0,height,1,-1); corner(width,height,-1,-1)
            }
        }
        ColumnLayout {
            anchors.left: parent.left; anchors.leftMargin: banner.passportOnly ? 18 : 21
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(parent.width - 42,Math.max(240,parent.width * .65))
            spacing: 5
            Label { text: "ОФОРМЛЕНИЕ МИРА"; color: view.theme[16]; font.letterSpacing: 1.15; font.pixelSize: 10; font.bold: true }
            Label { text: "Паспорт мира"; color: view.theme[14]; font.pixelSize: 24; font.bold: true }
            Label { Layout.fillWidth: true; text: view.fixture.coverName + (banner.passportOnly ? " · Зима · 10 фаз суток" : " · Зима · Закат"); color: view.theme[15]; font.pixelSize: 12; elide: Text.ElideRight }
            WButton {
                objectName: "OverviewCoverButton"
                theme: view.theme; text: "Сменить обложку"; wpfGlyph: "World"; highlightedAction: true; Layout.topMargin: 3
                implicitHeight: 32; font.pixelSize: 12; font.weight: Font.DemiBold
                enabled: !view.liveServer || !view.vanillaControl.busy
                onClicked: if (enabled) view.requestCover()
            }
        }
        Rectangle {
            visible: banner.passportOnly; anchors.fill: parent; z: 3
            color: "transparent"; border.color: view.theme[5]; radius: 12
        }
        Label {
            visible: !banner.passportOnly && banner.width > 440
            anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 11
            text: view.fixture.coverName + " · Зима"; color: "#fff5ff"; font.pixelSize: 11; padding: 5; leftPadding: 8; rightPadding: 8
            background: Rectangle { radius: 10; color: "#df251c30"; border.color: "#80684e91" }
        }
    }
    Component {
        id: overview
        ColumnLayout {
            id: dashboard
            spacing: 11
            property var copies: ({})
            function readCopies() {
                if (!view.liveServer || !view.vanillaControl.installed) { copies = ({}); return }
                if (!view.vanillaControl.serverBackup.busy && !view.vanillaControl.serverRestore.busy)
                    copies = view.vanillaControl.serverBackups(view.vanillaControl.selectedProfile)
            }
            Component.onCompleted: readCopies()
            Connections {
                target: view.vanillaControl ?? null
                function onBackupChanged() { dashboard.readCopies() }
                function onRestoreChanged() { dashboard.readCopies() }
            }
            Connections {
                target: view
                function onWorldProfileChanged() { dashboard.readCopies() }
            }
            WorldBanner { implicitHeight: 155 }
            GridLayout {
                Layout.fillWidth: true
                columns: width < 780 ? 2 : 4
                columnSpacing: 8
                rowSpacing: 8
                Repeater {
                    model: [["Игроки онлайн","На сервере сейчас"],["Процессор","Нагрузка JVM"],["Память","Память процессов"],["TPS","Тиков в секунду"]]
                    delegate: Plate {
                        required property int index
                        required property var modelData
                        Layout.preferredWidth: 140
                        Layout.minimumHeight: 78
                        RowLayout {
                            Layout.fillWidth: true; spacing: 10
                            Rectangle {
                                Layout.preferredWidth: 28; Layout.preferredHeight: 28; Layout.alignment: Qt.AlignTop
                                radius: 8; color: view.theme[13]
                                LibraryGlyph { anchors.centerIn: parent; name: ["Players","OverviewCpu","OverviewRam","OverviewPulse"][index]; ink: view.theme[16] }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 2
                                Note { text: modelData[0]; font.pixelSize: 12 }
                                Head {
                                    objectName: "overviewMetric" + index
                                    text: view.liveServer ? [view.onlineMetric,view.cpuLabel,view.ramLabel,"—"][index]
                                        : view.running ? ["2","7 %","1,4 ГБ","20,0"][index] : index === 0 ? "0" : "—"
                                    font.pixelSize: 19
                                }
                                Note { text: modelData[1]; font.pixelSize: 11 }
                            }
                        }
                    }
                }
            }
            GridLayout {
                Layout.fillWidth: true
                columns: width < 670 ? 1 : 2
                columnSpacing: 8
                rowSpacing: 8
                Plate {
                    Layout.alignment: Qt.AlignTop
                    Layout.preferredWidth: 400
                    RowLayout {
                        Head { text: "Нагрузка сервера"; font.pixelSize: 16 }
                        Repeater {
                            model: ["ЦП","ОЗУ","TPS"]
                            delegate: WButton {
                                required property int index
                                required property string modelData
                                theme: view.theme; selected: index === view.metric; text: modelData
                                onClicked: view.metric = index
                            }
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true; implicitHeight: 133; radius: 8; color: view.theme[4]
                        Canvas {
                            id: processChart
                            objectName: "serverProcessChart"
                            anchors.fill: parent
                            visible: view.running && series.some(value => value >= 0)
                            property int mode: view.metric
                            property var series: view.liveServer ? mode === 0 ? view.usage.cpuHistory || []
                                : mode === 1 ? view.usage.ramHistory || [] : []
                                : [[26,44,37,49,46,71,55,78,59],[35,37,41,44,42,46,49,53,52],[85,87,82,86,87,87,86,87,87]][mode]
                            property real chartScale: view.liveServer && mode === 1 ? Math.max(64, ...series) : 100
                            property color stroke: view.theme[16]
                            onSeriesChanged: requestPaint()
                            onChartScaleChanged: requestPaint()
                            onVisibleChanged: requestPaint()
                            onStrokeChanged: requestPaint()
                            onWidthChanged: requestPaint()
                            onHeightChanged: requestPaint()
                            onPaint: {
                                const ctx = getContext("2d"); ctx.reset()
                                if (!visible || width < 24 || height < 20) return
                                ctx.strokeStyle = stroke; ctx.fillStyle = stroke; ctx.lineWidth = 2
                                const slots = view.liveServer ? 59 : Math.max(1, series.length - 1)
                                let joined = false
                                let lastX = -1
                                let lastY = -1
                                ctx.beginPath()
                                series.forEach((value,i) => {
                                    if (value < 0) { joined = false; return }
                                    const x = width - 12 - (series.length - 1 - i) * (width - 24) / slots
                                    const y = (height - 20) * (1 - Math.min(1, value / chartScale)) + 10
                                    if (!joined) ctx.moveTo(x,y); else ctx.lineTo(x,y)
                                    joined = true; lastX = x; lastY = y
                                })
                                ctx.stroke()
                                if (lastX >= 0) {
                                    ctx.beginPath(); ctx.arc(lastX,lastY,2.5,0,Math.PI*2); ctx.fill()
                                }
                            }
                        }
                        Label { anchors.centerIn: parent; visible: !processChart.visible
                            text: view.liveServer && view.metric === 2 ? "Нет данных TPS" : "Нет измерений"; color: view.theme[15] }
                    }
                    Note { text: view.liveServer
                        ? view.metric === 0 ? "Доля всей мощности процессора · последние 60 секунд"
                            : view.metric === 1 ? "Рабочий набор Java в ОЗУ · последние 60 секунд"
                            : "Замеры TPS от сервера пока не подключены."
                        : view.running ? "Тестовые показатели · не замеры реального сервера" : "История собирается в этой сессии Wither"; font.pixelSize: 11 }
                }
                Plate {
                    Layout.alignment: Qt.AlignTop
                    Layout.preferredWidth: 255
                    Head { text: "Сейчас на сервере"; font.pixelSize: 16 }
                    Note {
                        textFormat: Text.PlainText
                        text: !view.running ? "Сервер остановлен" : !view.liveServer ? "●  Игрок 1\n●  Игрок 2"
                            : view.playerAccess.online === undefined ? "Список игроков не обновлён."
                            : view.playerAccess.online.length ? view.playerAccess.online.slice(0,5).join("\n") : "Нет игроков онлайн"
                    }
                    WButton { theme: view.theme; text: "Все игроки"; wpfGlyph: "Chevron"; implicitHeight: 28; onClicked: view.openTab(5) }
                }
            }
            GridLayout {
                Layout.fillWidth: true; columns: width < 690 ? 1 : 3; columnSpacing: 8; rowSpacing: 8
                Plate { Head { text: "Последние события" } Note { text: view.liveServer ? view.vanillaControl.notice || "Нет событий" : view.running ? "Тестовый сценарий запуска" : "Нет событий" } WButton { theme: view.theme; text: "Консоль"; onClicked: view.openTab(1) } }
                Plate {
                    id: connectionCard
                    Head { text: "Подключение" }
                    Note {
                        text: view.joinServer && view.joinServer.localStatus.kind === "minecraft"
                            ? "Локальный сервер · 127.0.0.1:" + view.joinServer.localStatus.port
                            : "Допустимый адрес не подтверждён"
                    }
                    RowLayout {
                        WButton {
                            objectName: "ServerCopyLocalAddress"
                            theme: view.theme; text: "Копировать"
                            enabled: !!view.joinServer && view.joinServer.localStatus.kind === "minecraft"
                            onClicked: if (enabled) addressCopy.copyAddress("127.0.0.1:" + view.joinServer.localStatus.port)
                        }
                        WButton {
                            objectName: "ServerJoinLocalOpen"
                            visible: !!view.joinController
                            theme: view.theme; text: "Подключиться"; highlightedAction: true
                            enabled: view.canOpenJoin
                            onClicked: {
                                if (!enabled) return
                                view.joinNotice = ""
                                const choice = view.joinController.localLaunchOptions(view.joinProfile)
                                if (!choice.ok) { view.joinNotice = choice.message || "Подключение недоступно."; return }
                                joinPicker.choice = choice
                                joinCombo.currentIndex = -1
                                joinPicker.open()
                            }
                        }
                    }
                    TextEdit {
                        id: addressCopy
                        visible: false
                        function copyAddress(value) { text = value; selectAll(); copy(); deselect(); text = "" }
                    }
                    Note { objectName: "ServerJoinLocalNotice"; visible: view.joinNotice !== ""; text: view.joinNotice }
                    WButton {
                        objectName: "ServerJoinLocalCancel"; visible: view.preparingJoin
                        theme: view.theme; text: "Отмена"
                        onClicked: if (view.preparingJoin) view.joinController.cancel()
                    }
                    WDialog {
                        id: joinPicker
                        theme: view.theme
                        emblem: "World"
                        objectName: "ServerJoinLocalPicker"
                        property var choice: null
                        title: "Подключиться к серверу"
                        modal: true
                        closePolicy: Popup.CloseOnEscape
                        parent: Overlay.overlay
                        anchors.centerIn: parent
                        width: Math.min(460, parent ? parent.width - 24 : 460)
                        palette.window: view.theme[3]; palette.windowText: view.theme[14]
                        contentItem: ColumnLayout {
                            Note {
                                textFormat: Text.PlainText
                                text: joinPicker.choice ? joinPicker.choice.name + " · 127.0.0.1:" + joinPicker.choice.port : ""
                            }
                            Note {
                                text: joinCombo.count ? "Выберите установленную сборку." :
                                    "Нет подготовленных сборок с подходящей версией Minecraft и загрузчиком."
                            }
                            Select {
                                id: joinCombo
                                objectName: "ServerJoinLocalPack"
                                visible: count > 0
                                model: joinPicker.choice ? joinPicker.choice.items.map(p => p.name + " · " + p.game + " · " + p.loader + (p.build ? " " + p.build : "")) : []
                                displayText: currentIndex < 0 ? "Выберите сборку" : currentText
                            }
                        }
                        footer: DialogButtonBox {
                            WButton { theme: view.theme; text: "Отмена"; DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
                            WButton {
                                objectName: "ServerJoinLocalConfirm"
                                theme: view.theme; text: "Подключиться"; highlightedAction: true
                                enabled: view.canOpenJoin && !!joinPicker.choice && view.joinProfile === joinPicker.choice.profile &&
                                    joinCombo.currentIndex >= 0 && joinCombo.currentIndex < joinCombo.count
                                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                            }
                        }
                        onAccepted: {
                            const choice = joinPicker.choice
                            if (!view.canOpenJoin || !choice || choice.profile !== view.joinProfile || joinCombo.currentIndex < 0 ||
                                joinCombo.currentIndex >= choice.items.length) return
                            const id = choice.items[joinCombo.currentIndex].id
                            if (view.joinController.launchLocalSelected(id,choice.profile,choice.run,choice.port))
                                view.joinPack = id
                            view.joinNotice = view.joinController.notice
                        }
                        onClosed: choice = null
                        Connections {
                            target: view
                            function onCanOpenJoinChanged() { if (!view.canOpenJoin && joinPicker.visible) joinPicker.close() }
                            function onJoinProfileChanged() { if (joinPicker.visible) joinPicker.close() }
                        }
                    }
                }
                Plate {
                    Head { text: "Резервные копии" }
                    Note { text: dashboard.copies.ok ? dashboard.copies.items.length ?
                        "Копий: " + dashboard.copies.items.length : "Копий пока нет" : view.liveServer ? "Список копий не прочитан" : "Копий пока нет" }
                    WButton { theme: view.theme; text: "Открыть"; wpfGlyph: "Archive"; implicitHeight: 28; onClicked: view.openTab(7) }
                }
            }
        }
    }
    Component {
        id: serverConsolePage
        GridLayout {
            id: consoleGrid
            columns: 2
            columnSpacing: 10
            rowSpacing: 9
            property string selectedText: ""
            readonly property int sideWidth: view.narrow ? 130 : view.compact ? 169 : 216
            readonly property bool canCommand: view.canManagePlayers
            function sendCommand() {
                if (!canCommand) return
                const cmd = commandLine.text.trim().toLowerCase()
                if (cmd === "list") {
                    view.trackPlayer(view.vanillaControl.refreshPlayers(view.playerAccess.profile,view.playerAccess.run))
                    commandLine.clear()
                } else if (cmd === "save-all" && view.playerAccess.canSaveWorld) {
                    view.trackPlayer(view.vanillaControl.saveRunningWorld(view.playerAccess.profile,view.playerAccess.run))
                    commandLine.clear()
                } else view.playerError = "В этой версии доступны list и save-all."
            }
            Shortcut {
                sequence: "Ctrl+F"
                enabled: view.tab === 1 && consoleGrid.visible
                onActivated: { search.forceActiveFocus(); search.selectAll() }
            }
            RowLayout {
                Layout.columnSpan: 2; Layout.fillWidth: true; spacing: 7
                Label {
                    text: "Minecraft Java"; font.pixelSize: 10; padding: 5; leftPadding: 8; rightPadding: 8
                    color: view.theme[14]; background: Rectangle { radius: 11; color: view.theme[11] }
                }
                Label {
                    text: view.liveServer ? view.vanillaControl.loader : "Vanilla"; textFormat: Text.PlainText
                    font.pixelSize: 10; padding: 5; leftPadding: 8; rightPadding: 8; color: view.theme[14]
                    background: Rectangle { radius: 11; color: view.theme[11] }
                }
                Item { Layout.fillWidth: true }
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.alignment: Qt.AlignTop; spacing: 8
                Plate {
                    Layout.fillWidth: true
                    Head { text: "Журнал сервера"; font.pixelSize: 14; font.bold: true }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 7
                        Rectangle {
                            implicitHeight: 34; implicitWidth: logFilter.implicitWidth + 4
                            radius: 8; color: "transparent"; border.color: view.theme[5]
                            RowLayout {
                                id: logFilter; anchors.centerIn: parent; spacing: 1
                                WButton {
                                    objectName: "ConsoleAll"; theme: view.theme; text: "Всё"; flatRail: true; selected: view.consoleModel.level === 0
                                    implicitHeight: 28; leftPadding: 5; rightPadding: 5; font.pixelSize: 11
                                    onClicked: view.consoleModel.level = 0
                                }
                                WButton {
                                    objectName: "ConsoleImportant"; theme: view.theme; text: "Важное"; flatRail: true; selected: view.consoleModel.level === 4
                                    implicitHeight: 28; leftPadding: 5; rightPadding: 5; font.pixelSize: 11
                                    onClicked: view.consoleModel.level = 4
                                }
                            }
                        }
                        Field {
                            id: search; objectName: "ConsoleSurface"
                            Layout.fillWidth: false; Layout.preferredWidth: view.narrow ? 106 : view.compact ? 130 : 160
                            implicitHeight: 34; rightPadding: 27; font.pixelSize: 11; clip: true
                            placeholderText: "Найти в журнале"; text: view.consoleModel.query
                            onTextEdited: view.consoleModel.query = text
                            Keys.onEscapePressed: { clear(); view.consoleModel.query = "" }
                            WButton {
                                theme: view.theme; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                implicitWidth: 24; implicitHeight: 30; padding: 0; flatRail: true; wpfGlyph: "Search"
                                Accessible.name: "Найти в журнале"
                                onClicked: { search.forceActiveFocus(); search.selectAll() }
                            }
                        }
                        WButton {
                            id: consoleActions; objectName: "ConsoleActions"; theme: view.theme; wpfGlyph: "More"
                            width: 32; implicitWidth: 32; implicitHeight: 34; padding: 0
                            Accessible.name: "Действия журнала"; onClicked: journalMenu.open()
                            WMenu { theme: view.theme;
                                id: journalMenu; y: consoleActions.height
                                palette.window: view.theme[3]; palette.base: view.theme[3]; palette.text: view.theme[14]
                                MenuItem { text: "Полный журнал"; enabled: view.liveServer && view.vanillaControl.journal !== ""
                                    onTriggered: if (enabled) view.vanillaControl.openServerJournal() }
                                MenuItem { text: "Копировать выделение"; enabled: !!consoleGrid.selectedText
                                    onTriggered: if (enabled) {
                                        clipboard.text = consoleGrid.selectedText
                                        clipboard.selectAll(); clipboard.copy(); clipboard.deselect(); clipboard.text = ""
                                    } }
                                MenuItem {
                                    objectName: "ServerSaveRunningWorld"; text: "Сохранить мир"
                                    enabled: consoleGrid.canCommand && !!view.playerAccess.canSaveWorld
                                    onTriggered: if (enabled) view.trackPlayer(view.vanillaControl.saveRunningWorld(view.playerAccess.profile,view.playerAccess.run))
                                }
                                MenuItem { text: "Список игроков"; enabled: consoleGrid.canCommand
                                    onTriggered: if (enabled) view.trackPlayer(view.vanillaControl.refreshPlayers(view.playerAccess.profile,view.playerAccess.run)) }
                                MenuSeparator {}
                                MenuItem { objectName: "ConsoleFollow"; text: "Автопрокрутка"; checkable: true; checked: view.followConsole
                                    onTriggered: { view.followConsole = checked; if (checked) lines.positionViewAtEnd() } }
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: Math.max(100, Math.min(510, view.viewportHeight - (view.narrow ? 324 : 275)))
                        radius: 9; color: view.theme[4]; border.color: view.theme[5]
                        ListView {
                            id: lines; objectName: "serverConsoleLines"
                            anchors.fill: parent; anchors.margins: 7; clip: true; spacing: 1
                            model: view.consoleModel
                            onCountChanged: { consoleGrid.selectedText = ""; if (view.followConsole) positionViewAtEnd() }
                            delegate: Rectangle {
                                id: line
                                required property int index
                                required property int lineNumber
                                required property string lineText
                                required property string severity
                                width: ListView.view.width; height: lineLabel.implicitHeight + 3
                                radius: 3
                                color: index % 2 ? view.theme[10] : "transparent"
                                Label {
                                    id: number
                                    x: 4; width: 27; text: String(line.lineNumber).padStart(2,"0")
                                    font.family: Qt.platform.os === "osx" ? "Menlo" : "monospace"; font.pixelSize: 10; color: view.theme[15]
                                }
                                TextEdit {
                                    id: lineLabel
                                    x: 35; width: line.width - 39
                                    text: line.lineText; textFormat: TextEdit.PlainText
                                    readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere
                                    color: line.severity === "WARN" || line.severity === "ERROR" ? view.theme[18] : view.theme[14]
                                    font.family: Qt.platform.os === "osx" ? "Menlo" : "monospace"; font.pixelSize: 11
                                    selectionColor: view.theme[16]; selectedTextColor: view.theme[17]
                                    onSelectedTextChanged: consoleGrid.selectedText = selectedText
                                }
                            }
                        }
                        Label {
                            visible: lines.count === 0; anchors.centerIn: parent
                            text: view.consoleModel.query ? "Нет совпадений" : "Вывод сервера появится здесь"
                            color: view.theme[15]; font.pixelSize: 11
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 8
                        LibraryGlyph { name: "Chevron"; ink: view.theme[15] }
                        Field {
                            id: commandLine; objectName: "ServerConsoleCommand"
                            implicitHeight: 34; font.pixelSize: 11
                            enabled: consoleGrid.canCommand
                            maximumLength: 32
                            placeholderText: enabled ? "list или save-all" : "Команды доступны после запуска сервера"
                            onAccepted: consoleGrid.sendCommand()
                        }
                        WButton {
                            objectName: "ServerConsoleSend"; theme: view.theme; text: "Отправить"; wpfGlyph: "Send"
                            highlightedAction: true; enabled: consoleGrid.canCommand && commandLine.text.trim() !== ""
                            onClicked: consoleGrid.sendCommand()
                        }
                        TextEdit { id: clipboard; visible: false }
                    }
                    Note { objectName: "ServerConsoleOperation"; visible: view.liveServer && view.playerMessage !== ""; text: view.playerMessage }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Note { text: "Ctrl+F · Поиск по журналу"; font.pixelSize: 10 }
                    Label { text: view.followConsole ? "Следить за выводом: включено" : "Следить за выводом: выключено"; color: view.theme[15]; font.pixelSize: 10 }
                }
            }
            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: consoleGrid.sideWidth; Layout.maximumWidth: consoleGrid.sideWidth
                spacing: 10
                Plate {
                    Head { text: "Состояние"; font.pixelSize: 14; font.bold: true }
                    Repeater {
                        model: [["Процессор",view.cpuLabel],["Память",view.ramLabel],["TPS","—"],["Время работы",view.elapsedLabel]]
                        delegate: ColumnLayout {
                            required property var modelData
                            RowLayout {
                                Layout.fillWidth: true
                                Note { text: modelData[0]; font.pixelSize: 11 }
                                Label { text: view.running ? modelData[1] : "—"; color: view.theme[14]; font.pixelSize: 11 }
                            }
                            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: view.theme[5] }
                        }
                    }
                }
                Plate {
                    Head { text: "Игроки онлайн"; font.pixelSize: 14; font.bold: true; wrapMode: Text.WordWrap; elide: Text.ElideNone }
                    Note { text: "На сервере · " + view.onlineMetric; font.pixelSize: 11 }
                    WButton { theme: view.theme; text: "Все игроки"; wpfGlyph: "Chevron"; implicitHeight: 28; font.pixelSize: 11; onClicked: view.openTab(5) }
                }
            }
        }
    }

    Component {
        id: launch
        ColumnLayout {
            id: launchForm
            objectName: "serverLaunchForm"
            spacing: 9
            readonly property bool local: !!view.vanillaControl
            readonly property string profile: local ? view.vanillaControl.selectedProfile : ""
            property var snapshot: ({})
            property int draftJava: 0
            property string draftMin: ""
            property string draftMax: ""
            property string draftThreads: ""
            // Reading profile can trigger onProfileChanged and refresh snapshot in this binding.
            readonly property bool canEdit: local && !!snapshot.revision
                && snapshot.profile === view.vanillaControl.selectedProfile
                && !view.vanillaControl.busy && !view.vanillaControl.running
            readonly property int ramLimit: snapshot.memoryLimit || view.settingsBridge?.memoryLimit || 4096
            readonly property bool valid: [draftMin,draftMax,draftThreads].every(value => value === "" || /^\d+$/.test(value))
                && [draftMin,draftMax].every(value => Number(value) === 0 || Number(value) >= 32 && Number(value) <= ramLimit)
                && Number(draftThreads) <= 1024 && (!Number(draftMax) || Number(draftMin) <= Number(draftMax))
            readonly property bool dirty: !!snapshot.revision && (snapshot.java !== draftJava || snapshot.min !== Number(draftMin)
                || snapshot.max !== Number(draftMax) || snapshot.threads !== Number(draftThreads))
            function refresh() {
                snapshot = local ? view.vanillaControl.launchSettings() : ({})
                draftJava = snapshot.java || 0
                draftMin = snapshot.min ? String(snapshot.min) : ""
                draftMax = snapshot.max ? String(snapshot.max) : ""
                draftThreads = snapshot.threads ? String(snapshot.threads) : ""
            }
            onProfileChanged: refresh()
            Component.onCompleted: refresh()
            Plate {
                Note { text: "КОНФИГУРАЦИЯ"; color: view.theme[16]; font.letterSpacing: 1.1; font.pixelSize: 10; font.bold: true; elide: Text.ElideRight }
                Head { text: "Среда запуска"; font.pixelSize: 17 }
                Note { text: "Java, память и точка входа для этой сборки." }
            }
            Note { visible: view.running; text: "Сервер запущен. Для изменения параметров остановите его."; color: view.theme[18] }
            GridLayout {
                id: launchGrid
                Layout.fillWidth: true
                columns: view.width >= 680 ? 2 : 1
                columnSpacing: 10
                rowSpacing: 9
                Plate {
                    Layout.alignment: Qt.AlignTop
                    Layout.preferredWidth: launchGrid.columns === 2 ? (view.width - 10) / 2 : view.width
                    Layout.maximumWidth: Layout.preferredWidth
                    Head { objectName: "JavaVersion"; text: "Java и память"; font.pixelSize: 17 }
                    Note { text: "Версия Java" }
                    Select {
                        objectName: "LaunchJava"
                        model: local ? ["Автоматически", "Java " + (launchForm.snapshot.required || "—")] : ["Java 8","Java 17","Java 21"]
                        currentIndex: local ? (launchForm.draftJava ? 1 : 0) : [8,17,21].indexOf(view.java)
                        enabled: local ? launchForm.canEdit : !view.running
                        onActivated: function(i) {
                            if (local) launchForm.draftJava = i === 1 ? launchForm.snapshot.required : 0
                            else view.java = [8,17,21][i]
                        }
                    }
                    Note { visible: local && !!launchForm.snapshot.required
                        text: "Minecraft требует Java " + launchForm.snapshot.required + (launchForm.snapshot.javaFound ? " · найдена" : " · не найдена") }
                    RowLayout {
                        ColumnLayout {
                            Layout.fillWidth: true
                            Note { text: "Минимум (Xms), МБ" }
                            Field { objectName: "LaunchMinRam"; text: local ? launchForm.draftMin : "1024"
                                placeholderText: "Авто"; readOnly: local ? !launchForm.canEdit : view.running; maximumLength: 5
                                validator: IntValidator { bottom: 0; top: launchForm.ramLimit }
                                onTextEdited: if (local) launchForm.draftMin = text }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Note { text: "Максимум (Xmx), МБ" }
                            Field { objectName: "LaunchMaxRam"; text: local ? launchForm.draftMax : String(Math.min(view.launchMemory,launchForm.ramLimit))
                                placeholderText: "Авто"; readOnly: local ? !launchForm.canEdit : view.running; maximumLength: 5
                                validator: IntValidator { bottom: 0; top: launchForm.ramLimit }
                                onTextEdited: if (local) launchForm.draftMax = text
                                onEditingFinished: {
                                    if (local) return
                                    const n = Number(text)
                                    if (/^\d+$/.test(text) && n >= 32 && n <= launchForm.ramLimit) view.launchMemory = n
                                    text = String(Math.min(view.launchMemory,launchForm.ramLimit))
                                }
                            }
                        }
                    }
                    Note { text: qsTr("Лимит на этом ПК: %1 МБ. 1 ГБ = 1024 МБ.").arg(launchForm.ramLimit) }
                    Note { visible: local; text: "Потоки процессора" }
                    Field { visible: local; objectName: "LaunchThreads"; text: launchForm.draftThreads; placeholderText: "Авто"
                        readOnly: !launchForm.canEdit; maximumLength: 4; validator: IntValidator { bottom: 0; top: 1024 }
                        onTextEdited: launchForm.draftThreads = text }
                    Note { text: "Аргументы JVM" }
                    Field { placeholderText: local ? "Пользовательские аргументы не подключены" : "Дополнительные аргументы не заданы"
                        readOnly: local || view.running }
                    WButton { visible: local; objectName: "LaunchAuto"; theme: view.theme; text: "Автоподбор"; enabled: launchForm.canEdit
                        onClicked: { launchForm.draftJava = 0; launchForm.draftMin = ""; launchForm.draftMax = String(Math.min(2048,launchForm.ramLimit)); launchForm.draftThreads = "" } }
                    Note { visible: local && launchForm.dirty && !launchForm.valid; text: "Проверь пределы памяти и число потоков."; color: view.theme[18] }
                }
                Plate {
                    Layout.alignment: Qt.AlignTop
                    Layout.preferredWidth: launchGrid.columns === 2 ? (view.width - 10) / 2 : view.width
                    Layout.maximumWidth: Layout.preferredWidth
                    Head { text: "Профиль запуска"; font.pixelSize: 17 }
                    Note { text: "Способ запуска" }
                    Select { visible: !local; model: ["Указанный файл","Автоматическое определение"]; enabled: !view.running }
                    Field { visible: local; text: launchForm.snapshot.method || "—"; readOnly: true }
                    Note { text: "Точка входа" }
                    Field { text: local ? launchForm.snapshot.entry || "—" : "server.jar"; readOnly: true }
                    Note { text: "Рабочая папка" }
                    Field { text: local ? launchForm.snapshot.directory || "—" : "Корень серверной сборки"; readOnly: true }
                    Flow {
                        Layout.fillWidth: true; spacing: 6
                        WButton { visible: local; theme: view.theme; text: "Перечитать"; enabled: !!launchForm.profile; onClicked: launchForm.refresh() }
                        WButton { objectName: "LaunchSave"; theme: view.theme; text: "Сохранить"; highlightedAction: true
                            enabled: launchForm.canEdit && launchForm.dirty && launchForm.valid
                            onClicked: {
                                if (view.vanillaControl.saveLaunchSettings(launchForm.profile,launchForm.snapshot.revision,launchForm.draftJava,
                                        Number(launchForm.draftMin),Number(launchForm.draftMax),Number(launchForm.draftThreads)))
                                    launchForm.refresh()
                            } }
                    }
                }
            }
            Plate {
                Head { text: "Автоматизация" }
                WitherCheck { theme: view.theme; text: "Запускать автоматически"; enabled: !local && !view.running; palette.windowText: view.theme[14] }
                WitherCheck { theme: view.theme; text: "Перезапускать при аварии"; enabled: !local && !view.running; palette.windowText: view.theme[14] }
                Note { text: local ? "Автозапуск и перезапуск пока не подключены." : "Изменения в предпросмотре не сохраняются." }
            }
        }
    }

    Component {
        id: world
        ColumnLayout {
            id: rules
            spacing: 7
            objectName: "serverWorldPage"
            readonly property bool local: !!view.vanillaControl
            readonly property bool canEdit: local ? view.worldEditable : !view.running
            readonly property int render: local ? view.worldValue("view-distance", 10) : view.renderDistance
            readonly property int simulation: local ? view.worldValue("simulation-distance", 10) : view.simulationDistance
            readonly property bool hasSimulation: !local || !!view.worldSnapshot.simulation
            readonly property int activeRadius: local ? view.worldValue("spawn-protection", 16) : view.previewSpawn
            property int lastRadius: 16
            property bool additional: false
            property bool connection: false
            property bool motdValid: true
            readonly property int localPort: local ? Number(view.observedServer.port || (view.vanillaControl.installed ? view.vanillaControl.configuredLocalPort() : 0)) : view.fixture.port
            function syncRadius() { lastRadius = activeRadius > 0 ? activeRadius : 16; motdValid = true }
            function setRadius(n) {
                if (n > 0) lastRadius = n
                if (local) view.changeWorld("spawn-protection", n)
                else view.previewSpawn = n
            }
            Component.onCompleted: { view.refreshWorldSettings(); syncRadius() }
            Connections { target: view; function onWorldProfileChanged() { rules.syncRadius(); rules.additional = false; rules.connection = false } }

            component Caption: Note { font.pixelSize: 11; font.bold: true }
            component WorldPane: Rectangle {
                default property alias entries: body.data
                id: worldPane
                required property string title
                Layout.fillWidth: true; Layout.alignment: Qt.AlignTop
                Layout.minimumWidth: 0
                implicitHeight: shell.implicitHeight
                color: Wpf.tone(view.theme,"#201C2B"); border.color: view.theme[5]; radius: 12
                ColumnLayout {
                    id: shell
                    width: parent.width; spacing: 0
                    Head {
                        text: worldPane.title; leftPadding: 14; topPadding: 11; bottomPadding: 11; font.pixelSize: 14; font.bold: true
                        background: Rectangle { radius: 13; bottomLeftRadius: 0; bottomRightRadius: 0; color: Wpf.tone(view.theme,"#272230") }
                    }
                    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: view.theme[5] }
                    ColumnLayout { id: body; Layout.fillWidth: true; Layout.margins: 14; spacing: 7 }
                }
            }
            component RuleChoice: RowLayout {
                id: choice
                required property string label
                required property string hint
                required property bool value
                property alias buttonName: toggle.objectName
                signal changed(bool value)
                Layout.fillWidth: true; Layout.minimumHeight: 39
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 1
                    Head { text: choice.label; font.pixelSize: 12 }
                    Note { text: choice.hint; font.pixelSize: 11 }
                }
                Switch {
                    id: toggle
                    checked: choice.value; Accessible.name: choice.label
                    implicitWidth: 43; implicitHeight: 28
                    onClicked: choice.changed(checked)
                    indicator: Rectangle {
                        x: 2; y: (toggle.height - height) / 2; width: 39; height: 21; radius: 11
                        color: toggle.checked ? view.theme[13] : view.theme[11]
                        border.color: toggle.activeFocus || toggle.checked ? view.theme[16] : view.theme[6]
                        Rectangle {
                            width: 13; height: 13; radius: 7; anchors.verticalCenter: parent.verticalCenter
                            x: toggle.checked ? parent.width - width - 4 : 4
                            color: toggle.checked ? view.theme[16] : view.theme[15]
                        }
                    }
                }
            }
            component RuleLine: Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: view.theme[5] }
            component WorldSelect: Select {
                id: combo
                required property var glyphs
                implicitHeight: 35
                palette.window: view.theme[3]; palette.base: view.theme[3]; palette.text: view.theme[14]
                leftPadding: 28; rightPadding: 21
                indicator: LibraryGlyph {
                    x: combo.width - width - 7; y: (combo.height-height)/2
                    width: 15; height: 15; name: "ChevronDown"; ink: view.theme[15]
                }
                contentItem: Label { text: combo.displayText; color: view.theme[14]; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight }
                LibraryGlyph { anchors.left: parent.left; anchors.leftMargin: 8; anchors.verticalCenter: parent.verticalCenter
                    width: 14; height: 14; name: combo.glyphs[combo.currentIndex] || ""; ink: view.theme[14] }
            }
            component StepControl: Rectangle {
                id: step
                required property string label
                required property int value
                required property int minimum
                required property int maximum
                signal changeValue(int n)
                Layout.fillWidth: true; Layout.preferredHeight: 35
                color: view.theme[11]; border.color: view.theme[5]; radius: 10
                RowLayout {
                    anchors.fill: parent; anchors.margins: 3; spacing: 2
                    WButton { theme: view.theme; objectName: step.objectName ? step.objectName + "Minus" : ""; wpfGlyph: "Remove"; padding: 2; Layout.preferredWidth: 27; Layout.preferredHeight: 29
                        contentItem: Item { LibraryGlyph { anchors.centerIn: parent; width: 13; height: 13; name: "Remove"; ink: view.theme[14] } }
                        enabled: step.enabled && step.value > step.minimum; Accessible.name: "Уменьшить " + step.label
                        onClicked: step.changeValue(step.value-1) }
                    Head { text: String(step.value); horizontalAlignment: Text.AlignHCenter; Accessible.name: step.label; font.pixelSize: 12 }
                    WButton { theme: view.theme; objectName: step.objectName ? step.objectName + "Plus" : ""; wpfGlyph: "Add"; padding: 2; Layout.preferredWidth: 27; Layout.preferredHeight: 29
                        contentItem: Item { LibraryGlyph { anchors.centerIn: parent; width: 13; height: 13; name: "Add"; ink: view.theme[14] } }
                        enabled: step.enabled && step.value < step.maximum; Accessible.name: "Увеличить " + step.label
                        onClicked: step.changeValue(step.value+1) }
                }
            }

            ScrollView {
                id: worldScroll
                objectName: "WorldScroll"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(130, view.viewportHeight - pane.y - footer.implicitHeight - (view.compact ? 22 : 34))
                contentWidth: availableWidth
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ColumnLayout {
                    width: Math.max(0, worldScroll.availableWidth - (view.narrow ? 20 : 9))
                    spacing: 10
                    WorldBanner { passportOnly: true; implicitHeight: 145 }
                    GridLayout {
                        id: worldGrid
                        Layout.fillWidth: true
                        columns: width >= 565 ? 2 : 1
                        columnSpacing: 11; rowSpacing: 10
                        WorldPane {
                            title: "Подключение"
                            Layout.preferredWidth: worldGrid.columns === 2 ? Math.floor((worldGrid.width - 11)/2) : worldGrid.width
                            RowLayout {
                                Layout.fillWidth: true; spacing: 10
                                ColumnLayout {
                                    Layout.fillWidth: true; Layout.preferredWidth: 1
                                    Caption { text: "Адрес привязки" }
                                    Field { text: view.fixture.address; readOnly: true; implicitHeight: 35; Accessible.name: "Адрес привязки" }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; Layout.preferredWidth: 1
                                    Caption { objectName: "WorldPort"; text: "Игровой порт" }
                                    Field {
                                        text: rules.localPort > 0 ? String(rules.localPort) : ""; readOnly: rules.local || view.running
                                        implicitHeight: 35; maximumLength: 5; Accessible.name: "Порт"
                                        onEditingFinished: {
                                            const n = Number(text)
                                            if (/^\d+$/.test(text) && n >= 1 && n <= 65535) view.fixture.port = n
                                            text = String(view.fixture.port)
                                        }
                                    }
                                }
                            }
                            RuleChoice { label: "Требовать лицензию Minecraft"; hint: "Проверка аккаунта при входе."; value: true; enabled: false }
                            RuleLine {}
                            RuleChoice { label: "Открыть доступ по сети"; hint: "Подключение только на этом компьютере."; value: false; enabled: false }
                            RuleLine {}
                            RuleChoice { label: "Подбирать порт автоматически"; hint: "Если выбранный локальный порт занят."; value: !rules.local; enabled: false }
                            Flow {
                                Layout.fillWidth: true; spacing: 5
                                WButton { theme: view.theme; text: "Проверить локально"; wpfGlyph: "World"; enabled: false }
                                WButton { theme: view.theme; text: "Проверить извне…"; wpfGlyph: "Link"; enabled: false }
                            }
                        }
                        WorldPane {
                            title: "Правила мира"
                            Layout.preferredWidth: worldGrid.columns === 2 ? Math.ceil((worldGrid.width - 11)/2) : worldGrid.width
                            RowLayout {
                                Layout.fillWidth: true; spacing: 10
                                ColumnLayout {
                                    Layout.fillWidth: true; Layout.preferredWidth: 1
                                    Caption { text: "Режим игры" }
                                    WorldSelect {
                                        objectName: "WorldGameMode"; model: ["Выживание","Творческий","Приключение","Наблюдатель"]
                                        glyphs: ["Sword","Cube","Compass","Eye"]; enabled: rules.canEdit; Accessible.name: "Режим игры"
                                        currentIndex: rules.local ? view.worldValue("gamemode", 0) : view.fixture.gameMode
                                        onActivated: function(i) { if (rules.local) view.changeWorld("gamemode", i); else view.fixture.gameMode = i }
                                    }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; Layout.preferredWidth: 1
                                    Caption { text: "Сложность" }
                                    WorldSelect {
                                        objectName: "WorldDifficulty"; model: ["Мирная","Лёгкая","Нормальная","Сложная"]
                                        glyphs: ["Leaf","Sun","Shield","Sword"]; enabled: rules.canEdit; Accessible.name: "Сложность"
                                        currentIndex: rules.local ? view.worldValue("difficulty", 1) : view.fixture.difficulty
                                        onActivated: function(i) { if (rules.local) view.changeWorld("difficulty", i); else view.fixture.difficulty = i }
                                    }
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true; spacing: 10
                                ColumnLayout {
                                    Layout.fillWidth: true; Layout.preferredWidth: 1
                                    Caption { text: "Дальность прорисовки" }
                                    StepControl { label: "дальность прорисовки"; value: rules.render; minimum: 3; maximum: 32; enabled: rules.canEdit
                                        onChangeValue: n => { if (rules.local) view.changeWorld("view-distance", n); else view.renderDistance = n } }
                                }
                                ColumnLayout {
                                    visible: rules.hasSimulation; Layout.fillWidth: true; Layout.preferredWidth: 1
                                    Caption { text: "Дальность симуляции" }
                                    StepControl { label: "дальность симуляции"; value: rules.simulation; minimum: 3; maximum: 32; enabled: rules.canEdit
                                        onChangeValue: n => { if (rules.local) view.changeWorld("simulation-distance", n); else view.simulationDistance = n } }
                                }
                            }
                            RuleChoice { buttonName: "WorldPvp"; label: "PvP"; hint: "Урон между игроками."; enabled: rules.canEdit
                                value: rules.local ? view.worldValue("pvp", true) : view.fixture.pvp
                                onChanged: n => { if (rules.local) view.changeWorld("pvp", n); else view.fixture.pvp = n } }
                            RuleLine {}
                            RuleChoice { label: "Хардкор"; hint: "Постоянные последствия смерти."; enabled: rules.canEdit
                                value: rules.local ? view.worldValue("hardcore", false) : view.hardcore
                                onChanged: n => { if (rules.local) view.changeWorld("hardcore", n); else view.hardcore = n } }
                            RuleLine {}
                            RowLayout {
                                Layout.fillWidth: true
                                WitherCheck { theme: view.theme;
                                    objectName: "WorldSpawnProtection"; text: "Защита спавна"; checked: rules.activeRadius > 0
                                    enabled: rules.canEdit; palette.windowText: view.theme[14]
                                    onClicked: rules.setRadius(checked ? rules.lastRadius : 0)
                                }
                                Item { Layout.fillWidth: true }
                                StepControl {
                                    objectName: "WorldSpawnStep"; Layout.fillWidth: false; Layout.preferredWidth: 100
                                    label: "радиус защиты"; value: rules.activeRadius || rules.lastRadius; minimum: 1; maximum: 29999984
                                    enabled: rules.canEdit && rules.activeRadius > 0; onChangeValue: n => rules.setRadius(n)
                                }
                            }
                        }
                    }
                    Plate {
                        WButton {
                            objectName: "WorldAdditional"; Layout.fillWidth: true; theme: view.theme; leadingText: true
                            wpfGlyph: rules.additional ? "ChevronDown" : "Chevron"
                            text: "Дополнительные правила и производительность"
                            onClicked: rules.additional = !rules.additional
                        }
                        ColumnLayout {
                            visible: rules.additional; Layout.fillWidth: true
                            RowLayout {
                                Layout.fillWidth: true
                                ColumnLayout {
                                    Layout.fillWidth: true; Layout.preferredWidth: 2
                                    Note { text: "Описание в списке серверов" }
                                    ScrollView {
                                        Layout.fillWidth: true; Layout.preferredHeight: 58
                                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                        TextArea {
                                            objectName: "WorldMotd"
                                            text: rules.local ? view.worldValue("motd", "") : view.serverName
                                            Accessible.name: "Описание в списке серверов"; readOnly: !rules.local || !rules.canEdit
                                            color: view.theme[14]; wrapMode: TextEdit.Wrap; selectByMouse: true
                                            // Keep this compatible with TextArea both before and after the
                                            // native textEdited signal was introduced by Qt.
                                            function commitMotdEdit() {
                                                if (readOnly) return
                                                rules.motdValid = text.length <= 512
                                                if (rules.motdValid && text !== String(view.worldValue("motd", ""))) view.changeWorld("motd", text)
                                            }
                                            onTextChanged: if (activeFocus) commitMotdEdit()
                                            background: Rectangle { radius: 8; color: view.theme[11]; border.color: view.theme[5] }
                                        }
                                    }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.alignment: Qt.AlignTop
                                    Note { text: "Лимит игроков" }
                                    Field {
                                        objectName: "WorldSlots"; text: String(view.worldValue("max-players", 20)); readOnly: !rules.local || !rules.canEdit
                                        validator: IntValidator { bottom: 1; top: 2147483647 }
                                        onTextEdited: {
                                            if (acceptableInput) view.changeWorld("max-players", Number(text))
                                            else view.changeWorld("max-players", view.worldSnapshot.values ? view.worldSnapshot.values["max-players"] : 20)
                                        }
                                        onEditingFinished: if (!acceptableInput) text = String(view.worldValue("max-players",20))
                                    }
                                }
                            }
                            Flow {
                                Layout.fillWidth: true; spacing: 7
                                WitherCheck { theme: view.theme; text: "Не отключать за полёт"; checked: !!view.worldValue("allow-flight", false)
                                    enabled: rules.local && rules.canEdit; onClicked: view.changeWorld("allow-flight", checked); palette.windowText: view.theme[14] }
                                WitherCheck { theme: view.theme; text: "Назначать режим при каждом входе"; checked: !!view.worldValue("force-gamemode", false)
                                    enabled: rules.local && rules.canEdit; onClicked: view.changeWorld("force-gamemode", checked); palette.windowText: view.theme[14] }
                            }
                        }
                    }
                    Plate {
                        WButton { Layout.fillWidth: true; theme: view.theme; leadingText: true; wpfGlyph: rules.connection ? "ChevronDown" : "Chevron"
                            text: "Сведения о подключении"; onClicked: rules.connection = !rules.connection }
                        Note { visible: rules.connection; text: rules.localPort > 0 ? "Подключение: " + view.fixture.address + ":" + rules.localPort : "Адрес подключения пока не назначен."; textFormat: Text.PlainText }
                    }
                }
            }
            Plate {
                id: footer
                objectName: "WorldFooter"
                color: view.theme[1]
                RowLayout {
                    Layout.fillWidth: true; spacing: 8
                    ColumnLayout {
                        Layout.fillWidth: true
                        Head { text: "Настройки мира"; font.pixelSize: 13 }
                        Note {
                            text: view.running ? "Остановите сервер, чтобы изменить настройки." :
                                  rules.local && !view.worldSnapshot.revision ? "Нет подготовленного файла настроек." :
                                  !rules.motdValid ? "Описание длиннее 512 символов." :
                                  view.worldChanged ? "Есть несохранённые изменения." : "Изменения применяются после сохранения."
                            visible: text !== ""; font.pixelSize: 11; wrapMode: Text.NoWrap; elide: Text.ElideRight
                        }
                    }
                    RowLayout {
                        spacing: 8
                        WButton { objectName: "WorldReload"; Layout.preferredWidth: 116; theme: view.theme; padding: 6; font.pixelSize: 11; font.bold: true; text: "Перечитать"; wpfGlyph: "Refresh"
                            enabled: rules.local ? !!view.worldProfile : !view.running
                            onClicked: { if (rules.local) view.refreshWorldSettings(); else view.resetWorld(); rules.syncRadius() } }
                        WButton { objectName: "WorldReduce"; Layout.preferredWidth: 152; theme: view.theme; padding: 6; font.pixelSize: 11; font.bold: true; text: "Снизить нагрузку"; wpfGlyph: "Settings"
                            enabled: rules.canEdit && (rules.render > 8 || rules.hasSimulation && rules.simulation > 6)
                            onClicked: {
                                if (rules.local) {
                                    if (rules.render > 8) view.changeWorld("view-distance", 8)
                                    if (rules.hasSimulation && rules.simulation > 6) view.changeWorld("simulation-distance", 6)
                                } else { view.renderDistance = Math.min(rules.render,8); view.simulationDistance = Math.min(rules.simulation,6) }
                            }
                        }
                        WButton { objectName: "WorldSave"; Layout.preferredWidth: 112; theme: view.theme; padding: 6; font.pixelSize: 11; font.bold: true; text: "Сохранить"; wpfGlyph: "Check"; highlightedAction: true
                            enabled: rules.local && rules.canEdit && rules.motdValid && view.worldChanged; onClicked: { view.saveWorld(); rules.syncRadius() } }
                    }
                }
            }
        }
    }

    Component {
        id: players
        ColumnLayout {
            id: directory
            objectName: "serverPlayerDirectory"
            spacing: 10
            readonly property var access: view.playerAccess
            readonly property int tabIndex: view.playersModel.tab
            readonly property bool listKnown: !view.liveServer || !!view.playersModel.known
            readonly property bool canEdit: view.canManagePlayers && !!access.revision
            readonly property bool selectedOnline: access.online !== undefined && access.online.indexOf(view.selectedPlayer) >= 0
            readonly property var allowed: view.membership("whitelist", view.selectedPlayer)
            readonly property var operatorRole: view.membership("operators", view.selectedPlayer)
            readonly property var banned: view.membership("bans", view.selectedPlayer)
            function switchList(index) {
                view.playersModel.tab = index
                view.selectedPlayer = ""
            }
            function propose(action, name, label, mode) {
                if (!canEdit) return
                confirmPlayer.intent = {profile:access.profile, run:access.run, revision:access.revision,
                    name:name, action:action, label:label, mode:mode || "", selection:view.selectedPlayer, tab:tabIndex}
                confirmPlayer.open()
            }
            function validIntent(intent) {
                return !!intent && canEdit && intent.profile === access.profile && intent.run === access.run &&
                    intent.revision === access.revision && intent.selection === view.selectedPlayer && intent.tab === tabIndex
            }
            onCanEditChanged: if (!canEdit && confirmPlayer.visible) confirmPlayer.close()
            onAccessChanged: if (confirmPlayer.visible && !validIntent(confirmPlayer.intent)) confirmPlayer.close()
            onTabIndexChanged: if (confirmPlayer.visible) confirmPlayer.close()
            Connections {
                target: view
                function onSelectedPlayerChanged() { if (confirmPlayer.visible) confirmPlayer.close() }
            }
            WDialog {
                id: confirmPlayer
                theme: view.theme
                emblem: "Shield"
                objectName: "ServerPlayerConfirmation"
                property var intent: null
                title: "Управление доступом игроков"
                parent: Overlay.overlay
                anchors.centerIn: parent
                modal: true
                closePolicy: Popup.CloseOnEscape
                width: Math.min(420, parent ? parent.width - 24 : 420)
                palette.window: view.theme[3]; palette.windowText: view.theme[14]
                contentItem: Label {
                    text: confirmPlayer.intent ? confirmPlayer.intent.label + (confirmPlayer.intent.name ? ": " + confirmPlayer.intent.name : "") +
                        "\nСервер: " + view.serverName : ""
                    textFormat: Text.PlainText
                    color: view.theme[14]; wrapMode: Text.WordWrap
                }
                footer: DialogButtonBox {
                    WButton { theme: view.theme; text: "Отмена"; DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
                    WButton {
                        objectName: "ServerPlayerConfirm"; theme: view.theme; text: "Подтвердить"; highlightedAction: true
                        DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                    }
                }
                onAccepted: {
                    const i = intent
                    if (!directory.validIntent(i)) return
                    const ctl = view.vanillaControl
                    view.trackPlayer(i.action === "gameMode" ? ctl.setPlayerGameMode(i.profile, i.run, i.revision, i.name, i.mode)
                        : ctl.playerAction(i.profile, i.run, i.revision, i.action, i.name))
                }
                onClosed: intent = null
            }
            GridLayout {
                Layout.fillWidth: true; columns: view.width < 700 ? 2 : 4; columnSpacing: 8; rowSpacing: 8
                Repeater {
                    model: view.liveServer ? [["ОНЛАЙН",view.playerCount("online")],["БЕЛЫЙ СПИСОК",view.playerCount("whitelist")],["ОПЕРАТОРЫ",view.playerCount("operators")],["БЛОКИРОВКИ",view.playerCount("bans")]]
                        : [["ОНЛАЙН",view.running ? "2" : "0"],["БЕЛЫЙ СПИСОК","2"],["ОПЕРАТОРЫ","1"],["БЛОКИРОВКИ","0"]]
                    delegate: Plate {
                        required property var modelData
                        Layout.preferredWidth: 140
                        Note { text: modelData[0]; font.pixelSize: 10 }
                        Head { text: modelData[1]; font.pixelSize: 21 }
                    }
                }
            }
            Flow {
                Layout.fillWidth: true; spacing: 5
                Repeater {
                    model: ["Онлайн","Белый список","Операторы","Блокировки"]
                    delegate: WButton {
                        required property int index
                        required property string modelData
                        theme: view.theme; text: modelData; selected: view.playersModel.tab === index
                        onClicked: directory.switchList(index)
                    }
                }
                WButton {
                    objectName: "ServerPlayersRefresh"; theme: view.theme; text: "Обновить"
                    visible: view.liveServer; enabled: view.canManagePlayers
                    onClicked: if (enabled) view.trackPlayer(view.vanillaControl.refreshPlayers(directory.access.profile, directory.access.run))
                }
                WButton {
                    objectName: "ServerWhitelistShortcut"; theme: view.theme; text: "В белый список"
                    visible: view.liveServer; enabled: directory.canEdit && directory.access.whitelist !== undefined
                    onClicked: { directory.switchList(1); whitelistName.forceActiveFocus() }
                }
            }
            Note {
                objectName: "ServerPlayerStatus"
                visible: view.liveServer
                text: view.playerMessage || (!directory.access.supported ? "Управление игроками: Vanilla 1.20.1 и 1.21.1."
                    : !directory.access.available ? "Управление доступно после запуска сервера в Wither." : "")
            }
            GridLayout {
                id: playerGrid
                Layout.fillWidth: true
                columns: view.width >= 760 ? 2 : 1
                columnSpacing: 10
                rowSpacing: 10
                Plate {
                    Layout.alignment: Qt.AlignTop
                    Layout.preferredWidth: playerGrid.columns === 2 ? Math.floor((view.width - 10) * 0.57) : view.width
                    Layout.maximumWidth: Layout.preferredWidth
                    Head { text: "Список игроков"; font.pixelSize: 17 }
                    Field { objectName: "PlayerDirectorySearch"; placeholderText: "Найти игрока"; text: view.playersModel.query; onTextEdited: { view.playersModel.query = text; view.selectedPlayer = "" } }
                    Note {
                        visible: !directory.listKnown || view.playersModel.count === 0
                        text: !directory.listKnown ? (!view.running ? "Сервер остановлен" : "Нет подтверждённых данных. Нажмите «Обновить».")
                            : view.playersModel.query ? "Нет совпадений" : "Список пуст"
                    }
                    Repeater {
                        objectName: "serverPlayerRows"
                        model: view.playersModel
                        delegate: WButton {
                            objectName: "ServerPlayerRow:" + playerName
                            required property string playerName
                            required property string playerStatus
                            Layout.fillWidth: true
                            theme: view.theme; text: playerName + "  ·  " + playerStatus
                            selected: view.selectedPlayer === playerName
                            onClicked: view.selectedPlayer = playerName
                        }
                    }
                }
                Plate {
                    Layout.alignment: Qt.AlignTop
                    Layout.preferredWidth: playerGrid.columns === 2 ? Math.floor((view.width - 10) * 0.43) : view.width
                    Layout.maximumWidth: Layout.preferredWidth
                    Head { text: view.selectedPlayer || "Профиль игрока"; font.pixelSize: 17 }
                    Note {
                        text: !view.selectedPlayer ? "Выберите игрока в списке, чтобы посмотреть его профиль."
                            : !view.liveServer ? "Тестовая запись · роль: " + (view.selectedPlayer === "Alex" ? "оператор" : "игрок")
                            : "Роль: " + (directory.operatorRole === undefined ? "—" : directory.operatorRole ? "Оператор" : "Игрок")
                        textFormat: Text.PlainText
                    }
                    Note {
                        visible: view.liveServer && !!view.selectedPlayer
                        text: "Белый список: " + (directory.allowed === undefined ? "—" : directory.allowed ? "Разрешён вход" : "Не добавлен")
                    }
                    RowLayout {
                        visible: view.liveServer && directory.tabIndex === 1
                        Field {
                            id: whitelistName
                            objectName: "ServerWhitelistName"
                            placeholderText: "Имя игрока"; maximumLength: 16
                            enabled: directory.canEdit && directory.access.whitelist !== undefined
                            validator: RegularExpressionValidator { regularExpression: /^[A-Za-z0-9_]{1,16}$/ }
                        }
                        WButton {
                            objectName: "ServerWhitelistAdd"; theme: view.theme; text: "Добавить"
                            enabled: whitelistName.enabled && whitelistName.acceptableInput && !view.membership("whitelist",whitelistName.text)
                            onClicked: if (enabled) directory.propose("whitelistAdd",whitelistName.text,"Добавить в белый список")
                        }
                    }
                    WButton {
                        visible: view.liveServer && directory.tabIndex === 1
                        theme: view.theme
                        text: directory.access.whitelistEnabled === true ? "Выключить белый список" : "Включить белый список"
                        enabled: directory.canEdit && directory.access.whitelistEnabled !== undefined
                        onClicked: if (enabled) directory.propose(directory.access.whitelistEnabled ? "whitelistOff" : "whitelistOn","",text)
                    }
                    Flow {
                        visible: view.selectedPlayer !== ""
                        Layout.fillWidth: true
                        spacing: 5
                        WButton {
                            objectName: "ServerPlayerKick"
                            theme: view.theme; text: "Кикнуть"; dangerAction: true
                            enabled: directory.canEdit && directory.selectedOnline
                            onClicked: if (enabled) directory.propose("kick",view.selectedPlayer,"Отключить игрока")
                        }
                        WButton {
                            id: moderationButton
                            objectName: "ServerPlayerActions"
                            theme: view.theme; text: "Действия"; enabled: directory.canEdit
                            onClicked: if (enabled) moderation.open()
                            WMenu { theme: view.theme;
                                id: moderation
                                y: moderationButton.height
                                MenuItem { text: "Отключить игрока"; enabled: directory.selectedOnline
                                    onTriggered: directory.propose("kick",view.selectedPlayer,text) }
                                MenuItem { text: directory.banned ? "Снять блокировку" : "Заблокировать вход"; enabled: directory.banned !== undefined
                                    onTriggered: directory.propose(directory.banned ? "pardon" : "ban",view.selectedPlayer,text) }
                                MenuItem { objectName: "ServerPlayerOperator"; text: directory.operatorRole ? "Снять права оператора" : "Назначить оператором"; enabled: directory.operatorRole !== undefined
                                    onTriggered: directory.propose(directory.operatorRole ? "deop" : "op",view.selectedPlayer,text) }
                                MenuItem { text: directory.allowed ? "Убрать из белого списка" : "Добавить в белый список"; enabled: directory.allowed !== undefined
                                    onTriggered: directory.propose(directory.allowed ? "whitelistRemove" : "whitelistAdd",view.selectedPlayer,text) }
                                MenuSeparator {}
                                MenuItem { text: "Список блокировок"; onTriggered: directory.switchList(3) }
                                MenuItem { text: "Список операторов"; onTriggered: directory.switchList(2) }
                            }
                        }
                        WButton {
                            id: modeButton; theme: view.theme; text: "Режим игры"
                            enabled: directory.canEdit && directory.selectedOnline
                            onClicked: if (enabled) modeMenu.open()
                            WMenu { theme: view.theme;
                                id: modeMenu; y: modeButton.height
                                MenuItem { text: "Выживание"; onTriggered: directory.propose("gameMode",view.selectedPlayer,text,"survival") }
                                MenuItem { text: "Творческий режим"; onTriggered: directory.propose("gameMode",view.selectedPlayer,text,"creative") }
                                MenuItem { text: "Приключение"; onTriggered: directory.propose("gameMode",view.selectedPlayer,text,"adventure") }
                                MenuItem { text: "Наблюдатель"; onTriggered: directory.propose("gameMode",view.selectedPlayer,text,"spectator") }
                            }
                        }
                    }
                }
            }
        }
    }

    Component {
        id: dataPages
        ServerDataPages {
            objectName: "serverDataPages"
            onRequestGuide: view.requestGuide()
            theme: view.theme; draft: schedule; tab: view.tab; serverName: view.serverName; controller: view.vanillaControl; preferences: view.preferences; consoleModel: view.consoleModel
            themeNames: view.themeNames; currentTheme: view.currentTheme
            settingsBridge: view.settingsBridge; launcherVersion: view.launcherVersion
            viewportHeight: view.viewportHeight
            onOpenTab: index => view.openTab(index)
            onSelectTheme: index => view.selectTheme(index)
        }
    }
}












