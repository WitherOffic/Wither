import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ScrollView {
    id: view
    required property var libraryModel
    required property var friendsState
    required property var diagnosticsState
    required property var journalReport
    required property var progressState
    required property var accountState
    required property var skinRenderer
    required property var theme
    required property var serverConsoleModel
    required property var serverPlayersModel
    required property var serverFixture
    property var vanillaServerControl: null
    property var vanillaClientControl: null
    property string runningClientPack: ""
    property string selectedClientPack: ""
    property var launcherUpdateSource: settingsBridge.launcherUpdates
    required property var launcherSettingsState
    required property var settingsBridge
    property string launcherVersion: ""
    property bool motion: true
    property bool winterDecoration: false
    property bool serverEnglish: false
    signal requestServerPower()
    signal requestCover()
    required property var themeNames
    required property int currentTheme
    signal selectTheme(int index)
    property string pageKey: "friends"
    property int tab: 0
    property string query: ""
    property var screenshotGallery: null
    property bool screenshotShareAvailable: false
    signal screenshotShare(string id,string name)
    property string backgroundOverride: ""
    property url ownFace: ""
    property var ownOutfit: ({})
    property var ownOverview: ({})
    property string frameOverride: ""
    property string friendsZipNotice: ""
    signal action(string title, string kind)
    // WPF keeps each page's vertical position for the session, not a shared offset.
    property var offsets: ({})
    property string laidOutPage: ""
    property int scrollRequest: 0
    function rememberScroll() {
        if (laidOutPage === pageKey && visible && scroll && pageKey !== "servers")
            offsets[pageKey] = Math.max(0, scroll.contentY - scroll.originY)
    }
    function restoreScroll() {
        const requestedPage = pageKey
        const ticket = ++scrollRequest
        laidOutPage = ""
        if (!scroll || !visible) return
        scroll.cancelFlick()
        Qt.callLater(() => {
            if (ticket !== scrollRequest || pageKey !== requestedPage || !visible || !scroll) return
            ensurePolished()
            const extent = Math.max(0, scroll.contentHeight - scroll.height)
            scroll.contentY = scroll.originY + Math.min(extent, requestedPage === "servers" ? 0 : (offsets[requestedPage] || 0))
            laidOutPage = requestedPage
        })
    }
    Connections {
        target: view.scroll
        function onContentYChanged() { view.rememberScroll() }
    }
    onPageKeyChanged: {
        laidOutPage = ""
        tab = 0
        query = ""
        restoreScroll()
    }
    onVisibleChanged: {
        if (visible && laidOutPage !== pageKey) restoreScroll()
        else if (!visible) { scrollRequest++; laidOutPage = "" }
    }
    readonly property Flickable scroll: contentItem
    readonly property var pages: ({
        friends: ["Центр друзей", "Друзья, сообщения и приглашения", []],
        journals: ["Журнал", "История запуска и события лаунчера", []],
        screenshots: ["Скриншоты", "Снимки из игры", []],
        profile: ["Мой профиль", "Аккаунты, внешний вид и статистика", []],
        settings: ["Настройки", "", []],
        achievements: ["Достижения", "Только прогресс, подтверждённый сервисом Wither.", []],
        servers: ["Серверы", "Управление экземплярами Minecraft", ["Обзор", "Консоль", "Моды и плагины", "Запуск", "Мир", "Игроки", "Файлы", "Резервные копии", "Планировщик", "Журналы", "Настройки"]]
    })
    readonly property var definition: pages[pageKey]
    clip: true
    contentWidth: availableWidth
    readonly property real serverMargin: (Window.window?.width || 1280) <= 870 ? 13 : (Window.window?.width || 1280) <= 1100 ? 19 : 26
    Layout.fillWidth: true
    Layout.fillHeight: true

    ColumnLayout {
        readonly property real gutter: view.pageKey === "friends" && view.serverMargin === 26 ? 20 : view.serverMargin
        readonly property real scrollReserve: ["profile","achievements","friends"].includes(view.pageKey) ||
            (view.pageKey === "journals" && implicitHeight + y + 20 > view.availableHeight) ||
            (view.pageKey === "settings" && view.tab===0) ? 12 : 0
        width: Math.max(0,Math.min(view.pageKey === "profile" ? 1600 : view.pageKey === "settings" ? 1120 : view.availableWidth,view.availableWidth - 2*gutter - scrollReserve))
        x: (view.pageKey === "settings" && width === 1120 || view.pageKey === "profile" && width === 1600) ? (view.availableWidth-width)/2 : gutter
        y: view.pageKey === "servers" ? view.serverMargin <= 13 ? 12 : view.serverMargin <= 19 ? 19 : 22 : gutter === 19 ? 20 : gutter === 26 ? 23 : 14
        spacing: view.pageKey === "profile" ? 0 : view.pageKey === "achievements" ? 8 : 13
        Label { visible: !["friends","servers","profile","journals","screenshots","settings"].includes(view.pageKey); text: "WITHER"; color: view.theme[16]; font.bold: true; font.letterSpacing: 1.4; font.pixelSize: 10 }
        RowLayout {
            id: achievementsHeading
            transform: HeadingShift { watched: achievementsHeading }
            visible: !["friends","servers","profile","journals","screenshots","settings"].includes(view.pageKey)
            Layout.fillWidth: true
            Label { objectName: view.pageKey === "achievements" ? "AchievementsTitle" : ""; text: view.pageKey === "achievements" && view.launcherSettingsState.committed.language === 1 ? "Achievements" : view.definition[0]; color: view.theme[14]; font.pixelSize: 34; font.letterSpacing: -1.95; font.weight: Font.Bold; Layout.fillWidth: true; elide: Text.ElideRight }
            WButton {
                visible: ["friends","profile","servers"].includes(view.pageKey)
                theme: view.theme
                text: view.pageKey === "friends" ? "Добавить друга" : view.pageKey === "profile" ? "Мастерская профиля" : "Добавить сервер"
                highlightedAction: true
                onClicked: view.action(text, view.pageKey === "profile" ? "workshop" : view.pageKey)
            }
        }
        Label { visible: !["friends","servers","profile","journals","screenshots","settings"].includes(view.pageKey); text: view.pageKey === "achievements" && view.launcherSettingsState.committed.language === 1 ? "Only progress verified by Wither is shown." : view.definition[1]; font.pixelSize: 12; color: view.theme[15]; Layout.fillWidth: true; wrapMode: Text.WordWrap }
        Flow {
            Layout.fillWidth: true
            visible: view.pageKey !== "servers" && view.definition[2].length > 0
            spacing: 6
            Repeater {
                model: view.definition[2]
                delegate: WButton {
                    required property int index
                    required property string modelData
                    theme: view.theme
                    text: modelData
                    selected: view.tab === index
                    onClicked: view.tab = index
                }
            }
        }
        Loader {
            id: section
            objectName: "previewSection"
            Layout.fillWidth: true
            active: view.visible
            sourceComponent: view.pageKey === "friends" ? social :
                             view.pageKey === "profile" ? profile :
                             view.pageKey === "achievements" ? progress :
                             view.pageKey === "servers" ? servers :
                             view.pageKey === "settings" ? settings : view.pageKey === "journals" ? journal : screenshots
        }
        Item { Layout.preferredHeight: 20 }
    }

    component Panel: Rectangle {
        id: panel
        default property alias body: items.data
        Layout.fillWidth: true
        implicitHeight: items.implicitHeight + 28
        color: view.theme[3]
        border.color: view.theme[5]
        radius: 13
        ColumnLayout { id: items; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 14; spacing: 8 }
    }
    component H: Label { color: view.theme[14]; font.weight: Font.DemiBold; font.pixelSize: 16; Layout.fillWidth: true; wrapMode: Text.WordWrap }
    component Note: Label { color: view.theme[15]; Layout.fillWidth: true; wrapMode: Text.WordWrap }

    Component {
        id: social
        FriendsCenter {
            theme: view.theme
            libraryModel: view.libraryModel
            social: view.friendsState
            profile: view.accountState
            ownFace: view.ownFace
            rosterViewport: view.scroll
            tab: view.tab
            artwork: view.backgroundOverride
            ownFrame: view.frameOverride; ownRank: view.progressState.rank
            runningClientPack: view.runningClientPack
            selectedClientPack: view.selectedClientPack
            localZipNotice: view.friendsZipNotice
            onExportLocalZip: view.action("", "friendsExportZip")
            onImportLocalZip: view.action("", "friendsImportZip")
            onNavigate: index => view.tab = index
            onPublicProfile: (nick, playerId) => view.friendsState.fixtureMode ? view.action(nick,"public") : view.action(playerId,"publicFriend")
            onPublicNickname: nick => view.action(nick,"publicNickname")
            onRequestProfile: requestId => view.action(requestId,"requestProfile")
        }
    }

    Component {
        id: profile
        OwnProfile {
            theme: view.theme
            artwork: view.backgroundOverride
            winter: view.winterDecoration
            portraitFrame: view.frameOverride
            worn: view.ownOutfit
            overview: view.ownOverview
            modelState: view.accountState
            renderer: view.skinRenderer
            progress: view.progressState
            english: view.launcherSettingsState.committed.language === 1
            libraryModel: view.libraryModel
            onAction: (title, kind) => view.action(title,kind)
        }
    }

    Component {
        id: progress
        ProgressPage {
            theme: view.theme
            progress: view.progressState
            english: view.launcherSettingsState.committed.language === 1
        }
    }

    Component {
        id: settings

        LauncherSettings {
            theme: view.theme; prefs: view.launcherSettingsState; bridge: view.settingsBridge; diagnostics: view.diagnosticsState; updateCheck: view.launcherUpdateSource
            themeNames: view.themeNames; versionLabel: view.launcherVersion; motion: view.motion; tab: view.tab
            onSectionChanged: section => { view.tab=section; view.scroll.contentY=0 }
            onCommand: (title,kind) => view.action(title,kind)
        }
    }
    Component {
        id: servers
        ServerPreview {
            objectName: "serverPreview"
            english: view.serverEnglish
            consoleModel: view.serverConsoleModel
            playersModel: view.serverPlayersModel
            fixture: view.serverFixture
            vanillaControl: view.vanillaServerControl
            joinController: view.vanillaClientControl
            onRequestPower: view.requestServerPower()
            onRequestCover: view.requestCover()
            onRequestGuide: view.action("Обучение", "tour")
            themeNames: view.themeNames
            currentTheme: view.currentTheme
            viewportHeight: view.availableHeight
            winter: view.winterDecoration
            preferences: view.launcherSettingsState
            settingsBridge: view.settingsBridge
            launcherVersion: view.launcherVersion
            onSelectTheme: index => view.selectTheme(index)
            theme: view.theme
            tab: view.tab
            onOpenTab: function(index) { view.tab = index }
        }
    }
    Component {
        id: journal
        JournalPage { theme: view.theme; stateModel: view.diagnosticsState; report: view.journalReport }
    }
    Component {
        id: screenshots
        ScreenshotsPage {
            theme: view.theme; stateModel: view.diagnosticsState; friends: view.friendsState; signedIn: view.accountState.online
            galleryModel: view.screenshotGallery
            liveShareAvailable: view.screenshotShareAvailable
            onLiveShareRequested: id => {
                const entry=shotRows.find(row=>row.id===id)
                if (entry) view.screenshotShare(id,entry.filename)
            }
        }
    }
}
