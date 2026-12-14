import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

WDialog {
    id: view
    header: null
    property string mode: "setup"
    property string serverName: ""
    property string port: "25565"
    property int accessMode: 0
    property bool automaticPort: true
    property int gameMode: 0
    property int difficulty: 2
    property bool pvp: true
    property bool protectSpawn: true
    property bool eula: false
    property int launchFile: 0
    property bool scriptConsent: false
    readonly property bool setup: mode === "setup"
    readonly property bool validPort: /^[0-9]{1,5}$/.test(port) && Number(port) > 0 && Number(port) <= 65535
    readonly property bool canSave: serverName.trim().length > 0 && validPort
    readonly property bool canLaunch: (!setup || canSave) && eula && (launchFile !== 1 || scriptConsent)
    signal setupConfirmed(string label, int networkPort, int access, bool autoPort, int game, int diff, bool allowPvp, bool spawn, bool start)
    signal firstLaunchConfirmed()
    function showMode(next: string, label: string) {
        mode = next; serverName = label; port = "25565"; accessMode = 0; automaticPort = true
        gameMode = 0; difficulty = 2; pvp = true; protectSpawn = true
        eula = false; launchFile = 0; scriptConsent = false; open()
    }
    function submit(start: bool): bool {
        if ((start && !canLaunch) || (!start && (!setup || !canSave))) return false
        close()
        if (setup) setupConfirmed(serverName.trim(), Number(port), accessMode, accessMode === 0 && automaticPort, gameMode, difficulty, pvp, protectSpawn, start)
        else firstLaunchConfirmed()
        return true
    }
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(570, parent ? parent.width - 26 : 570)
    height: Math.min(body.implicitHeight + 36, parent ? parent.height - 26 : 690)
    padding: 18
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    component Head: Label { Layout.fillWidth: true; color: view.theme[14]; font.weight: Font.DemiBold; wrapMode: Text.WordWrap }
    component Note: Label { Layout.fillWidth: true; color: view.theme[15]; wrapMode: Text.WordWrap }
    component Field: TextField {
        Layout.fillWidth: true; implicitHeight: 34; color: view.theme[14]; selectByMouse: true
        background: Rectangle { color: view.theme[4]; radius: 8; border.color: parent.activeFocus ? view.theme[16] : view.theme[5] }
    }
    component Select: WpfSettingsChoice { theme: view.theme;
        Layout.fillWidth: true; implicitHeight: 34
        palette.buttonText: view.theme[14]; palette.text: view.theme[14]; palette.base: view.theme[3]; palette.window: view.theme[3]
        background: Rectangle { color: view.theme[4]; radius: 8; border.color: parent.activeFocus ? view.theme[16] : view.theme[5] }
    }
    component Check: CheckBox {
        id: check
        spacing: 7; leftPadding: 8; rightPadding: 8; implicitHeight: 32
        indicator: Rectangle {
            x: check.leftPadding; y: (check.height - height) / 2
            width: 18; height: 18; radius: 5
            color: check.checked ? view.theme[16] : view.theme[4]
            border.color: check.activeFocus ? view.theme[16] : view.theme[6]
            opacity: check.enabled ? 1 : 0.6
            Text { anchors.centerIn: parent; text: check.checked ? "✓" : ""; font.pixelSize: 13; font.weight: Font.Bold; color: view.theme[17] }
        }
        contentItem: Label {
            leftPadding: check.indicator.width + check.spacing; text: check.text
            color: check.enabled ? view.theme[14] : view.theme[15]
            verticalAlignment: Text.AlignVCenter
        }
    }
    component Card: Rectangle {
        default property alias entries: group.data
        Layout.fillWidth: true; implicitHeight: group.implicitHeight + 22
        radius: 10; color: view.theme[2]; border.color: view.theme[5]
        ColumnLayout { id: group; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 11; spacing: 6 }
    }
    contentItem: ScrollView {
        id: scroller
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            id: body
            width: scroller.availableWidth; spacing: 10
            Head { text: view.setup ? "Первичная настройка" : "Первый запуск"; font.pixelSize: 24 }
            Card {
                Head { text: view.serverName.trim() || "Новый сервер"; font.pixelSize: 17 }
                Note { text: "Java 21 · Тестовая сборка" }
            }
            ColumnLayout {
                visible: view.setup
                Layout.fillWidth: true
                Note { text: "Имя сервера" }
                Field { text: view.serverName; Accessible.name: "Имя сервера"; maximumLength: 60; onTextEdited: view.serverName = text }
                Card {
                    RowLayout {
                        Head { text: "Подключение" }
                        Check { text: "Подбирать порт"; enabled: view.accessMode === 0; checked: enabled && view.automaticPort; onToggled: view.automaticPort = checked }
                    }
                    RowLayout {
                        ColumnLayout {
                            Layout.fillWidth: true
                            Note { text: "Доступ" }
                            Select { model: ["Только этот компьютер", "По сети"]; Accessible.name: "Доступ к серверу"; currentIndex: view.accessMode; onActivated: index => view.accessMode = index }
                        }
                        ColumnLayout {
                            Layout.preferredWidth: 105; Layout.maximumWidth: 105
                            Note { text: "Порт" }
                            Field { text: view.port; Accessible.name: "Порт"; maximumLength: 5; inputMethodHints: Qt.ImhDigitsOnly; onTextEdited: view.port = text }
                        }
                    }
                    Note { visible: !view.validPort; text: "Укажите порт от 1 до 65535."; color: view.theme[18] }
                    Note { visible: view.accessMode === 1; text: "Подключения через все сетевые интерфейсы (только предпросмотр)." }
                }
                Card {
                    Head { text: "Мир" }
                    RowLayout {
                        ColumnLayout {
                            Layout.fillWidth: true
                            Note { text: "Режим игры" }
                            Select { model: ["Выживание", "Творческий", "Приключение", "Наблюдатель"]; Accessible.name: "Режим игры"; currentIndex: view.gameMode; onActivated: index => view.gameMode = index }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Note { text: "Сложность" }
                            Select { model: ["Мирная", "Лёгкая", "Нормальная", "Сложная"]; Accessible.name: "Сложность"; currentIndex: view.difficulty; onActivated: index => view.difficulty = index }
                        }
                    }
                    RowLayout {
                        Check { text: "PvP"; checked: view.pvp; onToggled: view.pvp = checked }
                        Check { text: "Защита спавна"; checked: view.protectSpawn; onToggled: view.protectSpawn = checked }
                    }
                }
            }
            Card {
                Head { text: "Первый запуск"; visible: view.setup }
                Note { text: "Файл запуска" }
                Select { model: ["server.jar", "start.bat"]; Accessible.name: "Файл запуска"; currentIndex: view.launchFile; onActivated: index => { view.launchFile = index; view.scriptConsent = false } }
                Check { text: "Я принимаю условия Minecraft (EULA)"; checked: view.eula; onToggled: view.eula = checked }
                ColumnLayout {
                    visible: view.launchFile === 1
                    Layout.fillWidth: true
                    Note { text: "Содержимое сценария запуска (пример, не выполняется)" }
                    TextArea {
                        Layout.fillWidth: true; Accessible.name: "Содержимое сценария запуска"
                        readOnly: true; text: "REM Preview only"; color: view.theme[14]; font.family: Qt.platform.os === "osx" ? "Menlo" : "monospace"
                    }
                    Check { text: "Разрешаю выполнить этот сценарий"; checked: view.scriptConsent; onToggled: view.scriptConsent = checked }
                }
            }
            Note { text: "Предпросмотр. Ничего не записывается и не запускается." }
            Flow {
                Layout.fillWidth: true; layoutDirection: Qt.RightToLeft; spacing: 7
                WButton { theme: view.theme; text: view.setup ? "Добавить и запустить" : "Запустить"; highlightedAction: true; enabled: view.canLaunch; onClicked: view.submit(true) }
                WButton { theme: view.theme; text: "Добавить сервер"; visible: view.setup; enabled: view.canSave; onClicked: view.submit(false) }
                WButton { theme: view.theme; text: "Отмена"; onClicked: view.close() }
            }
        }
    }
}

