import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs as Native

WDialog {
    id: view
    header: null
    property string mode: "create"
    property string serverName: ""
    property int loaderIndex: 0
    property string minecraft: "1.21.1"
    property string buildVersion: ""
    property int importSource: 0
    property string link: ""
    property url serverArchive: ""
    property bool contentUnknown: false
    property bool contentConfig: false
    property bool contentTrustedKubeJs: false
    readonly property bool contentZip: serverImport && importSource === 2
    readonly property bool selectingVersions: mode === "create" || contentZip
    property string serverPackCreatorNotice: ""
    property var serverControl: null
    property var versionCatalog: null
    readonly property string family: (officialVanilla ? officialLoaders : loaders)[loaderIndex] || ""
    readonly property bool matchingCatalogue: !!versionCatalog && versionCatalog.loader === family
    readonly property var gameChoices: matchingCatalogue ? Array.from(versionCatalog.games || []) : []
    readonly property var buildChoices: matchingCatalogue && versionCatalog.game === minecraft && !versionCatalog.busy ? Array.from(versionCatalog.builds || []) : []
    readonly property bool exactSelection: !versionCatalog || (matchingCatalogue && !versionCatalog.busy
        && gameChoices.includes(minecraft) && versionCatalog.game === minecraft && (loaderIndex === 0 || buildChoices.includes(buildVersion)))
    function chooseLoader(index) {
        const previous = minecraft
        loaderIndex = index
        minecraft = ""
        buildVersion = ""
        if(versionCatalog) versionCatalog.load(family,previous)
        else minecraft = previous
    }
    function chooseMinecraft(index) {
        if(!versionCatalog || index < 0 || index >= gameChoices.length) return
        minecraft = gameChoices[index]
        buildVersion = ""
        versionCatalog.selectGame(minecraft)
    }
    Connections {
        target: view.versionCatalog || null
        function onChanged() {
            if(!view.selectingVersions || !view.matchingCatalogue) return
            if(!view.minecraft && view.versionCatalog.game) view.minecraft = view.versionCatalog.game
            if(view.buildVersion && !view.buildChoices.includes(view.buildVersion)) view.buildVersion = ""
        }
    }
    readonly property bool linkMode: serverImport && importSource === 1
    readonly property var checkedOffer: serverControl ? serverControl.modrinthOffer : ({})
    readonly property bool checkedLink: linkMode && checkedOffer.link === link.trim() && !!checkedOffer.id
    readonly property bool serverImport: mode === "import" && officialVanilla
    readonly property var loaders: ["Vanilla", "Paper", "Purpur", "Folia", "Fabric", "Quilt", "Forge", "NeoForge"]
    readonly property var officialLoaders: ["Vanilla", "Fabric", "Forge", "NeoForge", "Quilt", "Paper", "Purpur", "Folia"]
    readonly property string problem: mode === "create"
        ? (!/^[0-9][a-zA-Z0-9.\-_]{0,40}$/.test(minecraft.trim()) ? "Укажите версию Minecraft."
            : officialVanilla && (loaderIndex === 1 || loaderIndex === 4) && (!/^[a-zA-Z0-9][a-zA-Z0-9_+.\-]{0,62}$/.test(buildVersion.trim())
                || buildVersion.trim().includes("..") || buildVersion.trim().endsWith(".")) ? "Укажите точную сборку " + officialLoaders[loaderIndex] + " Loader." : officialVanilla && loaderIndex === 2 &&
              (!/^1\.(18|19|20|21)(\.[0-9]{1,2})?$/.test(minecraft.trim()) || !/^[0-9]{2,3}\.[0-9]{1,3}\.[0-9]{1,4}$/.test(buildVersion.trim())) ? "Укажите точную сборку Forge." : officialVanilla && loaderIndex === 3 &&
              (!/^1\.(21|22|23|24|25)(\.[0-9]{1,2})?$/.test(minecraft.trim()) || !/^(21|22|23|24|25)\.[0-9]{1,2}\.[0-9]{1,4}$/.test(buildVersion.trim())) ? "Укажите точную сборку NeoForge." : officialVanilla && (loaderIndex >= 5 && loaderIndex <= 7) &&
              (!/^1\.21(\.[0-9]{1,2})?$/.test(minecraft.trim()) || (buildVersion.trim() !== "" && !/^[1-9][0-9]{0,8}$/.test(buildVersion.trim())))
              ? "Укажите Minecraft 1.21.x и номер сборки " + officialLoaders[loaderIndex] + " либо оставьте номер пустым." : "")
        : serverImport ? "" : importSource === 2 && !/^https:\/\/[a-zA-Z0-9.-]+(?::[0-9]+)?(?:[/?#][^\s]*)?$/i.test(link.trim())
            ? "Вставьте ссылку HTTPS на сборку." : ""
    property bool officialVanilla: false
    signal prepared(string title)
    signal archiveRequested(url archive)
    signal officialRequested(string title, string version, string family, string build)
    function showMode(next: string) { showModeWithArchive(next, "") }
    function showServerArchive(archive: url) { showModeWithArchive("import", archive) }
    function showModeWithArchive(next, archive) {
        if (serverControl) serverControl.clearModrinthLink()
        mode = next
        serverName = ""
        loaderIndex = 0
        minecraft = "1.21.1"
        buildVersion = ""
        importSource = 0
        link = ""
        serverArchive = ""
        serverPackCreatorNotice = ""
        contentUnknown = false
        contentConfig = false
        contentTrustedKubeJs = false
        if(next === "import" && archive) { importSource = 2; serverArchive = archive; loaderIndex = -1; minecraft = "" }
        if(selectingVersions && loaderIndex >= 0 && versionCatalog) {
            minecraft = ""
            versionCatalog.load(family,"1.21.1")
        }
        open()
    }
    function submit(): bool {
        if (serverImport) {
            if (contentZip) {
                if (loaderIndex < 0 || !versionCatalog || !exactSelection || !serverControl || serverControl.busy || serverArchive.toString() === "") return false
                if (!serverControl.prepareContentZip(serverArchive, serverName.trim(), minecraft, family, buildVersion, contentUnknown, contentConfig, contentTrustedKubeJs)) return false
                close()
                return true
            }
            if (linkMode) {
                if (!serverControl || serverControl.busy || link.trim() === "") return false
                if (!checkedLink) return serverControl.checkModrinthLink(link)
                if (!serverControl.importModrinthLink(link)) return false
                close()
                return true
            }
            if (serverArchive.toString() === "") return false
            const selected = serverArchive
            close()
            archiveRequested(selected)
            return true
        }
        if (!exactSelection || problem !== "" || (officialVanilla && (mode !== "create" || loaderIndex < 0 || loaderIndex >= officialLoaders.length))) return false
        const title = mode === "create" ? (serverName.trim() || (officialVanilla ? officialLoaders[loaderIndex] : loaders[loaderIndex]) + " " + minecraft.trim()) : "Импорт сборки"
        close()
        if (officialVanilla) officialRequested(title, minecraft.trim(), officialLoaders[loaderIndex], buildVersion.trim())
        else prepared(title)
        return true
    }
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(510, parent ? parent.width - 26 : 510)
    modal: true
    focus: true
    padding: 18
    closePolicy: Popup.CloseOnEscape
    onClosed: {
        if (serverControl && serverImport) serverControl.clearModrinthLink()
        versionCatalog?.cancel()
    }
    component Caption: Label { color: view.theme[15]; Layout.fillWidth: true; wrapMode: Text.WordWrap }
    component Field: TextField {
        Layout.fillWidth: true; implicitHeight: 34; color: view.theme[14]; placeholderTextColor: view.theme[15]; selectByMouse: true
        background: Rectangle { radius: 8; color: view.theme[4]; border.color: parent.activeFocus ? view.theme[16] : view.theme[5] }
    }
    component Choice: WpfSettingsChoice {
        theme: view.theme
        Layout.fillWidth: true
        implicitHeight: 34
    }
    Native.FileDialog {
        id: archivePick
        title: "Импорт сборки"
        nameFilters: view.contentZip ? [qsTr("Server content ZIP (*.zip)")] : ["Modrinth (*.mrpack)", "Packwiz (pack.toml)"]
        onAccepted: view.serverArchive = selectedFile
    }
    Native.FolderDialog {
        id: creatorPick
        title: qsTr("Choose ServerPackCreator folder")
        onAccepted: {
            const result = view.serverControl ? view.serverControl.inspectServerPackCreator(selectedFolder) : ({})
            view.serverPackCreatorNotice = result.error || (result.found
                ? qsTr("ServerPackCreator: Minecraft %1 · %2 %3. No scripts were run.")
                    .arg(result.game).arg(result.loader).arg(result.build)
                : qsTr("No ServerPackCreator metadata was found."))
        }
    }
    contentItem: ColumnLayout {
        spacing: 9
        RowLayout {
            Rectangle {
                implicitWidth: 38; implicitHeight: 38; radius: 9; color: view.theme[13]; border.color: view.theme[5]
                LibraryGlyph { anchors.centerIn: parent; name: view.mode === "create" ? "Cube" : "TrayDownload"; width: 18; height: 18; ink: view.theme[16] }
            }
            Item { Layout.fillWidth: true }
            WButton { theme: view.theme; text: "×"; Accessible.name: "Закрыть окно"; implicitWidth: 34; onClicked: view.close() }
        }
        Label {
            text: view.mode === "create" ? "Создать сервер" : "Импорт сборки"
            font.pixelSize: 24; font.weight: Font.DemiBold; color: view.theme[14]
        }
        Caption { text: view.mode === "create" ? "Создайте отдельный профиль. Запуск сервера можно выбрать после подготовки." : view.serverImport ? "Выберите архив Modrinth или вставьте ссылку на выпуск." : "Выберите архив, папку сервера или ссылку на сборку." }
        ColumnLayout {
            visible: view.selectingVersions; Layout.fillWidth: true
            Caption { text: "Название" }
            Field { text: view.serverName; maximumLength: 60; placeholderText: "По умолчанию — загрузчик и версия"; Accessible.name: "Название"; onTextEdited: view.serverName = text }
            Caption { text: "Загрузчик" }
            Choice { objectName: "serverCreateLoader"; model: view.contentZip ? view.officialLoaders.slice(0,5) : view.officialVanilla ? view.officialLoaders : view.loaders; currentIndex: view.loaderIndex; Accessible.name: "Загрузчик"; onActivated: index => view.chooseLoader(index) }
            Caption { text: "Версия Minecraft" }
            Choice {
                objectName: "serverCreateMinecraft"; visible: !!view.versionCatalog
                model: view.gameChoices; currentIndex: view.gameChoices.indexOf(view.minecraft)
                displayText: currentIndex < 0 ? (view.versionCatalog?.busy ? "Загрузка…" : "Выбрать версию") : currentText
                enabled: model.length > 0
                Accessible.name: "Версия Minecraft"; onActivated: index => view.chooseMinecraft(index)
            }
            Field { visible: !view.versionCatalog; text: view.minecraft; maximumLength: 41; Accessible.name: "Версия Minecraft"; onTextEdited: view.minecraft = text }
            Caption { visible: view.loaderIndex !== 0; text: "Сборка загрузчика" }
            Choice {
                objectName: "serverCreateBuild"; visible: !!view.versionCatalog && view.loaderIndex !== 0
                model: view.buildChoices; currentIndex: view.buildChoices.indexOf(view.buildVersion)
                displayText: currentIndex < 0 ? (view.versionCatalog?.busy ? "Загрузка…" : "Выбрать точную сборку") : currentText
                enabled: model.length > 0
                Accessible.name: "Сборка загрузчика"; onActivated: index => view.buildVersion = view.buildChoices[index] || ""
            }
            Field { visible: !view.officialVanilla && !view.versionCatalog && view.loaderIndex !== 0; text: view.buildVersion; Accessible.name: "Сборка загрузчика"; onTextEdited: view.buildVersion = text }
            RowLayout {
                visible: !!view.versionCatalog?.notice
                Layout.fillWidth: true
                Caption { text: view.versionCatalog?.notice || "" }
                WButton { theme: view.theme; text: "Повторить"; onClicked: view.versionCatalog.retry() }
            }
        }
        ColumnLayout {
            visible: view.mode === "import" && !view.officialVanilla; Layout.fillWidth: true
            Caption { text: "Источник" }
            Choice {
                model: ["Архив или файл JAR", "Папка сервера", "Ссылка на сборку"]
                currentIndex: view.importSource; Accessible.name: "Источник импорта"; onActivated: index => view.importSource = index
            }
            Caption { visible: view.importSource === 2; text: "Ссылка HTTPS" }
            Field { visible: view.importSource === 2; text: view.link; maximumLength: 8192; placeholderText: "https://"; Accessible.name: "Ссылка HTTPS"; onTextEdited: view.link = text }
        }
        ColumnLayout {
            visible: view.serverImport; Layout.fillWidth: true
            Choice {
                model: [qsTr("Local .mrpack / Packwiz"), qsTr("Modrinth link"), qsTr("Server content ZIP")]
                currentIndex: view.importSource; Accessible.name: "Источник импорта"
                enabled: !view.serverControl || !view.serverControl.busy
                onActivated: index => { view.importSource = index; view.serverArchive = ""; if (view.serverControl) view.serverControl.clearModrinthLink(); if (view.contentZip) { view.loaderIndex = -1; view.minecraft = ""; view.buildVersion = "" } }
            }
            WButton { visible: !view.linkMode; theme: view.theme; text: "Выбрать архив"; onClicked: archivePick.open() }
            Caption { visible: !view.linkMode && view.serverArchive.toString() !== ""; text: view.serverArchive.toString() }
            CheckBox {
                visible: view.contentZip
                text: qsTr("Include mods whose side is unknown"); checked: view.contentUnknown
                onToggled: view.contentUnknown = checked
            }
            CheckBox {
                visible: view.contentZip
                text: qsTr("Include configuration files"); checked: view.contentConfig
                onToggled: view.contentConfig = checked
            }
            CheckBox {
                visible: view.contentZip
                text: qsTr("Trust and include KubeJS server scripts"); checked: view.contentTrustedKubeJs
                onToggled: view.contentTrustedKubeJs = checked
            }
            Caption { visible: view.contentZip
                text: qsTr("Uses the selected official runtime. Only enable KubeJS if you trust these scripts: the game can execute them when you later start the server. Host scripts and worlds are never imported.") }
            WButton {
                visible: !view.linkMode; theme: view.theme
                text: qsTr("Detect ServerPackCreator folder"); onClicked: creatorPick.open()
                enabled: !!view.serverControl && !view.serverControl.busy
            }
            Caption { visible: !view.linkMode && view.serverPackCreatorNotice !== ""; textFormat: Text.PlainText
                text: view.serverPackCreatorNotice }
            Field {
                visible: view.linkMode; text: view.link; maximumLength: 300
                placeholderText: "https://modrinth.com/modpack/…/version/…"; Accessible.name: "Ссылка на выпуск Modrinth"
                enabled: !view.serverControl || !view.serverControl.busy
                onTextEdited: { view.link = text; view.serverControl.clearModrinthLink() }
            }
            Caption {
                visible: view.checkedLink; textFormat: Text.PlainText
                text: view.checkedLink ? view.checkedOffer.title + " · " + view.checkedOffer.release
                    + "\nMinecraft " + view.checkedOffer.game + " · " + view.checkedOffer.loader
                    + "\n" + (view.checkedOffer.size/1048576).toFixed(2) + " МиБ · " + view.checkedOffer.id : ""
            }
            Caption {
                visible: view.linkMode && view.serverControl && view.serverControl.notice !== ""
                text: view.serverControl ? view.serverControl.notice : ""
            }
            Caption { text: qsTr("Choose a Modrinth archive or the pack.toml file inside a local Packwiz pack. Import does not run the server.") }
        }
        Caption { visible: view.problem !== ""; text: view.problem; color: view.theme[18] }
        Caption { visible: !view.serverImport; text: view.officialVanilla && view.mode === "create" ? "Будут скачаны официальные файлы сервера. Для запуска требуется подтверждение EULA." : "Предпросмотр. Ничего не скачивается и не записывается." }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            WButton { theme: view.theme; text: "Отмена"; onClicked: view.close() }
            WButton {
                theme: view.theme; highlightedAction: true; enabled: (!view.selectingVersions || (view.exactSelection && (!view.contentZip || (!!view.versionCatalog && view.loaderIndex >= 0)))) && view.problem === "" && (!view.serverImport || ((!view.serverControl || !view.serverControl.busy)
                    && (view.linkMode ? view.link.trim() !== "" : view.serverArchive.toString() !== "")))
                text: view.serverImport ? (view.linkMode ? (view.checkedLink ? "Скачать и импортировать" : "Проверить ссылку") : "Импортировать") : view.mode === "create" ? (view.officialVanilla ? "Подготовить сервер" : "Проверить подготовку") : "Проверить импорт"
                onClicked: view.submit()
            }
        }
    }
}
