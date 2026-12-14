import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ScrollView {
    id: view
    required property var theme
    required property string category
    required property string gameVersion
    required property bool locked
    property bool hasIris: true
    property bool hasOptiFine: false
    property var draft: ({})
    signal draftEdited(var nextDraft)
    property var saved: ({})
    property var advancedBase: ({})
    property var restoreBackup: ({})
    property bool confirmingRestore: false
    signal askRestore()
    signal cancelRestore()
    signal acceptRestore()
    property var advancedDraft: ({})
    signal advancedEdited(var draft)
    readonly property var advancedKeys: Object.keys(advancedBase).sort((a,b)=>a.localeCompare(b))
    function stageAdvanced(key: string, value: string): bool {
        if (locked || fixture || !Object.prototype.hasOwnProperty.call(advancedBase,key) ||
            value.length>16384 || /[\x00-\x1f\x7f-\x9f]/.test(value)) return false
        const next=Object.assign({},advancedDraft)
        if (advancedBase[key]===value) delete next[key]
        else next[key]=value
        advancedEdited(next)
        return true
    }
    property bool fixture: true
    property var resourcePacks: ["Faithful 32x"]
    property var installedResources: ["Faithful 32x","Vanilla Tweaks"]
    property bool resourcesAvailable: true
    signal resourcesEdited(var list)
    function editResources(list) {
        if (fixture) resourcePacks = list
        resourcesEdited(list)
    }
    function addResource(name: string): bool {
        if (locked || !resourcesAvailable || !installedResources.includes(name) || resourcePacks.includes(name)) return false
        editResources(resourcePacks.concat(name))
        currentPack = resourcePacks.length - 1
        return true
    }
    function removeResource(): bool {
        if (locked || !resourcesAvailable || currentPack < 0 || currentPack >= resourcePacks.length) return false
        const index = currentPack
        editResources(resourcePacks.filter((_,i) => i !== index))
        currentPack = Math.min(index,resourcePacks.length - 1)
        return true
    }
    property int currentPack: -1
    property string shader: "Выключено"
    property var shaderChoices: []
    property bool shaderAvailable: false
    property string shaderSelection: ""
    signal shaderEdited(string key)
    function chooseShader(index: int): bool {
        const choice = shaderChoices[index]
        if (locked || !shaderAvailable || !choice || choice.unavailable) return false
        shaderEdited(choice.key)
        return true
    }
    signal choose(string category)
    readonly property var categories: [["video","Видео и производительность"],["sound","Звук"],["controls","Управление и интерфейс"],["resources","Активные ресурспаки"],["iris","Шейдеры Iris"],["optifine","Шейдеры OptiFine"],["advanced","Расширенные параметры"]]
    readonly property var categoryIcons: ["Grid","Bell","Settings","Layers","Star","Star","Terminal"]
    readonly property var categoryHints: ["Графика, FPS и дальность прорисовки",
        "Громкость по категориям и субтитры", "Мышь, камера и параметры чата",
        "Включение и порядок ресурспаков", "Выбор шейдера для Iris",
        "Выбор шейдера для OptiFine", "Точные значения из options.txt"]
    function hasSaved(key) { return Object.prototype.hasOwnProperty.call(saved,key) }
    function versionAtLeast(minor) {
        const parts = gameVersion.match(/^(\d+)\.(\d+)(?:\.|$)/)
        return !!parts && (+parts[1] > 1 || (+parts[1] === 1 && +parts[2] >= minor))
    }
    function put(key, value) {
        if (locked) return
        const next = Object.assign({}, draft)
        next[key] = value
        draftEdited(next)
    }
    function validNumber(raw, low, high, whole) {
        const s = String(raw).trim().replace(",",".")
        if (!/^[+-]?(?:\d+(?:\.\d*)?|\.\d+)$/.test(s)) return false
        const n = Number(s)
        return Number.isFinite(n) && n >= low && n <= high && (!whole || Number.isInteger(n))
    }
    function movePack(delta: int) {
        if (locked || !resourcesAvailable || currentPack < 0 || currentPack + delta < 0 || currentPack + delta >= resourcePacks.length) return
        const next = resourcePacks.slice()
        const previous = next[currentPack]
        next[currentPack] = next[currentPack + delta]
        next[currentPack + delta] = previous
        editResources(next)
        currentPack += delta
    }
    function titleFor(id) { return categories.find(row => row[0] === id)?.[1] || "Настройки Minecraft" }
    readonly property var fieldSets: ({
        video: [
            ["renderDistance","Дальность прорисовки, чанков",12,2,32,1],
            ["maxFps","Ограничение FPS",120,10,260,1],
            ["guiScale","Масштаб интерфейса (0 = авто)",0,0,16,1],
            ["enableVsync","Вертикальная синхронизация",true],
            ["fullscreen","Полноэкранный режим",false],
            ["gamma","Яркость (0–1)",0.5,0,1,0.01],
            ["fov","Поле зрения (0 = 70°)",0,-1,1,0.01],
            ["particles","Частицы",0,["Все","Меньше","Минимум"]],
            ["mipmapLevels","Уровни мипмапов",4,0,4,1],
            (versionAtLeast(16) || hasSaved("graphicsMode")) ? ["graphicsMode","Качество графики",1,["Быстрая","Детальная","Потрясающая"]] : ["fancyGraphics","Детальная графика",true],
            ["simulationDistance","Дальность симуляции, чанков",12,5,32,1,18],
            ["entityShadows","Тени объектов",true,null,null,null,9],
            ["biomeBlendRadius","Смешивание биомов",2,0,7,1,13],
            ["entityDistanceScaling","Дальность прорисовки сущностей",1,0.5,5,0.01,16]
        ],
        sound: [
            ["soundCategory_master","Общая громкость (0–1)",1,0,1,0.01],
            ["soundCategory_music","Музыка",1,0,1,0.01],
            ["soundCategory_record","Проигрыватель и нотные блоки",1,0,1,0.01],
            ["soundCategory_weather","Погода",1,0,1,0.01],
            ["soundCategory_block","Блоки",1,0,1,0.01],
            ["soundCategory_hostile","Враждебные существа",1,0,1,0.01],
            ["soundCategory_neutral","Дружелюбные существа",1,0,1,0.01],
            ["soundCategory_player","Игроки",1,0,1,0.01],
            ["soundCategory_ambient","Окружение",1,0,1,0.01],
            ["soundCategory_voice","Голос и речь",1,0,1,0.01],
            ["soundCategory_ui","Интерфейс",1,0,1,0.01,21],
            ["showSubtitles","Субтитры звуков",false,null,null,null,9],
            ["directionalAudio","Пространственный звук",false,null,null,null,19]
        ],
        controls: [
            ["mouseSensitivity","Чувствительность мыши (0–1)",0.5,0,1,0.01],
            [hasSaved("invertY") && !hasSaved("invertYMouse") ? "invertY" : "invertYMouse","Инверсия мыши по вертикали",false],
            ["bobView","Покачивание камеры",true],
            ["advancedItemTooltips","Расширенные подсказки предметов",false],
            ["chatOpacity","Непрозрачность чата (0–1)",1,0,1,0.01],
            ["chatScale","Масштаб чата (0–1)",1,0,1,0.01],
            ["autoJump","Автопрыжок",false,null,null,null,10],
            ["rawMouseInput","Прямой ввод мыши",true,null,null,null,13],
            ["toggleCrouch","Приседание по переключателю",false,null,null,null,15],
            ["toggleSprint","Бег по переключателю",false,null,null,null,15],
            ["hideLightningFlashes","Убрать вспышки молний",false,null,null,null,19],
            ...(hasSaved("pauseOnLostFocus") ? [["pauseOnLostFocus","Пауза при потере фокуса",false]] : [])
        ]
    })
    readonly property var rows: (fieldSets[category] || []).filter(row => !row[6] || hasSaved(row[0]) || versionAtLeast(row[6]))
    readonly property var invalidKeys: {
        const all = [].concat(fieldSets.video, fieldSets.sound, fieldSets.controls)
        return all.filter(r => Object.prototype.hasOwnProperty.call(draft,r[0]) && Number.isFinite(r[3]) && !validNumber(draft[r[0]],r[3],r[4],r[5] === 1)).map(r => r[0])
    }
    clip: true
    contentWidth: availableWidth
    component Note: Label { color: view.theme[15]; Layout.fillWidth: true; wrapMode: Text.WordWrap }
    component Field: TextField { color: view.theme[14]; placeholderTextColor: view.theme[15]; readOnly: view.locked; background: Rectangle { radius: 7; color: view.theme[11]; border.color: view.theme[5] } }
    component Select: WpfSettingsChoice { enabled: !view.locked; theme: view.theme }
    ColumnLayout {
        width: view.availableWidth
        spacing: 9
        Note { text: view.locked ? "Сборка запущена. Параметры доступны только для просмотра." : view.fixture ? "Настройки только для выбранной сборки. Изменения в предпросмотре не записываются в Minecraft." : (view.category === "iris" || view.category === "optifine" ? "Изменения вступят в силу при следующем запуске этой сборки." : "Параметры сохраняются в options.txt этой сборки и действуют после запуска Minecraft.") }
        GridLayout {
            objectName: "minecraftSettingsTiles"
            visible: view.category === ""
            Layout.fillWidth: true
            columns: view.availableWidth >= 510 ? 2 : 1
            columnSpacing: 8; rowSpacing: 8
            Repeater {
                model: view.category === "" ? view.categories : []
                delegate: WButton {
                    required property var modelData
                    required property int index
                    objectName: "minecraftSettings-" + modelData[0]
                    Layout.fillWidth: true; Layout.preferredWidth: 250; Layout.minimumWidth: 0
                    implicitHeight: 59
                    theme: view.theme; text: modelData[1]
                    Accessible.description: view.categoryHints[index]
                    contentItem: RowLayout {
                        spacing: 9
                        Rectangle {
                            Layout.preferredWidth: 30; Layout.preferredHeight: 30
                            radius: 8; color: view.theme[12]
                            LibraryGlyph { anchors.centerIn: parent; name: view.categoryIcons[index]; ink: view.theme[16]; width: 15; height: 15 }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 2
                            Label { Layout.fillWidth: true; text: modelData[1]; color: view.theme[14]; font.weight: Font.DemiBold; elide: Text.ElideRight }
                            Label { Layout.fillWidth: true; text: view.categoryHints[index]; color: view.theme[15]; font.pixelSize: 10; elide: Text.ElideRight }
                        }
                        LibraryGlyph { name: "Chevron"; ink: view.theme[15]; Layout.preferredWidth: 12; Layout.preferredHeight: 12 }
                    }
                    onClicked: view.choose(modelData[0])
                }
            }
        }
        GridLayout {
            visible: view.rows.length > 0
            Layout.fillWidth: true
            columns: view.availableWidth >= 510 ? 2 : 1
            rowSpacing: 9; columnSpacing: 10
        Repeater {
            model: view.rows
            delegate: ColumnLayout {
                id: row
                spacing: 4
                required property var modelData
                readonly property string key: modelData[0]
                readonly property var value: Object.prototype.hasOwnProperty.call(view.draft,key) ? view.draft[key] : view.hasSaved(key) ? view.saved[key] : modelData[2]
                Layout.fillWidth: true; Layout.preferredWidth: 238; Layout.minimumWidth: 0; Layout.alignment: Qt.AlignTop
                Label { Layout.fillWidth: true; text: row.modelData[1]; color: view.theme[14]; wrapMode: Text.WordWrap }
                Loader {
                    Layout.fillWidth: true
                    sourceComponent: typeof row.modelData[2] === "boolean" ? toggleInput : (row.key === "particles" || row.key === "graphicsMode") ? choiceInput : numberInput
                }
                Component { id: toggleInput; Select { model: ["Вкл.","Выкл."]; currentIndex: row.value ? 0 : 1; Accessible.name: row.modelData[1]; onActivated: function(index) { view.put(row.key,index === 0) } } }
                Component { id: choiceInput; Select { model: row.modelData[3]; currentIndex: Number(row.value) >= 0 && Number(row.value) < model.length ? Number(row.value) : -1; Accessible.name: row.modelData[1]; onActivated: function(index) { view.put(row.key,index) } } }
                Component { id: numberInput; Field {
                    text: String(row.value)
                    maximumLength: 16
                    Accessible.name: row.modelData[1]
                    color: view.invalidKeys.includes(row.key) ? view.theme[18] : view.theme[14]
                    onTextEdited: view.put(row.key,text)
                } }
            }
        }
        }
        ColumnLayout {
            visible: view.category === "resources"
            Layout.fillWidth: true
            Note { text: !view.resourcesAvailable ? "Список в options.txt не читается. Исправь его в Minecraft перед изменением." :
                         !view.installedResources.length ? "В этой сборке пока нет ресурспаков. Добавь их во вкладке «Ресурспаки»." :
                         "Чем ниже ресурспак в списке, тем выше его приоритет. Встроенные и модовые паки не меняются." }
            Note { visible: view.resourcesAvailable && !!view.installedResources.length; text: "Установленные" }
            Select {
                id: resourceChoice
                objectName: "installedResourceChoice"
                visible: view.resourcesAvailable && !!view.installedResources.length
                Layout.fillWidth: true
                model: view.installedResources
                Accessible.name: "Установленные ресурспаки"
            }
            Note { visible: view.resourcesAvailable && !!view.installedResources.length; text: "Активные" }
            ListView {
                id: activeList
                visible: view.resourcesAvailable && !!view.installedResources.length
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(186,Math.max(74,count*34))
                Accessible.name: "Активные ресурспаки"
                clip: true
                model: view.category === "resources" ? view.resourcePacks : []
                delegate: WButton {
                    required property int index
                    required property string modelData
                    width: activeList.width
                    height: 34
                    theme: view.theme; text: modelData; selected: view.currentPack === index
                    onClicked: view.currentPack = index
                }
            }
            Flow {
                Layout.fillWidth: true
                visible: view.resourcesAvailable && !!view.installedResources.length
                spacing: 5
                WButton { objectName: "addActiveResource"; theme: view.theme; text: "Активировать"; enabled: !view.locked && !!resourceChoice.currentText && !view.resourcePacks.includes(resourceChoice.currentText); onClicked: view.addResource(resourceChoice.currentText) }
                WButton { objectName: "removeActiveResource"; theme: view.theme; text: "Отключить"; enabled: !view.locked && view.currentPack >= 0; onClicked: view.removeResource() }
                WButton { theme: view.theme; text: "Выше"; enabled: !view.locked && view.currentPack > 0; onClicked: view.movePack(-1) }
                WButton { theme: view.theme; text: "Ниже"; enabled: !view.locked && view.currentPack >= 0 && view.currentPack < view.resourcePacks.length - 1; onClicked: view.movePack(1) }
            }
        }
        ColumnLayout {
            visible: view.category === "iris" || view.category === "optifine"
            Layout.fillWidth: true
            readonly property bool supported: view.category === "iris" ? view.hasIris : view.hasOptiFine
            Note {
                text: view.fixture ? (parent.supported ? "Активный шейдер" : "Поддерживаемая конфигурация не найдена в тестовой сборке.") :
                      view.shaderAvailable ? "Активный шейдер" : "Поддерживаемая конфигурация не найдена. Открой настройки шейдеров в Minecraft и закрой игру."
            }
            Select { visible: view.fixture && parent.supported; model: ["Выключено","Complementary Reimagined"]; currentIndex: view.shader === "Выключено" ? 0 : 1; onActivated: function(index) { view.shader = model[index] } }
            Select {
                objectName: "activeShaderPicker"
                visible: !view.fixture && view.shaderAvailable
                Layout.fillWidth: true
                Accessible.name: "Активный шейдер"
                model: Array.from(view.shaderChoices).map(choice=>choice.label)
                currentIndex: Array.from(view.shaderChoices).findIndex(choice=>choice.key===view.shaderSelection)
                onActivated: index => { if (!view.chooseShader(index)) currentIndex = Qt.binding(()=>Array.from(view.shaderChoices).findIndex(choice=>choice.key===view.shaderSelection)) }
            }
        }
        ColumnLayout {
            visible: view.category === "advanced" && view.fixture
            Layout.fillWidth: true
            Note { text: "Черновик значений options.txt. Выберите ключ и добавьте изменение." }
            Select { id: key; model: ["renderDistance","maxFps","enableVsync"]; currentIndex: 0 }
            Field { id: raw; Layout.fillWidth: true; placeholderText: "Значение"; maximumLength: 16 }
            WButton {
                theme: view.theme; text: "В черновик"
                enabled: !view.locked && (key.currentIndex === 2 ? /^(true|false)$/.test(raw.text) : view.validNumber(raw.text,key.currentIndex === 0 ? 2 : 10,key.currentIndex === 0 ? 32 : 260,true))
                onClicked: { view.put(key.currentText,key.currentIndex === 2 ? raw.text === "true" : raw.text); raw.clear() }
            }
            Note { text: "Параметров в черновике: " + Object.keys(view.draft).length }
        }
        ColumnLayout {
            visible: view.category === "advanced" && !view.fixture
            Layout.fillWidth: true
            Note { text: "Точные значения из options.txt. Выбери ключ, добавь изменение в черновик, затем нажми «Сохранить»." }
            Note { visible: !view.advancedKeys.length; text: "В options.txt этой сборки пока нет параметров для редактирования." }
            Note { visible: !!view.advancedKeys.length; text: "Ключ" }
            Select {
                id: advancedKey
                objectName: "advancedOptionKey"
                visible: !!view.advancedKeys.length
                Layout.fillWidth: true
                model: view.advancedKeys
                Accessible.name: "Ключ параметра Minecraft"
            }
            Note { visible: !!view.advancedKeys.length; text: "Значение" }
            Field {
                id: advancedValue
                objectName: "advancedOptionValue"
                visible: !!view.advancedKeys.length
                Layout.fillWidth: true
                maximumLength: 16384
                Accessible.name: "Значение параметра Minecraft"
                text: view.advancedDraft[advancedKey.currentText] ?? view.advancedBase[advancedKey.currentText] ?? ""
            }
            WButton {
                objectName: "stageAdvancedOption"
                visible: !!view.advancedKeys.length
                theme: view.theme; text: "В черновик"
                enabled: !view.locked && !!advancedKey.currentText
                onClicked: view.stageAdvanced(advancedKey.currentText,advancedValue.text)
            }
            Note { text: "Изменено параметров: " + Object.keys(view.advancedDraft).length }
            WButton {
                objectName: "requestOptionsRestore"
                visible: view.restoreBackup.available === true && !view.confirmingRestore
                enabled: !view.locked
                theme: view.theme; text: "Восстановить предыдущие настройки…"
                onClicked: view.askRestore()
            }
            Note {
                visible: view.confirmingRestore
                text: "Вернуть options.txt из копии от " + (view.restoreBackup.date || "неизвестной даты") +
                      "? Текущий файл будет сохранён отдельно, несохранённый черновик сбросится."
            }
            RowLayout {
                visible: view.confirmingRestore
                WButton { objectName: "cancelOptionsRestore"; theme: view.theme; text: "Отмена"; onClicked: view.cancelRestore() }
                WButton { objectName: "acceptOptionsRestore"; theme: view.theme; text: "Восстановить"; enabled: !view.locked; highlightedAction: true; onClicked: view.acceptRestore() }
            }
        }
    }
}





