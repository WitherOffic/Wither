import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "PackContentData.js" as Content

Dialog {
    id: view
    required property var theme
    required property var libraryModel
    property string draftName: ""
    property int backupDays: 0
    property int draftBackupDays: 0
    function draftMemory(mib: int) { previewMemory=mib; memoryEntry=String(memoryInMiB ? mib : mib/1024) }
    function commitSettings(memoryOnly: bool): bool {
        if(!libraryModel.savePackSettingsWithBackups(packId,memoryOnly?packName:draftName,proposedMiB,memoryOnly?-1:draftBackupDays)){status=libraryModel.jobNotice;return false}
        const saved=libraryModel.previewPack(packId)
        packName=saved.name; memoryMiB=saved.memory; draftMemory(saved.memory)
        backupDays=saved.backupDays || 0
        if(!memoryOnly) { draftName=saved.name; draftBackupDays=backupDays }
        status=libraryModel.jobNotice
        return true
    }
    objectName: "packDialog"
    property string mode: "settings"
    property string packId: ""
    property var previewContent: ({})
    readonly property string contentKey: packId || "default"
    readonly property var contentDraft: contentFor(contentKey,loader)
    signal requestUpdates(string id)
    function contentFor(id: string, modLoader: string): var {
        return previewContent[id] ?? (modLoader.toLowerCase() === "fabric" ? Content.installed : Content.installed.filter(x=>x.kind!==1))
    }
    function saveContentFor(id: string,next: var) { previewContent = Object.assign({},previewContent,{[id]:next}) }
    function applyContent(next) { saveContentFor(contentKey,next) }
    property string packName: "Тестовая сборка"
    property string minecraft: "1.21.1"
    property string loader: "Fabric"
    property int memoryMiB: 4096
    property int section: 0
    property string query: ""
    property bool running: false
    property string optionSection: ""
    property var optionDraft: ({})
    property var optionBase: ({})
    property var advancedBase: ({})
    property var advancedDraft: ({})
    readonly property bool advancedSection: optionSection === "advanced"
    property string optionRevision: ""
    property bool optionsAvailable: false
    property var optionBackup: ({})
    property bool confirmOptionsRestore: false
    function requestOptionsRestore(): bool {
        if (mode!=="game-options" || !advancedSection || running || !optionBackup.available) return false
        confirmOptionsRestore = true
        status = ""
        return true
    }
    function restoreGameOptions(): bool {
        if (mode!=="game-options" || !advancedSection || running || !confirmOptionsRestore || !optionBackup.available) return false
        const ok = libraryModel.restorePackGameOptions(packId,optionRevision,optionBackup.revision)
        status = libraryModel.jobNotice
        confirmOptionsRestore = false
        if (ok) { optionDraft = ({}); advancedDraft = ({}); loadGameOptions() }
        return ok
    }
    property bool resourceOptionsAvailable: false
    property var shaderData: ({})
    property string shaderSelection: ""
    readonly property bool shaderSection: optionSection === "iris" || optionSection === "optifine"
    readonly property bool shaderSelectionValid: Array.from(shaderData.choices || []).some(row=>row.key === shaderSelection && !row.unavailable)
    onOptionSectionChanged: {
        confirmOptionsRestore = false
        if ((optionSection === "iris" || optionSection === "optifine") && !libraryModel.fixtureMode) {
            shaderData=libraryModel.packShaderOptions(packId,optionSection)
            shaderSelection=shaderData.current || ""
        }
    }
    property var installedResourceOptions: []
    property var savedResourceOptions: []
    property var resourceDraft: []
    property string resourceFilesRevision: ""
    readonly property bool resourceDraftChanged: JSON.stringify(resourceDraft) !== JSON.stringify(savedResourceOptions)
    function loadGameOptions() {
        const data = libraryModel.packGameOptions(packId)
        optionsAvailable = data.available === true
        optionRevision = data.revision || ""
        optionBase = data.values || ({})
        optionBackup = data.backup || ({})
        advancedBase = data.rawValues || ({})
        resourceOptionsAvailable = data.resources?.supported === true
        installedResourceOptions = Array.from(data.resources?.installed || [])
        savedResourceOptions = Array.from(data.resources?.active || [])
        resourceFilesRevision = data.resources?.fileRevision || ""
        resourceDraft = savedResourceOptions.slice()
    }
    function commitGameOptions(): bool {
        if (mode!=="game-options" || !optionSection || running || confirmOptionsRestore || (!shaderSection && !advancedSection && optionSection!=="resources" && optionsEditor.item?.invalidKeys?.length !== 0))
            return false
        if (libraryModel.fixtureMode) {
            status = "Черновик обновлён. Файлы Minecraft не изменены."
            return true
        }
        if (shaderSection) {
            if (!shaderData.available || !shaderSelectionValid || shaderSelection===shaderData.current) return false
            const success = libraryModel.savePackShaderOptions(packId,optionSection,shaderData.revision,shaderSelection)
            status = libraryModel.jobNotice
            if (success) {
                shaderData = libraryModel.packShaderOptions(packId,optionSection)
                shaderSelection = shaderData.current || ""
            }
            return success
        }
        if (!optionsAvailable) return false
        if (advancedSection) {
            if (Object.keys(advancedDraft).length===0) return false
            const unsavedResources = resourceDraftChanged ? resourceDraft.slice() : null
            const changedKeys = Object.keys(advancedDraft)
            const ok = libraryModel.savePackAdvancedOptions(packId,optionRevision,advancedDraft)
            status = libraryModel.jobNotice
            if (ok) {
                const remaining = Object.assign({},optionDraft)
                changedKeys.forEach(k=>delete remaining[k])
                optionDraft = remaining
                advancedDraft = ({})
                loadGameOptions()
                if (unsavedResources && !changedKeys.includes("resourcePacks")) resourceDraft = unsavedResources
            }
            return ok
        }
        const savingResources = optionSection === "resources"
        if (savingResources ? (!resourceOptionsAvailable || !resourceDraftChanged) : Object.keys(optionDraft).length===0) return false
        const ok = savingResources ? libraryModel.savePackResourceOptions(packId,optionRevision,resourceFilesRevision,resourceDraft)
                                   : libraryModel.savePackGameOptions(packId,optionRevision,optionDraft)
        status = libraryModel.jobNotice
        if (ok) {
            const unsavedResources = !savingResources && resourceDraftChanged ? resourceDraft.slice() : null
            if (!savingResources) optionDraft = ({})
            loadGameOptions()
            if (unsavedResources) resourceDraft = unsavedResources
        }
        return ok
    }
    property string memoryEntry: String(memoryMiB / 1024)
    property bool memoryInMiB: false
    property int previewMemory: 0
    readonly property int proposedMiB: parseMemory(memoryEntry,memoryInMiB)
    function parseMemory(raw, isMiB) {
        const text = String(raw).trim().replace(",",".")
        if (!/^\d+(?:\.\d{1,10})?$/.test(text)) return 0
        const n = Number(text) * (isMiB ? 1 : 1024)
        const rounded = Math.round(n)
        if (!Number.isFinite(n) || n < 512 || n > 32768 || n !== rounded) return 0
        return rounded
    }
    function openGameOptions() {
        confirmOptionsRestore = false; optionSection = ""; optionDraft = ({}); optionBase = ({}); advancedDraft = ({}); advancedBase = ({}); status = ""
        if (!libraryModel.fixtureMode) {
            loadGameOptions()
            if (!optionsAvailable) { status = "Не удалось открыть options.txt этой сборки."; return }
        }
        mode = "game-options"
    }
    property string status: ""
    readonly property var nav: ["Основное","Моды","Ресурспаки","Шейдеры","Миры"]
    readonly property var displayed: Content.rowsFor(contentDraft,section,query,0)
    function show(kind) { draftName=packName; backupDays=libraryModel.previewPack(packId).backupDays || 0; draftBackupDays=backupDays; mode = kind; previewMemory = 0; memoryInMiB = false; memoryEntry = String(memoryMiB / 1024); section = 0; query = ""; status = ""; open() }
    onSectionChanged: query = ""
    modal: true
    closePolicy: Popup.CloseOnEscape
    width: Math.min(mode === "settings" ? 850 : 660, parent.width - 30)
    height: Math.min(mode === "settings" ? 760 : mode === "game-options" ? (optionSection === "resources" ? 460 : advancedSection ? 455 : shaderSection ? 290 : 710) : 575, parent.height - 30)
    x: (parent.width - width) / 2
    y: (parent.height - height) / 2
    padding: view.mode === "settings" ? 18 : 14
    background: Rectangle { radius: 15; color: view.mode === "settings" ? view.theme[3] : view.theme[4]; border.color: view.theme[6] }
    header: Rectangle {
        implicitHeight: view.mode === "settings" ? 90 : 50
        radius: 13; color: view.mode === "settings" ? "transparent" : view.theme[10]
        Rectangle {
            visible: view.mode === "settings"
            x: 19; y: 16; width: 41; height: 41; radius: 10
            color: view.theme[12]; border.color: view.theme[5]
            LibraryGlyph { anchors.centerIn: parent; name: "Settings"; ink: view.theme[16]; width: 19; height: 19 }
        }
        RowLayout {
            visible: view.mode !== "settings"
            anchors.fill: parent; anchors.leftMargin: 15; anchors.rightMargin: 15
            Head { text: ({settings:"Настройки сборки", "game-options":view.optionSection ? optionsEditor.item?.titleFor?.(view.optionSection) || "Настройки Minecraft" : "Настройки Minecraft"})[view.mode] }
            WButton { theme: view.theme; text: "×"; Accessible.name: "Закрыть"; onClicked: view.close() }
        }
        Head { visible: view.mode === "settings"; x: 19; y: 72; text: "Настройки сборки"; font.pixelSize: 21 }
        WButton {
            visible: view.mode === "settings"; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 12
            theme: view.theme; text: "×"; Accessible.name: "Закрыть"; flatRail: true; onClicked: view.close()
        }
    }
    footer: RowLayout {
        spacing: 5
        Item { Layout.fillWidth: true }
        WButton {
            theme: view.theme; text: view.mode === "game-options" ? "Назад" : "Закрыть"
            onClicked: {
                if (view.mode === "game-options") {
                    view.status = ""
                    if (view.optionSection) view.optionSection = ""
                    else view.mode = "settings"
                } else view.close()
            }
        }
        WButton {
            objectName: "savePackSettingsButton"
            visible: view.mode === "settings" && view.section === 0 && !!view.packId && !view.libraryModel.readOnly
            enabled: view.proposedMiB>0 && !!view.draftName.trim() && (view.draftName.trim()!==view.packName || view.proposedMiB!==view.memoryMiB || view.draftBackupDays!==view.backupDays)
            theme: view.theme; text: "Сохранить"; highlightedAction: true
            onClicked: if(view.commitSettings(false)) view.close()
        }
        WButton {
            objectName: "saveGameOptions"
            visible: view.mode === "game-options" && view.optionSection !== "" && !view.running && !view.confirmOptionsRestore
            theme: view.theme; text: "Сохранить"; highlightedAction: true
            enabled: view.mode === "game-options" && (view.libraryModel.fixtureMode ? optionsEditor.item?.invalidKeys?.length === 0 :
                view.shaderSection ? view.shaderData.available === true && view.shaderSelectionValid && view.shaderSelection !== view.shaderData.current :
                view.optionsAvailable && (view.advancedSection ? Object.keys(view.advancedDraft).length>0 : view.optionSection === "resources" ? view.resourceOptionsAvailable && view.resourceDraftChanged :
                    optionsEditor.item?.invalidKeys?.length === 0 && Object.keys(view.optionDraft).length>0))
            onClicked: view.commitGameOptions()
        }
    }
    contentItem: Loader {
        id: optionsEditor
        active: view.visible
        sourceComponent: ({settings: detail, "game-options": gameOptions})[view.mode]
    }
    component Head: Label { color: view.theme[14]; font.weight: Font.DemiBold; Layout.fillWidth: true; elide: Text.ElideRight }
    component Note: Label { color: view.theme[15]; Layout.fillWidth: true; wrapMode: Text.WordWrap }
    component HeroFact: Rectangle {
        id: fact
        property string key
        property string value
        implicitWidth: Math.max(100, labels.implicitWidth+16); implicitHeight: 44
        radius: 8; color: view.theme[11]; border.color: view.theme[5]
        Column { id: labels; anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter; anchors.leftMargin: 8; spacing: 2
            Label { text: fact.key; color: view.theme[15]; font.pixelSize: 10 }
            Label { text: fact.value; color: view.theme[14]; font.pixelSize: 11; font.weight: Font.DemiBold }
        }
    }
    component Field: TextField { Layout.fillWidth: true; color: view.theme[14]; placeholderTextColor: view.theme[15]; background: Rectangle { radius: 7; color: view.theme[11]; border.color: parent.activeFocus ? view.theme[16] : view.theme[5] } }
    component Select: ComboBox { Layout.fillWidth: true; palette.buttonText: view.theme[14]; background: Rectangle { radius: 7; color: view.theme[11]; border.color: view.theme[5] } }
    component Plate: Rectangle {
        id: plate
        default property alias entries: group.data
        Layout.fillWidth: true
        implicitHeight: group.implicitHeight + 20
        border.color: view.theme[5]
        color: view.theme[3]
        radius: 10
        ColumnLayout { id: group; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 10; spacing: 5 }
    }
    Component {
        id: detail
        ScrollView {
            id: scroll
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                width: scroll.availableWidth
                spacing: 10
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 170
                    color: view.theme[3]; border.color: view.theme[5]; radius: 11; clip: true
                    Image {
                        anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom
                        anchors.margins: 13
                        width: parent.width * 0.57
                        source: "assets/pack/snow.jpg"; asynchronous: true; fillMode: Image.PreserveAspectCrop; clip: true; sourceSize.width: 900
                    }
                    Rectangle {
                        anchors.fill: parent; radius: 11
                        gradient: Gradient { orientation: Gradient.Horizontal
                            GradientStop { position: 0.36; color: view.theme[3] }
                            GradientStop { position: 0.80; color: "#1615141d" }
                        }
                    }
                    ColumnLayout {
                        anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 16
                        width: parent.width * 0.58
                        Note { text: "МОЯ СБОРКА"; font.letterSpacing: 1.1 }
                        Head { text: view.packName; font.pixelSize: 22 }
                        Note { text: "Minecraft " + view.minecraft + "  ·  " + view.loader }
                        Item { Layout.fillHeight: true }
                        RowLayout {
                            spacing: 6
                            HeroFact { key: "Наиграно в сборке"; value: "—" }
                            HeroFact { key: "Последний запуск"; value: "Не запускалась" }
                        }
                    }
                }
                Note { visible: view.running; text: "Игра запущена. Изменения настроек запуска применятся в следующий раз. Файлы текущей игры не изменятся." }
                GridLayout {
                    id: detailGrid
                    Layout.fillWidth: true
                    columns: scroll.availableWidth >= 695 ? 2 : 1
                    columnSpacing: 12
                    rowSpacing: 8
                    Rectangle {
                        Layout.alignment: Qt.AlignTop
                        Layout.preferredWidth: detailGrid.columns === 2 ? 153 : scroll.availableWidth
                        Layout.minimumWidth: Layout.preferredWidth
                        Layout.maximumWidth: Layout.preferredWidth
                        implicitHeight: tabs.implicitHeight+12
                        radius: 14; color: view.theme[3]; border.color: view.theme[5]
                        Flow {
                        id: tabs
                        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 6
                        spacing: 2
                        Repeater {
                            model: view.nav
                            delegate: WButton {
                                required property int index
                                required property string modelData
                                id: tab
                                width: detailGrid.columns === 2 ? tabs.width : implicitWidth
                                implicitHeight: 29
                                font.pixelSize: 12
                                theme: view.theme; text: modelData; selected: view.section === index; flatRail: true
                                contentItem: RowLayout {
                                    spacing: 5
                                    LibraryGlyph { name: ["Gear","Cube","Layers","Grid","World"][tab.index]; ink: view.theme[16] }
                                    Label { Layout.fillWidth: true; text: tab.text; color: view.theme[14] }
                                }
                                onClicked: view.section = index
                            }
                        }
                        }
                    }
                    ColumnLayout {
                        Layout.alignment: Qt.AlignTop
                        Layout.preferredWidth: detailGrid.columns === 2 ? scroll.availableWidth - 165 : scroll.availableWidth
                        Layout.maximumWidth: Layout.preferredWidth
                        spacing: 6
                        Head { text: view.nav[view.section]; font.pixelSize: 17 }
                        Plate {
                            visible: view.section === 0
                            Head { text: "Название сборки" }
                            Field { objectName: "packSettingsNameInput"; text: view.draftName; maximumLength: 84; readOnly: view.libraryModel.readOnly; placeholderText: "Название сборки"; onTextEdited: { view.draftName=text; view.status="" } }
                        }
                        Plate {
                            visible: view.section === 0
                            Head { text: "Память при запуске" }
                            Note { text: "Выделенная память · " + (view.proposedMiB ? view.proposedMiB / 1024 + " ГБ" : "—") }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 5
                                Repeater {
                                    model: [0.5, 2, 4, 8, 16, 32]
                                    delegate: WButton {
                                        required property int index
                                        required property real modelData
                                        theme: view.theme
                                        implicitWidth: 75
                                        implicitHeight: 68
                                        selected: memory.value === modelData
                                        text: modelData === 0.5 ? "512 МБ" : modelData + " ГБ"
                                        contentItem: Column {
                                            spacing: 3
                                            Image { anchors.horizontalCenter: parent.horizontalCenter; source: "assets/pack/ram-" + index + ".png"; width: 43; height: 28; fillMode: Image.PreserveAspectFit; asynchronous: true }
                                            Label { anchors.horizontalCenter: parent.horizontalCenter; text: modelData === 0.5 ? "512 МБ" : modelData + " ГБ"; color: view.theme[14] }
                                        }
                                        enabled: !view.libraryModel.readOnly; onClicked: view.draftMemory(Math.round(modelData * 1024))
                                    }
                                }
                            }
                            Slider {
                                id: memory; Layout.fillWidth: true; from: 0.5; to: 32; stepSize: 0.5; value: (view.previewMemory || view.memoryMiB) / 1024
                                enabled: !view.libraryModel.readOnly; onMoved: view.draftMemory(Math.round(value * 1024))
                                background: Rectangle {
                                    x: memory.leftPadding; y: (memory.height - height) / 2
                                    width: memory.availableWidth; height: 5; radius: 3; color: view.theme[5]
                                    Rectangle { width: memory.visualPosition * parent.width; height: parent.height; radius: 3; color: view.theme[16] }
                                }
                                handle: Rectangle {
                                    x: memory.leftPadding + memory.visualPosition * (memory.availableWidth - width)
                                    y: (memory.height - height) / 2
                                    width: 14; height: 14; radius: 5; color: view.theme[16]; border.color: view.theme[14]
                                }
                            }
                            RowLayout {
                                Note { text: "Точное значение"; Layout.fillWidth: false }
                                Field { objectName: "packSettingsMemoryInput"; text: view.memoryEntry; maximumLength: 14; readOnly: view.libraryModel.readOnly; onTextEdited: { view.memoryEntry=text; if(view.proposedMiB) view.previewMemory=view.proposedMiB }
                                    Accessible.name: "Точное количество памяти" }
                                Select { Layout.fillWidth: false; Layout.preferredWidth: 75; model: ["ГБ","МиБ"]; currentIndex: view.memoryInMiB ? 1 : 0
                                    onActivated: function(index) {
                                        const current=view.proposedMiB
                                        view.memoryInMiB=index===1
                                        view.memoryEntry=current ? String(view.memoryInMiB?current:current/1024) : ""
                                    }
                                }
                                WButton { objectName: "packSettingsApplyMemory"; theme: view.theme; text: "Применить"; enabled: !!view.packId && !view.libraryModel.readOnly && view.proposedMiB > 0 && view.proposedMiB!==view.memoryMiB; onClicked: view.commitSettings(true) }
                            }
                            Note { visible: view.proposedMiB === 0; text: "Введите от 512 МиБ до 32 ГБ."; color: view.theme[18] }
                        }
                        Plate {
                            visible: view.section === 0
                            Head { text: "Ежедневные резервные копии" }
                            Select { objectName: "WitherInstanceBackupRetention"; Layout.maximumWidth: 350; Layout.alignment: Qt.AlignHCenter; implicitHeight: 32
                                background: Rectangle { radius: 8; color: view.theme[4]; border.color: view.theme[5] }
                                enabled: !view.libraryModel.readOnly; currentIndex: view.draftBackupDays
                                Accessible.name: "Ежедневные резервные копии"
                                model: ["Отключено","Хранить: 1 день","Хранить: 2 дня","Хранить: 3 дня","Хранить: 4 дня","Хранить: 5 дней","Хранить: 6 дней","Хранить: 7 дней"]
                                function chooseRetention(choice: int) {
                                    if (!enabled || choice < 0 || choice > 7) return
                                    view.draftBackupDays = choice; view.status = ""
                                }
                                onActivated: choice => chooseRetention(choice)
                            }
                            Note { text: view.libraryModel.readOnly ? "Этот список открыт только для чтения." :
                                "В копию входят миры, моды и настройки. Не чаще раза в день, пока Wither открыт и сборка не запущена. Пропущенные дни не догоняются. Ручные ZIP не удаляются." }
                            WButton { visible: true; enabled: view.libraryModel.canUpdatePack(view.packId); text: "Обновления"; theme: view.theme; onClicked: view.requestUpdates(view.packId) }
                            WButton { objectName: "openGameOptions"; visible: view.libraryModel.fixtureMode || (!view.libraryModel.readOnly && !!view.packId); text: "Настройки Minecraft"; theme: view.theme; onClicked: view.openGameOptions() }
                        }
                        Note {
                            visible: view.running && view.section >= 2
                            text: "Этот раздел станет доступен после закрытия игры. Список модов по-прежнему можно просматривать."
                        }
                        Note { visible: !!view.status && view.section===0; text: view.status }
                        Note { visible: view.libraryModel.readOnly && view.section>0; text: "Этот список открыт только для чтения. Папки внешних сборок не подключены." }
                        PackContent {
                            visible: !view.libraryModel.readOnly && (view.section === 1 || (view.section > 1 && !view.running))
                            libraryModel: view.libraryModel; packId: view.packId; packName: view.packName
                            theme: view.theme; kind: view.section; locked: view.running
                            query: view.query; game: view.minecraft; loader: view.loader; draft: view.contentDraft
                            onQueryEdited: text => view.query = text
                            onDraftEdited: next => view.applyContent(next)
                        }
                    }
                }
            }
        }
    }
    Component {
        id: gameOptions
        ColumnLayout {
            property alias invalidKeys: opt.invalidKeys
            function titleFor(id) { return opt.titleFor(id) }
            Note { visible: view.status.length > 0; text: view.status }
            GameOptions {
                id: opt
                objectName: "gameOptionsForm"
                Layout.fillWidth: true; Layout.fillHeight: true
                theme: view.theme; category: view.optionSection; gameVersion: view.minecraft; locked: view.running
                draft: view.optionDraft
                saved: view.optionBase
                advancedBase: view.advancedBase
                restoreBackup: view.optionBackup
                confirmingRestore: view.confirmOptionsRestore
                onAskRestore: view.requestOptionsRestore()
                onCancelRestore: view.confirmOptionsRestore = false
                onAcceptRestore: view.restoreGameOptions()
                advancedDraft: view.advancedDraft
                onAdvancedEdited: patch => view.advancedDraft = patch
                fixture: view.libraryModel.fixtureMode
                shaderChoices: view.shaderData.choices || []
                shaderAvailable: view.shaderData.available === true
                shaderSelection: view.shaderSelection
                onShaderEdited: key => view.shaderSelection = key
                installedResources: view.libraryModel.fixtureMode ? ["Faithful 32x","Vanilla Tweaks"] : view.installedResourceOptions
                resourcesAvailable: view.libraryModel.fixtureMode || view.resourceOptionsAvailable
                resourcePacks: view.libraryModel.fixtureMode ? ["Faithful 32x"] : view.resourceDraft
                onResourcesEdited: list => { if (!view.libraryModel.fixtureMode) view.resourceDraft = list }
                onDraftEdited: nextDraft => view.optionDraft = nextDraft
                onChoose: function(category) { view.optionSection = category; view.status = ""; }
            }
        }
    }
}
