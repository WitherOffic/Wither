import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQml.Models
import QtQuick.Dialogs
import "LibraryArtwork.js" as Wpf

ApplicationWindow {
    id: root
    width: 1280
    height: 790
    minimumWidth: Math.min(800, Screen.desktopAvailableWidth)
    minimumHeight: Math.min(530, Screen.desktopAvailableHeight)
    property var trayBridge: null
    property var launcherUpdateOfferSource: settingsBridge?.launcherUpdates || null
    onTrayBridgeChanged: trayBridge?.setLanguage(launcherPrefs.committed.language===1)
    Connections {
        target: launcherPrefs
        function onCommittedChanged() { root.trayBridge?.setLanguage(launcherPrefs.committed.language===1) }
    }
    property bool trayFinishingWork: false
    property bool trayExitAfterSettings: false
    property bool trayExitAfterSettingsApproved: false
    property bool trayHideAfterSettingsApproved: false
    property bool useNativeChrome: false
    property bool nativeChromeReady: false
    visible: !useNativeChrome || nativeChromeReady
    title: "Wither"
    color: theme[0]
    palette.light: theme[12]
    palette.midlight: theme[13]
    palette.highlight: theme[16]
    palette.highlightedText: theme[17]
    font: Qt.application.font
    required property var skinRenderer
    required property var localProfileStore
    property bool profileFixtureMode: true
    property var minecraftAuth: null
    ProfileState {
        id: accountState; fixtureMode: root.profileFixtureMode; storage: root.localProfileStore; auth: root.minecraftAuth
        onOfflineChanged: root.vanillaClientControl?.selectOfflineMode(offline)
    }
    property var witherTime: null
    property var playtimeOverlay: null
    Binding {
        target: root.playtimeOverlay || null
        property: "enabled"
        value: launcherPrefs.committed.timer === true
        when: !!root.playtimeOverlay
    }
    property var screenshotGallery: null
    Connections {
        target: root.witherTime || null
        function onGameInviteOpenPack(pack) { if (accountState.online) root.showPreview(pack,"profile-pack") }
        function onFriendsChanged() { root.finishNotificationChat() }
        function onChatAccountCleared() {
            root.notificationPeer = ""
            root.notificationJump++
            notificationMenu.close()
        }
    }
    Connections {
        target: accountState
        function onOnlineChanged() { if (root.witherTime) root.witherTime.setActive(accountState.online) }
        function onOfflineChanged() { if(root.settingsReady) root.refreshDiscordSettings() }
    }
    ProgressState { id: progressState; account: accountState; witherTime: root.witherTime }
    DiagnosticsState { id: diagnosticsState }
    required property var journalReport
    FriendsState { id: socialState; fixtureMode: root.profileFixtureMode; service: root.witherTime }
    readonly property bool watchFriendsPage: currentPage === "friends"
    onWatchFriendsPageChanged: { if (witherTime) witherTime.watchFriends(watchFriendsPage) }
    readonly property alias profileAccountState: accountState
    Timer { running: root.profileFixtureMode && root.previewAutoTick && accountState.busy && accountState.pending !== ""; interval: 600; onTriggered: accountState.finishAccount() }
    required property var libraryModel
    property bool mrpackDownloadAvailable: false
    property var vanillaServerControl: null
    property var vanillaClientControl: null
    required property var serverConsoleModel
    required property var serverPlayersModel
    property int currentTheme: 0
    property bool guideSeen: false
    property bool showFirstGuide: false
    required property var settingsBridge
    required property var footerApiProvider
    property var seasonalThemeProvider: null
    property var serverCreationVersions: null
    property var gameCreationVersions: null
    property var settingsInitial: ({})
    property bool settingsReady: false
    property var discordBridge: null
    function refreshDiscordSettings() {
        if (discordBridge)
            discordBridge.configure(launcherPrefs.committed.discord,launcherPrefs.committed.links,
                                    launcherPrefs.committed.language===1,accountState.offline)
    }
    LauncherSettingsState {
        id: launcherPrefs; bridge: root.settingsBridge; initial: root.settingsInitial; limit: root.settingsBridge.memoryLimit
        seasonInfo: ({available:!!root.seasonalThemeProvider?.available,
                      id:root.seasonalThemeProvider?.seasonId || "",
                      key:root.seasonalThemeProvider?.seasonKey || "",
                      endsUtcMs:root.seasonalThemeProvider?.endsUtcMs || 0})
        onCommittedChanged: {
            if (!root.settingsReady) return
            root.currentTheme=committed.theme
            root.libraryModel.configurePackAutomation(committed.prepare,committed.updates)
            root.refreshDiscordSettings()
        }
    }
    property bool guideMotion: launcherPrefs.committed.motion===1 || (launcherPrefs.committed.motion===0 && settingsBridge.systemMotion)
    readonly property bool interfaceMotion: guideMotion && visible && visibility !== Window.Minimized
    readonly property bool navigationMotion: interfaceMotion && !guide.active && !guideWelcome.visible
    readonly property var ownVerifiedSkin: accountState.online ?
        (root.profileFixtureMode && !accountState.onlineSkin.face ? root.skinRenderer.fixture(false) : accountState.onlineSkin) :
        accountState.offline ? accountState.localSkin : ({})
    readonly property var ownEquippedVisuals: accountState.online ? (witherTime?.ownOutfit || ({})) : ({})
    readonly property bool ownFounderFrame: ownEquippedVisuals["1"] === "founder-frame"
    readonly property bool ownFounderSeal: progressState.rank?.badge === "creator" || ownFounderFrame || ownEquippedVisuals["5"] === "nick-founder"
    property int navigationEpoch: 0
    readonly property var ownOverview: accountState.online ? (witherTime?.ownOverview || ({})) : ({})
    readonly property bool watchOwnProfile: accountState.online && visible && visibility !== Window.Minimized && currentPage === "profile"
    onWatchOwnProfileChanged: root.witherTime?.watchOwnOverview(watchOwnProfile)
    function miniDuration(value: real): string {
        const seconds = Math.max(0, Math.floor(value || 0))
        const minutes = Math.floor(seconds/60)
        return seconds >= 3600 ? Math.floor(minutes/60) + " ч " + minutes%60 + " мин"
                               : minutes || !seconds ? minutes + " мин" : seconds + " сек"
    }
    property string rememberedGamePage: "library"
    property string rememberedServerPage: "server-catalogue"
    property int rememberedServerTab: 0
    property real rememberedLibraryOffset: -1
    property bool rememberedLibraryEnd: false
    function isServerPage(key: string): bool { return key === "servers" || key === "server-catalogue" }
    function switchWorkspace(toServer: bool) {
        if (toServer === serverArea) {
            if (workspaceMotion.pending) workspaceMotion.settle()
            return
        }
        const direction = toServer ? -1 : 1
        // Repeated clicks for the same destination must not restart snapshot
        // capture or extend its deadline. Clicking the active tab still cancels.
        if (workspaceMotion.pending && workspaceMotion.direction === direction) return
        const origin = currentPage
        const tab = rememberedServerTab
        const target = toServer ? rememberedServerPage : rememberedGamePage
        const enter = () => {
            if (currentPage !== origin) return false
            if (toServer && origin === "library") {
                rememberedLibraryOffset = Math.max(0, gameLibrary.contentY - gameLibrary.originY)
                rememberedLibraryEnd = rememberedLibraryOffset > 0 && gameLibrary.atYEnd
                gameLibrary.cancelFlick()
            }
            if (!toServer && origin === "servers") rememberedServerTab = otherPage.tab
            navigate(target, () => {
                if (toServer && target === "servers") otherPage.tab = tab
                if (!toServer && target === "library" && rememberedLibraryOffset >= 0) {
                    const offset = rememberedLibraryOffset
                    rememberedLibraryOffset = -1
                    gameLibrary.forceLayout()
                    if (rememberedLibraryEnd) gameLibrary.positionViewAtEnd()
                    else if (offset <= 1) gameLibrary.positionViewAtBeginning()
                    else {
                        gameLibrary.contentY = gameLibrary.originY + offset
                        gameLibrary.returnToBounds()
                    }
                }
            })
            return currentPage === target
        }
        // Dirty settings still get the normal confirmation, not a delayed route.
        if (origin === "settings" && launcherPrefs.dirty) { workspaceMotion.settle(); enter(); return }
        workspaceMotion.play(direction, toServer ? serverModeButton : gameModeButton, enter)
    }
    property int winterMonth: new Date().getMonth()
    property bool winter: launcherPrefs.committed.winter && (winterMonth === 11 || winterMonth < 2)
    property var windowsEditionStatus: null
    property string visualVersion: ""
    readonly property bool footerEnglish: launcherPrefs.committed.language === 1
    readonly property string currentGameNotice: {
        const original = vanillaClientControl?.notice || ""
        return footerEnglish ? (vanillaClientControl?.noticeForLanguage?.(true) || original) : original
    }
    readonly property int serverInstalls: vanillaServerControl?.preparing ? 1 : 0
    readonly property int clientInstalls: libraryModel.runningJobs + (vanillaClientControl?.preparing ? 1 : 0)
    property int activeInstallCount: 0
    ListModel { id: installationRows; objectName: "installationProgressRows" }
    function refreshInstallationRows(eager: bool) {
        const all = libraryModel.installationOperations(root.footerEnglish)
        const horizon = windowsEditionStatus?.installationOperation?.()
        if (horizon?.key) all.push(horizon)
        const game = vanillaClientControl?.installationOperation(root.footerEnglish)
        if (game?.key) all.push(game)
        const servers = vanillaServerControl?.installationOperations() ?? []
        for (const server of servers) all.push(server)
        const update = launcherUpdateOfferSource?.installationOperation?.()
        if (update?.key) all.push(update)
        const activeOperations = all.filter(item => item.active)
        activeInstallCount = activeOperations.length
        const progressKey = JSON.stringify(activeOperations.map(item => [item.key, item.title, item.phase, item.fraction]))
        if (globalLoading.operationsKey !== progressKey) {
            globalLoading.operationsKey = progressKey
            globalLoading.operations = activeOperations
        }
        if (!eager && !installationPane.visible) return
        for (let i=0; i<all.length; i++) {
            const row = all[i]
            let previous = -1
            for (let j=i; j<installationRows.count; j++)
                if (installationRows.get(j).key === row.key) { previous = j; break }
            if (previous < 0) installationRows.insert(i,row)
            else {
                if (previous !== i) installationRows.move(previous,i,1)
                const current = installationRows.get(i)
                if (current.title !== row.title || current.phase !== row.phase ||
                    current.fraction !== row.fraction || current.active !== row.active)
                    installationRows.set(i,row)
            }
        }
        if (installationRows.count > all.length)
            installationRows.remove(all.length, installationRows.count - all.length)
    }
    Timer {
        interval: 300; repeat: true; running: root.visible
        onTriggered: root.refreshInstallationRows(false)
    }
    InstallationProgress {
        id: installationPane
        launcher: root.contentItem
        anchorButton: installs
        theme: root.theme
        motion: root.interfaceMotion
        english: root.footerEnglish
        rows: installationRows
        onAboutToShow: root.refreshInstallationRows(true)
        onOpened: root.refreshInstallationRows(true)
    }
    function decimalSize(bytes: real): string {
        if (bytes < 0) return "—"
        const units = ["B","KB","MB","GB","TB","PB","EB"]
        let amount=bytes, unit=0
        while (unit < units.length-1 && amount >= 1000) { amount /= 1000; unit++ }
        if (unit && unit < units.length-1 && Math.round(amount*100) >= 100000) { amount /= 1000; unit++ }
        const formatted=String(Number(amount.toFixed(unit ? 2 : 0)))
        return (footerEnglish ? formatted : formatted.replace(".",",")) + " " + units[unit]
    }
    property string diskLabel: (footerEnglish ? "Free " : "Свободно ") + decimalSize(settingsBridge.diskAvailable)
    Timer { interval: 5000; repeat: true; running: root.visible && root.visibility !== Window.Minimized; triggeredOnStart: true; onTriggered: root.settingsBridge.refreshDisk() }
    Timer {
        interval: 20000; repeat: true
        running: root.visible && root.visibility !== Window.Minimized && !!root.footerApiProvider?.monitoring
        onRunningChanged: root.footerApiProvider?.setActive(running)
        onTriggered: root.footerApiProvider?.refresh()
    }
    flags: Qt.Window | (Qt.platform.os === "windows" ? Qt.FramelessWindowHint : 0)
    function toggleMaximized() { if (visibility === Window.Maximized) showNormal(); else showMaximized() }
    property var guideReturn: null
    property int guideRestoreEpoch: 0
    Component.onCompleted: {
        settingsReady=true
        root.libraryModel.configurePackAutomation(launcherPrefs.committed.prepare,launcherPrefs.committed.updates)
        root.refreshDiscordSettings()
        if (launcherPrefs.committed.theme) currentTheme=launcherPrefs.committed.theme
        if (showFirstGuide && !guideSeen) Qt.callLater(openGuide)
    }
    function openGuide() {
        if (guideWelcome.visible || guide.active) return
        guideWelcome.complete = false
        guideWelcome.game = !serverArea
        ++guideRestoreEpoch
        guideReturn = { page: currentPage, tab: otherPage.tab, edition: gameLibrary.edition,
            gameOffset: currentPage === "library" ? gameLibrary.guideScrollOffset() : 0,
            otherY: otherPage.scroll.contentY, serverY: entryPage.contentItem.contentY,
            query: otherPage.query, focus: activeFocusItem }
        guideWelcome.open()
    }
    function enterGuide(asGame: bool) {
        guideSeen = true
        guideWelcome.close()
        guide.begin(asGame)
    }
    function restoreGuide() {
        const previous = guideReturn
        if (!previous) return
        currentPage = previous.page
        otherPage.tab = previous.tab
        otherPage.query = previous.query
        gameLibrary.edition = previous.edition
        const revision = ++guideRestoreEpoch
        Qt.callLater(() => {
            if (revision !== guideRestoreEpoch || guide.active || currentPage !== previous.page) return
            if (previous.page === "library") gameLibrary.restoreGuideScroll(previous.gameOffset)
            else if (previous.page === "server-catalogue") entryPage.contentItem.contentY = previous.serverY
            else otherPage.scroll.contentY = previous.otherY
            if (!guideWelcome.visible) {
                if (previous.focus && previous.focus.visible && previous.focus.enabled) previous.focus.forceActiveFocus()
                else gameModeButton.forceActiveFocus()
            }
        })
    }
    function finishGuide(asGame: bool) {
        const revision = ++guideRestoreEpoch
        const destination = asGame ? "library" : "server-catalogue"
        currentPage = destination
        gameLibrary.edition = 0
        guideReturn = null
        Qt.callLater(() => {
            if (revision !== guideRestoreEpoch || guide.active || currentPage !== destination) return
            if (asGame) gameLibrary.restoreGuideScroll(0)
            else entryPage.contentItem.contentY = 0
        })
    }
    GuideWelcome {
        id: guideWelcome
        theme: root.theme
        motion: root.interfaceMotion
        onChoice: asGame => {
            if (!complete || asGame !== game) root.enterGuide(asGame)
            else {
                close()
                root.finishGuide(asGame)
            }
        }
        onDismissed: {
            root.guideSeen = true
            close()
            root.restoreGuide()
            root.guideReturn = null
        }
    }
    GuideOverlay {
        id: guide
        anchors.fill: parent
        theme: root.theme
        surface: root.contentItem
        motion: root.interfaceMotion
        emptyServers: !entryPage.hasProfiles
        friendTargetsAvailable: !root.profileFixtureMode && accountState.online && socialState.friends.length > 0
        onEnsureWorkspaceLayout: {
            workspaceRail.ensurePolished()
            workspaceColumn.ensurePolished()
            workspaceStack.ensurePolished()
        }
        onNavigate: (key, tab) => {
            root.currentPage = key
            if (key === "library") {
                gameLibrary.edition = 0
                gameLibrary.restoreGuideScroll(0)
            } else if (key === "server-catalogue") entryPage.contentItem.contentY = 0
            else {
                otherPage.tab = tab
                otherPage.scroll.contentY = 0
            }
        }
        onEnded: completed => {
            active = false
            root.restoreGuide()
            if (completed) {
                guideWelcome.game = game
                guideWelcome.complete = true
                guideWelcome.open()
            } else root.guideReturn = null
        }
    }
    property string currentPage: "library"
    property string lastPage: "library"
    property string nextSettingsPage: ""
    property var afterNavigation: null
    function navigate(page: string, action: var) {
        if(currentPage === "settings" && page !== "settings" && launcherPrefs.dirty && !bypassSettingsLeave && !guide.active && !guideWelcome.visible) {
            nextSettingsPage=page
            afterNavigation=action || null
            leaveSettings.open()
            return
        }
        currentPage=page
        if(action) action()
    }
    // Repeated launches stay in the same window and extend one quiet notice.
    function showExistingLauncherNotice() { existingLauncherNotice.visible = true; existingLauncherDismiss.restart() }
    Timer {
        id: existingLauncherDismiss
        interval: 3200
        onTriggered: existingLauncherNotice.visible = false
    }
    Rectangle {
        id: existingLauncherNotice
        objectName: "existingLauncherNotice"
        parent: Overlay.overlay
        visible: false
        z: 100
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: 54
        anchors.rightMargin: 20
        width: Math.min(parent.width - 40, existingLauncherText.implicitWidth + 28)
        height: Math.max(36, existingLauncherText.implicitHeight + 14)
        radius: 9
        color: root.theme[11]
        border.color: root.theme[6]
        Accessible.role: Accessible.StaticText
        Accessible.name: existingLauncherText.text
        Label {
            id: existingLauncherText
            anchors.centerIn: parent
            width: parent.width - 22
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: root.footerEnglish ? "Wither is already running" : "Wither уже запущен"
            color: root.theme[14]
            font.pixelSize: 13
        }
    }
    MessageNotice {
        id: messageNotice
        ownerWindow: root
        service: root.witherTime
        prefs: launcherPrefs.committed
        signedIn: accountState.online
        gameRunning: !!root.vanillaClientControl?.runningId
        motion: root.guideMotion
        onOpenInbox: peer => {
            if (!accountState.online) return
            if (root.trayBridge) root.trayBridge.restore()
            else {
                if (!root.visible || root.visibility===Window.Minimized) root.showNormal()
                root.requestActivate()
            }
            if (guide.active || guideWelcome.visible || leaveSettings.visible) return
            if (peer) root.openNotificationChat(peer,false)
            else root.navigate("friends")
        }
    }
    function openLauncherUpdate() {
        const source=launcherUpdateOfferSource
        if (!source?.hasVerifiedOffer || !(source.stagingSupported || source.opensReleasePage === true) || guide.active || guideWelcome.visible ||
            leaveSettings.visible || discordReview.visible || profileDialog.visible || packEntry.visible ||
            root.trayBridge?.hasDialog() || [2,6,9,10,13].includes(source.state)) return
        source.beginOnlineUpdate(source.offerRevision)
    }
    function receiveDiscordLink(kind: string, value: string, release: string, digest: string): bool {
        if (guide.active || guideWelcome.visible || leaveSettings.visible || discordReview.visible ||
            profileDialog.visible || packEntry.visible || trayBridge?.hasDialog()) return false
        if (kind!=="friend" && kind!=="pack") return false
        if (kind==="pack" && (libraryModel.readOnly || !packEntry.liveCatalog)) return false
        discordReview.kind=kind
        discordReview.subject=value
        discordReview.version=release
        discordReview.digest=digest
        discordReview.note=""
        discordReview.open()
        return true
    }
    function confirmDiscordFriend(nickname: string) {
        if (!accountState.online || !root.witherTime) { root.navigate("profile"); return }
        root.navigate("friends", () => {
            if (root.currentPage!=="friends" || !accountState.online ||
                !root.witherTime.openDiscordNickname(nickname)) return
            profileDialog.mode="public"; profileDialog.livePublic=true
            profileDialog.resetControls(); profileDialog.open()
        })
    }
    WDialog {
        id: discordReview
        objectName: "discordReview"
        theme: root.theme
        property string kind: ""
        property string subject: ""
        property string version: ""
        property string digest: ""
        property string note: ""
        property var continuation: null
        readonly property bool friendLink: kind==="friend"
        title: friendLink ? "Профиль из Discord" : "Сборка из Discord"
        emblem: friendLink ? "Players" : "TrayDownload"
        onClosed: {
            const next=continuation
            continuation=null
            kind=""; subject=""; version=""; digest=""; note=""
            if(next) Qt.callLater(next)
        }
        contentItem: ColumnLayout {
            spacing: 9
            Label {
                Layout.fillWidth: true; color: root.theme[14]; wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: discordReview.friendLink ?
                    (accountState.online ? "Посмотреть публичный профиль "+discordReview.subject+"? Заявка в друзья не отправится." :
                        (accountState.busy ? "Восстанавливаем вход в Microsoft…" : "Войди через Microsoft и открой приглашение для "+discordReview.subject+" ещё раз.")) :
                    "Будет проверен только опубликованный выпуск Modrinth "+discordReview.version+". Личные файлы, миры и настройки игрока не передаются."
            }
            Label {
                Layout.fillWidth: true; visible: !discordReview.friendLink; color: root.theme[15]
                wrapMode: Text.Wrap; text: "На этом шаге файлы не скачиваются. Для установки нужно отдельно подтвердить, что ты доверяешь сборке."
            }
            Label { objectName:"discordReviewNotice"; Layout.fillWidth:true; visible:!!text; wrapMode:Text.Wrap; color:root.theme[15]; text:discordReview.note }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                WButton { objectName:"discordReviewCancel"; theme:root.theme; text:"Отмена"; onClicked:discordReview.reject() }
                WButton {
                    objectName:"discordReviewContinue"; theme:root.theme; highlightedAction:true
                    enabled: !discordReview.friendLink || !accountState.busy
                    text: !discordReview.friendLink ? "Проверить выпуск" : accountState.online ? "Открыть профиль" : "К профилю"
                    onClicked: {
                        const friendLink=discordReview.friendLink
                        const subject=discordReview.subject
                        const version=discordReview.version
                        const digest=discordReview.digest
                        if(friendLink && accountState.online && accountState.nickname.toLowerCase()===subject.toLowerCase()) {
                            discordReview.note="Это твой профиль Wither."; return
                        }
                        discordReview.continuation=() => {
                            if (friendLink) root.confirmDiscordFriend(subject)
                            else root.navigate("library", () => packEntry.openDiscordRelease(subject,version,digest))
                        }
                        discordReview.close()
                    }
                }
            }
        }
    }
    property string notificationPeer: ""
    property int notificationJump: 0
    readonly property var noticeRows: accountState.online ? (witherTime?.unreadConversations || []) : []
    readonly property int noticeRequests: accountState.online ? (witherTime?.friendRequests?.incoming?.length || 0) : 0
    readonly property int noticeCount: socialState.unreadTotal + noticeRequests
    function openNotificationChat(peer: string, requireUnread: bool) {
        if (!accountState.online || !root.witherTime || !peer || (requireUnread && !socialState.unreadFor(peer))) return
        const jump = ++notificationJump
        root.navigate("friends", () => {
            if (root.notificationJump!==jump || !accountState.online || (requireUnread && !socialState.unreadFor(peer))) return
            otherPage.tab = 0
            socialState.notice = ""
            root.notificationPeer = peer
            if (!root.finishNotificationChat()) root.witherTime.refreshFriends()
        })
    }
    function finishNotificationChat(): bool {
        const peer = root.notificationPeer
        const service = root.witherTime
        if (!peer || !accountState.online || root.currentPage!=="friends" || !service || service.friendsBusy ||
            !service.friendsRoster?.friends?.some(row => row.id===peer)) return false
        root.notificationPeer = ""
        socialState.onlineOnly = false
        socialState.query = ""
        socialState.selectedId = peer
        otherPage.tab = 2
        return true
    }
    Timer {
        interval: 12000; running: root.notificationPeer!==""
        onTriggered: {
            root.notificationPeer=""
            if (root.currentPage==="friends" && accountState.online)
                socialState.notice="Не удалось открыть этот диалог. Попробуй обновить список друзей."
        }
    }
    Connections {
        target: otherPage
        function onTabChanged() { if(otherPage.tab!==0) root.notificationPeer="" }
    }
    property bool bypassSettingsLeave: false
    onCurrentPageChanged: {
        if(currentPage!=="friends") root.notificationPeer=""
        if(lastPage==="settings" && currentPage!=="settings" && launcherPrefs.dirty && !bypassSettingsLeave && !guide.active && !guideWelcome.visible) {
            nextSettingsPage=currentPage
            afterNavigation=null
            currentPage="settings"
            leaveSettings.open()
        } else if (lastPage !== currentPage) {
            const softSectionTransition = settingsReady && navigationMotion && !workspaceMotion.committing &&
                                          !isServerPage(lastPage) && !isServerPage(currentPage)
            lastPage=currentPage
            if (!workspaceMotion.committing) workspaceMotion.settle()
            const midSection = sectionFade.running
            sectionFade.stop()
            if (softSectionTransition) {
                // A rapid second click resumes from the visible alpha rather than flashing back.
                if (!midSection) workspaceStack.opacity = 0.87
                sectionFade.start()
            } else workspaceStack.opacity = 1
            if (settingsReady && !guide.active && !guideWelcome.visible) {
                if (isServerPage(currentPage)) rememberedServerPage = currentPage
                else rememberedGamePage = currentPage
                if (!workspaceMotion.committing) navigationEpoch++
            }
        }
    }
    onNavigationMotionChanged: if (!navigationMotion) {
        sectionFade.stop()
        workspaceStack.opacity = 1
    }
    NumberAnimation {
        id: sectionFade
        objectName: "workspaceSectionFade"
        target: workspaceStack
        property: "opacity"
        to: 1
        duration: 195
        easing.type: Easing.OutCubic
    }
    Timer {
        interval: 15000; repeat: true; running: root.visible && !root.libraryModel.fixtureMode && !root.libraryModel.readOnly
        onTriggered: if (!packDialog.visible && !packActions.visible &&
                         (!root.vanillaClientControl || (!root.vanillaClientControl.busy && !root.vanillaClientControl.runningId)))
                         root.libraryModel.runDailyBackups()
    }
    onClosing: close => {
        if(settingsBridge.managedUninstallBusy) {
            close.accepted=false
            return
        }
        if(libraryModel.packRemovalBusy) {
            close.accepted=false
            trayWait.open()
            return
        }
        if(trayBridge?.hasDialog()) {
            close.accepted=false
            return
        }
        if(lastPage==="settings" && launcherPrefs.dirty && !bypassSettingsLeave) {
            close.accepted=false
            nextSettingsPage=""
            afterNavigation=null
            trayExitAfterSettings=!!trayBridge?.explicitExit
            leaveSettings.open()
            return
        }
        if(trayBridge?.hideToTray(launcherPrefs.committed.tray,launcherPrefs.committed.language===1)) {
            close.accepted=false
            return
        }
        if(trayBridge?.explicitExit && (trayFinishingWork || trayBridge.workPending() || libraryModel.backupBusy || libraryModel.cloneBusy ||
                libraryModel.packExportBusy || libraryModel.sharedImportBusy || libraryModel.contentImportBusy)) {
            close.accepted=false
            trayWait.open()
            return
        }
        if(vanillaClientControl && (vanillaClientControl.busy || vanillaClientControl.runningId !== "")) {
            close.accepted=false
            currentPage="library"
            return
        }
        if(vanillaServerControl && (vanillaServerControl.running || vanillaServerControl.busy)) {
            close.accepted=false
            vanillaCloseWarning.open()
            return
        }
        if (close.accepted) messageNotice.hideAndForget()
    }
    WDialog {
        id: trayWait
        objectName: "trayExitBlocked"
        theme: root.theme
        emblem: "Clock"
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(430, parent ? parent.width - 26 : 430)
        title: launcherPrefs.committed.language===1 ? "Wither is busy" : "Wither ещё занят"
        contentItem: ColumnLayout {
            Label { Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: launcherPrefs.committed.language===1 ? "Finish or cancel the current task before exiting." :
                      "Перед выходом дождись завершения текущей задачи или отмени её." }
            WButton { theme: root.theme; text: launcherPrefs.committed.language===1 ? "OK" : "Понятно"; onClicked: trayWait.close() }
        }
    }
    Dialog {
        id: leaveSettings
        objectName: "leaveLauncherSettings"
        readonly property bool en: launcherPrefs.committed.language===1
        anchors.centerIn: Overlay.overlay; modal: true; width: Math.min(root.width-40,620); padding: 18
        title: en ? "Unsaved settings" : "Есть несохранённые настройки"
        header: Label { text: leaveSettings.title; color: root.theme[14]; font.pixelSize: 20; font.bold: true; padding: 16 }
        background: Rectangle { radius: 15; color: root.theme[8]; border.color: root.theme[6] }
        function proceed(save: bool) {
            if(save && !launcherPrefs.save()) return
            if(!save) launcherPrefs.reset()

            const destination=root.nextSettingsPage
            const action=root.afterNavigation
            const exitTray=!destination && root.trayExitAfterSettings
            root.trayExitAfterSettingsApproved=exitTray
            root.trayHideAfterSettingsApproved=!destination && !exitTray && !!root.trayBridge
            root.bypassSettingsLeave=true
            close()
            if(destination) root.navigate(destination,action)
            else if(!exitTray && !root.trayBridge) root.close()
            root.bypassSettingsLeave=false
        }
        contentItem: ColumnLayout {
            Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; color: root.theme[15]; text: leaveSettings.en ? "Stay in Settings, save your changes, or choose to leave without saving." : "Останься в настройках, сохрани изменения или явно выйди без сохранения." }
            Flow { Layout.fillWidth: true; spacing: 7
                WButton { theme: root.theme; objectName: "settingsStay"; text: leaveSettings.en ? "Stay" : "Остаться"; onClicked: leaveSettings.close() }
                WButton { theme: root.theme; objectName: "settingsDiscardLeave"; text: leaveSettings.en ? "Leave without saving" : "Выйти без сохранения"; onClicked: leaveSettings.proceed(false) }
                WButton { theme: root.theme; objectName: "settingsSaveLeave"; visible: !launcherPrefs.invalid; highlightedAction: true; text: leaveSettings.en ? "Save and leave" : "Сохранить и выйти"; onClicked: leaveSettings.proceed(true) }
            }
        }
        onOpened: contentItem.children[1].children[0].forceActiveFocus()
        onClosed: {
            root.afterNavigation=null
            if (root.trayExitAfterSettingsApproved) Qt.callLater(()=>root.trayBridge?.exitFromTray())
            else if (root.trayHideAfterSettingsApproved) Qt.callLater(()=>root.close())
            root.trayExitAfterSettingsApproved=false
            root.trayHideAfterSettingsApproved=false
            root.trayExitAfterSettings=false
        }
    }
    readonly property bool serverArea: isServerPage(currentPage)
    property bool serverSettingsOnly: false
    function serverRailText(row): string {
        if (!serverArea || !footerEnglish || row.key === "server-detail") return row.title
        if (row.key === "server-catalogue") return "Servers"
        if (row.key === "server-settings") return "Settings"
        if (row.tab >= 0)
            return ["Overview","Console","Mods and plugins","Startup and Java","World and network","Players",
                "Files","Backups","Scheduler","Logs","Settings"][row.tab] || row.title
        return ({"РАБОЧАЯ ОБЛАСТЬ":"WORKSPACE","МОИ СЕРВЕРЫ":"MY SERVERS","СЕРВЕР":"SERVER",
                  "КОНФИГУРАЦИЯ":"CONFIGURATION","УПРАВЛЕНИЕ":"MANAGEMENT","ДАННЫЕ":"DATA",
                  "ПРИЛОЖЕНИЕ":"LAUNCHER"})[row.title] || row.title
    }
    readonly property var serverCatalogueRows: {
        const base = [{tab:-1,title:"РАБОЧАЯ ОБЛАСТЬ"},{key:"server-catalogue",title:"Серверы",glyph:"Grid"},
            {key:"server-settings",title:"Настройки",glyph:"Settings"},{tab:-1,title:"МОИ СЕРВЕРЫ",divider:true}]
        if (vanillaServerControl)
            return base.concat(vanillaServerControl.profiles.map(p => ({key:"server-detail",id:p.id,title:p.name,glyph:"Cube",active:p.selected,running:p.running})))
        return base.concat([{key:"server-detail",title:serverFixture.name,glyph:"Cube",active:true,running:serverConsoleModel.running}])
    }
    function openServer(tab: int) {
        root.navigate("servers",()=>{ root.serverSettingsOnly = false; otherPage.tab=tab })
    }
    function openServerSettings() {
        root.navigate("servers",()=>{ root.serverSettingsOnly = true; otherPage.tab=10 })
    }
    function requestServerPower() {
        if (vanillaServerControl) {
            if (vanillaServerControl.busy) return
            if (vanillaServerControl.running) vanillaServerControl.stop()
            else requestSelectedServerStart()
        } else if (serverConsoleModel.running || serverFixture.launchApproved) serverConsoleModel.togglePreview()
        else setupWizard.showMode("first", serverFixture.name)
    }
    function requestSelectedServerStart(): bool {
        const server=root.vanillaServerControl
        if (!server || server.busy || server.running) return false
        if (!server.installed) entryPage.openWizard("create")
        else if (!server.mayStartWithoutPrompt) vanillaConsent.request()
        else if (server.start(false)) root.openServer(1)
        return true
    }
    function trayOpenEntry(isServer: bool,id: string): bool {
        if (guide.active || guideWelcome.visible || root.trayBridge?.hasDialog()) return false
        if (isServer) {
            const server=root.vanillaServerControl
            if (!server || !server.profiles.some(row=>row.id === id)) return false
            root.navigate("servers",()=>{
                if (!server.profiles.some(row=>row.id === id) || server.busy) return
                if (server.selectedProfile !== id && !server.selectProfile(id)) return
                root.serverSettingsOnly=false
                otherPage.tab=server.running ? 1 : 0
                // Choosing the currently running entry from the tray is not a stop command.
                if (!server.running && server.installed) root.requestSelectedServerStart()
            })
        } else {
            const row=root.libraryModel.previewPack(id)
            if (row.id !== id || row.stage || root.libraryModel.fixtureMode || root.libraryModel.readOnly) return false
            root.navigate("library",()=>{
                const current=root.libraryModel.previewPack(id)
                if (current.id !== id || current.stage || root.libraryModel.readOnly) return
                gameLibrary.edition=0
                gameLibrary.choosePack(id)
                gameLibrary.activatePrimaryPack(id)
            })
        }
        return true
    }
    WDialog {
        id: vanillaCloseWarning
        theme: root.theme
        emblem: "Clock"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(430, parent ? parent.width - 26 : 430)
        modal: true
        title: "Сервер ещё занят"
        contentItem: ColumnLayout {
            Label { Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: "Перед выходом останови локальный сервер, чтобы он сохранил мир, или дождись завершения подготовки." }
            WButton { theme: root.theme; text: root.vanillaServerControl && root.vanillaServerControl.running ? "Остановить сервер" : "Отменить подготовку"
                onClicked: {
                    if(root.vanillaServerControl.running) root.vanillaServerControl.stop()
                    else root.vanillaServerControl.cancel()
                    vanillaCloseWarning.close()
                } }
        }
    }
    WDialog {
        id: vanillaConsent
        theme: root.theme
        emblem: "Shield"
        property bool agreed: false
        property bool saveFailed: false
        property int previewPort: 0
        property string requestedProfile: ""
        objectName: "serverEulaDialog"
        function request() {
            agreed = false
            saveFailed = false
            requestedProfile = root.vanillaServerControl.selectedProfile
            previewPort = root.vanillaServerControl.configuredLocalPort()
            open()
        }
        readonly property bool canConsent: agreed && !!root.vanillaServerControl &&
            requestedProfile === root.vanillaServerControl.selectedProfile && !root.vanillaServerControl.busy && !root.vanillaServerControl.running
        motion: root.guideMotion && !root.profileFixtureMode
        title: "Условия Minecraft"
        contentItem: ColumnLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true; wrapMode: Text.WordWrap; color: root.theme[15]
                text: "Запускайте сборки, которым доверяете. Серверный JAR и его моды будут выполняться от вашего имени."
            }
            Label {
                objectName: "serverEulaAddress"
                Layout.fillWidth: true; wrapMode: Text.WordWrap; color: root.theme[15]
                text: vanillaConsent.previewPort ? "Только на этом компьютере · 127.0.0.1:" + vanillaConsent.previewPort
                    : "Локальный адрес пока не подтверждён."
            }
            WButton { theme: root.theme; text: "Открыть Minecraft EULA"; onClicked: Qt.openUrlExternally("https://www.minecraft.net/eula") }
            CheckBox {
                id: eulaCheck
                text: "Я принимаю Minecraft EULA"
                checked: vanillaConsent.agreed
                onToggled: vanillaConsent.agreed = checked
                spacing: 9
                indicator: Rectangle {
                    x: eulaCheck.leftPadding; y: (eulaCheck.height - height) / 2
                    width: 19; height: 19; radius: 5
                    color: eulaCheck.checked ? root.theme[16] : root.theme[11]
                    border.color: eulaCheck.activeFocus ? root.theme[16] : root.theme[6]
                    Label { anchors.centerIn: parent; visible: eulaCheck.checked; text: "✓"; color: root.theme[17]; font.bold: true }
                }
                contentItem: Label {
                    leftPadding: eulaCheck.indicator.width + eulaCheck.spacing
                    text: eulaCheck.text; color: root.theme[14]; verticalAlignment: Text.AlignVCenter
                }
            }
            Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; color: root.theme[15]
                text: "Сохранённое согласие действует только для локальных серверов в этом профиле Wither." }
            WButton {
                objectName: "serverEulaRemember"; theme: root.theme; text: "Принять и больше не спрашивать"
                enabled: vanillaConsent.canConsent
                onClicked: {
                    if (!vanillaConsent.canConsent) return
                    if (!root.vanillaServerControl.rememberEula()) { vanillaConsent.saveFailed = true; return }
                    vanillaConsent.close()
                    root.vanillaServerControl.start(false)
                    root.openServer(1)
                }
            }
            Label { Layout.fillWidth: true; wrapMode: Text.WordWrap
                color: root.theme[18]
                text: root.vanillaServerControl ? root.vanillaServerControl.notice : ""
                visible: vanillaConsent.saveFailed }
            RowLayout {
                Layout.fillWidth: true; spacing: 8
                Item { Layout.fillWidth: true }
                WButton { objectName: "serverEulaCancel"; theme: root.theme; text: "Отмена"; onClicked: vanillaConsent.close() }
                WButton { theme: root.theme; text: "Принять и продолжить"; highlightedAction: true; enabled: vanillaConsent.canConsent
                    onClicked: if (vanillaConsent.canConsent) {
                        vanillaConsent.close(); root.vanillaServerControl.start(true); root.openServer(1)
                    } }
            }
        }
    }
    QtObject {
        id: serverFixture
        objectName: "serverFixture"
        property string name: root.vanillaServerControl
            ? (root.vanillaServerControl.name || "Локальный сервер") : "Лесная долина"
        property int port: 25565
        property int accessMode: 0
        property bool autoPort: true
        property int gameMode: 0
        property int difficulty: 2
        property bool pvp: true
        property bool protectSpawn: true
        property bool launchApproved: false
        property string coverId: "pines"
        property string previewLoader: "Неполная сборка"
        property string coverName: "Хвойный лес"
        readonly property string address: accessMode === 0 ? "127.0.0.1" : "0.0.0.0"
        readonly property string coverSource: "assets/server/covers/" + coverId + "/sunset.jpg"
    }
    ServerSetupDialog {
        id: setupWizard
        objectName: "serverSetupDialog"
        theme: root.theme
        onSetupConfirmed: (label, port, access, autoPort, game, diff, pvp, spawn, start) => {
            if (root.serverConsoleModel.running) root.serverConsoleModel.togglePreview()
            serverFixture.name = label; serverFixture.port = port; serverFixture.accessMode = access
            serverFixture.autoPort = autoPort; serverFixture.gameMode = game; serverFixture.difficulty = diff
            serverFixture.pvp = pvp; serverFixture.protectSpawn = spawn; serverFixture.launchApproved = start
            entryPage.cancelPreparation()
            root.openServer(start ? 1 : 0)
            if (start) root.serverConsoleModel.togglePreview()
        }
        onFirstLaunchConfirmed: {
            serverFixture.launchApproved = true
            if (!root.serverConsoleModel.running) root.serverConsoleModel.togglePreview()
        }
    }
    ServerCoverDialog {
        id: coverWizard
        objectName: "serverCoverDialog"
        theme: root.theme
        onCoverApplied: (key, label) => { serverFixture.coverId = key; serverFixture.coverName = label }
    }
    readonly property var standardThemeNames: ["Лиловый сумрак", "Ледяное стекло", "Хвойный мох", "Морской прилив · светлая", "Обсидиан"]
    readonly property var themeNames: launcherPrefs.seasonalAvailable ? standardThemeNames.concat([launcherPrefs.selectedSeasonName]) : standardThemeNames
    readonly property int appearanceThemeCount: themeNames.length
    readonly property string activeSeasonId: launcherPrefs.seasonalActive ? launcherPrefs.currentSeasonId : ""
    readonly property int paletteThemeIndex: activeSeasonId === "winter" ? 1
        : activeSeasonId === "summer" ? 2 : activeSeasonId ? 0 : currentTheme
    // Keep the published event's calendar date in UTC+07:00, even on a box with
    // a different local timezone; bounds come from the trusted lease only.
    readonly property int seasonDateOffsetHours: 7
    readonly property string seasonalExpiry: {
        const cutoff = root.seasonalThemeProvider?.endsUtcMs || 0
        if (!root.activeSeasonId || cutoff < 1) return ""
        const day = new Date(cutoff - 1 + seasonDateOffsetHours*3600000)
        const months = root.footerEnglish
            ? ["Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"]
            : ["января","февраля","марта","апреля","мая","июня","июля","августа","сентября","октября","ноября","декабря"]
        return (root.footerEnglish ? "until " : "до ") + day.getUTCDate() + " " + months[day.getUTCMonth()]
    }
    readonly property url seasonalIcon: root.activeSeasonId ? "assets/seasonal/" + root.activeSeasonId + "-codex-icon.svg" : ""
    readonly property var seasonalPalettes: ({
        // Flat roles sampled from the clean Codex Java references. The end
        // metadata is the original HTML color transform for chrome roles only.
        spring: ["#221724","#221724","#2C1F2C","#2C1F2C","#271927","#4F3948","#986282","#714B68","#392337","#AD1A1021","#2E202E","#492B47","#553653","#533748","#FFF0F7","#D1B6C5","#FFB7D4","#35192D","#FFEBCD",["spring",1.08,.04,.47,1,1,9]],
        summer: ["#0D1F23","#0D1F23","#11282C","#11282C","#0C2327","#2D494A","#66A99A","#467E72","#193838","#AD0D1D1B","#112A2D","#2D5250","#336561","#214746","#ECFFF7","#ACD4CE","#88EFCA","#103934","#F8EB86",["summer",-.84,.80,.43,-1,1,9]],
        autumn: ["#23191C","#23191C","#2D2121","#2D2121","#281C1C","#513A37","#A97851","#77513A","#402B28","#AD1A110C","#302221","#542F22","#67452D","#513533","#FFF4E6","#DDC5B8","#FFBF7F","#3F2614","#FFDC9A",["autumn",1.11,.20,-.61,2,1,12]],
        winter: ["#0C1828","#0C1828","#122132","#122132","#0C1C2D","#293F5A","#557FA3","#466987","#192C48","#AD091324","#112638","#233C56","#284565","#233D5A","#EAF7FF","#B8D7E9","#A2DAFF","#0B1C31","#FFF1D2",["winter"]]
    })
    readonly property bool seasonalHorizon: currentPage === "library" && gameLibrary.edition===2
    readonly property var seasonalHorizonSurfaces: ({
        spring: ["#291626","#261424","#3F2538","#3B2235"],
        summer: ["#052425","#042123","#0E3837","#0B3534"],
        autumn: ["#2B1916","#271715","#412920","#3D261E"],
        winter: ["#111C31","#101A2E","#192B45","#172842"]
    })
    readonly property var activeSeasonPalette: {
        const base=seasonalPalettes[activeSeasonId]
        if (!base || !seasonalHorizon) return base
        const local=base.slice(), surface=seasonalHorizonSurfaces[activeSeasonId]
        local[0]=surface[0]; local[1]=surface[0]; local[4]=surface[1]
        local[2]=surface[2]; local[3]=surface[2]; local[10]=surface[3]
        local[19]=base[19].concat(["horizon"])
        return local
    }
    readonly property var theme: activeSeasonPalette || [
        ["#181620","#181620","#1B1825","#211D2A","#15131D","#3E344A","#645078","#4B405C","#292235","#AD100C19","#211E2C","#2C2539","#352749","#423154","#F7F0FF","#BCB0CB","#D9B8FA","#241733","#FFBE8A"],
        ["#132533","#0F202D","#192F40","#1F3749","#102331","#3D5B72","#658FA8","#4E7089","#263F51","#AD0C1821","#1E3649","#29495F","#2E536A","#375C75","#F1FAFF","#B7D2E2","#A9E6FF","#112A3B","#FFCF9D"],
        ["#182319","#152119","#1D2D21","#233529","#142017","#3C5841","#749473","#4B694F","#2B3F2B","#AD102016","#26372A","#304733","#38533C","#425D42","#F2F9EA","#B9CCB4","#B9DF92","#1C2D16","#FFD49D"],
        ["#EDF4ED","#DDEAE4","#E2EEE8","#F7F8F1","#E9F1EB","#9AB9AD","#6A998B","#8FAEA4","#F7F9F1","#7034554E","#ECF3EE","#D8E9E0","#CCDFD5","#BCDACD","#173B36","#46615C","#00695E","#FFFFFF","#813D1E"],
        ["#141519","#101115","#1A1B20","#202126","#121317","#423137","#8B565B","#533F44","#2A2428","#B4100D12","#1C1D22","#30262B","#3A2D33","#4A3037","#FAEDEF","#CAB8BB","#FFA19E","#33171B","#FFBE96"]
    ][Math.min(4,Math.max(0,currentTheme))]
    FileDialog {
        id: openIndex
        title: "Выберите копию списка сборок"
        nameFilters: ["Список сборок (*.json)"]
        onAccepted: root.libraryModel.openFile(selectedFile)
    }
    Dialog {
        id: previewDialog
        objectName: "launcherPreviewDialog"
        property string kind
        modal: true
        width: Math.min(480, root.width - 44)
        x: (root.width - width) / 2
        y: (root.height - height) / 2
        background: Rectangle { radius: 14; color: root.theme[8]; border.color: root.theme[6] }
        header: Label { padding: 16; text: previewDialog.title; color: root.theme[14]; font.pixelSize: 19; font.weight: Font.Bold }
        contentItem: ColumnLayout {
            Label {
                Layout.fillWidth: true
                color: root.theme[15]
                wrapMode: Text.WordWrap
                text:
                      "Предпросмотр. Сеть и сохранение не подключены."
            }
            TextField {
                Layout.fillWidth: true
                visible: ["friends","local","create","message"].includes(previewDialog.kind)
                placeholderText: ({ create: "Название сборки", message: "Сообщение" })[previewDialog.kind] || "Ник"
                color: root.theme[14]
                placeholderTextColor: root.theme[15]
                background: Rectangle { radius: 7; color: root.theme[11] }
            }
            RowLayout {
                visible: previewDialog.kind === "create"
                WpfSettingsChoice { theme: root.theme; model: ["1.21.1", "1.20.1", "1.12.2"]; Layout.fillWidth: true }
                WpfSettingsChoice { theme: root.theme; model: ["Vanilla", "Fabric", "Forge", "NeoForge"]; Layout.fillWidth: true }
            }
            WpfSettingsChoice { theme: root.theme; visible: previewDialog.kind === "updates"; Layout.fillWidth: true; model: ["Обновления сборки", "Обновления модов"] }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                WButton { theme: root.theme; text: "Закрыть"; onClicked: previewDialog.reject() }
            }
        }
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: root.guideMotion ? 135 : 0 } }
    }
    ProfileDialog {
        id: profileDialog
        service: root.witherTime
        liveWorkshop: !root.profileFixtureMode
        confirmedOutfit: accountState.online ? (root.witherTime?.ownOutfit || ({})) : ({})
        previewAccount: accountState.online ? accountState.account : ""
        previewLevel: progressState.rank?.level || 1
        playerFace: root.ownVerifiedSkin?.face || ""
        theme: root.theme
    }
    PackDialog {
        id: packDialog
        theme: root.theme; libraryModel: root.libraryModel
        versionCatalog: root.gameCreationVersions; clientControl: root.vanillaClientControl
        safeRamLimit: root.settingsBridge.memoryLimit
        detailsEnglish: root.footerEnglish
        detailsPlayAvailable: {
            if (!packId || root.libraryModel.readOnly) return false
            const revision = root.libraryModel.count + root.libraryModel.runningJobs + root.libraryModel.cleaningJobs
            const row = root.libraryModel.previewPack(packId)
            if (!row.id || row.stage) return false
            if (root.libraryModel.fixtureMode) return !!row.prepared
            return !gameLibrary.requiredArchiveFiles(packId) && gameLibrary.localAction(packId) === "vanillaLaunch" &&
                !root.vanillaClientControl?.busy && !root.vanillaClientControl?.runningId
        }
        onRequestUpdates: id => packUpdates.showFor(id)
        onPlayDetails: id => {
            if (!detailsPlayAvailable || id !== packId) return
            close()
            if (root.libraryModel.fixtureMode) root.showPreview(detailsEnglish ? "Play" : "Играть","details")
            else gameLibrary.activatePrimaryPack(id)
        }
    }
    PackUpdates { id: packUpdates; theme: root.theme; libraryModel: root.libraryModel; editor: packDialog
        onNewReleaseAdded: id => { root.currentPage="library"; gameLibrary.choosePack(id) }
    }

    property var dependencyConsentQueue: []
    function showNextDependencyConsent() {
        if (dependencyConsentDialog.visible || dependencyConsentDialog.requestId || !dependencyConsentQueue.length)
            return
        const pending = dependencyConsentQueue[0]
        dependencyConsentQueue = dependencyConsentQueue.slice(1)
        dependencyConsentDialog.requestId = pending.id
        dependencyConsentDialog.pack = pending.pack
        dependencyConsentDialog.mods = pending.mods
        dependencyConsentDialog.open()
    }
    Connections {
        target: root.libraryModel
        function onDependencyConsentRequested(id, pack, mods) {
            root.dependencyConsentQueue = root.dependencyConsentQueue.concat([{id: id, pack: pack, mods: mods}])
            Qt.callLater(root.showNextDependencyConsent)
        }
        function onDependencyConsentClosed(id) {
            root.dependencyConsentQueue = root.dependencyConsentQueue.filter(item => item.id !== id)
            if (dependencyConsentDialog.requestId === id) {
                dependencyConsentDialog.requestId = ""
                dependencyConsentDialog.close()
            }
        }
    }
    WDialog {
        id: dependencyConsentDialog
        objectName: "PackDependencyConsent"
        theme: root.theme
        title: launcherPrefs.committed.language === 1 ? "Required mods" : "Обязательные моды"
        emblem: "TrayDownload"
        wrapHeading: true
        property string requestId: ""
        property string pack: ""
        property var mods: []
        function decide(install) {
            const id = requestId
            requestId = ""
            if (id) root.libraryModel.answerDependencyConsent(id, install)
            close()
        }
        onRejected: decide(false)
        onClosed: {
            if (requestId) {
                const id = requestId
                requestId = ""
                root.libraryModel.answerDependencyConsent(id, false)
            }
            Qt.callLater(root.showNextDependencyConsent)
        }
        contentItem: ColumnLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true
                color: root.theme[14]
                font.bold: true
                objectName: "DependencyPackTitle"
                Layout.minimumWidth: 0
                text: dependencyConsentDialog.pack
                textFormat: Text.PlainText
                elide: Text.ElideNone
                wrapMode: Text.WrapAnywhere
            }
            Label {
                Layout.fillWidth: true
                color: root.theme[15]
                objectName: "DependencyMissingSummary"
                Layout.minimumWidth: 0
                elide: Text.ElideNone
                text: launcherPrefs.committed.language === 1
                    ? "Missing required mods: " + dependencyConsentDialog.mods.length + ". This pack may not start without them."
                    : "Не хватает обязательных модов: " + dependencyConsentDialog.mods.length + ". Без них сборка, скорее всего, не запустится."
                wrapMode: Text.Wrap
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(155, dependencyModsList.implicitHeight + 4)
                clip: true
                Label {
                    id: dependencyModsList
                    objectName: "DependencyModIds"
                    elide: Text.ElideNone
                    width: parent ? parent.width : 360
                    text: Array.from(dependencyConsentDialog.mods).join("\n")
                    color: root.theme[14]
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                }
            }
            GridLayout {
                columns: width < 310 ? 1 : 2
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignRight
                WButton {
                    objectName: "SkipPackDependencies"
                    wrapCaption: true
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    theme: root.theme
                    text: launcherPrefs.committed.language === 1 ? "Skip" : "Пропустить"
                    onClicked: dependencyConsentDialog.decide(false)
                }
                WButton {
                    objectName: "ConfirmPackDependencies"
                    wrapCaption: true
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    theme: root.theme
                    highlightedAction: true
                    text: launcherPrefs.committed.language === 1 ? "Download and prepare" : "Скачать и подготовить"
                    onClicked: dependencyConsentDialog.decide(true)
                }
            }
        }
    }
    property var droppedArchiveQueue: []
    property bool reviewingDroppedArchive: false
    property int awaitingDroppedArchive: 0
    property int droppedArchiveSequence: 0
    property string droppedArchiveFileKey: ""
    property int droppedArchiveTotal: 0
    property int droppedArchiveImported: 0
    property int droppedArchiveSkipped: 0
    property int droppedArchiveFailed: 0
    property int droppedArchiveUnprocessed: 0
    property bool droppedArchiveReportReady: false
    property bool droppedBatchActive: false
    ListModel { id: droppedArchiveReport; objectName: "archiveBatchReportModel" }
    function addArchiveReportRow(failed, reason) {
        const path = droppedArchiveFileKey.split(/[?#]/)[0]
        const pieces = path.replace(/\/$/, "").split("/")
        let name = pieces.pop() || ""
        try { name = decodeURIComponent(name) } catch (_) {}
        droppedArchiveReport.append({archiveName: name, failure: failed, message: reason || ""})
    }
    function archiveBatchResult() {
        return footerEnglish ? ("Imported: " + droppedArchiveImported + " · Skipped: " + droppedArchiveSkipped + " · Failed: " + droppedArchiveFailed)
                             : ("Импортировано: " + droppedArchiveImported + " · Пропущено: " + droppedArchiveSkipped + " · Ошибок: " + droppedArchiveFailed)
    }
    function finishDroppedBatch() {
        if (!droppedBatchActive || reviewingDroppedArchive || awaitingDroppedArchive || droppedArchiveQueue.length) return
        droppedBatchActive = false
        droppedArchiveReportReady = droppedArchiveTotal > 1 || droppedArchiveFailed > 0 || droppedArchiveSkipped > 0
    }
    function enqueueDroppedArchives(files) {
        if (libraryModel.readOnly) return
        const next = droppedArchiveQueue.slice()
        const have = new Set(next.map(file => file.toString()))
        if (droppedArchiveFileKey) have.add(droppedArchiveFileKey)
        if (packEntry.visible && packEntry.manifestFile) have.add(packEntry.manifestFile.toString())
        let added = 0
        for (const file of files) {
            const key = file.toString()
            if (!have.has(key)) { next.push(file); have.add(key); ++added }
        }
        if (!added) return
        if (!droppedBatchActive) {
            droppedArchiveReportReady = false
            droppedArchiveUnprocessed = 0
            droppedArchiveReport.clear()
            droppedArchiveTotal = 0
            droppedArchiveImported = 0
            droppedArchiveSkipped = 0
            droppedArchiveFailed = 0
            droppedBatchActive = true
        }
        droppedArchiveTotal += added
        droppedArchiveQueue = next
        pickNextDroppedArchive()
    }
    function discardDroppedArchives() {
        droppedArchiveUnprocessed = droppedArchiveQueue.length + (reviewingDroppedArchive ? 1 : 0)
        droppedArchiveReportReady = droppedArchiveTotal > 1 && droppedArchiveUnprocessed > 0
        droppedArchiveQueue = []
        reviewingDroppedArchive = false
        awaitingDroppedArchive = 0
        droppedArchiveFileKey = ""
        droppedBatchActive = false
    }
    function pickNextDroppedArchive() {
        if (!droppedArchiveQueue.length) { finishDroppedBatch(); return }
        if (root.serverArea || packEntry.visible || reviewingDroppedArchive ||
            awaitingDroppedArchive || libraryModel.sharedImportBusy || libraryModel.archiveInspectBusy ||
            !libraryModel.archiveImportSlot) return
        const files = droppedArchiveQueue.slice()
        const file = files.shift()
        droppedArchiveQueue = files
        reviewingDroppedArchive = true
        droppedArchiveFileKey = file.toString()
        packEntry.showEntry()
        packEntry.showArchive(false)
        // Correlate completion to this explicit review, never by file path or friendly title.
        droppedArchiveSequence = droppedArchiveSequence >= 2147483647 ? 1 : droppedArchiveSequence + 1
        packEntry.archiveReviewToken = droppedArchiveSequence
        if (!root.libraryModel.fixtureMode && libraryModel.isLocalPackFolder(file)) {
            packEntry.pickFolder(file)
            return
        }
        packEntry.localArchiveDrop = !root.libraryModel.fixtureMode
        packEntry.pickArchive(file)
    }
    Connections {
        target: root.libraryModel
        function onSharedImportChanged() { Qt.callLater(root.pickNextDroppedArchive) }
        function onArchiveInspectChanged() { Qt.callLater(root.pickNextDroppedArchive) }
        function onReviewedArchiveFinished(reviewToken, success) {
            if (!reviewToken || reviewToken !== root.awaitingDroppedArchive) return
            root.awaitingDroppedArchive = 0
            if (success) ++root.droppedArchiveImported
            else {
                ++root.droppedArchiveFailed
                root.addArchiveReportRow(true, root.libraryModel.jobNotice)
            }
            root.droppedArchiveFileKey = ""
            Qt.callLater(root.pickNextDroppedArchive)
        }
    }
    Connections {
        target: root
        function onCurrentPageChanged() { Qt.callLater(root.pickNextDroppedArchive) }
    }
    PackEntry {
        id: packEntry
        droppedBatchSize: root.reviewingDroppedArchive ? root.droppedArchiveTotal : 0
        droppedBatchPosition: root.droppedArchiveTotal - root.droppedArchiveQueue.length
        onArchiveInspectionFailed: (reviewToken,reason) => {
            if (!reviewToken || reviewToken !== root.droppedArchiveSequence ||
                !root.reviewingDroppedArchive || root.droppedArchiveTotal <= 1) return
            ++root.droppedArchiveFailed
            root.addArchiveReportRow(true,reason)
            root.reviewingDroppedArchive = false
            root.droppedArchiveFileKey = ""
            packEntry.close()
        }
        onArchiveReviewSkipped: {
            if (!root.reviewingDroppedArchive) return
            ++root.droppedArchiveSkipped
            root.addArchiveReportRow(false, packEntry.notice)
            root.reviewingDroppedArchive = false
            root.droppedArchiveFileKey = ""
        }
        onArchiveReviewCommitted: {
            if (!root.reviewingDroppedArchive) return
            ++root.droppedArchiveImported
            root.droppedArchiveFileKey = ""
        }
        onClosed: {
            if (root.reviewingDroppedArchive && !acceptedArchiveReview) root.discardDroppedArchives()
            root.reviewingDroppedArchive = false
            Qt.callLater(root.pickNextDroppedArchive)
        }
        onArchiveReviewAbandoned: {
            if (root.reviewingDroppedArchive) root.discardDroppedArchives()
        }
        onServerArchiveRequested: archive => root.navigate("server-catalogue", () => entryPage.openServerArchiveWizard(archive))
        progressMotion: root.interfaceMotion
        versionCatalog: root.gameCreationVersions
        safeRamLimit: root.settingsBridge.memoryLimit
        preferredRam: launcherPrefs.committed.memoryMode === 1 ? launcherPrefs.parse(launcherPrefs.committed.memory) : 0
        english: launcherPrefs.committed.language === 1
        theme: root.theme
        libraryModel: root.libraryModel
        mrpackDownloadAvailable: root.mrpackDownloadAvailable
        onBackgroundArchiveStarted: details => {
            if (root.reviewingDroppedArchive) root.awaitingDroppedArchive = packEntry.archiveReviewToken
            gameLibrary.beginBackgroundArchive(details)
            if (root.currentPage === "library" && gameLibrary.edition === 0)
                gameLibrary.positionViewAtBeginning()
            root.refreshInstallationRows(false)
        }
        onAdded: id => { root.currentPage = "library"; gameLibrary.edition = 0; gameLibrary.choosePack(id); gameLibrary.positionViewAtBeginning() }
    }
    WDialog {
        id: archiveReportDialog
        objectName: "archiveBatchReport"
        theme: root.theme
        title: root.footerEnglish ? "Import results" : "Итоги импорта"
        emblem: "TrayDownload"
        wrapHeading: true
        contentItem: ColumnLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: root.archiveBatchResult()
                color: root.theme[14]; font.bold: true; wrapMode: Text.Wrap
            }
            Label {
                visible: root.droppedArchiveUnprocessed > 0
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: (root.footerEnglish ? "Not processed: " : "Не обработано: ") + root.droppedArchiveUnprocessed
                color: root.theme[15]; wrapMode: Text.Wrap
            }
            ListView {
                objectName: "archiveBatchReportList"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, Math.max(104, root.height - 230))
                visible: count > 0
                model: droppedArchiveReport
                clip: true
                spacing: 8
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: Column {
                    id: archiveResultRow
                    required property string archiveName
                    required property bool failure
                    required property string message
                    width: Math.max(0, ListView.view.width - 14)
                    spacing: 3
                    Label {
                        width: parent.width
                        text: (archiveResultRow.failure
                            ? (root.footerEnglish ? "Failed: " : "Ошибка: ")
                            : (root.footerEnglish ? "Skipped: " : "Пропущен: ")) + archiveResultRow.archiveName
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap; color: root.theme[14]; font.bold: true
                    }
                    Label {
                        width: parent.width
                        visible: text.length > 0
                        text: archiveResultRow.message; textFormat: Text.PlainText
                        wrapMode: Text.Wrap; color: root.theme[15]
                    }
                }
            }
            WButton {
                Layout.alignment: Qt.AlignRight
                theme: root.theme
                text: root.footerEnglish ? "Close" : "Закрыть"
                onClicked: archiveReportDialog.close()
            }
        }
    }
    WDialog {
        id: interruptedPackDeletionDialog
        objectName: "interruptedPackDeletionDialog"
        theme: root.theme
        title: root.footerEnglish ? "Unfinished deletion" : "Незавершённое удаление"
        emblem: "Trash"
        wrapHeading: true
        contentItem: ColumnLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: root.footerEnglish
                    ? "Wither found temporary deletion folders in this library. Nothing was moved or deleted on restart. Check the folders before cleaning them up; they may still contain worlds or backups."
                    : "В этой библиотеке найдены временные папки удаления. При перезапуске Wither ничего не перемещал и не удалял. Перед очисткой проверь папки: в них могут остаться миры или резервные копии."
                wrapMode: Text.Wrap
                color: root.theme[14]
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(140, Math.max(70, root.height - 310))
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                TextArea {
                    objectName: "interruptedPackDeletionPaths"
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.WrapAnywhere
                    text: root.libraryModel.interruptedPackDeletionFolders.join("\n\n")
                    color: root.theme[14]
                }
            }
            WButton {
                Layout.alignment: Qt.AlignRight
                theme: root.theme
                text: root.footerEnglish ? "Close" : "Закрыть"
                onClicked: interruptedPackDeletionDialog.close()
            }
        }
    }
    property string friendsZipStatus: ""
    property string friendsZipPending: ""
    readonly property var friendsZipPacks: {
        const refresh = libraryModel.total + libraryModel.runningJobs + libraryModel.queuedJobs + libraryModel.cleaningJobs
        const occupied = vanillaClientControl?.runningId || ""
        const preparing = vanillaClientControl?.activeId || ""
        return libraryModel.previewPacksExcept("").filter(p => p.id && !p.stage && p.id!==occupied && p.id!==preparing)
            .map(p => ({id:p.id, label:[p.name,p.game || p.minecraft,p.loader].filter(Boolean).join(" · ")}))
    }
    function openFriendsZipExport() {
        if (libraryModel.readOnly || libraryModel.packExportBusy) return
        if (!friendsZipPacks.length) {
            friendsZipStatus = "Нет готовых к экспорту сборок. Закрой игру или дождись установки."
            return
        }
        friendsZipChoice.currentIndex = 0
        friendsZipForm.open()
    }
    function saveFriendsZip(packId: string, file: url): bool {
        if (!friendsZipPacks.some(p => p.id===packId) || libraryModel.readOnly || libraryModel.packExportBusy) return false
        if (!libraryModel.exportPackZip(packId,file)) { friendsZipStatus = libraryModel.jobNotice; return false }
        friendsZipPending = packId
        friendsZipStatus = "Готовлю архив…"
        return true
    }
    Connections {
        target: root.libraryModel
        function onPackExportFinished(id, ok, message) {
            if (id!==root.friendsZipPending) return
            root.friendsZipPending = ""
            root.friendsZipStatus = ok ? "ZIP сохранён. Друг сможет импортировать его в Wither." : message
        }
    }
    WDialog {
        id: friendsZipForm
        objectName: "FriendsZipExportForm"
        theme: root.theme; title: "Поделиться сборкой"; emblem: "TrayDownload"
        contentItem: ColumnLayout {
            spacing: 9
            Label {
                Layout.fillWidth: true; color: root.theme[15]; wrapMode: Text.Wrap
                text: "В архив войдут моды, конфиги, скрипты, ресурспаки и шейдеры. Миры не копируются. Проверь конфиги: некоторые моды хранят там персональные ключи."
            }
            Label { text: "Сборка"; color: root.theme[14] }
            WpfSettingsChoice {
                id: friendsZipChoice
                objectName: "FriendsZipPackChoice"
                theme: root.theme; Layout.fillWidth: true
                model: root.friendsZipPacks; textRole: "label"; valueRole: "id"
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                WButton { theme: root.theme; text: "Отмена"; onClicked: friendsZipForm.reject() }
                WButton {
                    objectName: "FriendsZipChooseDestination"
                    theme: root.theme; text: "Сохранить ZIP"; highlightedAction: true
                    enabled: !!friendsZipChoice.currentValue && !root.libraryModel.packExportBusy
                    onClicked: {
                        friendsZipSave.packId = String(friendsZipChoice.currentValue)
                        friendsZipSave.selectedFile = String(root.libraryModel.suggestedManifestFile(friendsZipSave.packId)).replace(/\.with$/i,".zip")
                        friendsZipForm.close()
                        friendsZipSave.open()
                    }
                }
            }
        }
    }
    FileDialog {
        id: friendsZipSave
        objectName: "FriendsZipSavePicker"
        property string packId: ""
        title: "Сохранить ZIP сборки"; fileMode: FileDialog.SaveFile
        defaultSuffix: "zip"; nameFilters: ["ZIP (*.zip)"]
        options: FileDialog.DontConfirmOverwrite
        onAccepted: { root.saveFriendsZip(packId, selectedFile); packId = "" }
        onRejected: packId = ""
    }
    ShareRecipient {
        id: shareRecipient
        theme: root.theme
        service: root.witherTime
        accountReady: accountState.online
        onDelivered: if (packActions.visible) packActions.status="Сборка отправлена."
    }
    PackActions {
        id: packActions
        fixtureRunning: !!root.vanillaClientControl && !!packActions.packId &&
                        (root.vanillaClientControl.activeId === packActions.packId || root.vanillaClientControl.runningId === packActions.packId)
        accountCanShare: accountState.online && !!root.witherTime
        onShareToFriend: (id,name) => shareRecipient.showFor(id,name,false)
        theme: root.theme
        libraryModel: root.libraryModel
        onCopied: id => { gameLibrary.choosePack(id); gameLibrary.positionViewAtBeginning() }
        onDismissedPack: id => { if (gameLibrary.selectedKey === id) gameLibrary.choosePack("") }
    }
    ServerCoverDialog {
        id: clientCover
        objectName: "clientCoverDialog"
        theme: root.theme
        property string packId: ""
        onCoverApplied: (key, label) => root.libraryModel.coverPreview(packId,key)
    }
    function openPackAction(kind: string, id: string) {
        const picked = root.libraryModel.previewPack(id)
        if (!picked.id || picked.stage || (root.vanillaClientControl &&
            (root.vanillaClientControl.activeId === id || root.vanillaClientControl.runningId === id))) return
        if (!root.libraryModel.fixtureMode && kind === "history") { root.showPreview("Операция пока не подключена","details"); return }
        if (root.libraryModel.readOnly) return
        if (kind === "vanillaPrepare" && root.vanillaClientControl) {
            root.vanillaClientControl.start(id)
        } else if (kind === "vanillaRepair" && root.vanillaClientControl) {
            root.vanillaClientControl.repairRuntime(id)
        } else if (kind === "vanillaLaunch" && root.vanillaClientControl) {
            if (accountState.offline || accountState.online)
                root.vanillaClientControl.play(id,accountState.offline && !root.vanillaClientControl.offlineReady(id))
            else root.navigate("profile",()=>accountState.beginAccount(""))
        } else if (kind === "offlineProfile" && root.vanillaClientControl) {
            offlineForm.pendingPack = id
            offlineForm.failure = ""
            offlineNick.text = accountState.offlineName
            offlineForm.open()
        } else if (kind === "cover") {
            clientCover.packId = id
            clientCover.showFor(picked.cover,picked.name)
        } else if (kind === "updates") { if (root.libraryModel.canUpdatePack(id)) packUpdates.showFor(id) }
        else if (kind === "history") packUpdates.showHistory(id)
        else packActions.showFor(kind,id)
    }
    Connections {
        target: root.vanillaClientControl || null
        function onArchiveLaunchWarningRequested(token, packTitle) {
            archiveLaunchWarning.ticket = token
            archiveLaunchWarning.packTitle = packTitle
            archiveLaunchWarning.open()
        }
    }
    WDialog {
        id: archiveLaunchWarning
        objectName: "archiveLaunchWarning"
        theme: root.theme
        title: root.footerEnglish ? "Unverified pack archive" : "Непроверенный архив сборки"
        emblem: "Play"
        wrapHeading: true
        property string ticket: ""
        property string packTitle: ""
        // Outside clicks never approve; Escape or the title close button cancels.
        closePolicy: Popup.CloseOnEscape
        onOpened: archiveLaunchCancel.forceActiveFocus()
        onClosed: if (ticket) {
            root.vanillaClientControl?.answerArchiveLaunchWarning(ticket,false)
            ticket = ""
        }
        contentItem: ColumnLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true
                text: archiveLaunchWarning.packTitle
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: root.theme[14]
                font.bold: true
            }
            Label {
                objectName: "archiveLaunchRiskText"
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: root.theme[15]
                text: root.footerEnglish
                    ? "The source of this archive has not been verified. Mods can run code with your permissions. If you continue, you launch this pack at your own risk. Continue only if you trust the source."
                    : "Происхождение архива не подтверждено. Моды могут выполнять код с твоими правами. Если продолжишь, запускаешь сборку на свой страх и риск. Продолжай, только если доверяешь источнику."
            }
        }
        footer: RowLayout {
            Item { Layout.fillWidth: true }
            WButton {
                id: archiveLaunchCancel
                objectName: "archiveLaunchCancel"
                theme: root.theme
                text: root.footerEnglish ? "Cancel" : "Отмена"
                highlightedAction: true
                onClicked: archiveLaunchWarning.close()
            }
            WButton {
                objectName: "archiveLaunchAnyway"
                theme: root.theme
                text: root.footerEnglish ? "Launch anyway" : "Всё равно запустить"
                enabled: !!archiveLaunchWarning.ticket
                onClicked: {
                    const ticket = archiveLaunchWarning.ticket
                    archiveLaunchWarning.ticket = ""
                    archiveLaunchWarning.close()
                    if (ticket) root.vanillaClientControl?.answerArchiveLaunchWarning(ticket,true)
                }
            }
        }
    }
    WDialog {
        id: offlineForm
        objectName: "offlineGameProfile"
        theme: root.theme
        title: "Локальная игра"
        emblem: "Play"
        property string pendingPack: ""
        property string failure: ""
        readonly property string blockedReason: accountState.busy ? "Проверяю профиль…" :
            root.vanillaClientControl?.preparing ? "Готовлю файлы игры. «Играть» станет доступно после подготовки." :
            root.vanillaClientControl?.busy ? "Дождись завершения текущего запуска или проверки." : ""
        function saveAndPlay() {
            if (!offlineSave.enabled) return
            failure = ""
            if (!accountState.saveLocal(offlineNick.text,true)) {
                failure = accountState.notice || "Не удалось сохранить локальный профиль."
                return
            }
            const id = pendingPack
            if (!id || !root.vanillaClientControl.play(id,!root.vanillaClientControl.offlineReady(id))) {
                failure = root.vanillaClientControl?.notice || "Не удалось запустить эту сборку."
                return
            }
            accept()
        }
        contentItem: ColumnLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true; wrapMode: Text.Wrap; color: root.theme[15]
                text: "Одиночная игра без входа. Игровое время и достижения Wither не начисляются."
            }
            TextField {
                id: offlineNick
                objectName: "offlineGameNickname"
                Layout.fillWidth: true
                implicitHeight: 40
                leftPadding: 13; rightPadding: 13
                placeholderText: "Например, Ёжик_101"
                Accessible.name: "Ник для локальной игры"
                color: root.theme[14]; placeholderTextColor: root.theme[15]
                selectionColor: root.theme[16]; selectedTextColor: root.theme[17]
                selectByMouse: true
                maximumLength: 64
                background: Rectangle {
                    radius: 9; color: root.theme[4]
                    border.color: offlineNick.text.trim().length && !accountState.validNick(offlineNick.text) ? "#ee8787" :
                                  offlineNick.activeFocus ? root.theme[16] : root.theme[6]
                }
                onTextEdited: offlineForm.failure = ""
                onAccepted: offlineForm.saveAndPlay()
            }
            Label {
                Layout.fillWidth: true; wrapMode: Text.Wrap
                color: offlineForm.failure.length || (offlineNick.text.trim().length && !accountState.validNick(offlineNick.text)) ? "#ee9696" : root.theme[15]
                text: offlineForm.failure || (accountState.validNick(offlineNick.text) ? offlineForm.blockedReason : "") ||
                    "3–16 символов: русские или латинские буквы, цифры и подчёркивание."
            }
            WButton {
                id: offlineSave
                objectName: "offlineGameSave"
                Layout.alignment: Qt.AlignRight
                Layout.preferredWidth: 112
                implicitHeight: 36
                theme: root.theme
                highlightedAction: enabled
                wpfGlyph: "Play"
                font.weight: Font.DemiBold
                text: "Играть"
                enabled: !accountState.busy && !root.vanillaClientControl?.busy && accountState.validNick(offlineNick.text)
                onClicked: offlineForm.saveAndPlay()
            }
        }
        onOpened: offlineNick.forceActiveFocus()
        onClosed: { pendingPack = ""; failure = "" }
    }
    property bool previewAutoTick: true
    Timer {
        interval: 480; repeat: true
        running: root.previewAutoTick && root.libraryModel.runningJobs + root.libraryModel.queuedJobs + root.libraryModel.cleaningJobs > 0
        onTriggered: root.libraryModel.advancePreview()
    }
    function showPreview(title: string, kind: string) {
        if (kind === "atlasCreate" || kind === "atlasImport" || kind === "atlasModrinth") {
            if (root.libraryModel.readOnly || packEntry.visible || packEntry.inspectingArchive ||
                (kind === "atlasModrinth" && !root.mrpackDownloadAvailable && !root.libraryModel.fixtureMode)) return
            packEntry.showEntry()
            if (kind === "atlasImport") packEntry.showArchive(false)
            else if (kind === "atlasModrinth") packEntry.showCatalogue()
            else packEntry.chooseCreate()
            return
        }
        if (kind === "tour") { openGuide(); return }
        if (kind === "create") { if(!root.libraryModel.readOnly) packEntry.showEntry(); return }
        if (kind === "friendsExportZip") { root.openFriendsZipExport(); return }
        if (kind === "friendsImportZip") { packEntry.openFriendZip(); return }
        if (kind === "updates") { root.openPackAction(kind,gameLibrary.selectedKey); return }
        if (kind === "publicFriend" || kind === "publicOwn" || kind === "publicNickname" || kind === "requestProfile") {
            if (!root.witherTime || !(kind === "publicOwn" ? root.witherTime.openOwnPublicPreview() :
                 kind === "requestProfile" ? root.witherTime.openRequestProfile(title) :
                 kind === "publicNickname" ? root.witherTime.openPublicNickname(title) : root.witherTime.openPublicFriend(title))) return
            profileDialog.mode = "public"
            profileDialog.livePublic = true
            profileDialog.resetControls()
            profileDialog.open()
            return
        }
        if (kind === "workshop" || kind === "public") {
            profileDialog.livePublic = false
            profileDialog.mode = kind
            if (kind === "public") {
                profileDialog.nickname = title
                profileDialog.friendData = socialState.friends.find(f=>f.nick===title) || null
                profileDialog.friendBackdrop = profileDialog.friendData?.art || ""
            }
            profileDialog.resetControls()
            profileDialog.open()
            return
        }
        if (kind === "profile-pack") { root.navigate("library",()=>{ gameLibrary.edition=0; gameLibrary.filter=0; gameLibrary.clearSearch(); gameLibrary.choosePack(title); gameLibrary.positionViewAtBeginning() }); return }
        if (kind === "achievements") { root.currentPage = "achievements"; return }
        previewDialog.title = title
        previewDialog.kind = kind

        previewDialog.open()
    }

    Rectangle {
        id: topChrome
        z: 5
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        height: 48
        color: root.theme[10]
        border.color: root.theme[5]
        DragHandler { target: null; enabled: Qt.platform.os === "windows" && !root.useNativeChrome; onActiveChanged: if (active) root.startSystemMove() }
        TapHandler { enabled: Qt.platform.os === "windows" && !root.useNativeChrome; onDoubleTapped: root.toggleMaximized() }
        WinterTrim { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 16; style: 2; visible: root.winter && (!root.activeSeasonId || root.activeSeasonId === "winter") }
        SeasonalChrome {
            objectName: "seasonalChrome"
            x: Math.max(parent.width * .42, brandRow.x + brandRow.width + 16)
            anchors.top: parent.top
            width: Math.max(0, Math.min(337, headerActions.x - x - 12))
            height: parent.height
            scene: "chrome"
            seasonId: width >= 105 ? root.activeSeasonId : ""
            animated: root.interfaceMotion
        }
        RowLayout {
            id: brandRow
            anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter; anchors.leftMargin: 22; anchors.verticalCenterOffset: 1; spacing: 9
            Image {
                objectName: "witherBrandMark"
                source: "assets/WitherBrand.png"; fillMode: Image.PreserveAspectFit
                Layout.preferredWidth: 27; Layout.preferredHeight: 27
                readonly property int pixelEdge: Math.max(1, Math.round(27 * (Screen.devicePixelRatio || 1)))
                sourceSize: Qt.size(pixelEdge,pixelEdge); smooth: false; mipmap: false
            }
            Label { text: "Wither"; font.pixelSize: 13; font.weight: Font.DemiBold; color: root.theme[14] }

            Control {
                id: seasonBadge
                objectName: "seasonalChromeBadge"
                readonly property string seasonTitle: root.footerEnglish ? launcherPrefs.selectedSeasonNameEn : launcherPrefs.selectedSeasonName
                readonly property real room: Math.max(0, Math.min(290, headerActions.x - brandRow.x - x - 18))
                readonly property bool showExpiry: !!root.seasonalExpiry &&
                    room >= 16 + seasonTitleLabel.implicitWidth + endDate.implicitWidth + 40
                visible: !!root.activeSeasonId && room >= 48
                leftPadding: 7; rightPadding: 7
                topPadding: 0; bottomPadding: 0
                Layout.preferredHeight: 25
                Layout.preferredWidth: Math.min(room, 16 + seasonTitleLabel.implicitWidth +
                    (showExpiry ? endDate.implicitWidth + 21 : 0) + 20)
                Layout.minimumWidth: 0
                Accessible.name: seasonTitle + (root.seasonalExpiry ? " · " + root.seasonalExpiry : "")
                background: Rectangle {
                    radius: 7
                    color: ({ spring:"#391f37",summer:"#103938",autumn:"#40251e",winter:"#1d3957" })[root.activeSeasonId] || "transparent"
                    border.color: Qt.alpha(root.theme[16], .31)
                }
                contentItem: Item {
                    RowLayout {
                        id: seasonBadgeLine
                        objectName: "seasonalBadgeLine"
                        anchors.centerIn: parent
                        width: Math.min(parent.width, implicitWidth)
                        spacing: 6
                        Image {
                            id: seasonIcon; source: root.seasonalIcon
                            Layout.preferredWidth: 16; Layout.preferredHeight: 16; Layout.alignment: Qt.AlignVCenter
                            fillMode: Image.PreserveAspectFit
                        }
                        Label {
                            id: seasonTitleLabel
                            objectName: "seasonalBadgeTitle"
                            text: seasonBadge.seasonTitle; elide: Text.ElideRight; Layout.fillWidth: true; Layout.minimumWidth: 0
                            Layout.alignment: Qt.AlignVCenter; verticalAlignment: Text.AlignVCenter
                            fontSizeMode: Text.HorizontalFit; minimumPixelSize: 8
                            color: root.theme[16]; font.pixelSize: root.width <= 870 ? 10 : 12; font.weight: Font.DemiBold
                        }
                        Rectangle { visible: seasonBadge.showExpiry; Layout.preferredWidth: 3; Layout.preferredHeight: 3; Layout.alignment: Qt.AlignVCenter; radius: 2; color: root.theme[15] }
                        Label {
                            id: endDate
                            objectName: "seasonalExpiryLabel"
                            visible: seasonBadge.showExpiry; text: root.seasonalExpiry
                            Layout.alignment: Qt.AlignVCenter; verticalAlignment: Text.AlignVCenter
                            color: root.theme[15]; font.pixelSize: 11
                        }
                    }
                }
            }
        }
        RowLayout {
            id: headerActions
            objectName: "launcherHeaderActions"
            anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
            spacing: 5
            Label {
                objectName: "launcherVersionBadge"
                visible: !!text
                text: root.visualVersion; textFormat: Text.PlainText
                Accessible.name: (root.footerEnglish ? "Wither version " : "Версия Wither ") + text
                color: root.theme[16]; font.pixelSize: 10; leftPadding: 8; rightPadding: 8; topPadding: 3; bottomPadding: 3
                background: Rectangle { radius: 8; color: root.theme[4]; border.color: root.theme[5] }
            }
            WButton {
                id: launcherUpgrade
                objectName: "launcherHeaderUpdateArrow"
                theme: root.theme
                visible: root.launcherUpdateOfferSource?.hasVerifiedOffer === true &&
                         (root.launcherUpdateOfferSource?.stagingSupported === true || root.launcherUpdateOfferSource?.opensReleasePage === true) &&
                         root.launcherUpdateOfferSource?.state !== 10
                enabled: visible && ![2,6,9,13].includes(root.launcherUpdateOfferSource?.state)
                implicitWidth: 29; implicitHeight: 28
                Layout.rightMargin: 1
                readonly property bool inEnglish: launcherPrefs.committed.language===1
                readonly property bool onLight: Qt.colorEqual(root.theme[16],"#00695e")
                readonly property color successInk: onLight ? "#205941" : "#a9dec4"
                function tint(base: color,tone: color,amount: real): color {
                    return Qt.rgba(base.r+(tone.r-base.r)*amount,base.g+(tone.g-base.g)*amount,base.b+(tone.b-base.b)*amount,1)
                }
                Accessible.name: (root.launcherUpdateOfferSource?.opensReleasePage === true
                                  ? (inEnglish ? "Open Wither on GitHub, version " : "Открыть Wither на GitHub, версия ")
                                  : (inEnglish ? "Update Wither to version " : "Обновить Wither до версии ")) +
                                    (root.launcherUpdateOfferSource?.availableVersion || "")
                background: Rectangle {
                    radius: 8
                    color: launcherUpgrade.tint(root.theme[3],launcherUpgrade.successInk,
                        (launcherUpgrade.onLight ? .08 : .18)+(launcherUpgrade.hovered && launcherUpgrade.enabled ? .09 : 0))
                    border.color: launcherUpgrade.activeFocus ? root.theme[16] : launcherUpgrade.tint(root.theme[6],launcherUpgrade.successInk,.32)
                    opacity: launcherUpgrade.enabled ? 1 : .58
                }
                contentItem: Item {
                    WpfVectorPaint {
                        objectName: "launcherHeaderUpdateGlyph"
                        anchors.centerIn: parent; width: 16; height: 16
                        ink: launcherUpgrade.successInk
                        paths: [["","M12,3 V14 M8,10 L12,14 L16,10 M5,16 V20 H19 V16"]]
                        penWidth: 1.8
                    }
                }
                WitherHint {
                    visible: launcherUpgrade.hovered
                    text: [6,9,13].includes(root.launcherUpdateOfferSource?.state) ?
                        (launcherUpgrade.inEnglish ? "Preparing the update…" : "Подготовка обновления…") :
                        ([8,11,14].includes(root.launcherUpdateOfferSource?.state) ?
                          (launcherUpgrade.inEnglish ? "Update failed. Click to retry." : "Обновление не удалось. Нажми, чтобы повторить.") : launcherUpgrade.Accessible.name)
                }
                onClicked: if(enabled) root.openLauncherUpdate()
            }
            WButton {
                theme: root.theme; flatRail: true; implicitHeight: 28; implicitWidth: 29
                visible: root.serverArea && Qt.platform.os === "windows"
                Accessible.name: root.footerEnglish ? "Server settings" : "Настройки серверов"
                WitherHint { visible: parent.hovered; text: parent.Accessible.name }
                contentItem: Item { LibraryGlyph { anchors.centerIn: parent; name: "Gear"; ink: root.theme[15] } }
                onClicked: root.openServerSettings()
            }
            WButton {
                theme: root.theme; flatRail: true; implicitHeight: 28; implicitWidth: 29
                visible: !root.serverArea; Accessible.name: "Открыть копию списка сборок"
                WitherHint { visible: parent.hovered; text: "Открыть копию списка сборок" }
                contentItem: Item { LibraryGlyph { anchors.centerIn: parent; name: "Folder"; ink: root.theme[15] } }
                onClicked: openIndex.open()
            }
            Item { visible: Qt.platform.os === "windows"; Layout.preferredWidth: 3 }
            Repeater {
                model: [{color:"#ffbd44",symbol:"−",title:"Свернуть"},{color:"#2ac95d",symbol:"+",title:"Развернуть или восстановить"},{color:"#ff6059",symbol:"×",title:"Закрыть"}]
                delegate: Button {
                    required property int index
                    required property var modelData
                    visible: Qt.platform.os === "windows"
                    Layout.preferredWidth: 20; Layout.preferredHeight: 28
                    padding: 0; hoverEnabled: true
                    Accessible.name: modelData.title
                    WitherHint { visible: parent.hovered; text: parent.modelData.title }
                    background: Item { Rectangle { anchors.centerIn: parent; width: 13; height: 13; radius: 7; color: parent.parent.modelData.color } }
                    contentItem: Item {}
                    onClicked: { if (index === 0) root.showMinimized(); else if (index === 1) root.toggleMaximized(); else root.close() }
                }
            }
        }
    }
    // Keep the selected surface fixed. Animate a solid tint's opacity instead of
    // interpolating a colour to transparent; quick reversals retain the current opacity.
    component WorkspaceTab: WButton {
        id: tab
        property string tabGlyph
        leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
        contentItem: Item {
            LibraryGlyph {
                visible: (parent.width - workspaceCaption.implicitWidth) / 2 >= 25
                anchors.left: parent.left; anchors.leftMargin: 7; anchors.verticalCenter: parent.verticalCenter
                width: 13; height: 13; name: tab.tabGlyph
                ink: tab.selected ? root.theme[17] : root.theme[15]
            }
            WitherDisplayTitle {
                id: workspaceCaption
                objectName: tab.objectName + "Caption"
                anchors.centerIn: parent; text: tab.text; wrapMode: Text.NoWrap
                font.pixelSize: tab.width < 69 ? 10 : 11
                color: tab.selected ? root.theme[17] : root.theme[15]
            }
        }
        topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
        background: Rectangle {
            radius: 7
            color: tab.hovered ? tab.theme[12] : "transparent"
            gradient: tab.selected ? tabFill : null
            border.color: tab.visualFocus ? tab.theme[16] : tab.selected ? Wpf.tone(tab.theme,"#e4caff") : "transparent"
            Gradient {
                id: tabFill
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Wpf.tone(tab.theme,"#f3d3fb") }
                GradientStop { position: 1; color: Wpf.tone(tab.theme,"#cdaaf4") }
            }
            Rectangle {
                anchors.fill: parent; radius: parent.radius
                color: tab.theme[17]; opacity: tab.down ? .16 : 0
                Behavior on opacity { enabled: tab.animateControl; NumberAnimation { duration: 85 } }
            }
        }
    }
    function railInk(base: color, accent: color, amount: real): color {
        return Qt.rgba(base.r+(accent.r-base.r)*amount, base.g+(accent.g-base.g)*amount,
                       base.b+(accent.b-base.b)*amount, 1)
    }
    component SidebarButton: WButton {
        id: side
        property bool navRow: false
        readonly property color railLabelInk: root.railInk(theme[14],theme[16],selected ? 0.80 : hovered ? 0.52 : 0.22)
        readonly property color railIconInk: root.railInk(theme[15],theme[16],selected ? 0.90 : hovered ? 0.62 : 0.40)
        font.weight: Font.DemiBold
        background: Rectangle {
            objectName: "sidebarButtonSurface"
            radius: 8
            color: side.selected ? Wpf.tone(side.theme,root.serverArea ? "#332743" : "#443551") : side.navRow ? "transparent" : Wpf.tone(side.theme,"#2b2537")
            Rectangle {
                objectName: "sidebarHoverTint"
                anchors.fill: parent; radius: parent.radius
                color: side.selected ? side.theme[16] : side.theme[12]
                opacity: side.enabled && side.hovered && !side.down ? (side.selected ? .12 : 1) : 0
                Behavior on opacity {
                    enabled: side.animateControl && side.enabled
                    NumberAnimation { duration: 110; easing.type: Easing.OutQuad }
                }
            }
            Rectangle {
                objectName: "sidebarPressTint"
                anchors.fill: parent; radius: parent.radius
                color: side.theme[16]
                opacity: side.enabled && side.down ? .23 : 0
                Behavior on opacity {
                    enabled: side.animateControl && side.enabled
                    NumberAnimation { duration: 85; easing.type: Easing.OutQuad }
                }
            }
            Rectangle {
                anchors.fill: parent; radius: parent.radius; color: "transparent"
                border.color: side.activeFocus && side.focusReason !== Qt.MouseFocusReason ? side.theme[16] :
                    side.navRow ? (side.selected && root.serverArea ? side.theme[6] : "transparent") : side.theme[7]
            }
        }
    }
    Item {
        id: workspaceSurface
        anchors.fill: parent
        anchors.topMargin: 48
        anchors.bottomMargin: 36
        Rectangle { anchors.fill: parent; color: root.serverArea ? root.theme[1] : root.theme[0] }
        SeasonalChrome {
            objectName: "seasonalWorkspace"
            x: workspaceColumn.x
            width: workspaceColumn.width
            height: workspaceColumn.height
            scene: "sky"
            serverScene: root.serverArea
            selectedPack: !root.serverArea && gameLibrary.edition===0 && !!gameLibrary.selected.id
            seasonId: root.currentPage === "library" || root.currentPage === "server-catalogue" ? root.activeSeasonId : ""
            animated: root.interfaceMotion
        }
        RowLayout {
        id: workspaceRail
        readonly property bool narrowGame: !root.serverArea && root.width <= 870
        readonly property bool shortGame: !root.serverArea && root.height < 680
        anchors.fill: parent
        anchors.bottomMargin: root.workspaceFooterHeight - 36
        spacing: 0
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: root.currentPage === "servers" && !root.serverSettingsOnly && root.width <= 870 ? 154
                : !root.serverArea && root.width <= 870 ? 168 : root.width <= 1100 ? 178 : 224
            color: root.activeSeasonId ? root.theme[4] : Wpf.tone(root.theme,"#1b1825")
            Rectangle { anchors.right: parent.right; height: parent.height; width: 1; color: Wpf.softRim(parent.color, root.serverArea ? root.theme[5] : Wpf.tone(root.theme,"#393448"), .72) }
            SeasonalChrome {
                objectName: "seasonalSidebar"
                anchors.horizontalCenter: parent.horizontalCenter
                readonly property real freeRail: Math.max(0,railNavigation.height - railNavigation.contentHeight)
                y: railNavigation.parent.y + railNavigation.y + railNavigation.height - height
                width: Math.min(222, parent.width - 4)
                height: Math.min(198,freeRail)
                scene: "sidebar"
                seasonId: freeRail >= 78 ? root.activeSeasonId : ""
                animated: root.interfaceMotion
            }
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                anchors.rightMargin: 15
                anchors.topMargin: workspaceRail.shortGame ? 9 : root.currentPage === "server-catalogue" || root.serverSettingsOnly && root.serverArea ? 20 : root.serverArea ? 14 : 18
                anchors.bottomMargin: workspaceRail.shortGame ? 8 : 16
                spacing: workspaceRail.shortGame ? 4 : 8
                Rectangle {
                    id: workspaceSwitcher
                    objectName: "WorkspaceSwitcher"
                    Layout.fillWidth: true; Layout.preferredHeight: 33; radius: 9
                    color: Wpf.tone(root.theme,"#191622"); border.color: Wpf.tone(root.theme,"#4b3b5f")
                    RowLayout {
                        anchors.fill: parent; anchors.margins: 3; spacing: 3
                        WorkspaceTab {
                            id: gameModeButton
                            objectName: "gameModeButton"; theme: root.theme; text: root.footerEnglish ? "Game" : "Игра"
                            selected: !root.serverArea; highlightedAction: selected; flatRail: true
                            Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.minimumWidth: 0; Layout.preferredHeight: 27
                            tabGlyph: "Gamepad"
                            onClicked: root.switchWorkspace(false)
                        }
                        WorkspaceTab {
                            id: serverModeButton
                            objectName: "serverModeButton"; theme: root.theme; text: root.footerEnglish ? "Servers" : "Серверы"
                            selected: root.serverArea; highlightedAction: selected; flatRail: true
                            Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.minimumWidth: 0; Layout.preferredHeight: 27
                            tabGlyph: "Layers"
                            onClicked: root.switchWorkspace(true)
                        }
                    }
                }
                SidebarButton {
                    visible: root.currentPage === "servers" && !root.serverSettingsOnly
                    objectName: "serverBackToCatalogue"
                    Layout.fillWidth: true; theme: root.theme; text: root.footerEnglish ? "All servers" : "Все серверы"; leadingText: true
                    implicitHeight: 30; leftPadding: 8
                    contentItem: RowLayout {
                        spacing: 7
                        LibraryGlyph { name: "Back"; width: 14; height: 14; ink: root.theme[15] }
                        Label { Layout.fillWidth: true; text: root.footerEnglish ? "All servers" : "Все серверы"; color: root.theme[14] }
                    }
                    onClicked: root.currentPage = "server-catalogue"
                }
                Rectangle {
                    visible: root.currentPage === "servers" && !root.serverSettingsOnly
                    Layout.fillWidth: true; Layout.leftMargin: 4; Layout.rightMargin: 4
                    implicitHeight: Math.max(46, serverIdentityText.implicitHeight + 16); radius: 10; color: root.theme[13]; border.color: root.theme[6]
                    RowLayout {
                        anchors.fill: parent; anchors.margins: 8; spacing: 8
                        Rectangle {
                            Layout.preferredWidth: 28; Layout.preferredHeight: 28; radius: 7; color: root.theme[11]
                            LibraryGlyph { anchors.centerIn: parent; name: "Layers"; ink: root.theme[16] }
                        }
                        ColumnLayout {
                            id: serverIdentityText
                            Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 2
                            Label { Layout.fillWidth: true; text: serverFixture.name; color: root.theme[14]; font.pixelSize: 12; font.bold: true; elide: Text.ElideNone; wrapMode: Text.Wrap; maximumLineCount: 3; clip: true; textFormat: Text.PlainText }
                            Label { Layout.fillWidth: true; text: root.vanillaServerControl ? root.vanillaServerControl.loader : "Vanilla"; color: root.theme[15]; font.pixelSize: 10 }
                        }
                    }
                }
                ListView {
                    clip: true
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: root.serverArea ? 4 : workspaceRail.shortGame ? 1 : 3
                    id: railNavigation
                    objectName: "workspaceNavigation"
                    ScrollBar.vertical: ScrollBar { width: 12; padding: 5; visible: size < 1; contentItem: Rectangle { implicitWidth: 2; radius: 1; color: root.theme[15] } }
                    model: root.currentPage === "server-catalogue" || (root.currentPage === "servers" && root.serverSettingsOnly) ? root.serverCatalogueRows
                        : root.currentPage === "servers" ? [{tab:-1,title:"СЕРВЕР"},{tab:0,title:"Обзор",glyph:"Grid"},{tab:1,title:"Консоль",glyph:"Terminal"},
                            {tab:-1,title:"КОНФИГУРАЦИЯ"},{tab:3,title:"Запуск и Java",glyph:"Settings"},{tab:4,title:"Мир и сеть",glyph:"World"},
                            {tab:-1,title:"УПРАВЛЕНИЕ"},{tab:5,title:"Игроки",glyph:"Players"},{tab:2,title:"Моды и плагины",glyph:"Layers"},
                            {tab:-1,title:"ДАННЫЕ"},{tab:6,title:"Файлы",glyph:"File"},{tab:7,title:"Копии",glyph:"Archive"},
                            {tab:8,title:"Планировщик",glyph:"Clock"},{tab:9,title:"Журналы",glyph:"File"},
                            {tab:-1,title:"ПРИЛОЖЕНИЕ"},{tab:10,title:"Настройки",glyph:"Settings"}] : [{tab:-1,title:"ЛАУНЧЕР"}, {key:"library", title:"Библиотека",glyph:"Layers"}, {key:"friends",title:"Друзья",glyph:"Players"},
                            {key:"journals",title:"Журналы",glyph:"Terminal"}, {key:"screenshots",title:"Скриншоты",glyph:"Folder"},
                            {tab:-1,title:"ПРОФИЛЬ"}, {key:"profile",title:"Мой профиль",glyph:"Players"},
                            {key:"achievements",title:"Достижения",glyph:"Star"}]
                    delegate: Item {
                        id: rail
                        required property var modelData
                        width: ListView.view.width - (ListView.view.contentHeight > ListView.view.height ? 12 : 0)
                        height: rowLoader.height
                        Loader {
                            id: rowLoader
                            width: rail.width

                            sourceComponent: rail.modelData.tab === -1 ? groupHeader : railButton
                        }
                        Component {
                            id: groupHeader
                            Item {
                                implicitHeight: workspaceRail.shortGame ? 19 : rail.modelData.divider ? 43 : !root.serverArea && rail.modelData.title === "ПРОФИЛЬ" ? 43 : root.serverArea ? 23 : 24
                                Rectangle { visible: !workspaceRail.shortGame && (!!rail.modelData.divider || (!root.serverArea && rail.modelData.title === "ПРОФИЛЬ")); x: 5; y: 10; width: parent.width-10; height: 1; color: root.theme[5] }
                                Label { x: 10; anchors.bottom: parent.bottom; anchors.bottomMargin: 3; text: root.serverRailText(rail.modelData); color: root.railInk(root.theme[15],root.theme[16],0.57); font.pixelSize: 10; font.letterSpacing: 1.65; font.bold: true }
                            }
                        }
                        Component {
                            id: railButton
                            SidebarButton {
                                id: routeButton
                                navRow: true
                                theme: root.theme
                                objectName: "workspaceNav-" + (rail.modelData.key || String(rail.modelData.tab))
                                text: root.serverRailText(rail.modelData)
                                leadingText: true
                                flatRail: true
                                readonly property bool serverName: rail.modelData.key === "server-detail"
                                implicitHeight: serverName ? Math.max(37,railTitle.implicitHeight+13) :
                                    root.currentPage === "servers" && !root.serverSettingsOnly ? 30 : workspaceRail.shortGame ? 28 : (!root.serverArea && root.width < 1050 ? 34 : 39)
                                leftPadding: 11; rightPadding: workspaceRail.narrowGame ? 1 : 11
                                contentItem: RowLayout {
                                    spacing: 8
                                    LibraryGlyph { Layout.preferredWidth: 16; Layout.preferredHeight: 16; Layout.rightMargin: 2; visible: !!rail.modelData.glyph; name: rail.modelData.glyph || ""; ink: routeButton.railIconInk }
                                    Label {
                                        id: railTitle
                                        Layout.fillWidth: true; text: root.serverRailText(rail.modelData); textFormat: Text.PlainText
                                        font.pixelSize: root.serverArea || root.width < 1050 ? 12 : 14
                                        font.weight: routeButton.selected ? Font.Bold : Font.DemiBold; color: routeButton.railLabelInk
                                        elide: root.serverArea || root.width < 1050 ? Text.ElideNone : Text.ElideRight
                                        wrapMode: root.serverArea || root.width < 1050 ? Text.WordWrap : Text.NoWrap
                                        maximumLineCount: 3
                                    }
                                    Rectangle {
                                        visible: rail.modelData.key === "server-detail"
                                        Layout.preferredWidth: 7; Layout.preferredHeight: 7; radius: 4
                                        color: rail.modelData.running ? "#77dda5" : "#a1afbb"
                                    }
                                    Image {
                                        visible: !!root.activeSeasonId && routeButton.selected &&
                                            (rail.modelData.key === "library" || rail.modelData.key === "server-catalogue") && !workspaceRail.narrowGame
                                        source: visible ? root.seasonalIcon : ""
                                        Layout.preferredWidth: 17; Layout.preferredHeight: 17
                                        fillMode: Image.PreserveAspectFit
                                    }
                                    Label { visible: rail.modelData.key === "achievements"; text: "β"; color: routeButton.railIconInk; font.weight: Font.DemiBold }
                                }
                                selected: serverName ? !!rail.modelData.active : root.currentPage === "servers" ? (root.serverSettingsOnly ? rail.modelData.key === "server-settings" : otherPage.tab === rail.modelData.tab) : root.currentPage === rail.modelData.key
                                function openSelectedServer() {
                                    if (rail.modelData.key === "server-detail" && (!root.vanillaServerControl ||
                                        root.vanillaServerControl.selectedProfile === rail.modelData.id ||
                                        root.vanillaServerControl.selectProfile(rail.modelData.id)))
                                        root.openServer(0)
                                }
                                onDoubleClicked: openSelectedServer()
                                Keys.onReturnPressed: event => {
                                    if (rail.modelData.key === "server-detail") { openSelectedServer(); event.accepted = true }
                                    else event.accepted = false
                                }
                                onClicked: {
                                    if (root.currentPage === "servers" && !root.serverSettingsOnly) otherPage.tab = rail.modelData.tab
                                    else if (rail.modelData.key === "server-detail") {
                                        if (root.vanillaServerControl && rail.modelData.id)
                                            root.vanillaServerControl.selectProfile(rail.modelData.id)
                                    } else if (rail.modelData.key === "server-settings") root.openServerSettings()
                                    else root.navigate(rail.modelData.key, null)
                                }
                            }
                        }
                    }
                }
                SidebarButton {
                    id: notificationBell
                    objectName: "witherNotifications"; visible: !root.serverArea && accountState.online; Layout.fillWidth: true
                    theme: root.theme; text: "Уведомления"; leadingText: true; implicitHeight: 27; font.pixelSize: 10; leftPadding: 8
                    Accessible.name: root.noticeRequests>0 ? "Заявок: " + root.noticeRequests + " · сообщений: " + socialState.unreadTotal :
                        socialState.unreadTotal>0 ? "Непрочитанных сообщений: " + socialState.unreadTotal : "Уведомления"
                    contentItem: RowLayout {
                        spacing: 7
                        LibraryGlyph { name: "Bell"; width: 14; height: 14; ink: root.theme[14] }
                        Label { Layout.fillWidth: true; text: "Уведомления"; color: root.theme[14]; font.pixelSize: 10; font.weight: Font.DemiBold }
                        Label {
                            objectName: "witherUnreadBadge"; visible: root.noticeCount>0; text: socialState.unreadLabel(root.noticeCount)
                            color: root.theme[14]; font.pixelSize: 10; font.bold: true; leftPadding: 5; rightPadding: 5
                            background: Rectangle { radius: 6; color: root.theme[13] }
                        }
                    }
                    onClicked: {
                        if (root.profileFixtureMode) root.navigate("friends",()=>{otherPage.tab=3})
                        else {
                            notificationMenu.open()
                            if (root.witherTime?.unreadStatus!==1) root.witherTime?.refreshUnreadNotifications()
                        }
                    }
                    WMenu {
                        id: notificationMenu
                        objectName: "FriendsNotificationMenu"
                        theme: root.theme
                        x: 0; y: -height
                        width: 250
                        MenuItem {
                            objectName: "FriendsNotificationRequestItem"
                            text: "Входящие заявки · "+root.noticeRequests
                            visible: root.noticeRequests>0
                            height: visible ? implicitHeight : 0
                            onTriggered: root.navigate("friends",()=>{otherPage.tab=3})
                        }
                        Instantiator {
                            model: root.noticeRows.slice(0,100)
                            onObjectAdded: (index,item) => notificationMenu.insertItem(index+1,item)
                            onObjectRemoved: (index,item) => notificationMenu.removeItem(item)
                            delegate: MenuItem {
                                id: entry
                                required property var modelData
                                objectName: "NoticeChat-"+modelData.id
                                text: (modelData.name || "Друг") + "  ·  " + modelData.count
                                contentItem: Label {
                                    text: entry.text; textFormat: Text.PlainText
                                    elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
                                    color: entry.highlighted ? root.theme[17] : root.theme[14]
                                }
                                onTriggered: root.openNotificationChat(modelData.id,true)
                            }
                        }
                        MenuItem {
                            objectName: "FriendsNotificationEmpty"
                            visible: !root.noticeRows.length
                            height: visible ? implicitHeight : 0
                            enabled: false
                            text: root.witherTime?.unreadStatus===1 ? "Новых сообщений нет" :
                                root.witherTime?.unreadStatus===2 ? "Уведомления пока недоступны" : "Проверяю сообщения…"
                        }
                        MenuItem {
                            visible: root.noticeRows.length>100
                            height: visible ? implicitHeight : 0
                            text: "Открыть список друзей"
                            onTriggered: root.navigate("friends",()=>{otherPage.tab=0})
                        }
                    }
                }
                SidebarButton { objectName: "railFriendsInGame"; visible: !root.serverArea; Layout.fillWidth: true; theme: root.theme; text: "Друзья в игре"; leadingText: true; implicitHeight: 27; font.pixelSize: 10; leftPadding: 8; contentItem: RowLayout { spacing: 7; LibraryGlyph { name: "Players"; width: 14; height: 14; ink: root.theme[14] } Label { Layout.fillWidth: true; text: "Друзья в игре"; color: root.theme[14]; font.pixelSize: 10; font.weight: Font.DemiBold } } onClicked: root.navigate("friends",()=>{otherPage.tab=1})
                    Label { objectName: "railFriendsPlayingCount"; anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; text: accountState.online && (root.profileFixtureMode || socialState.liveReady) ? String(socialState.playingCount) : "–"; color: root.theme[14]; font.bold: true; font.pixelSize: 10; leftPadding: 6; rightPadding: 6; background: Rectangle { radius: 7; color: root.theme[13] } }
                }
                SidebarButton {
                    id: railProfile; Layout.topMargin: workspaceRail.shortGame ? 1 : 3; objectName: "railProfileShortcut"; visible: !root.serverArea; Layout.fillWidth: true; theme: root.theme; implicitHeight: Math.max((root.width < 1050) ? 46 : 50, railIdentityText.implicitHeight + topPadding + bottomPadding + 4)
                    leftPadding: 9; rightPadding: (root.width < 1050) ? 5 : 9; topPadding: 5; bottomPadding: 5; Accessible.name: "Мой профиль"
                    onClicked: root.navigate("profile", null)
                    contentItem: RowLayout {
                        spacing: 8
                        Rectangle {
                            Layout.preferredWidth: workspaceRail.shortGame ? 27 : (root.width < 1050) ? 30 : 34; Layout.preferredHeight: Layout.preferredWidth
                            radius: 7; color: root.theme[13]; border.color: root.theme[6]
                            Image {
                                objectName: "railVerifiedSkin"; id: railFace
                                anchors.fill: parent; anchors.margins: 3; source: root.ownVerifiedSkin?.face || ""
                                fillMode: Image.PreserveAspectFit; smooth: false
                                visible: status === Image.Ready
                            }
                            LibraryGlyph { visible: !railFace.visible; anchors.centerIn: parent; name: "Players"; ink: root.theme[15] }
                            RankBadge { objectName: "railFounderFrame"; logicalEdge: workspaceRail.shortGame ? 27 : (root.width < 1050) ? 30 : 34; anchors.fill: parent; visible: root.ownFounderFrame; level: 1; creatorFrame: true }
                        }
                        ColumnLayout { id: railIdentityText; Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 2
                            GridLayout {
                                columns: root.width < 1050 && !workspaceRail.shortGame ? 1 : 2
                                Layout.fillWidth: true; columnSpacing: 3; rowSpacing: 1
                                Label {
                                    id: railNickname
                                    Layout.fillWidth: true; Layout.minimumWidth: 0
                                    wrapMode: (root.width < 1050) ? Text.Wrap : Text.NoWrap
                                    elide: !root.serverArea && root.width < 1050 ? Text.ElideNone : Text.ElideRight
                                    maximumLineCount: (root.width < 1050) ? 2 : 1
                                    clip: (root.width < 1050)
                                    Accessible.name: railNickname.text
                                    ToolTip.visible: railProfile.hovered && railNickname.truncated
                                    ToolTip.text: railNickname.text
                                    text: accountState.online || accountState.offline ? accountState.nickname : "Мой профиль"
                                    textFormat: Text.PlainText; color: progressState.rank?.badge === "creator" ? "#FFCF85" : root.theme[14]
                                    font.pixelSize: (root.width < 1050) ? 11 : 12; font.weight: Font.DemiBold
                                }
                                RowLayout {
                                    visible: accountState.online && (progressState.available || root.ownFounderSeal)
                                    spacing: 3
                                    RankBadge { objectName: "railRankBadge"; visible: accountState.online && progressState.available; level: progressState.rank?.level || 0; Layout.preferredWidth: 19; Layout.preferredHeight: 19 }
                                    RankBadge { objectName: "railCreatorBadge"; visible: accountState.online && root.ownFounderSeal; creator: true; level: 1; Layout.preferredWidth: 19; Layout.preferredHeight: 19 }
                                }
                            }
                            Label {
                                Layout.fillWidth: true; Layout.minimumWidth: 0; wrapMode: Text.Wrap
                                objectName: "miniProfileTime"
                                text: accountState.online ? (progressState.timeAvailable ? root.miniDuration(progressState.totalSeconds) :
                                      root.ownOverview.totalSeconds !== undefined ? root.miniDuration(root.ownOverview.totalSeconds) : "—") + (workspaceRail.shortGame ? "" : " в Wither") :
                                      accountState.offline ? "Локальный профиль" : "0 мин на ПК"
                                color: root.theme[15]; font.pixelSize: 10
                            }
                            Label {
                                objectName: "railProfileJoined"
                                Layout.fillWidth: true; Layout.minimumWidth: 0; wrapMode: Text.Wrap; elide: Text.ElideNone
                                text: root.ownOverview.last || ""
                                textFormat: Text.PlainText
                                visible: !!text && !workspaceRail.shortGame
                                color: root.theme[15]; font.pixelSize: 9
                            }
                        }
                        LibraryGlyph { visible: !workspaceRail.narrowGame; name: "Chevron"; ink: root.theme[15]; Layout.preferredWidth: 12; Layout.preferredHeight: 12 }
                    }
                    WinterTrim { visible: root.winter; style: 1; width: parent.width-24; height: 12; anchors.horizontalCenter: parent.horizontalCenter; y: workspaceRail.shortGame ? -4 : -7 }
                }
                SidebarButton {
                    id: railLauncherSettings
                    objectName: "workspaceNav-settings"
                    visible: !root.serverArea
                    Layout.fillWidth: true
                    implicitHeight: 31
                    theme: root.theme; navRow: true; flatRail: true; leadingText: true
                    text: root.footerEnglish ? "Settings" : "Настройки"
                    selected: root.currentPage === "settings"
                    leftPadding: 10; rightPadding: 8
                    contentItem: RowLayout {
                        spacing: 8
                        LibraryGlyph { name: "Gear"; Layout.preferredWidth: 16; Layout.preferredHeight: 16; ink: railLauncherSettings.railIconInk }
                        Label {
                            Layout.fillWidth: true; text: railLauncherSettings.text; color: railLauncherSettings.railLabelInk
                            font.pixelSize: root.width < 1050 ? 12 : 14
                            font.weight: railLauncherSettings.selected ? Font.Bold : Font.DemiBold
                        }
                    }
                    onClicked: root.navigate("settings",null)
                }
                ColumnLayout {
                    visible: root.currentPage === "server-catalogue" || (root.serverArea && root.serverSettingsOnly)
                    Label { text: root.footerEnglish ? "Local setup" : "Локальная установка"; Layout.leftMargin: 10; font.pixelSize: 12; font.weight: Font.DemiBold; color: root.theme[14] }
                }
                Label { visible: root.currentPage === "servers" && !root.serverSettingsOnly; text: root.serverConsoleModel.running ? (root.footerEnglish ? "●  Running" : "●  Запущен") : (root.footerEnglish ? "○  Stopped" : "○  Остановлен"); color: root.theme[15]; leftPadding: 9; bottomPadding: 4 }
            }
        }
        ColumnLayout {
            id: workspaceColumn
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0
            StackLayout {
                id: workspaceStack
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: root.currentPage === "library" ? 0 : root.currentPage === "server-catalogue" ? 2 : 1
                Item {
                Library {
                    anchors.fill: parent
                    id: gameLibrary
                    atlasEnglish: root.footerEnglish
                    modrinthAvailable: root.mrpackDownloadAvailable || root.libraryModel.fixtureMode
                    archiveDropHost: archiveDropWorkspace
                    archiveDropEnabled: !root.serverArea && (root.currentPage !== "library" || edition === 0) &&
                        !packEntry.visible && !packDialog.visible && !guide.active && !guideWelcome.visible && !openIndex.visible && !(root.currentPage === "settings" && launcherPrefs.dirty) &&
                        !leaveSettings.visible && !profileDialog.visible && !discordReview.visible && !previewDialog.visible
                    archiveDropGuard: () => !root.trayBridge?.hasDialog()
                    windowsEditionStatus: root.windowsEditionStatus
                    objectName: "libraryPage"
                    libraryModel: root.libraryModel
                    vanillaClientControl: root.vanillaClientControl
                    microsoftProfileReady: accountState.online
                    offlineProfileReady: accountState.offline
                    motion: root.interfaceMotion
                    editionMotion: editionMotionLayer
                    winter: root.winter
                    theme: root.theme
                    onOpenRequested: openIndex.open()
                    onPackAction: (kind,id) => root.openPackAction(kind,id)
                    onModsDropped: (id, files) => packDialog.acceptLibraryModDrop(root.libraryModel.previewPack(id),files)
                    onArchiveDropped: files => root.enqueueDroppedArchives(files)
                    onPackSettings: function(name, minecraft, loader, memory, id) {
                        packDialog.packId = id
                        packDialog.packName = name
                        packDialog.minecraft = minecraft
                        packDialog.loader = loader
                        packDialog.memoryMiB = memory
                        packDialog.show("settings")
                    }
                    onPreviewAction: function(title, kind) { root.showPreview(title, kind) }
                }
                WorkspaceMotion {
                    id: editionMotionLayer
                    objectName: "editionMotion"
                    anchors.fill: gameLibrary
                    // The renderer is not a child of the source; it is composited separately.
                    z: 4
                    allowed: root.navigationMotion && root.currentPage === "library" && !workspaceMotion.running && !workspaceMotion.pending
                    edition: true
                    duration: 680
                    sourceSurface: gameLibrary
                    body: gameLibrary.editionBody
                    backing: root.theme[0]
                    themeIndex: root.paletteThemeIndex
                }
                }
                PreviewPage {
                    id: otherPage
                    objectName: "otherPage"
                    libraryModel: root.libraryModel; accountState: root.profileAccountState; skinRenderer: root.skinRenderer
                    ownFace: root.ownVerifiedSkin?.face || ""
                    friendsState: socialState
                    friendsZipNotice: root.friendsZipStatus
                    diagnosticsState: diagnosticsState
                    screenshotGallery: root.screenshotGallery
                    screenshotShareAvailable: accountState.online && !!root.witherTime
                    onScreenshotShare: (id,name) => shareRecipient.showFor(id,name,true)
                    launcherSettingsState: launcherPrefs; launcherUpdateSource: root.launcherUpdateOfferSource
                    settingsBridge: root.settingsBridge; launcherVersion: root.visualVersion; motion: root.interfaceMotion; winterDecoration: root.winter
                    journalReport: root.journalReport
                    progressState: progressState
                    theme: root.theme
                    serverConsoleModel: root.serverConsoleModel
                    serverPlayersModel: root.serverPlayersModel
                    serverFixture: serverFixture
                    onRequestServerPower: root.requestServerPower()
                    vanillaServerControl: root.vanillaServerControl
                    vanillaClientControl: root.vanillaClientControl
                    runningClientPack: root.vanillaClientControl?.runningId || ""
                    selectedClientPack: gameLibrary.selectedKey
                    onRequestCover: coverWizard.showFor(serverFixture.coverId, serverFixture.name)
                    themeNames: root.themeNames
                    currentTheme: launcherPrefs.seasonalActive ? launcherPrefs.seasonalIndex : root.currentTheme
                    onSelectTheme: index => {
                        if (launcherPrefs.setAppearance("theme",index)) root.currentTheme = launcherPrefs.committed.theme
                    }
                    backgroundOverride: profileDialog.equippedBackground
                    frameOverride: profileDialog.equippedFrame
                    ownOutfit: profileDialog.outfit
                    ownOverview: root.ownOverview
                    serverEnglish: root.footerEnglish
                    pageKey: root.currentPage === "library" || root.currentPage === "server-catalogue" ? "friends" : root.currentPage
                    onAction: function(title, kind) { root.showPreview(title, kind) }
                }
                ServerEntry {
                    id: entryPage
                    english: root.footerEnglish
                    versionCatalog: root.serverCreationVersions
                    objectName: "serverEntry"
                    theme: root.theme; running: root.serverConsoleModel.running; fixture: serverFixture
                    vanillaControl: root.vanillaServerControl
                    compact: root.width <= 1100; winter: root.winter
                    onOpenServer: tab => root.openServer(tab)
                    onToggleServer: root.requestServerPower()
                    onConfigureServer: label => setupWizard.showMode("setup", label)
                }
            }
        }
    }
    }
    Rectangle {
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                height: root.workspaceFooterHeight
                color: root.theme[10]; z: 4
                Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: root.theme[5] }
                GlobalLoadingStrip {
                    id: globalLoading
                    property string operationsKey: "[]"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.top
                    accent: root.theme[6]
                    trackColor: root.theme[5]
                    motion: root.interfaceMotion && root.visible && root.visibility !== Window.Minimized
                    english: root.footerEnglish
                    pending: [
                        root.libraryModel.wpfImportRunning ? (english ? "Importing launcher data" : "Импорт данных лаунчера") : "",
                        packEntry.visible && packEntry.catalogBusy ? (english ? "Loading the modpack catalog" : "Загрузка каталога сборок") : "",
                        root.vanillaClientControl?.busy ? (english ? "Preparing Minecraft" : "Подготовка Minecraft") : "",
                        root.vanillaServerControl?.busy ? (english ? "Preparing the server" : "Подготовка сервера") : "",
                        root.witherTime?.relayBusy ? (english ? "Transferring the modpack" : "Передача сборки") : "",
                        root.minecraftAuth?.skinUploadBusy ? (english ? "Uploading your skin" : "Загрузка скина") : "",
                        root.currentPage === "friends" && root.witherTime?.friendsBusy ? (english ? "Loading friends" : "Загрузка списка друзей") : ""
                    ]
                }
                RowLayout {
                    id: footerRow
                    readonly property bool compact: root.width <= 960
                    anchors.fill: parent
                    anchors.leftMargin: compact ? 12 : 18
                    anchors.rightMargin: 7
                    spacing: 0
                    // WPF MainWindow.xaml (FooterAchievementsButton) and MainWindow.ChatXp.cs.
                    WButton {
                        id: footerProfileButton
                        objectName: "footerOpenAchievements"
                        visible: !root.serverArea && accountState.online && progressState.available
                        theme: root.theme
                        text: root.footerEnglish ? "Wither profile" : "Профиль Wither"
                        implicitHeight: 36
                        implicitWidth: Math.ceil(footerProfileContent.implicitWidth) + leftPadding + rightPadding
                        leftPadding: 7; rightPadding: 7
                        topPadding: 2; bottomPadding: 2
                        Accessible.name: root.footerEnglish ? "Open achievements" : "Открыть достижения"
                        onClicked: root.navigate("achievements", null)
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                        background: Rectangle {
                            radius: 10
                            color: footerProfileButton.down ? Qt.tint(Wpf.tone(root.theme, "#30253B"), Qt.alpha(root.theme[16], .18)) :
                                   footerProfileButton.hovered ? Qt.tint(Wpf.tone(root.theme, "#30253B"), Qt.alpha(root.theme[16], .09)) :
                                   Wpf.tone(root.theme, "#30253B")
                            border.color: footerProfileButton.activeFocus || footerProfileButton.hovered ? root.theme[6] : Wpf.tone(root.theme, "#5A4668")
                            Behavior on color { enabled: root.interfaceMotion; ColorAnimation { duration: 125 } }
                        }
                        contentItem: Item {
                            implicitWidth: footerProfileContent.implicitWidth
                            implicitHeight: footerProfileContent.implicitHeight
                            Row {
                                id: footerProfileContent
                                anchors.centerIn: parent
                                spacing: 5
                                RankBadge {
                                    objectName: "profileFooterRank"
                                    // Keep the original artwork, with more room for the numeral at 100% DPI.
                                    level: progressState.rank?.level ?? 0
                                    logicalEdge: 25
                                    width: pixelEdge / scaleFactor
                                    height: width
                                    anchors.verticalCenter: parent.verticalCenter
                                    Accessible.name: level > 0 ? (root.footerEnglish ? "Wither level " : "Уровень Wither ") + level : ""
                                }
                                Text {
                                    text: footerProfileButton.text
                                    color: Wpf.tone(root.theme,"#E8CEF7")
                                    font.pixelSize: 11
                                    width: Math.min(145,implicitWidth)
                                    elide: Text.ElideRight
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                        }
                    }
                    Rectangle {
                        visible: footerProfileButton.visible
                        objectName: "footerXpTrack"
                        Layout.fillWidth: footerRow.compact
                        Layout.minimumWidth: 0
                        Layout.preferredWidth: footerRow.compact ? Math.min(108, root.width*.12) : Math.min(370, root.width*.29)
                        Layout.maximumWidth: Layout.preferredWidth; Layout.preferredHeight: 5; Layout.leftMargin: 8; radius: 3
                        color: Wpf.tone(root.theme,"#493857")
                        Rectangle { id: footerXpFill; height: parent.height; width: parent.width * (progressState.rank ? progressState.rank.step / progressState.rank.target : 0); radius: 3; color: Wpf.tone(root.theme,"#C99DEB"); Behavior on width { enabled: root.interfaceMotion && footerXpFill.visible; NumberAnimation { duration: 205; easing.type: Easing.OutCubic } } }
                    }
                    Label {
                        visible: footerProfileButton.visible
                        objectName: "footerXpLabel"
                        readonly property var xpLocale: Qt.locale(root.footerEnglish ? "en_US" : "ru_RU")
                        text: progressState.rank ? (progressState.rank.max ? (root.footerEnglish ? "Max level" : "Макс. уровень") : progressState.rank.step.toLocaleString(xpLocale,'f',0) + " / " + progressState.rank.target.toLocaleString(xpLocale,'f',0) + " XP") : ""
                        color: Wpf.tone(root.theme,"#E8CEF7"); font.pixelSize: 11; font.weight: Font.DemiBold; Layout.leftMargin: 8
                    }
                    Item { Layout.fillWidth: true }
                    Label {
                        id: footerNotice
                        objectName: "launcherFooterNotice"
                        property int migrationTick: 0
                        visible: !root.serverArea && text.length > 0
                        text: {
                            if (root.libraryModel.wpfImportRunning) {
                                migrationTick
                                return root.libraryModel.wpfImportStatus()
                            }
                            return root.libraryModel.wpfImportNotice ||
                                (root.vanillaClientControl && root.vanillaClientControl.busy ? root.currentGameNotice :
                                 root.libraryModel.jobNotice || root.currentGameNotice)
                        }
                        color: root.theme[15]; Layout.fillWidth: true; Layout.minimumWidth: 0; elide: Text.ElideRight
                        Layout.leftMargin: footerProfileButton.visible ? 10 : 0
                        Timer {
                            interval: 350; repeat: true; running: root.libraryModel.wpfImportRunning && footerNotice.visible
                            onTriggered: footerNotice.migrationTick++
                        }
                        WitherHint { theme: root.theme; visible: footerNotice.truncated && migrationNoticeHover.hovered; text: footerNotice.text }
                        HoverHandler { id: migrationNoticeHover }
                    }
                    WButton {
                        objectName: "archiveBatchReportButton"
                        visible: !root.serverArea && root.droppedArchiveReportReady && !root.droppedBatchActive
                        theme: root.theme; implicitHeight: 22; font.pixelSize: 11
                        leftPadding: 7; rightPadding: 7; topPadding: 0; bottomPadding: 0
                        text: footerRow.compact ? (root.footerEnglish ? "Results" : "Итоги") :
                              (root.footerEnglish ? "Import results" : "Итоги импорта")
                        Accessible.name: root.footerEnglish ? "Archive import results" : "Итоги импорта архивов"
                        onClicked: archiveReportDialog.open()
                    }
                    WButton {
                        objectName: "interruptedPackDeletionButton"
                        visible: !root.serverArea && root.libraryModel.interruptedPackDeletionFolders.length > 0
                        theme: root.theme; implicitHeight: 22; font.pixelSize: 11
                        leftPadding: 7; rightPadding: 7; topPadding: 0; bottomPadding: 0
                        text: footerRow.compact ? (root.footerEnglish ? "Check files" : "Проверить файлы")
                              : (root.footerEnglish ? "Unfinished deletion" : "Незавершённое удаление")
                        Accessible.name: root.footerEnglish ? "Review unfinished deletion" : "Проверить незавершённое удаление"
                        onClicked: interruptedPackDeletionDialog.open()
                    }
                    WButton {
                        objectName: "retryStagedPackDeletion"
                        visible: !root.serverArea && root.libraryModel.stagedPackDeletionPending
                        enabled: !root.libraryModel.packRemovalBusy
                        theme: root.theme; implicitHeight: 22; font.pixelSize: 11
                        leftPadding: 7; rightPadding: 7; topPadding: 0; bottomPadding: 0
                        text: root.footerEnglish ? "Retry deletion" : "Повторить удаление"
                        onClicked: root.libraryModel.retryStagedPackDeletion()
                    }
                    WButton {
                        id: cancelWpfImport
                        objectName: "cancelWpfImport"
                        visible: root.libraryModel.wpfImportRunning && !root.serverArea
                        theme: root.theme; implicitHeight: 22; font.pixelSize: 11
                        leftPadding: 7; rightPadding: 7; topPadding: 0; bottomPadding: 0
                        text: root.footerEnglish ? "Cancel import" : "Отменить перенос"
                        onClicked: root.libraryModel.cancelWpfImport()
                    }
                    Label {
                        objectName: "footerRunningServers"
                        visible: entryPage.profiles.length > 0
                        Layout.leftMargin: footerRow.compact ? 8 : 16
                        text: (root.footerEnglish ? "Running · " : "Запущено · ") + entryPage.profiles.filter(p=>p.running).length
                        color: root.theme[15]; font.pixelSize: 12
                    }
                    Rectangle {
                        id: installs
                        objectName: "libraryInstallFooter"
                        Layout.leftMargin: 10
                        implicitHeight: 22
                        implicitWidth: installContent.implicitWidth + 14
                        radius: 7
                        color: root.theme[10]
                        border.color: root.theme[5]
                        Accessible.role: Accessible.StaticText
                        Accessible.name: text
                        readonly property string counter: (root.footerEnglish ? "Installs · " : "Установки · ") +
                            Math.max(root.activeInstallCount, root.clientInstalls + root.serverInstalls)
                        readonly property string text: counter +
                            (root.libraryModel.queuedJobs ? (root.footerEnglish ? " · queued " : " · в очереди ") + root.libraryModel.queuedJobs : "") +
                            (root.libraryModel.cleaningJobs ? (root.footerEnglish ? " · cleanup " : " · очистка ") + root.libraryModel.cleaningJobs : "")
                        readonly property alias containsMouse: installHover.containsMouse
                        WitherHint { theme: root.theme; visible: footerRow.compact && installs.text !== installs.counter && installHover.containsMouse; text: installs.text }
                        MouseArea {
                            id: installHover
                            objectName: "installationProgressHover"
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.NoButton
                            onContainsMouseChanged: installationPane.updateHover()
                        }
                        Row {
                            id: installContent; objectName: "footerInstallContents"
                            anchors.centerIn: parent; spacing: 5
                            LibraryGlyph { name: "TrayDownload"; width: 12; height: 12; anchors.verticalCenter: parent.verticalCenter; ink: root.theme[14] }
                            Text {
                                text: footerRow.compact ? installs.counter : installs.text; font.pixelSize: 11; font.weight: Font.DemiBold
                                color: root.theme[14]; anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                    }
                    Label { objectName: "footerDiskSpace"; Layout.leftMargin: 9; Layout.rightMargin: 2; text: root.diskLabel; color: root.theme[15]; font.pixelSize: 12 }
                    Rectangle {
                        id: footerApi
                        objectName: "footerApi"
                        Layout.leftMargin: 5
                        implicitHeight: 22; implicitWidth: 47
                        radius: 6; color: root.theme[10]; border.color: root.theme[5]
                        readonly property int status: root.footerApiProvider?.state ?? 0
                        readonly property int latency: root.footerApiProvider?.latency ?? -1
                        readonly property bool light: root.paletteThemeIndex === 3

                        readonly property string delayLabel: latency > 0 ? latency + (root.footerEnglish ? " ms" : " мс") : ""
                        readonly property string detail: status === 3 ? (root.footerEnglish ? "API unavailable" : "API недоступен") :
                            status === 0 ? (root.footerEnglish ? "Checking connection…" : "Проверка связи…") :
                            (status === 2 ? (root.footerEnglish ? "Primary unavailable · Reserve: " : "Основной недоступен · Резервный: ") : "") + delayLabel
                        Accessible.role: Accessible.StaticText
                        Accessible.name: "API"
                        Accessible.description: detail
                        HoverHandler { id: apiHover }
                        WitherHint { objectName: "footerApiLatencyHint"; visible: apiHover.hovered; text: footerApi.detail }
                        Row {
                            id: apiContent; objectName: "footerApiContents"
                            spacing: 5; anchors.centerIn: parent
                            Rectangle {
                                objectName: "footerApiDot"
                                width: 7; height: 7; radius: 3.5; anchors.verticalCenter: parent.verticalCenter
                                color: footerApi.status === 1 ? (footerApi.light ? "#205941" : "#A9DEC4") :
                                    footerApi.status === 2 ? (footerApi.light ? "#8B5C00" : "#FFCE55") :
                                    footerApi.status === 3 ? (footerApi.light ? "#8B2735" : "#F6BEC3") : root.theme[15]
                            }
                            Text {
                                id: apiText; objectName: "footerApiText"
                                anchors.verticalCenter: parent.verticalCenter; font.pixelSize: 11; color: root.theme[14]
                                text: "API"
                            }
                        }
                    }
                }
            }
    WorkspaceMotion {
        id: workspaceMotion
        objectName: "workspaceMotion"
        anchors.fill: workspaceSurface
        z: 5
        allowed: root.navigationMotion
        anchorWithinSurface: true
        sourceSurface: workspaceSurface
        themeIndex: root.paletteThemeIndex
    }
    Item { id: archiveDropWorkspace; anchors.fill: parent; z: 7 }
    Snowfall { objectName: "witherSnowfall"; z: 6; anchors.fill: parent; visible: root.winter && !root.activeSeasonId; animated: root.interfaceMotion }
    readonly property int workspaceFooterHeight: root.serverArea ? 36 : accountState.online ? 46 : 36
    Repeater {
        model: [Qt.LeftEdge, Qt.RightEdge, Qt.BottomEdge, Qt.TopEdge,
                Qt.LeftEdge | Qt.BottomEdge, Qt.RightEdge | Qt.BottomEdge,
                Qt.LeftEdge | Qt.TopEdge, Qt.RightEdge | Qt.TopEdge]
        delegate: MouseArea {
            required property int modelData
            readonly property bool atLeft: modelData & Qt.LeftEdge
            readonly property bool atRight: modelData & Qt.RightEdge
            readonly property bool atTop: modelData & Qt.TopEdge
            readonly property bool atBottom: modelData & Qt.BottomEdge
            readonly property bool corner: (atLeft || atRight) && (atTop || atBottom)
            z: corner ? 101 : 100
            x: atLeft ? 0 : atRight ? parent.width-width : 5
            y: atTop ? 0 : atBottom ? parent.height-height : 5
            width: atLeft || atRight ? (corner ? 6 : 4) : parent.width-10
            height: atTop || atBottom ? (corner ? 6 : 4) : parent.height-10
            enabled: Qt.platform.os === "windows" && !root.useNativeChrome && root.visibility === Window.Windowed && !guide.active
            visible: enabled
            cursorShape: corner ? (atLeft === atTop ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor) : atLeft || atRight ? Qt.SizeHorCursor : Qt.SizeVerCursor
            onPressed: root.startSystemResize(modelData)
        }
    }
}
