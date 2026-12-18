import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "LibraryArtwork.js" as Wpf

GridView {
    id: page
    property int atlasMode: 0
    property bool atlasEnglish: false
    readonly property bool shortJavaViewport: edition === 0 && height < 500
    property bool modrinthAvailable: false
    function atlasWords(ru: string,en: string): string { return atlasEnglish ? en : ru }
    function atlasRows(widths, available: real, gap: int): int {
        let rows=1, used=0
        for (const w of widths) {
            if (used && used+gap+w > available) { ++rows; used=w }
            else used += (used ? gap : 0) + w
        }
        return rows
    }
    readonly property var atlasTheme: theme
    readonly property var atlasTones: {
        const dark = Qt.colorEqual(theme[16], "#D9B8FA")
        const light = Qt.colorEqual(theme[16], "#00695E")
        const panel = dark ? "#15141c" : light ? "#eff5f2" : theme[4]
        const card = dark ? "#25232f" : light ? "#ffffff" : theme[3]
        const ink = theme[14], accent = theme[16]
        const button = dark ? "#302d3c" : light ? "#f7fbf9" : theme[10]
        const field = card, hover = dark ? "#383245" : light ? "#d9eae4" : theme[12]
        const active = dark ? "#433354" : light ? "#c2e3d9" : theme[13]
        const edge = dark ? "#393644" : light ? "#cdded7" : theme[5]
        function lum(value) {
            const c=Qt.color(value)
            function channel(v) { return v <= 0.04045 ? v/12.92 : Math.pow((v+0.055)/1.055, 2.4) }
            return 0.2126*channel(c.r)+0.7152*channel(c.g)+0.0722*channel(c.b)
        }
        function blend(from,to,f) {
            const a=Qt.color(from), b=Qt.color(to)
            return Qt.rgba(a.r+(b.r-a.r)*f,a.g+(b.g-a.g)*f,a.b+(b.b-a.b)*f,1)
        }
        function ensure(fg,bg,against,min) {
            const base=lum(bg)
            for(let step=0; step<=10; ++step) {
                const c=step===0 ? fg : blend(fg,against,step/10), L=lum(c)
                if ((Math.max(L,base)+.05)/(Math.min(L,base)+.05)>=min) return c
            }
            return against
        }
        const accentHover=blend(accent,ink,.12), accentPress=blend(accent,card,.10)
        const opposite=lum(accent)>.38 ? "black" : "white"
        return {
            panel, card, ink, accent, field, hover, button, active, accentHover, accentPress,
            pressed: theme[7], selected: theme[8], panelEdge: edge, divider: edge,
            muted: ensure(theme[15],card,ink,4.5),
            fieldInk: ensure(theme[15],field,ink,4.5),
            buttonInk: ensure(theme[15],button,ink,4.5),
            activeInk: ensure(ink,active,ink,4.5),
            rim: ensure(theme[6],panel,ink,3),
            activeRim: ensure(theme[6],active,ink,3),
            focus: ensure(accent,card,ink,3),
            onAccent: ensure(theme[17],accent,opposite,4.5),
            onAccentHover: ensure(theme[17],accentHover,opposite,4.5),
            onAccentPress: ensure(theme[17],accentPress,opposite,4.5),
            badge: theme[4], badgeInk: ensure(ink,panel,ink,4.5),
            warning: ensure(theme[18],panel,ink,4.5)
        }
    }

    Rectangle {
        parent: page
        anchors.fill: parent
        z: -1
        visible: page.edition === 0
        color: page.atlasTones.panel
    }
    component AtlasTool: Button {
        id: tool
        property string symbol
        property bool mint: false
        property bool activeChoice: false
        property bool framed: true
        property bool iconOnly: false
        hoverEnabled: true
        leftPadding: framed ? (page.narrow ? 6 : 9) : page.narrow ? 4 : 7
        rightPadding: leftPadding; topPadding: 3; bottomPadding: 3
        font.pixelSize: page.narrow || !framed && page.compact ? 10 : 11
        font.weight: Font.DemiBold
        implicitWidth: iconOnly ? (page.narrow ? 26 : 29) :
                       Math.ceil(Math.max(30, captionMetrics.advanceWidth + (symbol ? 21 : 0) + leftPadding + rightPadding))
        TextMetrics { id: captionMetrics; text: tool.text; font: tool.font }
        implicitHeight: framed ? 32 : 27
        Accessible.name: text
        readonly property color toolInk: mint ? (down ? page.atlasTones.onAccentPress : hovered ? page.atlasTones.onAccentHover : page.atlasTones.onAccent)
            : (activeChoice || hovered || down) ? page.atlasTones.activeInk : page.atlasTones.buttonInk
        contentItem: Item {
            Row {
                id: toolLine
                objectName: "libraryActionContents"
                anchors.centerIn: parent; spacing: 5
                LibraryGlyph {
                    visible: !!tool.symbol
                    anchors.verticalCenter: parent.verticalCenter
                    name: tool.symbol; width: 16; height: 16
                    ink: tool.toolInk
                }
                Label {
                    visible: !tool.iconOnly; text: tool.text
                    font: tool.font
                    color: tool.toolInk
                }
            }
        }
        background: Rectangle {
            radius: tool.framed ? 8 : 6
            Behavior on color { enabled: page.motion; ColorAnimation { duration: 130 } }
            color: tool.down ? (tool.mint ? page.atlasTones.accentPress : page.atlasTones.active) :
                tool.hovered ? (tool.mint ? page.atlasTones.accentHover : page.atlasTones.hover) :
                tool.mint ? page.atlasTones.accent : tool.activeChoice ? page.atlasTones.active : tool.framed ? page.atlasTones.button : "transparent"
            border.width: tool.visualFocus ? 2 : 1
            border.color: tool.visualFocus ? (tool.mint ? tool.toolInk : page.atlasTones.focus) :
                tool.mint ? page.atlasTones.accent : tool.framed ? page.atlasTones.divider : "transparent"
            opacity: tool.enabled ? 1 : .53
        }
        WitherHint { visible: (tool.hovered || tool.visualFocus) && tool.iconOnly; text: tool.text }
    }
    required property var theme
    required property var libraryModel
    property var vanillaClientControl: null
    readonly property string currentGameNotice: {
        const original = vanillaClientControl?.notice || ""
        return atlasEnglish ? (vanillaClientControl?.noticeForLanguage?.(true) || original) : original
    }
    onAtlasEnglishChanged: if (libraryModel) refreshBackgroundArchives()
    property var backgroundArchives: ({})
    readonly property bool backgroundArchiveActive: Object.keys(backgroundArchives).length > 0
    readonly property var backgroundArchive: backgroundArchiveActive ? backgroundArchives[Object.keys(backgroundArchives)[0]] : ({})
    function beginBackgroundArchive() { refreshBackgroundArchives() }
    function refreshBackgroundArchives() {
        const statuses = libraryModel.archiveImportRows(atlasEnglish)
        const now = Date.now()
        const next = Object.create(null)
        for (const status of statuses) {
            const prior = backgroundArchives[status.key]
            const bytes = status.networkBytes || 0
            let speed = 0
            if (prior && prior.sampling && status.downloading && !status.cancelling &&
                now > prior.sampledAt && now - prior.sampledAt <= 2000 && bytes >= prior.bytes)
                speed = (bytes - prior.bytes) * 1000 / (now - prior.sampledAt)
            const item = {
                jobKey: status.key, title: status.title, step: status.step || "",
                cancelling: !!status.cancelling, finishing: !!status.finishing,
                fraction: status.fraction || 0, total: status.total || 0,
                progressLabel: status.progressText || "",
                bytes: bytes, sampledAt: now, sampling: !!status.downloading && !status.cancelling,
                speed: speed
            }
            next[status.key] = item
        }
        backgroundArchives = next
    }
    function archiveProgressText(status): string {
        const step = status.step || (atlasEnglish ? "Preparing import" : "Подготавливаем импорт")
        let detail = status.progressLabel || ""
        if (status.speed > 0) {
            const units = status.speed >= 1048576 ? 1048576 : 1024
            const rate = Number(status.speed / units).toLocaleString(Qt.locale(atlasEnglish ? "en_US" : "ru_RU"), "f", 1)
            const unit = atlasEnglish ? (units === 1048576 ? " MiB/s" : " KiB/s") : (units === 1048576 ? " МиБ/с" : " КиБ/с")
            detail += (detail ? " · " : "") + rate + unit
        }
        return step + (detail ? " · " + detail : "")
    }
    Timer {
        interval: 300; repeat: true
        running: page.visible && page.edition === 0 && page.backgroundArchiveActive
        onTriggered: page.refreshBackgroundArchives()
    }
    Connections {
        target: page.libraryModel
        function onSharedImportChanged() { page.refreshBackgroundArchives() }
    }
    property bool microsoftProfileReady: false
    property bool offlineProfileReady: false
    property string localLaunchFeedbackId: ""
    readonly property string preparationErrorText: {
        const revision = vanillaClientControl?.revision
        return selected.id && !libraryModel.fixtureMode
             ? (vanillaClientControl?.preparationError?.(selected.id) || "") : ""
    }
    function launchText(id: string): string {
        if (offlineProfileReady) {
            const revision = vanillaClientControl?.revision
            return vanillaClientControl?.offlineReady(id) ? "Играть локально" : "Подготовить офлайн"
        }
        return microsoftProfileReady ? "Запустить" : "Войти в Microsoft"
    }
    function runningVanilla(id: string): bool { return !!vanillaClientControl && !!id && vanillaClientControl.runningId === id }
    function preparedVanilla(id: string): bool {
        if (!vanillaClientControl || !id) return false
        const update = vanillaClientControl.revision + libraryModel.count + (libraryModel.pendingFileBusy ? 1 : 0)
        return vanillaClientControl.preparedFiles(id)
    }
    readonly property string launchErrorText: {
        const revision=vanillaClientControl?.revision
        return selected.id && !libraryModel.fixtureMode ? (vanillaClientControl?.launchError?.(selected.id) || "") : ""
    }
    readonly property bool offerRuntimeRepair: {
        const revision=vanillaClientControl?.revision
        return !!selected.id && !!vanillaClientControl?.suggestRuntimeRepair?.(selected.id)
    }
    function requiredArchiveFiles(id: string): string {
        // Re-evaluate the preview map when a pending-file check/import finishes.
        const update = libraryModel.pendingFileBusy + libraryModel.total
        const revision=vanillaClientControl?.revision
        const row = libraryModel.previewPack(id)
        if (row.archiveFormat === "Modrinth" && vanillaClientControl?.suggestArchiveFiles?.(id))
            return "pendingFiles"
        if (!(row.pendingFiles > 0)) return ""
        if (row.archiveFormat === "Modrinth") return "pendingFiles"
        if (row.archiveFormat === "CurseForge") return "curseFiles"
        return ""
    }
    function localAction(id: string): string {
        const missing = requiredArchiveFiles(id)
        if (missing) return missing
        if (canInstallVanilla(id)) return (microsoftProfileReady || offlineProfileReady) ? "vanillaLaunch" : "vanillaPrepare"
        return preparedVanilla(id) ? "vanillaLaunch" : "readiness"
    }
    function activatePrimaryPack(id: string): bool {
        const row=libraryModel.previewPack(id)
        if (!id || row.id !== id || row.stage || libraryModel.readOnly || libraryModel.fixtureMode ||
                !vanillaClientControl || activeVanilla(id) || runningVanilla(id) ||
                vanillaClientControl.busy || vanillaClientControl.runningId !== "") return false
        if (offlineProfileReady && (preparedVanilla(id) || canInstallVanilla(id))) localLaunchFeedbackId = id
        packAction(localAction(id),id)
        return true
    }
    function activeVanilla(id: string): bool { return !!vanillaClientControl && !!id && vanillaClientControl.activeId === id }
    function canInstallVanilla(id: string): bool {
        if (!vanillaClientControl || !id) return false
        const update = vanillaClientControl.revision + libraryModel.count + (libraryModel.pendingFileBusy ? 1 : 0)
        return vanillaClientControl.canPrepare(id)
    }
    property bool motion: true
    property bool archiveDropEnabled: true
    property Item archiveDropHost: null
    property var archiveDropGuard: null
    readonly property bool archiveDragActive: archiveDropZone.containsDrag && archiveDropZone.enabled
    property bool winter: false
    readonly property var recent: { const update = libraryModel.total + libraryModel.count + libraryModel.runningJobs + libraryModel.cleaningJobs; return libraryModel.recentPreview() }
    readonly property var resumeChoice: {
        const revision = vanillaClientControl?.revision
        return microsoftProfileReady && recent.id && vanillaClientControl ? vanillaClientControl.resumeOptions(recent.id) : ({})
    }
    function playingLabel(seconds: real): string { const h = Math.floor(seconds/3600), m = Math.floor(seconds%3600/60); return (h ? h + " ч " : "") + (m ? m + " мин " : "") + seconds%60 + " сек" }
    signal openRequested()
    signal packSettings(string name, string minecraft, string loader, int memory, string id)
    signal previewAction(string title, string kind)
    signal archiveDropped(var files)
    signal modsDropped(string id,var files)
    signal packAction(string kind, string id)
    property var windowsEditionStatus: null
    readonly property string editionState: windowsEditionStatus?.state || ""
    readonly property string checkedEditionVersion: windowsEditionStatus?.version || ""
    readonly property bool canInstallHorizon: edition === 2 && !!windowsEditionStatus?.horizonInstallAvailable &&
                                             ["missing","incomplete","installFailed","cancelled"].includes(editionState)
    readonly property string editionStateText: {
        switch (editionState) {
        case "checking": return "Проверка…"
        case "installing": return "Установка Horizon…"
        case "horizonSigningIn": return "Ожидаем вход в Microsoft…"
        case "horizonSignInRequired": return "Требуется вход в Horizon"
        case "horizonLaunching": return "Подготовка Horizon…"
        case "installFailed": return "Не удалось установить"
        case "cancelled": return "Установка отменена"
        case "launching": return "Ожидаем запуска…"
        case "installed": return "Установлено"
        case "running": return "Игра запущена"
        case "missing": return "Не установлено"
        case "incomplete": return "Установка не завершена"
        case "damaged": return "Проверка файлов не пройдена"
        case "unavailable": return "Не удалось проверить"
        case "unsupported": return edition === 2 ? "Только Windows x64" : "Только Windows"
        default: return "Установка не проверена"
        }
    }
    property bool horizonBrowserPending: false
    function openHorizonVerification(): bool {
        if (edition !== 2 || !visible || editionState !== "horizonSigningIn" || !windowsEditionStatus?.horizonDeviceCode) return false
        const url = String(windowsEditionStatus.horizonDeviceUrl || "")
        // Accept just the canonical verification destinations, never a URL containing the device code.
        if (!/^https:\/\/(www\.)?microsoft\.com(:443)?\/(link|devicelogin)$/.test(url)) return false
        return Qt.openUrlExternally(url)
    }
    function startHorizonMicrosoftSignIn() {
        if (edition !== 2 || !visible || !windowsEditionStatus || editionState === "horizonSigningIn") return
        horizonBrowserPending = windowsEditionStatus.signInHorizon()
    }
    Connections {
        target: page.windowsEditionStatus
        function onChanged() {
            if (!page.horizonBrowserPending || !page.windowsEditionStatus?.horizonDeviceCode) return
            page.horizonBrowserPending = false
            page.openHorizonVerification()
        }
    }
    onEditionStateChanged: if (editionState !== "horizonSigningIn") horizonBrowserPending = false
    onVisibleChanged: if (!visible) horizonBrowserPending = false
    onWindowsEditionStatusChanged: horizonBrowserPending = false
    onRequestedEditionChanged: if (requestedEdition >= 0 && requestedEdition !== 2) horizonBrowserPending = false
    onEditionChanged: {
        horizonBrowserPending = false
        windowsEditionStatus?.refresh(edition)
    }
    property int edition: 0
    property var editionMotion: null
    property int requestedEdition: -1
    readonly property Item editionBody: headerItem ? headerItem.body : null
    readonly property int selectedEdition: requestedEdition >= 0 ? requestedEdition : edition
    property int filter: 0
    property int sortMode: 0
    property string selectedKey: ""
    readonly property var selected: { const count = libraryModel.count; const playtimeUpdate = libraryModel.playtimeRevision; const jobs = libraryModel.runningJobs + libraryModel.queuedJobs + libraryModel.cleaningJobs; return count ? libraryModel.activePack(selectedKey) : ({}) }
    readonly property color activeHue: theme[13]
    readonly property color backdropTone: Qt.colorEqual(theme[16],"#D9B8FA") ? "#342a45" : Qt.tint(theme[1], Qt.rgba(activeHue.r,activeHue.g,activeHue.b,.66))
    readonly property var editions: Qt.platform.os === "windows" ? ["Java","Bedrock","Horizon"] : ["Java"]
    // Same pinned signed build as WPF WindowsEditionInstallers.HorizonWindows.GameTag; not an upstream latest claim.
    readonly property string horizonPinnedRelease: "v0.2.97"
    function openEditionSource() {
        if (edition === 2) return Qt.openUrlExternally("https://playhorizon.dev/releases")
        if (edition !== 1) return false
        if (Qt.platform.os === "windows" && Qt.openUrlExternally("ms-windows-store://pdp/?ProductId=9NBLGGH2JHXJ")) return true
        return Qt.openUrlExternally("https://apps.microsoft.com/detail/9nblggh2jhxj")
    }
    readonly property var banners: ["assets/java.jpg","assets/bedrock.jpg","assets/horizon.jpg"]
    readonly property var titles: ["Minecraft Java Edition","Minecraft: Bedrock Edition","Horizon"]
    readonly property var subtitles: ["Добавь сборку с нуля, из файла или по ссылке Modrinth.","Официальный Bedrock для Windows. Запуск установленной игры и переход в Microsoft Store.","Экспериментальная реализация Minecraft: Java Edition на Rust."]
    readonly property int columns: atlasMode === 2 ? 1 : atlasMode === 1 ? (cardSpace < 683 ? 2 : 3)
                                   : cardSpace >= 700 ? 4 : cardSpace >= 505 ? 3 : cardSpace >= 290 ? 2 : 1
    readonly property real frameWidth: Window.window?.width || width + 224
    readonly property bool narrow: frameWidth <= 870
    readonly property bool compact: frameWidth <= 1100
    readonly property int inset: narrow ? 13 : compact ? 17 : 24
    readonly property int tileGap: atlasMode === 2 ? 7 : narrow ? 9 : compact ? 10 : 13
    readonly property bool shortWindow: (Window.window?.height ?? 640) <= 610
    readonly property real cardSpace: Math.max(0,width-2*inset-12)
    // Resizing an inline GridView header otherwise preserves the first tile's
    // screen coordinate and pushes the heading above the viewport.
    onWidthChanged: {
        if (atYBeginning || contentY <= originY + 1)
            Qt.callLater(restoreTop)
    }
    function restoreTop() {
        if (!moving && !dragging) positionViewAtBeginning()
    }
    // GridView can move its coordinate origin when the tour changes edition
    // or when the first row is removed. Save distance from the header, not contentY.
    function guideScrollOffset(): real {
        forceLayout()
        return !headerItem || atYBeginning ? 0 : Math.max(0, contentY - headerItem.y)
    }
    function restoreGuideScroll(offset: real) {
        cancelFlick()
        forceLayout()
        positionViewAtBeginning()
        // With no delegates, Qt can leave the viewport at a stale beginning
        // after changing models. The inline header is our actual top anchor.
        if (headerItem) contentY = headerItem.y
        if (offset > 0) {
            contentY += Math.min(offset, Math.max(0, contentHeight - height))
            returnToBounds()
        }
    }
    readonly property real bannerMinimum: Math.max(compact ? (edition ? 220 : 219) : (edition ? 238 : 231),
                                                   Math.min(445,235 + (frameWidth-1320)*.19))
    readonly property string platformLabel: Qt.platform.os === "windows" ? "Windows x64" :
                                            Qt.platform.os === "osx" ? "macOS" : "Linux"
    readonly property var bannerTags: edition === 0 ?
        selected.id ? ["Minecraft " + selected.game, selected.loader, selected.pendingFiles ? "Нет файлов: " + selected.pendingFiles : selected.prepared ? "Установлена" : "К установке"] :
                      [platformLabel,"Java","Сборка не выбрана"] :
        edition === 1 ? ["Windows",checkedEditionVersion || "Отдельно от Java",editionStateText] : ["Windows x64",checkedEditionVersion || horizonPinnedRelease,editionStateText]
    function choosePack(id: string) { selectedKey = id }
    function clearSearch() {
        if (headerItem && headerItem.searchField) headerItem.searchField.clear()
        libraryModel.search("")
    }
    function openPackMenu(id: string, anchor: Item, favorite: bool) {
        const picked = libraryModel.previewPack(id)
        if (!picked.id || picked.stage || !anchor || page.runningVanilla(id) || page.activeVanilla(id)) return
        cancelFlick()
        choosePack(id)
        packMenu.favoritePack = favorite
        packMenu.popup(anchor,0,anchor.height)
    }
    component PackMenuAction: MenuItem {
        property bool available: true
        visible: available
        // ListView allocates an invisible item's height unless it is zero.
        height: available ? implicitHeight : 0
    }
    WMenu {
        id: packMenu
        objectName: "clientPackMenu"
        property bool favoritePack: false
        theme: page.theme
        width: 235
        MenuItem { objectName: "packMenuSettingsAction"; text: "Настройки сборки"; onTriggered: page.openSelectedSettings() }
        PackMenuAction {
            objectName: "atlasFavoriteMenuAction"
            available: !page.libraryModel.readOnly && !!page.selectedKey
            text: packMenu.favoritePack ? page.atlasWords("Убрать из избранного","Remove from favorites") :
                page.atlasWords("В избранное","Add to favorites")
            onTriggered: if (page.libraryModel.setFavorite(page.selectedKey,!packMenu.favoritePack))
                packMenu.favoritePack = !packMenu.favoritePack
        }
        PackMenuAction {
            objectName: "clientRuntimeRepair"
            available: !page.libraryModel.fixtureMode && !!page.vanillaClientControl?.canRepairRuntime(page.selectedKey)
            text: "Восстановить файлы игры"
            onTriggered: page.packAction("vanillaRepair",page.selectedKey)
        }
        PackMenuAction { objectName: "clientReadiness"; available: !page.libraryModel.fixtureMode && !page.libraryModel.readOnly; text: "Проверить файлы игры"; onTriggered: page.packAction("readiness",page.selectedKey) }
        PackMenuAction { objectName: "clientOpenPackFolder"; available: !page.libraryModel.fixtureMode && !page.libraryModel.readOnly; text: "Открыть папку"; onTriggered: page.libraryModel.openPackFolder(page.selectedKey) }
        MenuItem { enabled: !page.libraryModel.readOnly; text: "Сменить обложку"; onTriggered: page.packAction("cover",page.selectedKey) }
        MenuItem { enabled: page.libraryModel.canUpdatePack(page.selectedKey); text: "Проверить обновления"; onTriggered: page.packAction("updates",page.selectedKey) }
        PackMenuAction { objectName: "clientCurseFiles"; text: "Недостающие файлы"; available: !page.libraryModel.readOnly && page.selected.archiveFormat === "CurseForge"; onTriggered: page.packAction("curseFiles",page.selectedKey) }
        PackMenuAction { objectName: "clientPendingFiles"; text: "Недостающие файлы"; available: !page.libraryModel.readOnly && page.selected.archiveFormat === "Modrinth"; onTriggered: page.packAction("pendingFiles",page.selectedKey) }
        PackMenuAction { objectName: "localPackHistory"; text: "История действий"; available: !page.libraryModel.fixtureMode && !page.libraryModel.readOnly; onTriggered: page.packAction("localHistory",page.selectedKey) }
        PackMenuAction { text: "Что изменилось?"; available: page.selected.provider === "Modrinth"; onTriggered: page.packAction("history",page.selectedKey) }
        PackMenuAction { objectName: "clientSharePack"; available: !page.libraryModel.fixtureMode && !page.libraryModel.readOnly; text: "Поделиться сборкой"; onTriggered: page.packAction("share",page.selectedKey) }
        MenuItem { objectName: "atlasBackupMenuAction"; enabled: !page.libraryModel.readOnly; text: page.libraryModel.fixtureMode ? "Восстановить" : "Резервные копии"; onTriggered: page.packAction("restore",page.selectedKey) }
        MenuSeparator {}
        MenuItem { enabled: !page.libraryModel.readOnly; text: "Клонировать сборку"; onTriggered: page.packAction("clone",page.selectedKey) }
        MenuItem { objectName: "clientDiskUsage"; text: qsTr("Disk usage and cache"); onTriggered: page.packAction("storage",page.selectedKey) }
        MenuItem { objectName: "clientComparePacks"; enabled: !page.libraryModel.readOnly; text: "Сравнить сборки"; onTriggered: page.packAction("compare",page.selectedKey) }
        MenuSeparator {}
        MenuItem { objectName: "atlasPackRemoveMenuAction"; enabled: !page.libraryModel.readOnly; text: "Удалить сборку…"; onTriggered: page.packAction("remove",page.selectedKey) }
    }
    function openSelectedSettings() {
        if (selected.id && !selected.stage) packSettings(selected.name,selected.game,selected.loader,selected.memory,selected.id)
    }
    function selectEdition(i: int) {
        if (i < 0 || i >= editions.length || selectedEdition === i) return
        requestedEdition = i
        const enter = function() {
            const changed = page.edition !== i
            page.edition = i
            page.requestedEdition = -1
            if (changed) page.forceLayout()
            return changed
        }
        if (editionMotion && edition !== i)
            editionMotion.play(i > edition ? 1 : -1, headerItem?.editionTabs.itemAt(i), enter)
        else {
            if (editionMotion) editionMotion.settle()
            enter()
        }
    }
    Connections {
        target: page.libraryModel
        function onCountChanged() { if (page.selectedKey && !page.libraryModel.activePack(page.selectedKey).id) page.selectedKey = "" }
    }
    onFilterChanged: libraryModel.setFilter(filter)
    onSortModeChanged: libraryModel.setSort(sortMode)
    clip: true
    reuseItems: true
    keyNavigationEnabled: false
    // Keep the anchor still while its menu is open, including after a wheel gesture.
    pressDelay: 0
    flickDeceleration: 3600
    interactive: !packMenu.visible
    boundsBehavior: Flickable.StopAtBounds
    model: edition === 0 ? page.libraryModel : null
    // Keep the viewport pitch independent of status labels, overlays and scrollbar visibility.
    cellWidth: Math.max(1, Math.floor((cardSpace + tileGap) / columns))
    readonly property bool atlasNarrowCards: atlasMode === 0 && cellWidth - tileGap <= 184
    // Reserve two title lines even when shorter titles share the row.
    cellHeight: tileGap + (atlasMode === 0 ? (shortWindow ? 168 : compact ? 180 : 184)
                                         : atlasMode === 1 ? 225 : 70)
    ScrollBar.vertical: ScrollBar { width: 12; padding: 5; visible: size < 1; contentItem: Rectangle { implicitWidth: 2; radius: 1; color: page.theme[15]; opacity: parent.active ? .95 : .8 } }

    property string modDragTarget: ""
    function selectedModDropTarget(): string {
        if (!page.visible || page.edition !== 0 || !page.selectedKey || page.libraryModel.fixtureMode ||
            page.libraryModel.readOnly || page.libraryModel.contentImportBusy ||
            (page.archiveDropGuard && !page.archiveDropGuard())) return ""
        const row = page.libraryModel.previewPack(page.selectedKey)
        if (!row.id || row.stage ||
            page.vanillaClientControl?.activeId === row.id || page.vanillaClientControl?.runningId === row.id) return ""
        return row.id
    }
    function isOnlyLocalModBatch(files): bool {
        if (!files || files.length < 1 || files.length > 64) return false
        for (const file of files) {
            const uri = String(file)
            if (!/^file:\/\/\/[^?#]+$/i.test(uri)) return false
            let name
            try { name = decodeURIComponent(uri.substring(uri.lastIndexOf("/") + 1)) } catch (_) { return false }
            if (!/\.jar$/i.test(name) || /[/\\\x00-\x1f]/.test(name)) return false
        }
        return true
    }
    function canDropPack(file) { return (!archiveDropGuard || archiveDropGuard()) && (libraryModel.fixtureMode ? !!libraryModel.previewArchiveName(file,false) : (libraryModel.isPackManifest(file) || libraryModel.isLocalPackArchive(file) || libraryModel.isLocalPackFolder(file))) }
    function canDropPacks(files): bool {
        if (files.length < 1) return false
        for (let i = 0; i < files.length; ++i) if (canDropPack(files[i])) return true
        return false
    }
    Label {
        id: skippedDropLabel
        property int count: 0
        parent: page.archiveDropHost || page
        anchors.left: parent.left; anchors.bottom: parent.bottom
        anchors.leftMargin: 14; anchors.bottomMargin: 14
        padding: 9; z: 49; visible: count > 0
        text: "Не добавлены файлы неподдерживаемого типа: " + count
        color: page.theme[14]
        background: Rectangle { radius: 8; color: page.theme[3]; border.color: page.theme[5] }
        Timer { id: skippedDropTimer; interval: 6000; onTriggered: skippedDropLabel.count=0 }
    }
    DropArea {
        id: archiveDropZone
        objectName: "libraryArchiveDropArea"
        parent: page.archiveDropHost || page
        anchors.fill: parent
        enabled: page.archiveDropEnabled && (page.archiveDropHost || (page.visible && page.edition === 0)) && !page.libraryModel.readOnly

        onEntered: drag => {
            page.modDragTarget = ""
            if (!drag.hasUrls || !(drag.supportedActions & Qt.CopyAction)) { drag.accepted = false; return }
            if (page.isOnlyLocalModBatch(drag.urls)) {
                page.modDragTarget = page.selectedModDropTarget()
                drag.accepted = !!page.modDragTarget
            } else drag.accepted = page.canDropPacks(drag.urls)
        }
        onExited: page.modDragTarget = ""
        onDropped: drop => {
            const target = page.modDragTarget
            page.modDragTarget = ""
            if (target) {
                if (drop.hasUrls && (drop.supportedActions & Qt.CopyAction) &&
                    target === page.selectedModDropTarget() && page.isOnlyLocalModBatch(drop.urls)) {
                    drop.accept(Qt.CopyAction)
                    page.modsDropped(target, Array.from(drop.urls))
                }
                return
            }
            if (drop.hasUrls && (drop.supportedActions & Qt.CopyAction) && page.canDropPacks(drop.urls)) {
                drop.accept(Qt.CopyAction)
                const files = []
                for (let i = 0; i < drop.urls.length; ++i)
                    if (page.canDropPack(drop.urls[i])) files.push(drop.urls[i])
                skippedDropLabel.count = drop.urls.length - files.length
                if (skippedDropLabel.count) skippedDropTimer.restart()
                page.archiveDropped(files)
            }
        }
    }
    Rectangle {
        objectName: "archiveDropOverlay"
        parent: page.archiveDropHost || page
        anchors.fill: parent
        z: 50
        enabled: false
        visible: opacity > 0
        opacity: page.archiveDragActive ? 1 : 0
        color: Qt.alpha(page.theme[1], .75)
        border.width: 2
        border.color: page.theme[16]
        radius: 13
        Behavior on opacity { enabled: page.motion; NumberAnimation { duration: 175; easing.type: Easing.OutCubic } }
        Rectangle {
            anchors.centerIn: parent
            width: Math.min(496, parent.width - 30)
            height: dropCopy.implicitHeight + 36
            radius: 16
            color: page.theme[3]
            border.color: page.theme[16]
            scale: page.archiveDragActive ? 1 : .96
            Behavior on scale { enabled: page.motion; NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
            ColumnLayout {
                id: dropCopy
                anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 16; anchors.rightMargin: 16; spacing: 9
                LibraryGlyph { name: "TrayDownload"; ink: page.theme[16]; Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: 27; Layout.preferredHeight: 27 }
                Label {
                    Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap
                    text: page.modDragTarget ? "Отпустите JAR-файл, чтобы добавить мод" : "Отпусти файлы, чтобы добавить сборки"
                    color: page.theme[14]; font.pixelSize: 17; font.bold: true
                }
                Label {
                    Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap
                    textFormat: Text.PlainText
                    text: page.modDragTarget ? "Сборка: " + (page.libraryModel.previewPack(page.modDragTarget).name || "") : "Архивы встанут в очередь. Версии загрузчиков подберутся, если их можно определить."
                    color: page.theme[15]; font.pixelSize: 12
                }
            }
        }
    }
    component Action: WButton {
        id: action
        property bool pillAction: flatRail
        background: Rectangle {
            radius: action.pillAction ? 7 : 10
            color: action.down ? page.theme[12] : action.hovered && action.enabled ? page.theme[13]
                : action.pillAction ? (action.selected ? Wpf.tone(page.theme,"#443551") : "transparent")
                : Wpf.tone(page.theme,action.highlightedAction ? "#d8b8ff" : "#2b2537")
            border.color: action.activeFocus ? page.theme[16] : action.pillAction ? "transparent" : Wpf.tone(page.theme,"#50445e")
            opacity: action.enabled ? 1 : .45
            Behavior on color { enabled: action.animateControl; ColorAnimation { duration: action.down ? 95 : 145; easing.type: Easing.OutQuad } }
        }
        theme: page.theme; font.pixelSize: 12; font.weight: Font.DemiBold; implicitHeight: 36; topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
        property string glyph: ""
        property bool centeredHeader: false
        readonly property real naturalWidth: Math.ceil(actionMetrics.advanceWidth(text) + leftPadding + rightPadding + (glyph ? 22 : 0))
        FontMetrics { id: actionMetrics; font: action.font }
        contentItem: Loader {
            sourceComponent: action.centeredHeader ? centeredGroup : ordinaryGroup
        }
        Component {
            id: centeredGroup
            Item {
                Row {
                    objectName: "libraryActionContents"
                    anchors.centerIn: parent
                    spacing: 7
                    LibraryGlyph {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 15; height: 15; visible: !!action.glyph
                        name: action.glyph; ink: action.highlightedAction ? page.theme[17] : page.theme[14]
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        objectName: action.objectName + "Caption"; text: action.text; font: action.font; elide: Text.ElideRight
                        width: Math.min(implicitWidth,Math.max(0,action.availableWidth-(action.glyph?22:0)))
                        color: action.highlightedAction ? page.theme[17] : page.theme[14]
                    }
                }
            }
        }
        Component {
            id: ordinaryGroup
            Item {
                id: ordinary
                readonly property real iconWidth: action.glyph ? Math.min(15, width) : 0
                readonly property real gap: action.glyph && action.text && width > iconWidth + 7 ? 7 : 0
                readonly property real textWidth: Math.min(Math.ceil(actionMetrics.advanceWidth(action.text)),
                                                          Math.max(0, width - iconWidth - gap))
                implicitWidth: Math.ceil(actionMetrics.advanceWidth(action.text)) +
                               (action.glyph ? 15 + (action.text ? 7 : 0) : 0)
                implicitHeight: Math.max(15, ordinaryCaption.implicitHeight)
                Item {
                    width: ordinary.iconWidth + ordinary.gap + ordinary.textWidth
                    height: ordinary.height
                    anchors.centerIn: parent
                    LibraryGlyph {
                        anchors.verticalCenter: parent.verticalCenter
                        width: ordinary.iconWidth; height: Math.min(15, parent.height)
                        visible: width > 0
                        name: action.glyph; ink: action.highlightedAction ? page.theme[17] : page.theme[14]
                    }
                    Label {
                        id: ordinaryCaption
                        x: ordinary.iconWidth + ordinary.gap
                        width: ordinary.textWidth
                        anchors.verticalCenter: parent.verticalCenter
                        visible: width > 0
                        text: action.text; textFormat: Text.PlainText
                        color: action.highlightedAction ? page.theme[17] : page.theme[14]
                        font: action.font; elide: Text.ElideRight
                    }
                }
            }
        }
    }
    component Pill: Label {
        color: page.theme[14]
        leftPadding: 8; rightPadding: 8; topPadding: 3; bottomPadding: 3
        font.pixelSize: 11
        background: Rectangle { radius: 11; color: Wpf.tone(page.theme,"#282132"); border.color: Wpf.tone(page.theme,"#50445e") }
    }
    component NoteJob: Label { color: page.theme[16]; font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.WordWrap }
    component Mark: LibraryGlyph { width: 16; height: 16; ink: page.theme[15] }
    component EditionMark: Mark {
        // Original WPF contours, sampled above native size for sharper output on fractional DPI.
        textureSize: Qt.size(48,48)
        smooth: true
    }
    header: Item {
        property alias searchField: search
        property Item body: page.edition === 0 ? javaTools : banner
        property alias editionTabs: editionButtons
        width: page.width
        implicitHeight: headerColumn.implicitHeight + headerColumn.anchors.topMargin + (page.narrow ? 10 : 16)
        ColumnLayout {
            id: headerColumn
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.leftMargin: page.inset; anchors.rightMargin: page.inset+12; anchors.topMargin: page.inset
            spacing: page.shortJavaViewport ? 10 : 15
            GridLayout {
                visible: page.edition !== 0
                Layout.fillWidth: true
                columns: page.cardSpace < 540 || page.libraryModel.readOnly && page.cardSpace < 725 ? 1 : 2
                rowSpacing: 8
                ColumnLayout {
                    id: libraryHeading
                    transform: HeadingShift { watched: libraryHeading; scopeKey: String(page.edition) }
                    Layout.fillWidth: true; spacing: 6
                    Label { text: "ИГРА / БИБЛИОТЕКА"; color: page.theme[16]; font.letterSpacing: 1.2; font.pixelSize: 10; font.bold: true }
                    WitherDisplayTitle { text: page.edition === 0 ? "Мои сборки" : "Клиенты Minecraft"; color: page.theme[14]; font.pixelSize: 34; font.letterSpacing: -1.0; topPadding: 3; bottomPadding: -3 }
                    Label {
                        text: page.edition === 0 ? "Клиентские профили Minecraft со своими файлами и настройками." :
                              "Отдельные клиенты. Каталог серверов остаётся только для Java."
                        color: page.theme[15]; font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.WordWrap
                    }
                }
            }
            Rectangle {
                objectName: "Editions"
                visible: page.editions.length>1
                Layout.preferredWidth: 325
                Layout.preferredHeight: 39
                radius: 9; color: "transparent"; border.color: Wpf.tone(page.theme,"#50445E")
                RowLayout {
                    id: editionBar
                    anchors.centerIn: parent; spacing: 3
                    Repeater {
                        id: editionButtons
                        model: page.editions
                        delegate: Action {
                            id: tab
                            required property int index
                            required property string modelData
                            objectName: "libraryEdition" + String(index)
                            text: index === 1 ? "Bedrock Edition" : modelData; Accessible.name: text
                            selected: page.selectedEdition === index; flatRail: true; implicitHeight: 33; leftPadding: 9; rightPadding: 9
                            implicitWidth: index === 0 ? 69 : index === 1 ? 123 : 119
                            contentItem: RowLayout {
                                spacing: 6
                                EditionMark { name: tab.modelData; Layout.preferredWidth: 16; Layout.preferredHeight: 16 }
                                Label { text: tab.text; color: page.theme[14]; font.pixelSize: 12 }
                                Label {
                                    visible: tab.index === 2; text: "beta"; font.pixelSize: 8; color: page.theme[14]
                                    leftPadding: 4; rightPadding: 4; topPadding: 1; bottomPadding: 1
                                    background: Rectangle { radius: 6; color: Wpf.tone(page.theme,"#635078") }
                                }
                            }
                            onClicked: page.selectEdition(index)
                            Keys.onLeftPressed: event => { const n=Math.max(0, page.selectedEdition-1); page.selectEdition(n); editionButtons.itemAt(n).forceActiveFocus(); event.accepted=true }
                            Keys.onRightPressed: event => { const n=Math.min(page.editions.length-1, page.selectedEdition+1); page.selectEdition(n); editionButtons.itemAt(n)?.forceActiveFocus(); event.accepted=true }
                        }
                    }
                }
            }
            Rectangle {
                id: banner
                objectName: "libraryBanner"
                visible: page.edition !== 0
                Layout.fillWidth: true; Layout.preferredHeight: Math.max(page.bannerMinimum, hero.implicitHeight + 34)
                radius: 17; color: page.theme[3]; border.color: page.theme[6]; clip: true
                Repeater {
                    model: page.edition === 0 ? [] : page.banners
                    delegate: Image {
                        id: layer
                        required property int index
                        required property string modelData
                        anchors.fill: parent; anchors.margins: 1
                        source: modelData; sourceSize.width: 1440
                        fillMode: Image.PreserveAspectCrop
                        horizontalAlignment: Image.AlignHCenter; verticalAlignment: Image.AlignVCenter
                        asynchronous: true
                        opacity: index === page.edition && status === Image.Ready && packArt.status !== Image.Ready ? 1 : 0
                        Behavior on opacity { enabled: page.motion && !(page.editionMotion?.running || page.editionMotion?.committing); NumberAnimation { duration: 230; easing.type: Easing.InOutCubic } }
                    }
                }
                Item {
                    id: packArt
                    objectName: "libraryPackCoverTransition"
                    anchors.fill: parent; anchors.margins: 1
                    visible: page.edition === 0 && !!page.selected.cover && ready
                    readonly property bool ready: base.status === Image.Ready || coming.status === Image.Ready || frozen.status === Image.Ready
                    readonly property int status: ready && visible ? Image.Ready : Image.Null
                    readonly property string wanted: ""
                    property string loading: ""
                    property int revision: 0
                    property var snapshotHold: null
                    property bool basePending: false
                    property bool fast: false
                    property real phase: 0
                    function startNext(url, quick) {
                        shade.stop()
                        phase = 0
                        basePending = false
                        fast = quick
                        loading = url
                        coming.source = url
                        if (coming.status === Image.Ready) incomingReady()
                    }
                    function incomingReady() {
                        if (!loading || loading !== wanted || basePending || shade.running) return
                        if (!page.motion || !visible || (base.status !== Image.Ready && frozen.status !== Image.Ready)) { finish(); return }
                        shade.restart()
                    }
                    function finish() {
                        if (!loading || loading !== wanted) return
                        phase = 1
                        basePending = true
                        base.source = loading
                        if (base.status === Image.Ready) commitBase()
                    }
                    function commitBase() {
                        if (!basePending || base.status !== Image.Ready || String(base.source) !== loading) return
                        basePending = false
                        coming.source = ""
                        frozen.source = ""
                        snapshotHold = null
                        phase = 0
                    }
                    onWantedChanged: {
                        const epoch = ++revision
                        const url = wanted
                        if (!url) {
                            shade.stop(); phase = 0; basePending = false; loading = ""
                            coming.source = ""; base.source = ""; frozen.source = ""; snapshotHold = null
                        } else if (shade.running && page.motion && visible && width>1 && height>1) {
                            const ratio=Math.min(1,Math.sqrt(1000000/(width*height)))
                            if (!packArt.grabToImage(result => {
                                if (epoch !== revision) return
                                snapshotHold = result
                                frozen.source = result.url
                                startNext(url,true)
                            },Qt.size(Math.round(width*ratio),Math.round(height*ratio)))) startNext(url,true)
                        } else startNext(url,false)
                    }
                    Connections {
                        target: page
                        function onMotionChanged() { if (!page.motion && shade.running) { shade.stop(); packArt.finish() } }
                    }
                    Image {
                        id: base; anchors.fill: parent
                        sourceSize: Qt.size(Math.max(32,Math.round(width)),Math.max(32,Math.round(height)))
                        asynchronous: true; fillMode: Image.Stretch; retainWhileLoading: true
                        onStatusChanged: if(status===Image.Ready) packArt.commitBase()
                    }
                    Image { id: frozen; anchors.fill: parent; visible: status===Image.Ready; fillMode: Image.Stretch }
                    Image {
                        id: coming; anchors.fill: parent
                        opacity: packArt.phase; visible: status===Image.Ready
                        sourceSize: Qt.size(Math.max(32,Math.round(width)),Math.max(32,Math.round(height)))
                        asynchronous: true; fillMode: Image.Stretch
                        onStatusChanged: if(status===Image.Ready) packArt.incomingReady()
                    }
                    NumberAnimation {
                        id: shade; target: packArt; property: "phase"; from: 0; to: 1
                        duration: packArt.fast ? 270 : 320
                        easing.type: Easing.BezierSpline; easing.bezierCurve: [0,0,.58,1,1,1]
                        onFinished: packArt.finish()
                    }
                }
                Rectangle {
                    anchors.fill: parent; radius: 17; visible: !packArt.visible
                    gradient: Gradient { orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: "#e0251e2b" }
                        GradientStop { position: .46; color: "#72221a25" }
                        GradientStop { position: 1; color: "#11181123" }
                    }
                }
                WinterTrim { visible: page.winter; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.leftMargin: 8; anchors.rightMargin: 8; height: 10 }
                Rectangle {
                    visible: Qt.colorEqual(page.theme[16],"#00695e")
                    x: 19; y: hero.y - (page.edition === 0 && page.selected.id ? 13 : 7)
                    width: Math.min(hero.width + 16,Math.max(editionHeading.implicitWidth + 16,bannerActions.childrenRect.width + 32,414))
                    height: hero.height + hero.y - y + 7
                    radius: 10; color: Qt.alpha(page.theme[3],235/255)
                }
                RowLayout {
                    id: hero
                    anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
                    anchors.leftMargin: 27; anchors.rightMargin: 15; anchors.topMargin: page.frameWidth >= 1500 ? (banner.height-height)/2 : page.edition === 0 && page.selected.id ? 24 : 14
                    spacing: 9
                    ColumnLayout {
                        Layout.fillWidth: true; Layout.alignment: Qt.AlignTop
                        spacing: 7
                        Label {
                            visible: page.edition !== 0 || !page.selected.id
                            text: page.edition === 2 ? "НЕОФИЦИАЛЬНЫЙ КЛИЕНТ · ЭКСПЕРИМЕНТ" :
                                  page.edition === 1 ? "ОФИЦИАЛЬНЫЙ КЛИЕНТ · BEDROCK EDITION" : "JAVA EDITION"
                            color: Wpf.tone(page.theme,"#d9bcf5"); font.letterSpacing: 1.35; font.pixelSize: 10; font.bold: true
                            Layout.fillWidth: true; wrapMode: Text.WordWrap
                        }
                        WitherDisplayTitle {
                            id: editionHeading
                            objectName: "libraryEditionHeading"
                            transform: HeadingShift { watched: editionHeading; scopeKey: String(page.edition) }
                            text: page.edition === 0 && page.selected.id ? page.selected.name : page.titles[page.edition]; color: page.theme[14]; font.pixelSize: page.compact ? 31 : 38
                            font.letterSpacing: page.compact ? -0.75 : -1.0; Layout.fillWidth: true; Layout.minimumWidth: 0
                        }
                        Label {
                            visible: page.edition !== 0 || !page.selected.id
                            text: page.subtitles[page.edition]
                            color: Wpf.tone(page.theme,"#c9b9d6"); font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.WordWrap
                        }
                        Flow {
                            Layout.fillWidth: true; Layout.topMargin: 5; spacing: 6
                            Repeater { model: page.bannerTags; delegate: Pill { required property string modelData; text: modelData; color: modelData === "Установлена" ? (Qt.colorEqual(page.theme[16],"#00695E") ? "#205941" : "#a9dec4") : modelData === "К установке" ? (Qt.colorEqual(page.theme[16],"#00695e") ? page.theme[18] : "#f0be82") : page.theme[14] } }
                        }
                        NoteJob {
                            visible: page.edition === 0 && !!page.selected.stage
                            text: page.selected.stage === 1 ? "В очереди на установку" : page.selected.stage === 3 ? "Отменяем…" : page.selected.stage === 4 ? "Удаляем временные файлы…" : "Подготовка сборки"
                        }
                        NoteJob {
                            Layout.fillWidth: true
                            visible: page.edition === 2 && !!page.windowsEditionStatus?.horizonDeviceCode
                            text: "Скопируй этот код и введи его на странице Microsoft."
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            visible: page.edition === 2 && !!page.windowsEditionStatus?.horizonDeviceCode
                            TextField {
                                id: horizonCodeField
                                objectName: "libraryHorizonDeviceCode"
                                Layout.fillWidth: true; readOnly: true; selectByMouse: true
                                text: visible ? (page.windowsEditionStatus?.horizonDeviceCode || "") : ""
                                Accessible.name: "Код входа Microsoft для Horizon"
                                color: page.theme[14]; selectionColor: page.theme[16]
                                background: Rectangle { radius: 8; color: page.theme[4]; border.color: page.theme[5] }
                            }
                            Action {
                                objectName: "libraryHorizonCopyCode"
                                text: "Скопировать код"; implicitWidth: naturalWidth
                                onClicked: {
                                    if (!horizonCodeField.text) return
                                    horizonCodeField.selectAll()
                                    horizonCodeField.copy()
                                    horizonCodeField.deselect()
                                }
                            }
                            Action {
                                objectName: "libraryHorizonOpenMicrosoft"
                                text: "Открыть Microsoft"; implicitWidth: naturalWidth
                                onClicked: page.openHorizonVerification()
                            }
                        }
                        Flow {
                            id: bannerActions
                            visible: page.edition !== 0 || (!!page.selected.id && !page.selected.stage)
                            Layout.fillWidth: true; Layout.topMargin: 5; spacing: 6
                            Action {
                                objectName: "clientPrimaryPackAction"
                                enabled: page.edition !== 0 ? !["checking","launching","installing","horizonSigningIn","horizonLaunching","unsupported","running"].includes(page.editionState) : !page.activeVanilla(page.selected.id || "") && !page.runningVanilla(page.selected.id || "")
                                text: page.edition !== 0 ? (page.editionState === "checking" ? "Проверка…" :
                                    page.edition === 1 && page.editionState === "installed" ? "Запустить" :
                                    page.canInstallHorizon ? "Установить Horizon" :
                                    page.edition === 2 && page.windowsEditionStatus?.horizonInstallAvailable && page.editionState === "installed" ? "Запустить Horizon" :
                                    page.editionState === "horizonSignInRequired" ? "Войти через Microsoft" :
                                    ["installing","horizonSigningIn","horizonLaunching"].includes(page.editionState) ? page.editionStateText :
                                    page.edition === 1 && ["launching","running"].includes(page.editionState) ? page.editionStateText : "Проверить установку") : !page.libraryModel.fixtureMode ? (page.runningVanilla(page.selected.id || "") ? "Игра запущена" :
                                    page.activeVanilla(page.selected.id || "") ? "Подготовка…" :
                                    page.requiredArchiveFiles(page.selected.id || "") ? "Недостающие файлы" :
                                    page.canInstallVanilla(page.selected.id || "") && (page.microsoftProfileReady || page.offlineProfileReady) ? qsTr("Играть") :
                                    page.canInstallVanilla(page.selected.id || "") ? (page.preparationErrorText ? "Повторить подготовку" : "Скачать сборку") :
                                    page.preparedVanilla(page.selected.id || "") ? page.launchText(page.selected.id || "") : "Проверить файлы игры") : page.selected.prepared ? "Запустить" : "Скачать сборку"
                                glyph: page.edition === 0 && (page.preparedVanilla(page.selected.id || "") ||
                                    (page.canInstallVanilla(page.selected.id || "") && (page.microsoftProfileReady || page.offlineProfileReady))) ? (page.microsoftProfileReady || page.offlineProfileReady ? "Play" : "Windows")
                                    : page.edition === 0 && page.selected.prepared ? "Play" : page.edition === 1 && ["installed","launching","running"].includes(page.editionState) ? "Play" : page.canInstallHorizon ? "TrayDownload" : page.edition !== 0 ? "Refresh" : "TrayDownload"
                                highlightedAction: true; implicitHeight: 36; implicitWidth: Math.max(naturalWidth, page.edition !== 0 ? 175 : page.selected.prepared ? 110 : 208); onClicked: {
                                    if (page.edition === 0 && page.selected.id && !page.libraryModel.fixtureMode) page.activatePrimaryPack(page.selected.id)
                                    else if (page.edition === 0 && page.selected.id && !page.selected.prepared) page.libraryModel.preparePreview(page.selected.id)
                                    else if (page.edition === 1 && page.editionState === "installed") page.windowsEditionStatus?.playBedrock()
                                    else if (page.canInstallHorizon) page.windowsEditionStatus?.installHorizon()
                                    else if (page.edition === 2 && page.editionState === "installed" && page.windowsEditionStatus?.horizonInstallAvailable) page.windowsEditionStatus?.playHorizon()
                                    else if (page.edition === 2 && page.editionState === "horizonSignInRequired") page.startHorizonMicrosoftSignIn()
                                    else if (page.edition !== 0) page.windowsEditionStatus?.refresh(page.edition)
                                    else page.previewAction(text,"details")
                                }
                            }
                            Action {
                                objectName: "libraryHorizonCancel"
                                visible: page.edition === 2 && ["installing","horizonSigningIn","horizonLaunching"].includes(page.editionState)
                                text: "Отменить"; implicitWidth: naturalWidth
                                onClicked: {
                                    page.horizonBrowserPending = false
                                    page.windowsEditionStatus?.cancelHorizon()
                                }
                            }
                            Action {
                                objectName: "libraryHorizonAccount"
                                visible: page.edition === 2 && !!page.windowsEditionStatus?.horizonInstallAvailable &&
                                         page.editionState === "installed"
                                text: "Вход в Horizon"; implicitWidth: naturalWidth
                                onClicked: page.startHorizonMicrosoftSignIn()
                            }
                            Action {
                                objectName: "libraryHorizonRecheck"
                                visible: page.edition === 2 && page.editionState === "running"
                                text: "Проверить состояние"; glyph: "Refresh"; implicitWidth: naturalWidth
                                onClicked: page.windowsEditionStatus?.refresh(2)
                            }
                            Action {
                                objectName: "libraryBedrockRecheck"
                                visible: page.edition === 1 && ["installed","running"].includes(page.editionState)
                                text: "Проверить установку"; glyph: "Refresh"; implicitWidth: naturalWidth
                                onClicked: page.windowsEditionStatus?.refresh(1)
                            }
                            Action {
                                visible: page.edition === 0 && !!page.selected.id
                                enabled: !page.libraryModel.readOnly && !page.activeVanilla(page.selected.id || "") && !page.runningVanilla(page.selected.id || "")
                                objectName: "libraryRestorePack"
                                text: page.libraryModel.fixtureMode ? "Восстановить" : "Резервные копии"
                                leftPadding: 13; glyph: "History"; implicitWidth: Math.max(naturalWidth,134)
                                onClicked: page.packAction("restore",page.selectedKey)
                            }
                            Action {
                                visible: page.edition === 1 || (page.edition === 0 && !!page.selected.id)
                                text: page.edition === 1 ? "Microsoft Store" : ""; glyph: page.edition === 0 ? "More" : ""
                                Accessible.name: page.edition === 1 ? text : "Настройки сборки"
                                id: more
                                implicitWidth: page.edition === 0 ? 36 : Math.max(110,naturalWidth+20); leftPadding: 0; rightPadding: 0
                                objectName: "libraryPackMore"
                                enabled: !page.activeVanilla(page.selected.id || "") && !page.runningVanilla(page.selected.id || "")
                                onClicked: page.edition === 1 ? page.openEditionSource() : page.openPackMenu(page.selectedKey,more,false)
                            }
                        }
                    }
                    Rectangle {
                        objectName: "libraryEditionMark"
                        Layout.alignment: Qt.AlignTop
                        Layout.preferredWidth: 84; Layout.preferredHeight: 63; Layout.topMargin: page.edition === 0 && page.selected.id ? -9 : 0
                        color: page.theme[3]; border.color: page.theme[6]; radius: 11
                        Accessible.name: page.titles[page.edition]
                        ColumnLayout {
                            anchors.centerIn: parent; spacing: 1
                            EditionMark { name: page.editions[page.edition]; Layout.alignment: Qt.AlignHCenter; Layout.bottomMargin: 2 }
                            Label { text: page.edition === 2 ? "HORIZON" : "MINECRAFT"; color: page.theme[14]; font.bold: true; font.pixelSize: 11; Layout.alignment: Qt.AlignHCenter }
                            Label { text: page.edition === 2 ? "RUST CLIENT" : page.editions[page.edition].toUpperCase() + " EDITION"; color: page.theme[15]; font.bold: true; font.pixelSize: 9; Layout.alignment: Qt.AlignHCenter }
                        }
                    }
                }
                Pill {
                    objectName: "libraryPlaytimeChip"
                    visible: page.edition === 0 && Number(page.selected.played || 0) > 0
                    anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 14
                    leftPadding: 28
                    LibraryGlyph { name: "Clock"; width: 13; height: 13; anchors.left: parent.left; anchors.leftMargin: 9; anchors.verticalCenter: parent.verticalCenter; ink: page.theme[15] }
                    text: page.playingLabel(Number(page.selected.played || 0)) + " в этой сборке"
                    color: page.theme[14]; topPadding: 6; bottomPadding: 6; rightPadding: 10
                }
                Rectangle { anchors.fill: parent; radius: 17; color: "transparent"; border.color: page.theme[5] }
            }
            Rectangle {
                objectName: "libraryContinueCard"
                visible: page.edition === 0 && !!page.recent.id && (!!page.resumeChoice.token || !!page.recent.destination || !page.libraryModel.count)
                Layout.fillWidth: true; Layout.preferredHeight: page.shortJavaViewport ? Math.max(48, resumeRow.implicitHeight + 12) : Math.max(66, resumeRow.implicitHeight + 18); Layout.topMargin: -5
                color: page.theme[3]; border.color: page.theme[5]; radius: 16
                RowLayout {
                    id: resumeRow
                    anchors.fill: parent; anchors.margins: 14; spacing: 8
                    anchors.topMargin: page.shortJavaViewport ? 6 : 14; anchors.bottomMargin: anchors.topMargin
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 3
                        Label { Layout.fillWidth: true; elide: Text.ElideRight; color: page.theme[14]; font.pixelSize: 14; font.weight: Font.DemiBold; text: (page.resumeChoice.name ? page.resumeChoice.name + " · " : page.recent.destination ? page.recent.destination + " · " : "") + (page.recent.name || "") }
                        Label { Layout.fillWidth: true; elide: Text.ElideRight; color: page.theme[15]; font.pixelSize: 12; text: page.resumeChoice.kind === "world" ? page.atlasWords("Последний одиночный мир","Last single-player world") :
                            page.resumeChoice.kind === "server" || page.recent.destination ? page.atlasWords("Подключиться к последнему серверу","Connect to the last server") :
                            page.atlasWords("Вернуться к последней сборке","Return to the last modpack") }
                    }
                    Action {
                        objectName: "libraryContinueButton"
                        text: page.atlasWords("Продолжить игру", "Resume game"); glyph: "Play"; highlightedAction: true; implicitHeight: 32; implicitWidth: Math.max(150, naturalWidth + 4)
                        onClicked: {
                            const id = page.recent.id, token = page.resumeChoice.token
                            page.filter = 0; search.clear(); page.choosePack(id); page.positionViewAtBeginning()
                            if (token) page.vanillaClientControl.resume(id,token)
                            else if (page.libraryModel.fixtureMode && page.recent.destination) page.previewAction("Продолжить игру", "details")
                        }
                    }
                }
            }
            ColumnLayout {
                id: javaTools
                objectName: "atlasLibraryToolbar"
                visible: page.edition === 0
                Layout.fillWidth: true
                spacing: page.narrow ? 10 : 16
                Item {
                    id: atlasHeading
                    Layout.fillWidth: true
                    Layout.preferredHeight: atlasHeading.actionsBelow ? atlasCaption.height + 8 + actionsHeight
                                                                      : Math.max(atlasCaption.height, actionsHeight)
                    readonly property real available: page.cardSpace
                    readonly property var actionWidths: [createPack.implicitWidth,importPack.implicitWidth,
                        modrinthPacks.implicitWidth,packUpdatesButton.implicitWidth].concat(ownLibrary.visible?[ownLibrary.implicitWidth]:[])
                    readonly property real combined: actionWidths.reduce((n,w)=>n+w,0)+5*(actionWidths.length-1)
                    readonly property bool actionsBelow: available < combined + atlasCaption.implicitWidth + 12
                    readonly property real actionsWidth: actionsBelow ? available : combined+1
                    readonly property int actionsHeight: page.atlasRows(actionWidths,actionsWidth,5)*37-5
                    Column {
                        id: atlasCaption
                        anchors.left: parent.left; anchors.top: parent.top
                        spacing: 1
                        Label {
                            objectName: "atlasLibraryTitle"; text: page.atlasWords("Мои сборки","My packs")
                            color: page.atlasTones.ink; font.pixelSize: page.narrow ? 21 : page.compact ? 23 : 25
                            font.family: WitherDisplayFont.status === FontLoader.Ready ? WitherDisplayFont.name : Qt.application.font.family
                            font.weight: Font.ExtraBold; font.letterSpacing: -0.7
                        }
                        Label { objectName: "libraryCount"; text: page.libraryModel.count + page.atlasWords(" из "," of ") + page.libraryModel.total + page.atlasWords(" сборок"," packs"); color: page.atlasTones.fieldInk; font.pixelSize: 11 }
                    }
                    Flow {
                        id: atlasActions
                        x: atlasHeading.actionsBelow ? 0 : Math.max(0,atlasHeading.available-atlasHeading.actionsWidth)
                        y: atlasHeading.actionsBelow ? atlasCaption.height + 8 : (atlasHeading.height - height)/2
                        width: atlasHeading.actionsWidth
                        height: atlasHeading.actionsHeight
                        spacing: 5
                        AtlasTool {
                            id: createPack; objectName: "NewInstance"; symbol: "Add"; mint: true
                            text: page.atlasWords("Создать сборку","Create pack")
                            enabled: !page.libraryModel.readOnly
                            onClicked: page.previewAction(text,"atlasCreate")
                        }
                        AtlasTool {
                            id: importPack; objectName: "atlasImport"; symbol: "TrayDownload"
                            text: page.atlasWords("Импорт","Import"); enabled: !page.libraryModel.readOnly
                            onClicked: page.previewAction(text,"atlasImport")
                        }
                        AtlasTool {
                            id: modrinthPacks; objectName: "atlasModrinth"; symbol: "Folder"
                            text: page.atlasWords("Модринт","Modrinth"); enabled: !page.libraryModel.readOnly && page.modrinthAvailable
                            onClicked: page.previewAction(text,"atlasModrinth")
                        }
                        AtlasTool {
                            id: packUpdatesButton; objectName: "libraryOpenUpdates"; symbol: "Up"
                            text: page.atlasWords("Проверить обновления","Check updates"); enabled: page.libraryModel.canUpdatePack(page.selectedKey)
                            onClicked: page.previewAction(text,"updates")
                        }
                        AtlasTool {
                            id: ownLibrary; visible: page.libraryModel.readOnly; symbol: "Folder"
                            text: page.atlasWords("Своя библиотека","My library")
                            onClicked: { page.libraryModel.openLocalLibrary(); page.clearSearch(); page.selectedKey = "" }
                        }
                    }
                }
                Item {
                    id: filterFrame
                    Layout.fillWidth: true
                    Layout.preferredHeight: page.atlasRows([search.width,filterGroup.width,
                                                          atlasSorting.width,atlasLayouts.width],page.cardSpace,5)*40-5
                    Flow {
                    id: polarFilters
                    width: page.cardSpace
                    height: filterFrame.height
                    spacing: 5
                    TextField {
                        id: search
                        objectName: "librarySearch"
                        width: Math.max(page.narrow ? 119 : 132, Math.floor(page.cardSpace - filterGroup.width -
                                        atlasSorting.width - atlasLayouts.width - 15))
                        height: 35; leftPadding: 26; rightPadding: 6
                        placeholderText: page.atlasWords("Поиск сборок","Search packs")
                        Accessible.name: placeholderText
                        font.pixelSize: 11; color: page.atlasTones.ink; placeholderTextColor: page.atlasTones.fieldInk
                        selectionColor: page.atlasTones.accent; selectedTextColor: page.atlasTones.onAccent
                        onTextChanged: page.libraryModel.search(text)
                        LibraryGlyph { name: "Search"; ink: page.atlasTones.fieldInk; width: 12; height: 12; x: 8; anchors.verticalCenter: parent.verticalCenter }
                        background: Rectangle { radius: 8; color: page.atlasTones.field; border.color: search.activeFocus ? page.atlasTones.focus : page.atlasTones.divider }
                    }
                    Rectangle {
                        id: filterGroup
                        width: atlasFilterButtons.implicitWidth + 8; height: 35; radius: 10
                        color: page.atlasTones.field; border.color: page.atlasTones.divider
                        Row {
                            id: atlasFilterButtons; anchors.centerIn: parent; spacing: 2
                            Repeater {
                                model: [0,3,1,2]
                                AtlasTool {
                                    required property int modelData
                                    objectName: "libraryFilter" + modelData
                                    framed: false; activeChoice: page.filter === modelData
                                    text: modelData === 3 ? page.atlasWords("Избранное","Favorites") :
                                        modelData === 1 ? page.atlasWords("Установлены","Installed") :
                                        modelData === 2 ? page.atlasWords("К установке","To install") : page.atlasWords("Все","All")
                                    onClicked: page.filter = modelData
                                }
                            }
                        }
                    }
                    WpfSettingsChoice {
                        id: atlasSorting
                        objectName: "librarySort"
                        theme: page.atlasTheme
                        width: page.narrow && page.sortMode === 0 ? 105 : page.compact ? 161 : 176
                        height: 35; rightPadding: 21; font.pixelSize: page.compact ? 10 : 11
                        background: Rectangle { radius: 8; color: page.atlasTones.field; border.color: atlasSorting.hot ? page.atlasTones.focus : page.atlasTones.divider }
                        model: [page.atlasWords("По имени","Name"),page.atlasWords("По последнему запуску","Last launched"),page.atlasWords("По времени игры","Playtime")]
                        currentIndex: page.sortMode
                        Accessible.name: page.atlasWords("Сортировка","Sort")
                        onActivated: index => page.sortMode = index
                        menuMinimumWidth: 168
                    }
                    Rectangle {
                        id: atlasLayouts
                        width: layoutRow.implicitWidth + 8; height: 35; radius: 10
                        color: page.atlasTones.field; border.color: page.atlasTones.divider
                        Row {
                            id: layoutRow; anchors.centerIn: parent; spacing: 2
                            Repeater {
                                model: ["AtlasCompact","AtlasGrid","AtlasList"]
                                AtlasTool {
                                    required property int index
                                    required property string modelData
                                    objectName: ["libraryDenseMode","libraryGridMode","libraryListMode"][index]
                                    symbol: modelData
                                    text: index === 0 ? page.atlasWords("Компактная сетка","Compact grid") :
                                          index === 1 ? page.atlasWords("Большая сетка","Large grid") : page.atlasWords("Список","List")
                                    iconOnly: true; framed: false
                                    activeChoice: page.atlasMode === index
                                    onClicked: page.atlasMode = index
                                }
                            }
                        }
                    }
                }
                }
            }
            ColumnLayout {
                visible: page.edition === 0 &&
                    (!!page.launchErrorText || !!page.preparationErrorText || page.offerRuntimeRepair ||
                     (page.offlineProfileReady && !!page.localLaunchFeedbackId) ||
                     (!page.libraryModel.fixtureMode && !page.microsoftProfileReady && !page.offlineProfileReady &&
                      (page.preparedVanilla(page.selected.id || "") || page.canInstallVanilla(page.selected.id || ""))))
                Layout.fillWidth: true; spacing: 4
                        Label {
                            id: launchFailureBanner
                            objectName: "libraryLaunchFailure"
                            Layout.fillWidth: true; Layout.minimumWidth: 0
                            visible: page.edition === 0 && !!page.launchErrorText &&
                                     !page.selected.stage && !page.activeVanilla(page.selected.id)
                            text: page.launchErrorText
                            textFormat: Text.PlainText
                            color: page.theme[18]
                            wrapMode: Text.Wrap
                            maximumLineCount: 3
                            elide: Text.ElideRight
                            Accessible.name: text
                            HoverHandler { id: launchFailureHover }
                            ToolTip.visible: launchFailureHover.hovered && launchFailureBanner.truncated
                            ToolTip.text: launchFailureBanner.text
                        }
                        Action {
                            objectName: "libraryRuntimeRepairOffer"
                            visible: page.edition === 0 && page.offerRuntimeRepair && !page.activeVanilla(page.selected.id)
                            text: "Восстановить файлы игры"; glyph: "Refresh"
                            onClicked: page.packAction("vanillaRepair",page.selected.id)
                        }
                        Label {
                            id: preparationErrorBanner
                            objectName: "libraryPreparationError"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            visible: page.edition === 0 && page.preparationErrorText !== "" &&
                                     !page.selected.stage && !page.activeVanilla(page.selected.id || "") &&
                                     !page.preparedVanilla(page.selected.id || "")
                            text: visible ? "Не удалось подготовить сборку: " + page.preparationErrorText : ""
                            textFormat: Text.PlainText
                            color: page.theme[18]
                            wrapMode: Text.Wrap
                            maximumLineCount: 3
                            elide: Text.ElideRight
                            Accessible.name: text
                            HoverHandler { id: preparationErrorHover }
                            ToolTip.visible: preparationErrorHover.hovered && preparationErrorBanner.truncated
                            ToolTip.text: preparationErrorBanner.text
                        }
                        Label {
                            objectName: "libraryLocalLaunchStatus"
                            Layout.fillWidth: true
                            visible: page.edition === 0 && page.offlineProfileReady && !page.launchErrorText && page.localLaunchFeedbackId !== "" &&
                                     page.localLaunchFeedbackId === page.selected.id && text !== ""
                            text: page.currentGameNotice
                            color: page.theme[15]
                            wrapMode: Text.Wrap
                        }
                            Action {
                                objectName: "libraryOfflineEntry"
                                visible: page.edition === 0 && !page.libraryModel.fixtureMode && !page.microsoftProfileReady && !page.offlineProfileReady && (page.preparedVanilla(page.selected.id || "") || page.canInstallVanilla(page.selected.id || ""))
                                enabled: !page.activeVanilla(page.selected.id || "") && !page.runningVanilla(page.selected.id || "")
                                text: "Играть локально"; glyph: "Play"
                                onClicked: {
                                    page.localLaunchFeedbackId = page.selected.id
                                    page.packAction("offlineProfile",page.selected.id)
                                }
                            }
            }
            Rectangle {
                objectName: "libraryEmpty"
                visible: page.edition === 0 && ((!page.libraryModel.count && !page.backgroundArchiveActive) || page.libraryModel.error.length > 0)
                color: page.theme[3]; border.color: page.theme[5]; radius: 12
                Layout.fillWidth: true; implicitHeight: empty.implicitHeight + 36
                Label {
                    id: empty; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 18
                    text: page.libraryModel.error || (page.libraryModel.total === 0 ? "Библиотека пока пуста" : "Сборки не найдены")
                    color: page.libraryModel.error ? page.theme[18] : page.theme[15]; wrapMode: Text.WordWrap; font.pixelSize: 12
                }
            }
            GridLayout {
                visible: page.edition !== 0
                Layout.fillWidth: true; columns: page.cardSpace < 640 ? 1 : 2
                rowSpacing: 9; columnSpacing: 10
                Repeater {
                    model: ["Источник установки","Совместимость"]
                    delegate: Rectangle {
                        id: panel
                        required property int index
                        required property string modelData
                        Layout.fillWidth: true; Layout.preferredWidth: 280; implicitHeight: info.implicitHeight + 28
                        color: page.theme[3]; border.color: page.theme[5]; radius: 12
                        ColumnLayout {
                            id: info; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 14; spacing: 8
                            Label { text: panel.modelData; color: page.theme[14]; font.bold: true }
                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: page.theme[5] }
                            RowLayout {
                                Layout.fillWidth: true
                                LibraryGlyph {
                                    name: panel.index === 0 ? "TrayDownload" : "Layers"; ink: page.theme[16]
                                    Layout.preferredWidth: 18; Layout.preferredHeight: 18
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 3
                                    Label {
                                        Layout.fillWidth: true; wrapMode: Text.Wrap
                                        text: panel.index === 0 ? (page.edition === 1 ? "Microsoft Store" : "Horizon · подписанный выпуск") : (page.edition === 1 ? "Аддоны Bedrock" : "Отдельный профиль Horizon")
                                        color: page.theme[14]; font.weight: Font.DemiBold
                                    }
                                    Label {
                                        text: panel.index === 0 ? (page.edition === 1 ? (page.windowsEditionStatus?.detail || "Нужна установленная Minecraft: Bedrock Edition из Microsoft Store.") : (page.windowsEditionStatus?.detail || (page.editionState === "installing" && page.windowsEditionStatus?.horizonProgress >= 0 ? "Скачивание архива: " + page.windowsEditionStatus.horizonProgress + " %" : "Подписанный выпуск Horizon " + page.horizonPinnedRelease + "."))) :
                                                                   (page.edition === 1 ? "Bedrock использует свои дополнения и форматы миров." : "Требуется совместимая лицензированная Java Edition.")
                                        color: page.theme[15]; Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 12
                                    }
                                }
                                Action {
                                    visible: panel.index === 0; objectName: "libraryViewEditionSource"; centeredHeader: true
                                    font.family: WitherDisplayFont.status === FontLoader.Ready ? WitherDisplayFont.name : Qt.application.font.family
                                    font.weight: Font.ExtraBold
                                    font.variableAxes: WitherDisplayFont.status === FontLoader.Ready ? ({ "wght": 800 }) : ({})
                                    text: "Смотреть"
                                    implicitWidth: Math.max(naturalWidth + 8, 108)
                                    Layout.minimumWidth: implicitWidth
                                    Layout.preferredWidth: implicitWidth
                                    Layout.alignment: Qt.AlignVCenter
                                    onClicked: page.openEditionSource()
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    delegate: Item {
        id: cell
        required property int index
        required property string packId
        required property string packName
        required property string minecraft
        required property string loader
        required property string loaderVersion
        required property string provider
        required property int memoryMiB
        required property string packCover
        required property bool packPrepared
        required property double packPlayed
        required property double packLastLaunch
        required property bool favorite
        required property int packJobStage
        required property int packJobProgress
        required property string packJobText
        required property string packJobBadge
        required property string packImportKey
        readonly property bool importing: packImportKey !== ""
        readonly property bool localInstallReady: !importing && page.canInstallVanilla(packId)
        readonly property var importState: importing ? (page.backgroundArchives[packImportKey] || ({})) : ({})
        width: page.cellWidth; height: page.cellHeight
        LibraryCard {
            anchors.fill: parent
            anchors.leftMargin: page.inset
            anchors.rightMargin: page.tileGap-page.inset
            anchors.bottomMargin: page.tileGap
            theme: page.theme; motion: page.motion; winter: page.winter
            objectName: cell.importing ? "libraryBackgroundArchive" : "libraryPackCard"
            title: cell.packName; minecraft: cell.minecraft
            atlasMode: page.atlasMode; atlasEnglish: page.atlasEnglish; atlasPalette: page.atlasTones; atlasNarrow: page.atlasNarrowCards; atlasCoverKey: cell.packId || cell.packImportKey
            lastLaunchMs: cell.packLastLaunch; favorite: cell.favorite
            canRemove: !cell.importing && !page.libraryModel.readOnly
            loader: cell.loader; loaderVersion: cell.loaderVersion
            provider: cell.provider; cover: cell.packCover; prepared: cell.packPrepared; playedSeconds: cell.packPlayed
            jobStage: cell.importing ? (cell.importState.cancelling ? 3 : 2) :
                page.activeVanilla(cell.packId) ? 2 : cell.packJobStage
            coverProgress: cell.importing ? !!cell.importState.progressLabel : page.activeVanilla(cell.packId) ? !!page.vanillaClientControl?.progressMeasured : cell.packJobStage === 2
            jobProgress: cell.importing ? Math.floor((cell.importState.fraction || 0) * 100) : page.activeVanilla(cell.packId) ? Math.round(page.vanillaClientControl.fraction*100) : cell.packJobProgress
            jobText: cell.importing ? page.archiveProgressText(cell.importState) :
                page.activeVanilla(cell.packId) ? page.currentGameNotice : cell.packJobText
            jobBadge: cell.importing ? (cell.importState.progressLabel ? jobProgress + "%" : "") :
                page.activeVanilla(cell.packId) ? (page.vanillaClientControl.progressMeasured ? jobProgress + "%" : "") : cell.packJobBadge
            checkLocal: !cell.importing && !page.libraryModel.fixtureMode
            missingArchiveFiles: checkLocal && !!page.requiredArchiveFiles(cell.packId)
            installLocal: cell.localInstallReady
            playLocal: page.preparedVanilla(cell.packId)
            prepareAndPlayLocal: (page.microsoftProfileReady || page.offlineProfileReady) && cell.localInstallReady
            gameRunning: page.runningVanilla(cell.packId)
            clientBlocked: !!page.vanillaClientControl && (page.vanillaClientControl.busy || page.vanillaClientControl.runningId !== "")
            onPrepare: { if (cell.importing) return; page.choosePack(cell.packId); if (page.libraryModel.fixtureMode) page.libraryModel.preparePreview(cell.packId); else page.activatePrimaryPack(cell.packId) }
            allowJobCancel: !cell.importing || (!cell.importState.finishing && !cell.importState.cancelling)
            cancelJobLabel: cell.importing ? qsTr("Отменить импорт") + " " + title : qsTr("Отменить") + " " + title
            onCancelJob: {
                if (cell.importing) page.libraryModel.cancelArchiveImport(cell.packImportKey)
                else if (page.activeVanilla(cell.packId)) page.vanillaClientControl.cancel()
                else page.libraryModel.cancelPreview(cell.packId)
            }
            selected: !cell.importing && page.selectedKey === cell.packId
            onChoose: { if (!cell.importing) page.choosePack(cell.packId) }
            onSettings: { if (cell.importing) return; page.choosePack(cell.packId); page.packSettings(cell.packName,cell.minecraft,cell.loader,Number(cell.memoryMiB),cell.packId) }
            onOpenMenu: anchor => { if (!cell.importing) page.openPackMenu(cell.packId,anchor,cell.favorite) }
            onPackAction: kind => { if (!cell.importing) page.packAction(kind,cell.packId) }
            onAction: (title,kind) => { if (!cell.importing) page.previewAction(title,kind) }
        }
    }
}
