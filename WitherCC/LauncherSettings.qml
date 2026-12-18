import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "LauncherSettingsStrings.js" as Wpf

Item {
    id: settings
    objectName: "launcherSettings"
    required property var theme
    required property var prefs
    required property var themeNames
    required property var bridge
    property string uninstallNotice: ""
    required property var diagnostics
    property int tab: 0
    property string versionLabel: ""
    property var updateCheck: bridge.launcherUpdates
    property bool motion: true
    readonly property alias headingShift: settingsHeadingMotion
    readonly property bool light: Qt.colorEqual(theme[16],"#00695e")
    readonly property bool en: prefs.committed.language === 1
    readonly property bool compact: width < 680
    signal command(string title,string kind)
    signal sectionChanged(int section)
    function tr(key: string): string { return Wpf.strings[key]?.[en?1:0] || key }
    function words(ru: string, english: string): string { return en ? english : ru }
    implicitHeight: body.implicitHeight
    component Box: Rectangle {
        default property alias items: content.data
        Layout.fillWidth: true; color: settings.theme[3]; border.color: settings.theme[5]; radius: 14
        implicitHeight: content.implicitHeight+24
        ColumnLayout { id: content; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 13; anchors.topMargin: 12; spacing: 5 }
    }
    component TextLine: Label { Layout.fillWidth: true; color: settings.theme[14]; font.pixelSize: 13; font.weight: Font.DemiBold; wrapMode: Text.WordWrap }
    component Note: Label { Layout.fillWidth: true; color: settings.theme[15]; font.pixelSize: 12; wrapMode: Text.WordWrap }
    component Heading: TextLine { font.pixelSize: 15; font.bold: true }
    component Command: WButton {
        id: b
        theme: settings.theme; font.pixelSize: 12; font.weight: Font.DemiBold
        property string glyph: ""
        property string style: ""
        readonly property color ink: style === "save" ? settings.theme[17] :
            style === "danger" ? (settings.light ? "#8b2735" : "#f6bec3") : settings.theme[14]
        readonly property color commandSurface: style === "save" ? settings.theme[16] :
            style === "danger" ? Qt.tint(settings.theme[3],settings.light ? "#178b2735" : "#29f6bec3") : settings.theme[11]
        implicitWidth: Math.ceil(contentItem.implicitWidth+28)
        background: Rectangle {
            radius: 9
            color: b.down && b.enabled ? Qt.tint(b.commandSurface,Qt.alpha(b.ink,.14)) :
                b.hovered && b.enabled ? (b.style === "" ? settings.theme[12] : Qt.tint(b.commandSurface,Qt.alpha(b.ink,.08))) : b.commandSurface
            border.width: b.visualFocus ? 2 : 1
            border.color: b.visualFocus ? (b.style === "save" ? b.ink : settings.theme[16]) : settings.theme[5]
            opacity: b.enabled ? 1 : .40
            Behavior on color { enabled: settings.motion && b.visible; ColorAnimation { duration: 145; easing.type: Easing.OutQuad } }
            Behavior on opacity { enabled: settings.motion && b.visible; NumberAnimation { duration: 135; easing.type: Easing.OutQuad } }
        }
        contentItem: RowLayout {
            spacing: 7
            LibraryGlyph { visible: !!b.glyph; name: b.glyph; Layout.preferredWidth: 15; Layout.preferredHeight: 15; ink: b.ink }
            Label { text: b.text; font: b.font; color: b.ink; opacity: b.enabled || b.style==="save" ? 1 : .42 }
        }
    }
    component Segment: WButton {
        theme: settings.theme; flatRail: true; implicitHeight: 30; font.pixelSize: 12; font.weight: Font.DemiBold
        leftPadding: 9; rightPadding: 9
        implicitWidth: contentItem.implicitWidth+23
        background: Rectangle { radius: 7; color: parent.selected ? settings.theme[13] : parent.hovered ? settings.theme[12] : "transparent"; border.color: parent.activeFocus ? settings.theme[16] : "transparent" }
    }
    component Choice: WpfSettingsChoice {
        theme: settings.theme
        Layout.fillWidth: true
        implicitHeight: 34
    }
    component Toggle: Switch {
        id: b
        display: AbstractButton.TextBesideIcon
        padding: 3; spacing: 11; implicitHeight: Math.max(29,contentItem.implicitHeight+6)
        implicitWidth: contentItem.implicitWidth+6
        hoverEnabled: true
        indicator: Rectangle {
            id: track
            width: 40; height: 22; radius: 11
            x: b.leftPadding; y: (b.height-height)/2
            color: b.checked ? settings.theme[16] : settings.theme[11]
            opacity: b.enabled ? 1 : .55
            border.color: b.activeFocus || b.hovered ? settings.theme[16] : settings.theme[6]
            Behavior on color { enabled: settings.motion && b.visible; ColorAnimation { duration: 175; easing.type: Easing.OutQuad } }
            Rectangle {
                x: b.checked ? 22 : 4; width: 14; height: 14; radius: 7
                anchors.verticalCenter: parent.verticalCenter
                color: b.checked ? settings.theme[17] : settings.theme[15]
                Behavior on x { enabled: settings.motion && b.visible; NumberAnimation { duration: 175; easing.type: Easing.OutQuad } }
                Behavior on color { enabled: settings.motion && b.visible; ColorAnimation { duration: 175; easing.type: Easing.OutQuad } }
            }
        }
        contentItem: Label {
            leftPadding: 51; text: b.text; color: settings.theme[14]; font.pixelSize: 14; font.weight: Font.DemiBold
            opacity: b.enabled ? 1 : .56; verticalAlignment: Text.AlignVCenter; wrapMode: Text.WordWrap
        }
    }

    ColumnLayout {
        id: body; anchors.left: parent.left; anchors.right: parent.right; spacing: 10
        Rectangle {
            objectName: "settingsAtlasHeader"
            Layout.fillWidth: true; implicitHeight: mast.implicitHeight+20; radius: 11
            color: settings.theme[10]; border.color: settings.theme[5]
            RowLayout {
                id: mast
                transform: HeadingShift { id: settingsHeadingMotion; watched: mast; scopeKey: String(settings.tab) }
                anchors.fill: parent; anchors.margins: 10; spacing: 10
                Rectangle {
                    Layout.preferredWidth: 38; Layout.preferredHeight: 38; radius: 9
                    color: settings.theme[12]; border.color: settings.theme[6]
                    LibraryGlyph { anchors.centerIn: parent; name: "Gear"; width: 18; height: 18; ink: settings.theme[16] }
                }
                ColumnLayout {
                    Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 2
                    Label {
                        Layout.fillWidth: true; text: settings.tr("SettingsScope")
                        color: settings.theme[16]; font.weight: Font.DemiBold; font.letterSpacing: .8; font.pixelSize: 10
                        wrapMode: Text.WordWrap
                    }
                    Label {
                        Layout.fillWidth: true; text: settings.tr("SettingsTitle")
                        color: settings.theme[14]; font.bold: true; font.pixelSize: 23
                        wrapMode: Text.WordWrap; elide: Text.ElideNone
                    }
                    Note { text: settings.tr("SettingsSubtitle"); font.pixelSize: 11 }
                }
            }
        }
        Flow {
            objectName: "settingsAtlasToolbar"
            Layout.fillWidth: true; spacing: 7
            Rectangle {
                width: tabs.implicitWidth+6; height: 35; radius: 9
                color: settings.theme[4]; border.color: settings.theme[5]
                RowLayout { id: tabs; anchors.centerIn: parent; spacing: 1
                    Segment { objectName: "settingsGeneralTab"; text: settings.tr("GameSettingsGeneral"); selected: settings.tab===0; onClicked: settings.sectionChanged(0) }
                    Segment { objectName: "settingsAboutTab"; text: settings.tr("GameSettingsAbout"); selected: settings.tab===1; onClicked: settings.sectionChanged(1) }
                }
            }
            Command { objectName: "settingsSave"; glyph: "Check"; style: "save"; text: settings.tr("SaveTitle"); implicitHeight: 35; visible: settings.tab===0; enabled: prefs.dirty && !prefs.invalid; onClicked: prefs.save() }
            Command { objectName: "settingsReset"; text: settings.tr("ResetTitle"); implicitHeight: 35; visible: settings.tab===0; enabled: prefs.dirty; onClicked: prefs.reset() }
        }
        Note {
            text: prefs.status; visible: settings.tab===0 && !!text
            Accessible.name: text
        }

        GridLayout {
            visible: settings.tab===0; Layout.fillWidth: true; columns: settings.compact ? 1 : 2; columnSpacing: 12; rowSpacing: 10
            ColumnLayout {
                Layout.fillWidth: true; Layout.preferredWidth: settings.compact ? settings.width : (settings.width-12)*5/11
                Layout.minimumWidth: 0; Layout.alignment: Qt.AlignTop; spacing: 10
                Box {
                    objectName: "settingsMemoryPanel"
                    Heading { text: settings.tr("DefaultMemoryTitle") }
                    Note { text: settings.tr("DefaultMemorySubtitle"); Layout.bottomMargin: 9 }
                    Rectangle {
                        Layout.preferredWidth: memoryModes.implicitWidth+6; Layout.preferredHeight: 35; color: settings.theme[4]; border.color: settings.theme[7]; radius: 10
                        RowLayout { id: memoryModes; anchors.centerIn: parent; spacing: 1
                            Segment { text: settings.tr("MemoryAuto"); objectName: "settingsMemoryAuto"; selected: prefs.draft.memoryMode===0; onClicked: prefs.write("memoryMode",0) }
                            Segment { text: settings.tr("MemoryCustom"); objectName: "settingsMemoryCustom"; selected: prefs.draft.memoryMode===1; onClicked: prefs.write("memoryMode",1) }
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true; Layout.topMargin: 9; spacing: 8
                        enabled: prefs.draft.memoryMode===1; opacity: enabled ? 1 : .50
                        RowLayout { Layout.fillWidth: true
                            TextLine { text: settings.tr("MemoryPerPack") }
                            Label { text: prefs.draft.memoryMode===0 ? settings.words("Авто","Auto") : prefs.amount ? String(prefs.amount/1024)+settings.words(" ГБ"," GB") : "—"; color: settings.theme[16]; font.pixelSize: 19; font.weight: Font.DemiBold }
                        }
                        GridLayout {
                            id: presetGrid; readonly property int tileWidth: 82
                            Layout.fillWidth: true; Layout.topMargin: 6; rowSpacing: 3; columnSpacing: 3
                            columns: width >= 6*tileWidth+5*columnSpacing ? 6
                                   : width >= 3*tileWidth+2*columnSpacing ? 3
                                   : width >= 2*tileWidth+columnSpacing ? 2 : 1
                            Repeater {
                                model: prefs.presets
                                delegate: WButton {
                                    id: preset
                                    required property int index
                                    required property int modelData
                                    theme: settings.theme; flatRail: true; selected: prefs.amount===modelData && prefs.draft.memoryMode===1
                                    Layout.fillWidth: true; Layout.preferredWidth: presetGrid.tileWidth; Layout.minimumWidth: 0
                                    Layout.preferredHeight: Math.max(70,46+caption.implicitHeight)
                                    Layout.minimumHeight: Layout.preferredHeight
                                    padding: 2; leftPadding: 3; rightPadding: 3
                                    objectName: "settingsRamPreset-" + preset.index
                                    readonly property bool fitsMemoryLimit: modelData<=prefs.limit
                                    enabled: fitsMemoryLimit
                                    text: modelData===512 ? settings.words("512 МБ","512 MB") : modelData/1024+settings.words(" ГБ"," GB")
                                    Accessible.name: text+" / "+caption.text.replace("\n"," ")
                                    Accessible.description: fitsMemoryLimit ? "" :
                                        settings.words("Больше доступного лимита ОЗУ", "Exceeds the available memory budget")
                                    contentItem: ColumnLayout {
                                        objectName: "settingsRamPresetContent-" + preset.index
                                        opacity: preset.fitsMemoryLimit ? 1 : .35
                                        spacing: 1
                                        Image { Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: 34; Layout.preferredHeight: 27; source: "assets/pack/ram-"+preset.index+".png"; fillMode: Image.PreserveAspectFit; smooth: false }
                                        Label { text: preset.text; color: settings.theme[14]; font.pixelSize: 12; font.bold: true; Layout.alignment: Qt.AlignHCenter }
                                        Label {
                                            id: caption
                                            objectName: "settingsRamPresetCaption-" + preset.index
                                            Layout.fillWidth: true; Layout.minimumWidth: 0
                                            Layout.preferredHeight: Math.max(24,implicitHeight)
                                            Layout.minimumHeight: Layout.preferredHeight
                                            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignTop
                                            wrapMode: Text.WordWrap; elide: Text.ElideNone; textFormat: Text.PlainText
                                            font.pixelSize: 10; font.weight: Font.DemiBold
                                            color: settings.theme[16]
                                            text: (settings.en?["Life support","Just enough","Office PC","Gaming\nlaptop","Gaming PC","Flagship"]:["На последнем\nболте","Дедов комп","Ноутбук","Рабочая\nлошадка","Обычный ПК","Супер-ПК"])[preset.index]
                                        }
                                    }
                                    onClicked: if (preset.enabled && preset.fitsMemoryLimit && prefs.draft.memoryMode===1) prefs.chooseRam(modelData)
                                }
                            }
                        }
                        Slider {
                            id: ram; objectName: "settingsRamSlider"; Layout.fillWidth: true; Layout.leftMargin: 13; Layout.rightMargin: 12; Layout.topMargin: 2; implicitHeight: 31
                            from: 0; to: prefs.ramPosition(prefs.limit); stepSize: 5; value: prefs.ramPosition(prefs.amount||4096)
                            Accessible.name: settings.tr("MemoryPerPack")
                            background: Rectangle { x: ram.leftPadding; y: (ram.height-height)/2; width: ram.availableWidth; height: 6; radius: 3; color: settings.theme[7] }
                            handle: Rectangle { x: ram.leftPadding + ram.visualPosition*(ram.availableWidth-width); y: (ram.height-height)/2; width: 14; height: 14; radius: 4; color: settings.theme[16]; border.color: settings.theme[14] }
                            onMoved: prefs.choosePosition(value)
                        }
                        RowLayout {
                            TextField {
                                objectName: "settingsMemoryText"; Layout.preferredWidth: 69; implicitHeight: 32
                                text: prefs.draft.memory; color: settings.theme[14]; maximumLength: 11
                                Accessible.name: settings.tr("MemoryPerPack"); onTextEdited: prefs.write("memory",text)
                                background: Rectangle { radius: 8; color: settings.theme[4]; border.color: prefs.invalid ? settings.theme[18] : settings.theme[5] }
                            }
                            Note { text: settings.words("ГБ","GB") }
                        }
                    }
                    Note {
                        Layout.topMargin: 5
                        text: prefs.invalid ? settings.words("Введите от 0,5 до "+prefs.limit/1024+" GB. Дробное значение должно соответствовать целым MB. 1 GB = 1024 MB.","Enter 0.5 to "+prefs.limit/1024+" GB, in whole MB. 1 GB = 1024 MB.") :
                              prefs.draft.memoryMode===1 ? settings.words("Доступный лимит Wither: "+prefs.limit/1024+" GB с запасом для системы. 1 GB = 1024 MB.","Wither limit: "+prefs.limit/1024+" GB, with spare memory for the system. 1 GB = 1024 MB.") :
                              settings.words("Wither подберёт объём по загрузчику и количеству модов.","Wither selects memory based on the loader and number of mods.")
                        color: prefs.invalid ? settings.theme[18] : settings.theme[15]
                    }
                }
                Box {
                    Heading { text: settings.tr("PackSettingsTitle") }
                    Toggle { Layout.fillWidth: true; Layout.topMargin: 6; text: settings.tr("AutoPreparePacksTitle"); checked: prefs.draft.prepare; onClicked: prefs.write("prepare",checked) }
                    Note { text: settings.tr("AutoPreparePacksHint") }
                    Toggle {
                        objectName: "settingsSkipMinecraftAccessibilityIntro"
                        Layout.fillWidth: true; Layout.topMargin: 6
                        text: settings.words("Сразу открывать меню в новых сборках", "Open the main menu directly in new packs")
                        checked: prefs.draft.skipMinecraftAccessibilityIntro
                        onClicked: prefs.write("skipMinecraftAccessibilityIntro",checked)
                    }
                    Note {
                        text: settings.words("Пропускает только вступительный экран Minecraft, если сборка или игрок ещё не задали настройки. Специальные возможности по-прежнему доступны в меню игры.",
                                             "Skips only Minecraft’s introductory screen if neither the pack nor the player has set options. Accessibility settings remain available in the game menu.")
                    }
                    TextLine { text: settings.tr("UpdatesTitle"); Layout.topMargin: 6 }
                    Choice { objectName: "settingsPackUpdates"; Accessible.name: settings.tr("UpdatesTitle"); model: [settings.tr("UpdatesManual"),settings.tr("UpdatesOff"),settings.tr("UpdatesDaily")]; currentIndex: prefs.draft.updates; onActivated: i=>prefs.write("updates",i) }
                    Note { text: settings.tr("UpdatesSubtitle") }
                }
                Box {
                    Heading { text: settings.tr("L4") }
                    Note { text: settings.tr("TrainingSettingDescription") }
                    Command { Layout.topMargin: 4; objectName: "gameGuideAction"; glyph: "Play"; text: settings.tr("TrainingSettingOpen"); onClicked: settings.command(text,"tour") }
                }
                Box {
                    Heading { text: settings.tr("DiagnosticsTitle") }
                    Note { text: settings.tr("DiagnosticsSubtitle") }
                    Flow { Layout.fillWidth: true; Layout.topMargin: 4; spacing: 7
                        Command { glyph: "Folder"; text: settings.tr("OpenDataTitle"); onClicked: if(!settings.bridge.openData()) settings.command(text,"details") }
                        Command { glyph: "Terminal"; objectName: "settingsJournal"; text: settings.tr("JournalSettingsTitle"); onClicked: info.show("journal",text) }
                    }
                }
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.preferredWidth: settings.compact ? settings.width : (settings.width-12)*6/11
                Layout.minimumWidth: 0; Layout.alignment: Qt.AlignTop; spacing: 10
                Box {
                    objectName: "settingsBehaviorPanel"
                    Heading { text: settings.tr("BehaviorTitle") }
                    TextLine { Layout.topMargin: 10; text: settings.tr("LanguageTitle") }
                    Choice { objectName: "settingsLanguage"; Accessible.name: settings.tr("LanguageTitle"); model: ["Русский","English (beta)"]; currentIndex: prefs.draft.language; onActivated: i=>prefs.write("language",i) }
                    Note { text: settings.tr("LanguageSubtitle"); Layout.topMargin: 2; Layout.bottomMargin: 2 }
                    TextLine { Layout.topMargin: 5; text: settings.tr("WitherThemeTitle") }
                    Choice {
                        id: themePicker; objectName: "settingsTheme"; Accessible.name: settings.tr("WitherThemeTitle")
                        readonly property var englishBase: ["Lilac Twilight","Glacier Glass","Pine Moss","Ocean Tide · light","Obsidian"]
                        readonly property var baseNames: settings.en ? englishBase : settings.themeNames.slice(0,prefs.seasonalIndex)
                        model: prefs.seasonalAvailable ? baseNames.concat([prefs.seasonChoiceLabel(settings.en)]) : baseNames
                        currentIndex: prefs.appearanceDraftIndex
                        displayText: themePicker.model[prefs.appearanceDraftIndex] || ""
                        // A translated ComboBox model rebuild resets its selection in Qt.
                        // Restore the draft's selection only; this does not emit activated.
                        onModelChanged: Qt.callLater(() => {
                            themePicker.currentIndex = Qt.binding(() => prefs.appearanceDraftIndex)
                        })
                        onActivated: i => prefs.chooseAppearanceTheme(i)
                    }
                    TextLine { Layout.topMargin: 9; text: settings.tr("AnimationTitle") }
                    Choice { objectName: "settingsMotion"; Accessible.name: settings.tr("AnimationTitle"); model: [settings.tr(Qt.platform.os === "windows" ? "MotionWindows" : "MotionAutomatic"),settings.tr("MotionAlways"),settings.tr("MotionReduced")]; currentIndex: prefs.draft.motion; onActivated: i=>prefs.write("motion",i) }
                    Toggle { objectName: "settingsWinter"; Layout.fillWidth: true; Layout.topMargin: 8; text: settings.tr("WinterDecorTitle"); checked: prefs.draft.winter; onClicked: prefs.write("winter",checked) }
                    Note { text: settings.tr("WinterDecorSeason"); Layout.topMargin: 2 }
                    Toggle { visible: Qt.platform.os === "windows" || Qt.platform.os === "osx"; Layout.fillWidth: true; Layout.topMargin: 8; text: settings.words("Время сборки поверх Minecraft Java","Modpack playtime over Minecraft Java"); checked: prefs.draft.timer; onClicked: prefs.write("timer",checked) }
                    Note { visible: Qt.platform.os === "windows" || Qt.platform.os === "osx"; Layout.topMargin: 3; text: Qt.platform.os === "osx"
                        ? settings.words("Время сборки видно справа вверху, пока окно Minecraft активно.",
                                         "Modpack time appears in the top-right while Minecraft is active.")
                        : settings.words("Местное время сборки с учётом текущей игры. Видно слева вверху в активном окне или безрамочном режиме.",
                                         "Local modpack time including the current game. Shown at the top left of an active window or in borderless mode.") }
                }
                Box {
                    Heading { text: settings.tr("NotificationSettingsTitle") }
                    Toggle { objectName: "settingsNotifications"; Layout.fillWidth: true; Layout.topMargin: 5; text: settings.tr("MessageNoticeTitle"); checked: prefs.draft.notices; onClicked: prefs.write("notices",checked) }
                    Note {
                        text: Qt.platform.os === "osx"
                            ? settings.words("В фоне Wither показывает системный баннер. Текст сообщения не показывается.",
                                             "In the background, Wither uses a system banner without showing the message text.")
                            : settings.tr("MessageNoticeHint")
                    }
                    Command {
                        visible: Qt.platform.os === "osx"
                        enabled: prefs.draft.notices
                        text: settings.words("Разрешить системные уведомления","Allow system notifications")
                        onClicked: {
                            settings.bridge.requestMacNotifications()
                            macPermissionHint.visible = true
                        }
                    }
                    Note {
                        id: macPermissionHint
                        visible: false
                        text: settings.words("Если запрос не появился, проверь Wither в разделе «Уведомления» системных настроек.",
                                             "If no prompt appears, check Wither in System Settings → Notifications.")
                    }
                    Flow { Layout.fillWidth: true; spacing: 7; visible: Qt.platform.os === "windows" || Qt.platform.os === "osx"
                        Toggle { objectName: "settingsSoundSwitch"; text: settings.tr("MessageSoundTitle"); enabled: prefs.draft.notices; checked: prefs.draft.sound; onClicked: prefs.write("sound",checked) }
                        Command {
                            objectName: "settingsSoundPreview"
                            text: settings.tr("MessageSoundPreview")
                            enabled: !soundPreviewHold.running
                            onClicked: {
                                if (soundPreviewHold.running) return
                                soundResult.text=""
                                if (settings.bridge.playSample()) soundPreviewHold.start()
                                else soundResult.text=settings.words("Не удалось воспроизвести звук. Проверь устройство вывода и громкость.",
                                                                    "Could not play the sound. Check your output device and volume.")
                            }
                        }
                    }
                    Timer { id: soundPreviewHold; interval: 240 } // The original Wither notification WAV is 240 ms.
                    Note { id: soundResult; visible: !!text }
                    Note {
                        visible: Qt.platform.os !== "windows" && Qt.platform.os !== "osx"
                        text: settings.words("Звук уведомлений пока недоступен на этой платформе.",
                                             "Notification sounds aren't available on this platform yet.")
                    }
                    Toggle { Layout.fillWidth: true; Layout.topMargin: 3; text: settings.tr("MessageDndTitle"); checked: prefs.draft.dnd; onClicked: prefs.write("dnd",checked) }
                    Toggle { Layout.fillWidth: true; Layout.topMargin: 3; text: settings.tr("MessageDndInGameTitle"); checked: prefs.draft.dndGame; onClicked: prefs.write("dndGame",checked) }
                    Note { text: settings.tr("MessageDndHint") }
                    Toggle { Layout.fillWidth: true; Layout.topMargin: 5; text: settings.tr("TrayHintTitle"); checked: prefs.draft.tray; onClicked: prefs.write("tray",checked) }
                    Note { text: settings.tr("TrayHintDescription") }
                }
                Box {
                    Heading { text: settings.tr("DiscordPresenceTitle"); Layout.bottomMargin: 3 }
                    Choice { objectName: "settingsDiscord"; Accessible.name: settings.tr("DiscordPresenceTitle"); model: [settings.tr("DiscordPresenceOff"),settings.tr("DiscordPresenceActivity"),settings.tr("DiscordPresencePack")]; currentIndex: prefs.draft.discord; onActivated: i=>prefs.write("discord",i) }
                    Note { text: settings.words("Нужен открытый Discord для ПК. Название сборки видно только в третьем режиме.","Requires the Discord desktop app. The modpack name is only shared in the third mode.") }
                    Toggle { objectName: "settingsDiscordLinks"; Layout.fillWidth: true; Layout.topMargin: 3; text: settings.words("Кнопки приглашений в Discord","Invite buttons in Discord"); enabled: prefs.draft.discord>0; checked: prefs.draft.links; onClicked: prefs.write("links",checked) }
                    Note { text: settings.words("По кнопке друзья смогут найти твой ник Minecraft. Ссылка на выпуск Modrinth видна только в режиме с названием сборки. Личные архивы не публикуются.","Others can look up your Minecraft nickname. The Modrinth release link is only shown in modpack-name mode. Private archives are never published.") }
                }
            }
        }
        Box {
            visible: settings.tab===1
            Heading { text: "Wither" }
            Note { text: settings.versionLabel; Layout.bottomMargin: 12 }
            TextLine { text: settings.tr("LauncherAutoUpdates") }
            Flow { Layout.fillWidth: true; spacing: 8
                Choice { objectName: "settingsLauncherCadence"; width: 175; height: 32; enabled: false; Accessible.name: settings.tr("LauncherAutoUpdates"); model: ["LauncherUpdateOff","LauncherUpdateHourly","LauncherUpdateSixHours","LauncherUpdateDaily"].map(settings.tr); currentIndex: prefs.committed.cadence; onActivated: i=>prefs.setCadence(i) }
                Command {
                    objectName: "settingsCheckLauncherUpdate"; glyph: "TrayDownload"
                    text: settings.tr("CheckLauncherUpdates"); implicitHeight: 32
                    enabled: !!settings.updateCheck && ![2,6,9,13].includes(settings.updateCheck.state)
                    onClicked: settings.updateCheck.check()
                }
                Command {
                    visible: [9,13].includes(settings.updateCheck?.state) && typeof settings.updateCheck?.cancelPreparation === "function"
                    text: settings.words("Отменить подготовку","Cancel preparation")
                    implicitHeight: 32
                    onClicked: settings.updateCheck.cancelPreparation()
                }
            }
            Note {
                objectName: "settingsLauncherUpdateResult"
                textFormat: Text.PlainText
                visible: !!text
                text: {
                    const state=settings.updateCheck?.state
                    if (settings.updateCheck?.opensReleasePage === true) {
                        if (state===2) return settings.words("Проверяем релизы на GitHub…","Checking GitHub releases…")
                        if (state===4) return settings.words("Версия %1 доступна. Зелёная стрелка откроет её страницу на GitHub.","Version %1 is available. The green arrow opens its GitHub release page.").arg(settings.updateCheck.availableVersion)
                        if (state===5) return settings.words("Не удалось найти подходящее обновление на GitHub.","Could not find a matching update on GitHub.")
                    }
                    if (state===1) return settings.words("Обновление из лаунчера недоступно для этой сборки.","In-app updates are not available for this build.")
                    if (state===2) return settings.words("Проверяется наличие новой версии…","Checking for a newer version…")
                    if (state===3) return settings.words("Текущая версия не старее опубликованной.","This build is up to date.")
                    if (state===4 && !settings.updateCheck.stagingSupported) return settings.words(
                        "Эту установку нельзя обновить из Wither. Скачай новый выпуск с официального сайта.",
                        "This installation cannot update itself. Download the new release from the official website.")
                    if (state===4) return settings.words("Версия %1 проверена. Для загрузки нажми зелёную стрелку вверху.","Version %1 is verified. Click the green arrow to download.").arg(settings.updateCheck.availableVersion)
                    if (state===5) return settings.words("Обновление не подтверждено. Ничего не установлено.","The update could not be verified. Nothing was installed.")
                    if (state===6) return settings.words("Проверяется контрольная сумма ZIP…","Checking the ZIP checksum…")
                    if (state===7) return settings.words("Размер и контрольная сумма ZIP совпадают. Ничего не установлено.","The ZIP size and checksum match. Nothing was installed.")
                    if (state===8) return settings.words("Размер или контрольная сумма пакета не совпадает.","The package size or checksum does not match.")
                    if (state===9) return settings.words("Обновление распаковывается в отдельную папку…","Unpacking the update to a separate folder…")
                    if (state===10) return settings.words("Обновление подготовлено во временной папке. Текущий лаунчер не изменён.","The update is ready in a temporary folder. Your launcher has not changed.")
                    if (state===11) return settings.words("Пакет отклонён. Временные файлы удалены.","The package was rejected. Temporary files were cleared.")
                    if (state===13) return settings.words("Скачивается обновление Wither…","Downloading the Wither update…")
                    if (state===14) return settings.words("Загрузка не удалась. Текущий Wither не изменён.","Download failed. Your Wither has not changed.")
                    if (state===12) return settings.words("Распаковка отменена. Текущий лаунчер не изменён.","Unpacking cancelled. Your launcher has not changed.")
                    return ""
                }
            }
            Flow { Layout.fillWidth: true; Layout.topMargin: 12; spacing: 7
                Command { glyph: "Link"; text: settings.tr("L39"); onClicked: info.show("sources",text) }
                Command { glyph: "File"; text: settings.tr("LicensesTitle"); onClicked: info.show("licenses",text) }
                Command {
                    objectName: "settingsOpenManagedUninstaller"
                    visible: !!settings.bridge.managedUninstallAvailable
                    text: settings.words("Удалить лаунчер","Uninstall launcher")
                    style: "danger"
                    onClicked: { settings.uninstallNotice = ""; uninstallConfirm.open() }
                }
            }
            Note { visible: !!settings.uninstallNotice; text: settings.uninstallNotice; textFormat: Text.PlainText }
        }
    }
    WDialog {
        id: uninstallConfirm
        objectName: "settingsUninstallConfirm"
        theme: settings.theme
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(465, parent ? parent.width - 26 : 465)
        closePolicy: Popup.NoAutoClose
        title: settings.words("Удаление Wither","Uninstall Wither")
        contentItem: ColumnLayout {
            spacing: 10
            Note {
                text: settings.words("Если сборка открыта, Wither закроет игру. Сначала сохрани мир. Локальный сервер получит команду остановки. Какие файлы удалять, ты подтвердишь в следующем окне.",
                                     "Save your world first. Wither will close its game and stop its local server. Confirm which files to delete in the next window.")
            }
            Note {
                text: settings.uninstallNotice || settings.bridge.managedUninstallNotice || ""
                textFormat: Text.PlainText
                visible: !!text
            }
            Flow {
                Layout.fillWidth: true
                spacing: 8
                Command {
                    text: settings.words("Отмена","Cancel")
                    enabled: !settings.bridge.managedUninstallBusy
                    onClicked: uninstallConfirm.close()
                }
                Command {
                    style: "danger"
                    text: settings.words("Закрыть игру и продолжить","Close game and continue")
                    enabled: !settings.bridge.managedUninstallBusy
                    onClicked: settings.uninstallNotice = settings.bridge.openManagedUninstaller() ? "" :
                        settings.words("Не удалось запустить удаление Wither.","Could not start the Wither uninstaller.")
                }
            }
        }
    }
    Dialog {
        id: info; objectName: "settingsInfo"; anchors.centerIn: Overlay.overlay
        enter: Transition { enabled: settings.motion; NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 145; easing.type: Easing.OutCubic } }
        property string kind: ""
        property int detail: 0
        property int retention: 0
        property bool crash: true
        function show(k: string,label: string) {
            kind=k; title=label; detail=settings.diagnostics.detail; retention=settings.diagnostics.retention; crash=settings.diagnostics.showCrash; open()
        }
        width: Math.min(info.kind==="journal"?744:580,Overlay.overlay ? Overlay.overlay.width-36 : settings.width-16); modal: true; padding: 19
        background: Rectangle { radius: 15; color: settings.theme[8]; border.color: settings.theme[6] }
        header: Heading { text: info.title; padding: 18 }
        contentItem: ColumnLayout {
            spacing: 7
            Note { visible: info.kind==="sources"; text: settings.words("Java Edition: файлы Minecraft загружаются у Mojang, загрузчики модов — из их официальных каталогов.","Java Edition: Minecraft files come from Mojang; mod loaders use their official repositories.") }
            Note { visible: info.kind==="sources"; text: settings.words("Сборки по ссылке загружаются с Modrinth. ZIP CurseForge проверяется через официальный API; защищённые файлы скачиваются вручную.","Linked modpacks download from Modrinth. CurseForge ZIP files are checked through the official API; restricted downloads are fetched manually.") }
            Note { visible: info.kind==="sources"; text: settings.words("Bedrock: установку и лицензию проверяет Microsoft Store. Horizon — сторонний проект, Wither использует подписанный выпуск.","Bedrock is installed and licensed through Microsoft Store. Horizon is a third-party project; Wither uses a signed release.") }
            Repeater {
                model: info.kind==="sources" ? [["Minecraft · Download","https://www.minecraft.net/en-us/download"],["Minecraft · EULA","https://www.minecraft.net/eula"],["Modrinth","https://modrinth.com/modpacks"],["CurseForge","https://www.curseforge.com/minecraft/modpacks"]].concat(Qt.platform.os === "windows" ? [["Minecraft: Bedrock Edition · Microsoft Store","https://www.xbox.com/games/store/minecraft-for-windows/9NBLGGH2JHXJ"],["Horizon · Releases","https://playhorizon.dev/releases"]] : []) : info.kind==="licenses" ? [["Qt / Qt Quick","https://www.qt.io/licensing"],["Inter · SIL Open Font License","https://rsms.me/inter/#license"]] : []
                delegate: Command { required property var modelData; glyph: "Link"; text: modelData[0]; onClicked: Qt.openUrlExternally(modelData[1]) }
            }
            ColumnLayout {
                visible: info.kind==="journal"; Layout.fillWidth: true; spacing: 8
                Note { text: "Клиент, сервер и лаунчер ведут отдельные журналы. Текущий журнал игры доступен в папке её сборки." }
                Note { text: "Папка журналов Wither" }
                RowLayout { Layout.fillWidth: true
                    TextField { Layout.fillWidth: true; readOnly: true; text: settings.bridge.logsPath; color: settings.theme[14]; Accessible.name: "Папка журналов"; background: Rectangle { radius: 8; color: settings.theme[4]; border.color: settings.theme[5] } }
                    Command { glyph: "Folder"; Accessible.name: "Открыть папку журналов"; onClicked: settings.bridge.openLogs()
                        WitherHint { visible: parent.hovered; text: "Открыть папку журналов" } }
                }
                RowLayout {
                    Layout.fillWidth: true; spacing: 10
                    ColumnLayout { Layout.fillWidth: true
                        Note { text: "Подробность" }
                        Choice { objectName: "settingsJournalDetail"; Accessible.name: "Подробность журналов"; model: ["Предупреждения и ошибки","Обычная","С отладочными строками"]; currentIndex: info.detail; onActivated: i=>info.detail=i }
                    }
                    ColumnLayout { Layout.fillWidth: true
                        Note { text: "Хранить архивы" }
                        Choice { objectName: "settingsJournalRetention"; Accessible.name: "Срок хранения архивов журналов"; model: ["Без ограничения срока","7 дней","14 дней","30 дней"]; currentIndex: info.retention; onActivated: i=>info.retention=i }
                    }
                }
                Rectangle { Layout.fillWidth: true; implicitHeight: rotation.implicitHeight+16; radius: 9; color: settings.theme[11]
                    Note { id: rotation; anchors.fill: parent; anchors.margins: 8; text: "При достижении 16 МБ Wither переносит журнал в архив. При новом запуске клиента сохраняется предыдущий журнал. " + (info.retention>0 ? "После сохранения Wither удаляет только свои архивы старше выбранного срока." : "Архивы сохраняются бессрочно.") }
                }
                Rectangle { Layout.fillWidth: true; implicitHeight: crashRow.implicitHeight+16; radius: 9; color: settings.theme[3]; border.color: settings.theme[5]
                    RowLayout { id: crashRow; anchors.fill: parent; anchors.margins: 8
                        ColumnLayout { Layout.fillWidth: true
                            TextLine { text: "Открывать окно при вылете" }
                            Note { text: "Штатный выход из Minecraft не считается ошибкой." }
                        }
                        Toggle { Accessible.name: "Показывать сообщение при неожиданном выходе Java-клиента"; checked: info.crash; onClicked: info.crash=checked }
                    }
                }
                Note { text: "Отчёт копируется или сохраняется только по вашему действию." }
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Command { visible: info.kind==="journal"; objectName: "settingsJournalSave"; text: settings.tr("SaveTitle"); onClicked: { settings.diagnostics.detail=info.detail; settings.diagnostics.retention=info.retention; settings.diagnostics.showCrash=info.crash; info.close() } }
                Command { text: info.kind==="journal" ? "Отмена" : settings.words("Закрыть","Close"); onClicked: info.close() }
            }
        }
    }
}
