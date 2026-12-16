import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs

Dialog {
    id: view
    required property var theme
    required property var libraryModel
    property bool accountCanShare: false
    signal shareToFriend(string id,string name)
    objectName: "packActions"
    property var storageReport: ({})
    property bool storageBusy: false
    property bool storageConfirm: false
    function storageSize(bytes) {
        if (bytes < 1024) return qsTr("%1 B").arg(bytes)
        if (bytes < 1048576) return qsTr("%1 KiB").arg((bytes / 1024).toFixed(1))
        if (bytes < 1073741824) return qsTr("%1 MiB").arg((bytes / 1048576).toFixed(1))
        return qsTr("%1 GiB").arg((bytes / 1073741824).toFixed(1))
    }
    function refreshStorage() {
        storageConfirm = false
        storageReport = ({})
        storageBusy = libraryModel.scanPackStorage(packId)
        if (!storageBusy) status = qsTr("Cannot scan this pack.")
    }
    Connections {
        target: view.libraryModel
        function onPackStorageScanned(id, report) {
            if (view.mode === "storage" && view.packId === id) {
                view.storageReport = report
                view.storageBusy = false
            }
        }
    }
    property string mode: "restore"
    property string packId: ""
    property string packName: ""
    property bool fixtureRunning: false
    property var removalPaths: []
    onOpened: if (mode === "remove") cancelPackAction.forceActiveFocus()
    readonly property bool compactReadiness: mode === "readiness" && !showReadinessReport && !showReadinessIssues && !showGameFileRescues && !(readiness.rows || []).length
    property bool checkingReadiness: false
    property var readiness: ({})
    property bool showReadinessIssues: false
    property string readinessFileKey: ""
    readonly property var readinessCopyPaths: Array.from(readiness.copyPaths || [])
    property string readinessFileNote: ""
    readonly property var damagedFilePaths: Array.from(readiness.replacePaths || [])
    property bool showReadinessReport: false
    property string readinessReportText: ""
    property bool showGameFileRescues: false
    function openReadinessReport() {
        if (mode!=="readiness" || !visible || checkingReadiness) return
        readinessReportText=libraryModel.packReadinessReport(packId)
        if (!readinessReportText) return
        showReadinessReport=true
        showReadinessIssues=false
        showGameFileRescues=false
        damagedPath=""; damagedCopy=""; pendingGameUndo=""
        readinessFileNote=""
    }
    function saveReadinessReport(file: url): bool {
        if (mode!=="readiness" || !visible || !showReadinessReport || checkingReadiness) return false
        const ok=libraryModel.savePackReadinessReport(packId,file)
        readinessFileNote=ok ? "Отчёт сохранён." : libraryModel.jobNotice
        return ok
    }
    property var gameFileRescues: []
    property string pendingGameUndo: ""
    readonly property var pendingGameRescue: gameFileRescues.find(entry=>entry.id===pendingGameUndo) || ({})
    function refreshGameRescues() {
        gameFileRescues=Array.from(libraryModel.gameFileRescues(packId))
    }
    function toggleGameRescues() {
        showGameFileRescues=!showGameFileRescues
        showReadinessIssues=false
        pendingGameUndo=""
        damagedPath=""; damagedCopy=""
        if(showGameFileRescues) refreshGameRescues()
    }
    function selectGameUndo(point: string): bool {
        if (mode!=="readiness" || !visible || !showGameFileRescues || checkingReadiness ||
            !gameFileRescues.some(entry=>entry.id===point && entry.usable && !entry.used)) return false
        pendingGameUndo=point
        readinessFileNote=""
        return true
    }
    function confirmGameUndo(): bool {
        if (!pendingGameUndo || !selectGameUndo(pendingGameUndo)) return false
        const ok=libraryModel.undoGameFileReplacement(packId,pendingGameUndo)
        restoringReadinessFile=ok
        checkingReadiness=ok
        pendingGameUndo=""
        readinessFileNote=ok ? "" : libraryModel.jobNotice
        return ok
    }
    property string damagedPath: ""
    property url damagedCopy: ""
    function stageDamagedCopy(path: string,source: url): bool {
        if (mode!=="readiness" || !visible || checkingReadiness ||
            !damagedFilePaths.includes(path) || !source.toString()) return false
        damagedPath=path
        damagedCopy=source
        readinessFileNote=""
        return true
    }
    function confirmDamagedCopy(): bool {
        if (mode!=="readiness" || !visible || checkingReadiness ||
            !damagedFilePaths.includes(damagedPath) || !damagedCopy.toString()) return false
        const key=damagedPath===readiness.clientPath ? "client" :
            damagedPath===readiness.indexPath ? "assetIndex" : damagedPath
        const ok=libraryModel.replaceDamagedGameFile(packId,key,damagedCopy)
        restoringReadinessFile=ok
        checkingReadiness=ok
        readinessFileNote=ok ? "" : libraryModel.jobNotice
        damagedPath=""; damagedCopy=""
        return ok
    }
    property bool restoringReadinessFile: false
    readonly property var readinessFolderKeys: (readiness.copyClient ? ["client"] : [])
        .concat(readiness.copyIndex ? ["assetIndex"] : []).concat(readinessCopyPaths)
    function restoreReadinessFolder(folder: url): bool {
        if (mode!=="readiness" || !visible || checkingReadiness || !readinessFolderKeys.length) return false
        const ok=libraryModel.copyMissingGameFolder(packId,readinessFolderKeys,folder)
        restoringReadinessFile=ok
        checkingReadiness=ok
        readinessFileNote=ok ? "" : libraryModel.jobNotice
        return ok
    }
    function pickReadinessFile(key: string) {
        readinessFileKey=key
        readinessFilePicker.open()
    }
    function restoreReadinessFile(key: string, source: url): bool {
        if (mode!=="readiness" || !visible || checkingReadiness ||
            !(key==="client" ? readiness.copyClient : key==="assetIndex" ? readiness.copyIndex : readinessCopyPaths.includes(key))) return false
        const ok=libraryModel.copyMissingGameFile(packId,key,source)
        restoringReadinessFile=ok
        checkingReadiness=ok
        readinessFileNote=ok ? "" : libraryModel.jobNotice
        return ok
    }
    property url javaHome: ""
    property var inspectedJava: ({})
    property var savedJava: ({})
    readonly property url savedJavaHome: savedJava.folder || ""
    readonly property bool canSaveJava: !checkingReadiness && inspectedJava.state === "match" &&
        !savedJava.error && javaHome.toString() !== savedJavaHome.toString()
    function changeJavaSelection(clear: bool): bool {
        if (mode!=="readiness" || !visible || checkingReadiness ||
            (clear ? !savedJava.folder : !canSaveJava)) return false
        if (!libraryModel.setPackJavaSelection(packId,clear ? "" : javaHome)) {
            status=libraryModel.jobNotice
            return false
        }
        savedJava=libraryModel.packJavaSelection(packId)
        javaHome=savedJava.folder || ""
        inspectedJava=javaHome.toString() ? libraryModel.inspectLocalJava(javaHome,readiness.java || 0) : ({})
        status=clear ? "Выбор Java для сборки сброшен." : "Папка Java сохранена для этой сборки."
        return true
    }
    function inspectJavaHome(folder: url): bool {
        if (mode!=="readiness" || !visible || checkingReadiness) return false
        status=""
        javaHome=folder
        inspectedJava=libraryModel.inspectLocalJava(folder,readiness.java || 0)
        return true
    }
    readonly property var readinessIssues: Array.from(readiness.issues || [])
    function checkReadiness(): bool {
        if (mode!=="readiness" || !visible || checkingReadiness) return false
        const ok=libraryModel.inspectPackReadiness(packId)
        checkingReadiness=ok
        status=ok ? "" : libraryModel.jobNotice
        if(ok) {readiness=({}); showReadinessIssues=false; showReadinessReport=false; readinessReportText=""; damagedPath=""; damagedCopy=""}
        return ok
    }
    property string curseQuery: ""
    property var curseData: ({})
    readonly property var curseRows: Array.from(curseData.rows || [])
    readonly property var visibleCurseRows: curseRows.filter(row =>
        !curseQuery.trim() || String(row.project).includes(curseQuery.trim()) || String(row.file).includes(curseQuery.trim()))
    function copyCurse(all: bool) {
        const row = visibleCurseRows[curseList.currentIndex]
        if (!all && !row) return
        status = libraryModel.copyCursePackFiles(packId,all ? 0 : row.project,all ? 0 : row.file) ?
            (all ? "Список скопирован." : "Запись скопирована.") : libraryModel.jobNotice
    }
    function openCurrentCurse() {
        const row = visibleCurseRows[curseList.currentIndex]
        if (row && !libraryModel.openCurseProject(packId,row.project,row.file))
            status = "Не удалось открыть проект CurseForge."
    }
    onCurseQueryChanged: curseList.currentIndex = visibleCurseRows.length ? 0 : -1
    property int pendingIndex: 0
    property string pendingKey: ""
    property string repairKey: ""
    property var repairPoints: []
    property bool showRepairPoints: false
    property int repairPointIndex: 0
    property string rollbackKey: ""
    function confirmPendingRollback(): bool {
        if (mode !== "pendingFiles" || !visible || addingPending || !rollbackKey) return false
        const ok = libraryModel.rollbackPendingRepair(packId,rollbackKey)
        rollbackKey = ""
        status = ok ? "" : libraryModel.jobNotice
        return ok
    }
    property url repairSource: ""
    readonly property var pendingSelected: pendingRows[pendingIndex] || ({})
    function setRepairSource(file: url): bool {
        if (mode !== "pendingFiles" || !visible || addingPending || !repairKey || !file.toString()) return false
        repairSource = file
        return true
    }
    function confirmPendingRepair(): bool {
        if (mode !== "pendingFiles" || !visible || addingPending || !repairKey || !repairSource.toString()) return false
        const ok = libraryModel.repairPendingFile(packId,repairKey,repairSource)
        repairKey = ""; repairSource = ""
        status = ok ? "" : libraryModel.jobNotice
        return ok
    }
    property var pendingData: ({})
    readonly property var pendingRows: Array.from(pendingData.rows || [])
    readonly property bool addingPending: mode === "pendingFiles" && libraryModel.pendingFileBusy
    function refreshPending() {
        if (mode === "pendingFiles") {
            pendingData = libraryModel.pendingPackFiles(packId)
            repairPoints = Array.from(libraryModel.pendingRepairPoints(packId))
            repairPointIndex = Math.max(0, Math.min(repairPointIndex, repairPoints.length - 1))
            pendingIndex = Math.max(0, Math.min(pendingIndex, pendingRows.length - 1))
        }
    }
    function choosePendingFolder(folder: url): bool {
        if (mode !== "pendingFiles" || !visible || addingPending || !pendingRows.length) return false
        const ok = libraryModel.installPendingFolder(packId,folder)
        status = ok ? "" : libraryModel.jobNotice
        return ok
    }
    function choosePendingFile(key: string, file: url): bool {
        if (mode !== "pendingFiles" || !visible || addingPending || !pendingRows.some(row => row.path === key)) return false
        const ok = libraryModel.installPendingFile(packId,key,file)
        status = ok ? "" : libraryModel.jobNotice
        return ok
    }
    property int historyFilter: 0
    property var historyData: ({})
    readonly property var historyRows: Array.from(historyData.rows || []).filter(r => !historyFilter || r.group === historyFilter)
    function refreshHistory() {
        if (mode === "localHistory") historyData = libraryModel.localPackHistory(packId)
    }
    property int snapshotIndex: 0
    property var actualSnapshots: []
    property string pendingRestoreKey: ""
    property bool recoveryAvailable: false
    function confirmRestore() {
        const key = pendingRestoreKey
        if (!key || key !== snapshots[snapshotIndex]?.key || busy || managingBackup) return
        pendingRestoreKey = ""
        status = libraryModel.restoreBackup(packId,key) ? "" : libraryModel.jobNotice
        syncBackup()
    }
    property var backupState: ({})
    readonly property bool managingBackup: !!backupState.active
    function syncBackup() { backupState = mode === "restore" && libraryModel.backupBusy ? libraryModel.backupStatus(packId) : ({}) }
    function refreshBackups() {
        if (mode !== "restore" || libraryModel.fixtureMode) return
        const current = snapshots[snapshotIndex]?.key
        actualSnapshots = Array.from(libraryModel.backupList(packId))
        snapshotIndex = Math.max(0, actualSnapshots.findIndex(p => p.key === current))
    }
    function manageBackup(key: string) {
        if (busy || managingBackup || libraryModel.fixtureMode) return
        status = libraryModel.manageBackup(packId,key) ? "" : libraryModel.jobNotice
        syncBackup()
    }
    Timer { interval: 180; repeat: true; running: view.visible && view.managingBackup; onTriggered: view.syncBackup() }
    property int compareIndex: 0
    property int diffFilter: 0
    property string copyName: ""
    property var cloneState: ({})
    readonly property bool cloning: !!cloneState.active
    function syncClone() { cloneState = mode === "clone" && libraryModel.cloneBusy ? libraryModel.cloneStatus(packId) : ({}) }
    Timer { interval: 180; repeat: true; running: view.visible && view.cloning; onTriggered: view.syncClone() }
    property bool copyWorlds: false
    property bool launchCopy: false
    property string status: ""
    property string comparisonFile: ""
    property url comparisonZip: ""
    property var comparisonResult: ({})
    property var comparisonState: ({})
    readonly property bool comparing: mode === "compare" && !!comparisonState.active
    function syncComparison() {
        comparisonState = mode === "compare" && libraryModel.comparisonBusy ? libraryModel.comparisonStatus(packId) : ({})
    }
    Timer { interval: 180; repeat: true; running: view.visible && view.comparing; onTriggered: view.syncComparison() }
    property var exportState: ({})
    readonly property bool savingZip: mode === "share" && !!exportState.active
    function syncExport() {
        exportState = mode === "share" && libraryModel.packExportBusy ? libraryModel.packExportStatus(packId) : ({})
    }
    Timer { interval: 180; repeat: true; running: view.visible && view.savingZip; onTriggered: view.syncExport() }
    Connections {
        target: view.libraryModel
        function onPackReadinessFolderFinished(id,result) {
            if(view.mode !== "readiness" || view.packId !== id || !view.visible) return
            view.checkingReadiness=false
            view.restoringReadinessFile=false
            if (result.restored>0) view.checkReadiness()
            view.readinessFileNote=result.message || ""
        }
        function onPackReadinessFileFinished(id, ok, message) {
            if(view.mode !== "readiness" || view.packId !== id || !view.visible) return
            view.checkingReadiness=false
            view.restoringReadinessFile=false
            view.refreshGameRescues()
            if (ok) view.checkReadiness()
            view.readinessFileNote=message
        }
        function onPackReadinessFinished(id,result) {
            if(view.mode === "readiness" && view.packId === id && view.visible) {
                view.readiness = result
                view.checkingReadiness = false
                if(view.javaHome.toString()) view.inspectJavaHome(view.javaHome)
            }
        }
        function onPendingFileFinished(id, ok, message) {
            if (view.mode === "pendingFiles" && view.packId === id && view.visible) {
                view.status = message
                view.refreshPending()
            }
        }
        function onPackHistoryChanged(id) { if (view.packId === id && view.visible) view.refreshHistory() }
        function onBackupChanged() { view.syncBackup() }
        function onBackupFinished(id, ok, message) {
            if (view.mode === "restore" && view.packId === id && view.visible) {
                view.status = message
                view.refreshBackups()
                view.recoveryAvailable = view.libraryModel.recoveryAvailable(view.packId)
            }
        }
        function onCloneChanged() { view.syncClone() }
        function onCloneFinished(source,copy,message) {
            if (view.mode !== "clone" || view.packId !== source || !view.visible) return
            view.syncClone()
            if (!copy) { view.status = message; return }
            view.close()
            view.copied(copy)
        }
        function onComparisonChanged() { view.syncComparison() }
        function onComparisonFinished(id,result) {
            if (view.mode !== "compare" || view.packId !== id || !view.visible) return
            view.syncComparison()
            if (result.error) {view.status = result.error; return}
            view.comparisonResult = result
            view.status = ""; view.diffFilter = 0; view.mode = "report"
        }
        function onPackExportChanged() { view.syncExport() }
        function onPackExportFinished(id, ok, message) {
            if (view.mode === "share" && view.packId === id && view.visible) {
                view.status = message
                view.syncExport()
            }
        }
    }
    function saveChosenZip(file: url): bool {
        if (mode !== "share" || !visible || busy || savingZip || libraryModel.readOnly) return false
        if (!libraryModel.exportPackZip(packId,file)) { status = libraryModel.jobNotice; return false }
        status = ""
        syncExport()
        return true
    }
    signal copied(string id)
    signal dismissedPack(string id)
    readonly property var pack: { const count=libraryModel.total; const jobs=libraryModel.runningJobs+libraryModel.queuedJobs+libraryModel.cleaningJobs; return libraryModel.previewPack(packId) }
    readonly property var otherPacks: { const count=libraryModel.total; const jobs=libraryModel.runningJobs+libraryModel.queuedJobs+libraryModel.cleaningJobs; return libraryModel.previewPacksExcept(packId) }
    readonly property var other: otherPacks[compareIndex] || ({})
    readonly property var snapshots: !libraryModel.fixtureMode ? actualSnapshots : packId === "1585d14c-6351-4f13-a919-5abe61a9ee87" ? [
        {label:"10 дек 2026 · 21:15  ·  624 МиБ",code:0},
        {label:"8 дек 2026 · 22:06  ·  612 МиБ",code:1},
        {label:"5 дек 2026 · 19:42  ·  596 МиБ",code:null}
    ] : []
    readonly property bool busy: fixtureRunning || !pack.id || Number(pack.stage) !== 0
    readonly property var differences: [
        {kind:1,mark:"+",path:"mods/sodium-example.jar"}, {kind:1,mark:"−",path:"mods/iris-example.jar"},
        {kind:2,mark:"≠",path:"config/example.toml"}, {kind:2,mark:"+",path:"resourcepacks/example.zip"}
    ]
    readonly property var visibleDifferences: libraryModel.fixtureMode ?
        differences.filter(p=>!diffFilter || p.kind===diffFilter) :
        Array.from(comparisonResult.rows || []).filter(p=>diffFilter ? p.kind===diffFilter && p.inCategory : p.inAll)
    readonly property var diffCounts: libraryModel.fixtureMode ?
        [differences.length,differences.filter(p=>p.kind===1).length,differences.filter(p=>p.kind===2).length] :
        [comparisonResult.all || 0,comparisonResult.mods || 0,comparisonResult.configs || 0]
    function packLabel(p) {
        return [p.name,p.game,[p.loader,p.build].filter(Boolean).join(" ")].filter(Boolean).join(" · ")
    }
    function line(p) {
        const a=p.yoursVersion || "", b=p.friendVersion || ""
        const ver=a && b && a!==b ? a+" → "+b : b || a
        return p.mark+"  "+p.path+(ver?"  ("+ver+")":"")
    }
    readonly property string titleLabel: ({
        restore:libraryModel.fixtureMode ? "Восстановить сборку" : "Резервные копии сборки", restored:"Восстановление сборки", share:"Поделиться сборкой",
        readiness:"Проверка файлов игры", curseFiles:"Недостающие файлы CurseForge", pendingFiles:"Недостающие файлы", localHistory:"История действий", clone:"Тестовая копия сборки", compare:"Сравнить сборки", report:"Различия сборок", remove:"Удалить сборку навсегда?"
    })[mode] || "Сборка"
    function showFor(kind: string, id: string) {
        const picked = libraryModel.previewPack(id)
        if (!picked.id) return
        packId = id; packName = picked.name; mode = kind; status = ""; removalPaths = kind === "remove" ? Array.from(libraryModel.packRemovalPaths(id)) : []; snapshotIndex = 0; pendingRestoreKey = ""; recoveryAvailable = libraryModel.recoveryAvailable(id); compareIndex = 0
        diffFilter = 0; comparisonFile = ""; comparisonZip = ""; comparisonResult = ({}); comparisonState = ({}); copyName = libraryModel.suggestCloneName(id); copyWorlds = false; launchCopy = false; syncClone()
        syncExport(); syncBackup(); refreshBackups(); historyFilter = 0; refreshHistory(); pendingIndex = 0; pendingKey = ""; repairKey = ""; repairSource = ""; showRepairPoints = false; rollbackKey = ""; repairPointIndex = 0; refreshPending(); curseQuery = ""; curseData = kind === "curseFiles" ? libraryModel.cursePackFiles(id) : ({})
        open()
        if (kind === "storage") refreshStorage()
        if (kind === "readiness") {
            checkingReadiness=false; readiness=({}); inspectedJava=({})
            readinessFileKey=""; readinessFileNote=""; restoringReadinessFile=false; damagedPath=""; damagedCopy=""
            showGameFileRescues=false; showReadinessReport=false; readinessReportText=""; pendingGameUndo=""; refreshGameRescues()
            savedJava=libraryModel.packJavaSelection(id)
            javaHome=savedJava.folder || ""
            checkReadiness()
        }
    }
    function saveChosenManifest(file: url): bool {
        if (mode !== "share" || !visible || busy || libraryModel.fixtureMode || libraryModel.readOnly) return false
        if (!libraryModel.exportManifest(packId,file)) { status = libraryModel.jobNotice; return false }
        close()
        return true
    }
    function submit() {
        if (mode === "storage") { close(); return }
        if (mode === "readiness") { if (!checkingReadiness) close(); return }
        if (mode === "localHistory" || mode === "pendingFiles" || mode === "curseFiles") { if (!addingPending) close(); return }
        if (mode === "restore" && !libraryModel.fixtureMode) {
            if (pendingRestoreKey) confirmRestore(); else manageBackup("")
        } else if (mode === "restore" && !busy && snapshots[snapshotIndex]) {
            status = "Сценарий восстановления проверен. Миры, моды и настройки не изменены."
            mode = "restored"
        } else if (mode === "clone" && !busy && !cloning && copyName.trim()) {
            if (!libraryModel.fixtureMode) {
                status = libraryModel.clonePack(packId,copyName,copyWorlds) ? "" : libraryModel.jobNotice
                syncClone()
                return
            }
            const id = libraryModel.clonePreview(packId,copyName)
            if (!id) { status = libraryModel.jobNotice || "Такое название уже есть, или исходная сборка недоступна."; return }
            close(); copied(id)
        } else if (mode === "compare" && !comparing && (other.id || comparisonFile)) {
            if (libraryModel.fixtureMode) {mode = "report"; return}
            status = libraryModel.comparePacks(packId,other.id || "",comparisonZip) ? "" : libraryModel.jobNotice
            syncComparison()
        } else if (mode === "remove" && !busy) {
            if (!visible || libraryModel.readOnly) return
            if (!removalPaths.length) return
            if (JSON.stringify(Array.from(libraryModel.packRemovalPaths(packId))) !== JSON.stringify(removalPaths)) {
                status = "Папка сборки или её резервные копии изменились. Открой удаление заново."
                return
            }
            if (!libraryModel.removePackPermanently(packId,removalPaths)) {
                status = libraryModel.jobNotice || "Не удалось удалить эту сборку."
                return
            }
            close(); dismissedPack(packId)
        } else if (mode === "restored" || mode === "report") close()
    }
    function pickComparisonArchive(file: url): bool {
        if (comparing) return false
        comparisonFile = libraryModel.fixtureMode ? libraryModel.previewArchiveName(file,true) : libraryModel.sharedZipLabel(file)
        comparisonZip = comparisonFile ? file : ""
        return !!comparisonFile
    }
    parent: Overlay.overlay
    modal: true
    focus: true
    closePolicy: savingZip || comparing || cloning || managingBackup || addingPending || checkingReadiness ? Popup.NoAutoClose : Popup.CloseOnEscape
    width: Math.min(["share","clone"].includes(mode) ? 510 : mode === "report" ? 650 : 580, parent ? parent.width-28 : 580)
    height: Math.min(mode === "share" ? 484 : mode === "pendingFiles" && (showRepairPoints || !!repairSource.toString()) ? 480 : mode === "report" ? 633 : mode === "remove" ? (status ? 366 : 324) : mode === "readiness" ? (compactReadiness ? 315 : 615) : ["localHistory","curseFiles"].includes(mode) ? 525 : mode === "clone" ? (cloning || status || libraryModel.fixtureMode ? 417 : 373) : mode === "restore" ? (managingBackup || status || pendingRestoreKey || recoveryAvailable || libraryModel.fixtureMode ? 417 : 373) : 395,parent ? parent.height-24 : 510)
    x: parent ? Math.round((parent.width-width)/2) : 0
    y: parent ? Math.round((parent.height-height)/2) : 0
    leftPadding: 18; rightPadding: 18; topPadding: 7; bottomPadding: 12
    background: Rectangle { radius: ["share","clone","restore"].includes(view.mode) ? 18 : 15; color: view.theme[["share","clone","compare","report","restore","localHistory","curseFiles"].includes(view.mode) ? 8 : 10]; border.color: view.theme[6] }
    header: Item {
        implicitHeight: view.mode === "remove" || view.compactReadiness ? 73 : 103
        Rectangle {
            x: ["clone","restore"].includes(view.mode) ? 19 : 18; y: 16; width: 40; height: 40; radius: 10
            color: view.theme[["clone","restore"].includes(view.mode) ? 13 : 12]; border.color: view.theme[5]
            LibraryGlyph { anchors.centerIn: parent; name: ["share","curseFiles"].includes(view.mode) ? "Link" : ["restore","localHistory"].includes(view.mode) ? "History" : view.mode === "clone" ? "Copy" : "Layers"; ink: view.theme[16]; width: 19; height: 19 }
        }
        Heading { x: view.mode === "remove" || view.compactReadiness ? 68 : 18; y: view.mode === "remove" || view.compactReadiness ? 25 : ["share","report","clone","restore"].includes(view.mode) ? 73 : 69; text: view.titleLabel; font.pixelSize: 21 }
        Action { anchors.top: parent.top; anchors.right: parent.right; anchors.margins: 12; anchors.rightMargin: ["clone","restore"].includes(view.mode) ? 30 : 12; anchors.topMargin: ["clone","restore"].includes(view.mode) ? 8 : 12; text: "×"; Accessible.name: "Закрыть"; flatRail: true; enabled: !view.savingZip && !view.comparing && !view.cloning && !view.managingBackup && !view.addingPending && !view.checkingReadiness; onClicked: view.close() }
    }
    footer: Item {
        implicitHeight: 55
        RowLayout {
            anchors.right: parent.right; anchors.left: parent.left; anchors.bottom: parent.bottom
            anchors.rightMargin: view.mode === "share" ? 19 : 17; anchors.leftMargin: 18; anchors.bottomMargin: ["share","report","clone","restore"].includes(view.mode) ? 18 : 14; spacing: view.mode === "share" ? 8 : 6
            Action {
                objectName: "verifyInstalledModrinth"
                visible: view.mode === "pendingFiles"
                enabled: !view.addingPending && !view.rollbackKey && !view.repairSource.toString() && view.pendingData.available === true
                text: "Сверить установленные"
                onClicked: view.status = view.libraryModel.verifyInstalledPendingFiles(view.packId) ? "" : view.libraryModel.jobNotice
            }
            Action {
                objectName: "pendingRollbackList"
                visible: view.mode === "pendingFiles" && view.repairPoints.length > 0
                enabled: !view.addingPending && !view.rollbackKey && !view.repairSource.toString()
                text: view.showRepairPoints ? "Назад к файлам" : "Копии замен"
                onClicked: { view.status = ""; view.showRepairPoints = !view.showRepairPoints }
            }
            Action {
                objectName: "checkReadinessAgain"
                visible: view.mode === "readiness"
                text: view.restoringReadinessFile ? "Отменить копирование" : view.checkingReadiness ? "Отменить проверку" : "Проверить снова"
                onClicked: view.checkingReadiness ? view.libraryModel.cancelPackReadiness(view.packId) : view.checkReadiness()
            }
            Action {
                objectName: "readinessIssuesButton"
                visible: view.mode === "readiness" && !view.showReadinessReport && !view.showGameFileRescues && view.readinessIssues.length > 0
                text: view.showReadinessIssues ? "К сводке" : "Проблемные файлы"
                onClicked: view.showReadinessIssues = !view.showReadinessIssues
            }
            Action {
                objectName: "readinessGameRescues"
                visible: view.mode === "readiness" && !view.showReadinessReport && !!view.gameFileRescues.length
                enabled: !view.checkingReadiness
                text: view.showGameFileRescues ? "К проверке" : "Резервные копии"
                onClicked: view.toggleGameRescues()
            }
            Action {
                objectName: "readinessReportButton"
                visible: view.mode === "readiness" && (view.showReadinessReport || !!(view.readiness.rows || []).length)
                enabled: !view.checkingReadiness
                text: view.showReadinessReport ? "К проверке" : "Отчёт"
                onClicked: view.showReadinessReport ? (view.showReadinessReport=false) : view.openReadinessReport()
            }
            Item { Layout.fillWidth: true }
            Action {
                id: cancelPackAction
                visible: view.mode !== "readiness" && view.mode !== "restored" && view.mode !== "report" && view.mode !== "localHistory" && view.mode !== "curseFiles" && (view.mode !== "pendingFiles" || view.addingPending)
                objectName: "packShareCancel"
                text: view.addingPending ? "Отменить проверку" : view.savingZip ? "Отменить сохранение" : view.comparing ? "Отменить сравнение" : view.cloning ? "Отменить копирование" : view.managingBackup ? "Отменить" : view.mode === "restore" && !libraryModel.fixtureMode && !view.pendingRestoreKey ? "Закрыть" : "Отмена"
                enabled: view.managingBackup ? !view.backupState.cancelling : view.cloning ? !view.cloneState.cancelling : view.comparing ? !view.comparisonState.cancelling :
                         !view.savingZip || (!view.exportState.cancelling && !view.exportState.finishing)
                onClicked: view.addingPending ? view.libraryModel.cancelPendingFile(view.packId) : view.savingZip ? view.libraryModel.cancelPackExport(view.packId) :
                           view.comparing ? view.libraryModel.cancelComparison(view.packId) :
                           view.cloning ? view.libraryModel.cancelClone(view.packId) :
                           view.managingBackup ? view.libraryModel.cancelBackup(view.packId) :
                           view.pendingRestoreKey ? view.pendingRestoreKey = "" : view.close()
            }
            Action { objectName: "SharePackToFriend"; visible: view.mode === "share"; text: "Отправить другу в Wither"; highlightedAction: true; enabled: view.accountCanShare && !view.busy && !view.savingZip && !view.libraryModel.fixtureMode && !view.libraryModel.readOnly; onClicked: view.shareToFriend(view.packId,view.packName) }
            Action { objectName: "restoreBackupButton"; text: "Восстановить из копии"; dangerAction: true
                visible: view.mode === "restore" && !libraryModel.fixtureMode && !view.pendingRestoreKey && !!view.snapshots.length
                enabled: !view.busy && !view.managingBackup && !!view.snapshots[view.snapshotIndex]?.key
                onClicked: { view.status = ""; view.pendingRestoreKey = view.snapshots[view.snapshotIndex].key }
            }
            Action {
                objectName: "packActionsSubmit"
                text: ({restore:libraryModel.fixtureMode || view.pendingRestoreKey ? "Восстановить" : "Создать копию",clone:view.launchCopy?"Создать и запустить":"Создать копию",compare:"Сравнить",remove:"Удалить навсегда",report:"Закрыть",restored:"Закрыть"})[view.mode] || "Закрыть"
                visible: view.mode !== "share" && (view.mode !== "remove" || view.removalPaths.length > 0) && (view.mode !== "restore" || !libraryModel.fixtureMode || (!!view.snapshots.length && !view.busy))
                enabled: view.mode === "readiness" ? !view.checkingReadiness : view.mode === "pendingFiles" ? !view.addingPending : view.mode === "clone" ? !view.busy && !view.cloning && !libraryModel.readOnly && !!view.copyName.trim() :
                    view.mode === "restore" ? !view.busy && !view.managingBackup && (!libraryModel.fixtureMode || !!view.snapshots.length) :
                    view.mode === "remove" ? !view.busy && !libraryModel.readOnly && view.removalPaths.length > 0 : view.mode === "compare" ? !view.comparing && !!(view.other.id || view.comparisonFile) : true
                highlightedAction: true
                dangerAction: (view.mode === "restore" && (libraryModel.fixtureMode || !!view.pendingRestoreKey)) || view.mode === "remove"
                onClicked: view.submit()
            }
        }
    }
    FileDialog {
        id: readinessReportPicker
        title: "Сохранить отчёт проверки"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "txt"
        nameFilters: ["Текстовый отчёт (*.txt)"]
        options: FileDialog.DontConfirmOverwrite
        onAccepted: view.saveReadinessReport(selectedFile)
    }
    FileDialog {
        id: damagedFilePicker
        title: "Выбрать локальную копию для замены"
        onAccepted: view.stageDamagedCopy(view.damagedPath,selectedFile)
        onRejected: {view.damagedPath="";view.damagedCopy=""}
    }
    FolderDialog {
        id: readinessFolderPicker
        title: "Выбрать папку с копией Minecraft для восстановления"
        onAccepted: view.restoreReadinessFolder(selectedFolder)
    }
    FileDialog {
        id: readinessFilePicker
        title: view.readinessFileKey==="client" ? "Выбрать локальный JAR Minecraft" :
            view.readinessFileKey==="assetIndex" ? "Выбрать локальный индекс ресурсов" : "Выбрать локальную копию файла"
        nameFilters: view.readinessFileKey==="client" ? ["Клиентский JAR (*.jar)"] :
            view.readinessFileKey==="assetIndex" ? ["Индекс ресурсов (*.json)"] : ["Все файлы (*)"]
        onAccepted: view.restoreReadinessFile(view.readinessFileKey,selectedFile)
        onRejected: view.readinessFileKey=""
    }
    FolderDialog { id: javaHomePicker; title: "Выбрать папку Java"; onAccepted: view.inspectJavaHome(selectedFolder) }
    FolderDialog { id: pendingFolderPicker; title: "Папка с файлами Modrinth"; onAccepted: view.choosePendingFolder(selectedFolder) }
    FileDialog {
        id: repairPicker
        title: "Выбрать замену для файла Modrinth"
        onAccepted: view.setRepairSource(selectedFile)
        onRejected: { view.repairKey = ""; view.repairSource = "" }
    }
    FileDialog { id: pendingPicker; title: "Выбрать файл из манифеста Modrinth"; onAccepted: view.choosePendingFile(view.pendingKey,selectedFile) }
    FileDialog {
        id: comparisonPicker
        title: "Выбрать ZIP друга"
        nameFilters: ["Wither ZIP (*.zip)"]
        onAccepted: { if (view.pickComparisonArchive(selectedFile)) view.submit() }
    }
    FileDialog {
        id: manifestPicker
        title: "Сохранить манифест Wither"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "with"
        nameFilters: ["Манифест Wither (*.with)"]
        options: FileDialog.DontConfirmOverwrite
        onAccepted: view.saveChosenManifest(selectedFile)
    }
    FileDialog {
        id: zipPicker
        title: "Сохранить ZIP сборки"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "zip"
        nameFilters: ["ZIP сборки (*.zip)"]
        options: FileDialog.DontConfirmOverwrite
        onAccepted: view.saveChosenZip(selectedFile)
    }
    component Heading: Label { color: view.theme[14]; font.bold: true; wrapMode: Text.WordWrap }
    component Note: Label { color: view.theme[15]; Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 12 }
    component Action: WButton { theme: view.theme; font.pixelSize: 12 }
    component CompactCheck: CheckBox {
        id: check
        implicitHeight: 34
        leftPadding: 0
        indicator: Rectangle {
            x: check.leftPadding
            y: Math.round((check.height-height)/2)
            width: view.mode === "clone" ? 22 : 18; height: width; radius: 5
            color: check.checked ? view.theme[16] : view.theme[11]
            border.color: check.activeFocus ? view.theme[16] : view.theme[view.mode === "clone" ? 5 : 6]
            Label { anchors.centerIn: parent; visible: check.checked; text: "✓"; color: view.theme[17]; font.pixelSize: 12 }
        }
        contentItem: Label { text: check.text; color: view.theme[check.enabled ? 14 : 15]; leftPadding: view.mode === "clone" ? 31 : 26; verticalAlignment: Text.AlignVCenter }
    }
    component Pick: WpfSettingsChoice {
        theme: view.theme
        Layout.fillWidth: true; implicitHeight: 37
    }
    contentItem: ScrollView {
        id: scroll
        contentWidth: availableWidth
        clip: true
        ColumnLayout {
            width: Math.max(0,scroll.availableWidth)
            spacing: 9

            ColumnLayout {
                visible: view.mode === "storage"
                Layout.fillWidth: true
                Heading { text: qsTr("Disk usage: %1").arg(view.packName); Layout.fillWidth: true }
                Note { visible: view.storageBusy; text: qsTr("Measuring files…"); Layout.fillWidth: true }
                Repeater {
                    model: view.mode === "storage" && !view.storageBusy && view.storageReport.saves !== undefined ?
                            [["saves",qsTr("Worlds")],["mods",qsTr("Mods")],["screenshots",qsTr("Screenshots")],["cache",qsTr("Game cache (not deleted)")]] : []
                    delegate: Note {
                        required property var modelData
                        Layout.fillWidth: true
                        text: modelData[1] + ": " + view.storageSize(Number(view.storageReport[modelData[0]] || 0))
                    }
                }
                Note { visible: !!view.storageReport.partial; text: qsTr("Estimate is partial: a directory was too large, unavailable, or redirected."); Layout.fillWidth: true }
                Note {
                    visible: !view.storageBusy && view.storageReport.saves !== undefined
                    text: Qt.platform.os !== "windows" ? qsTr("Disk usage is available. Catalogue cleanup is currently supported only on Windows.") : (view.storageReport.candidates || []).length ?
                              qsTr("Eligible in the shared launcher catalogue cache (more than two days old): %1").arg(
                                  Array.from(view.storageReport.candidates).map(x => x.name + " (" + view.storageSize(Number(x.bytes)) + ")").join(", ")) :
                              qsTr("No safely removable catalogue files found. Worlds, mods, screenshots and game cache are never deleted here.")
                    Layout.fillWidth: true
                }
                Button {
                    visible: (view.storageReport.candidates || []).length > 0
                    enabled: !view.storageBusy && !libraryModel.readOnly && !view.fixtureRunning
                    text: view.storageConfirm ? qsTr("Confirm: remove listed catalogue files") : qsTr("Clean stale catalogue cache")
                    onClicked: {
                        if (!view.storageConfirm) { view.storageConfirm = true; return }
                        const ok = libraryModel.cleanPackStorage(view.packId, view.storageReport.candidates)
                        view.status = ok ? libraryModel.jobNotice : qsTr("Cleanup skipped. Close running games or wait for launcher operations.")
                        view.refreshStorage()
                    }
                }
            }
            ColumnLayout {
                visible: view.mode === "curseFiles"
                Layout.fillWidth: true; spacing: 9
                Heading { text: view.packName; Layout.fillWidth: true }
                Note { text: "В ZIP указаны только ID проекта и файла. Открой проект и найди нужный File ID во вкладке Files. Wither ничего не скачивает и не помечает установленным." }
                TextField {
                    objectName: "cursePackQuery"; Layout.fillWidth: true
                    visible: !!view.curseRows.length; text: view.curseQuery; placeholderText: "Поиск по Project ID или File ID"
                    Accessible.name: placeholderText
                    maximumLength: 20; color: view.theme[14]; placeholderTextColor: view.theme[15]; onTextEdited: view.curseQuery = text
                    background: Rectangle { radius: 8; color: view.theme[4]; border.color: parent.activeFocus ? view.theme[16] : view.theme[5] }
                }
                Note {
                    text: view.curseData.available === false ? "Список CurseForge не удалось прочитать." :
                        !view.curseRows.length ? "В манифесте нет обязательных внешних файлов." :
                        view.visibleCurseRows.length ? "Найдено: " + view.visibleCurseRows.length + " из " + view.curseRows.length :
                            "По этому номеру ничего не найдено."
                }
                Rectangle {
                    visible: !!view.visibleCurseRows.length; Layout.fillWidth: true; Layout.preferredHeight: 159
                    radius: 8; color: view.theme[4]; border.color: view.theme[5]
                    ListView {
                        id: curseList
                        objectName: "cursePackFilesList"
                        anchors.fill: parent; anchors.margins: 7; clip: true
                        model: view.visibleCurseRows
                        currentIndex: model.length ? 0 : -1
                        ScrollBar.vertical: ScrollBar {}
                        delegate: ItemDelegate {
                            id: curseRow
                            required property var modelData
                            required property int index
                            width: ListView.view.width - 8; height: 34
                            text: modelData.label; highlighted: ListView.isCurrentItem
                            Accessible.name: text
                            contentItem: Label { text: curseRow.text; color: view.theme[14]; verticalAlignment: Text.AlignVCenter }
                            background: Rectangle { radius: 7; color: parent.highlighted || parent.hovered ? view.theme[13] : view.theme[10] }
                            onClicked: curseList.currentIndex = index
                        }
                    }
                }
                RowLayout {
                    visible: !!view.curseRows.length
                    Action {
                        objectName: "curseOpenProject"; text: "Открыть проект"
                        enabled: curseList.currentIndex >= 0
                        onClicked: view.openCurrentCurse()
                    }
                    Action {
                        text: "Копировать запись"; enabled: curseList.currentIndex >= 0
                        onClicked: view.copyCurse(false)
                    }
                    Action { objectName: "curseCopyAll"; text: "Копировать весь список"; onClicked: view.copyCurse(true) }
                }
            }
            ColumnLayout {
                visible: view.mode === "readiness" && view.showReadinessReport
                Layout.fillWidth: true; spacing: 8
                Heading { text: "Отчёт для поддержки" }
                Note { text: "В отчёте нет имён профилей и абсолютных путей. Перед отправкой проверь названия файлов." }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 315
                    contentWidth: availableWidth
                    TextArea {
                        objectName: "readinessReportPreview"
                        readOnly: true; selectByMouse: true; textFormat: TextEdit.PlainText
                        wrapMode: TextEdit.WrapAnywhere; color: view.theme[14]
                        text: view.readinessReportText
                        background: Rectangle { radius: 8; color: view.theme[11]; border.color: view.theme[5] }
                    }
                }
                RowLayout {
                    Action {
                        objectName: "readinessCopyReport"
                        text: "Скопировать"
                        onClicked: view.readinessFileNote=view.libraryModel.copyPackReadinessReport(view.packId) ?
                            "Отчёт скопирован." : view.libraryModel.jobNotice
                    }
                    Action { text: "Сохранить как TXT…"; onClicked: readinessReportPicker.open() }
                }
                Note { visible: !!view.readinessFileNote; text: view.readinessFileNote }
            }
            ColumnLayout {
                visible: view.mode === "readiness" && view.showGameFileRescues
                Layout.fillWidth: true; spacing: 8
                Heading { text: "Копии перед заменой" }
                Note { text: "Возвратит прежний файл, даже если он был повреждён. Текущий файл сохранится в отдельной копии." }
                Note { visible: view.checkingReadiness; text: view.restoringReadinessFile ? "Проверяю копии…" : "Проверяю файлы игры…" }
                Note { visible: !!view.readinessFileNote; text: view.readinessFileNote }
                Repeater {
                    model: view.mode === "readiness" && view.showGameFileRescues ? view.gameFileRescues : []
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 2
                            Note { text: modelData.path; textFormat: Text.PlainText; wrapMode: Text.Wrap }
                            Note { text: (modelData.stamp ? new Date(modelData.stamp).toLocaleString(Qt.locale(),"dd.MM.yyyy hh:mm") + " · " : "") +
                                (modelData.used ? "Копия файла до отката сохранена" : modelData.usable ? "Можно вернуть" : "Только вручную в папке сборки") }
                        }
                        Action {
                            text: "Выбрать"
                            enabled: !view.checkingReadiness && modelData.usable && !modelData.used
                            onClicked: view.selectGameUndo(modelData.id)
                        }
                    }
                }
                Note { visible: !!view.pendingGameUndo; textFormat: Text.PlainText; wrapMode: Text.Wrap
                    text: "Вернуть прежний файл: " + (view.pendingGameRescue.path || "") + "?" }
                RowLayout {
                    visible: !!view.pendingGameUndo
                    Action { text: "Не возвращать"; onClicked: view.pendingGameUndo="" }
                    Action { objectName: "readinessConfirmGameUndo"; text: "Вернуть файл"; highlightedAction: true; onClicked: view.confirmGameUndo() }
                }
            }
            ColumnLayout {
                visible: view.mode === "readiness" && !view.showGameFileRescues && !view.showReadinessReport
                Layout.fillWidth: true; spacing: 10
                Heading { text: view.packName; Layout.fillWidth: true }
                Note { text: "Wither сверяет локальные файлы по контрольным суммам. Ничего не скачивает и не запускает." }
                Note { visible: view.checkingReadiness; text: view.restoringReadinessFile ? "Сверяю и копирую файл…" : "Проверяю файлы…" }
                Note { objectName: "readinessFileNote"; visible: !!view.readinessFileNote; text: view.readinessFileNote }
                ProgressBar { visible: view.checkingReadiness; Layout.fillWidth: true; indeterminate: true; palette.highlight: view.theme[16] }
                Note { visible: !view.showReadinessIssues && !!view.readiness.loaderNotice; text: view.readiness.loaderNotice || "" }
                Repeater {
                    model: view.mode === "readiness" && !view.showReadinessIssues ? view.readiness.rows || [] : []
                    delegate: ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true; spacing: 2
                        Heading { text: modelData.label; font.pixelSize: 13; Layout.fillWidth: true }
                        Note { text: (["loaderClient","loaderPresent"].includes(modelData.key) ? "Найдены: " : "Совпали: ") + modelData.matched + " · Нет: " + modelData.missing + " · Не совпали: " + modelData.bad + " · Пропущено: " + modelData.skipped }
                    }
                }
                Note { visible: !view.showReadinessIssues && !!view.readiness.java; text: "Манифест требует Java " + view.readiness.java + "." }
                Note {
                    objectName: "readinessSavedJava"
                    visible: !view.showReadinessIssues && !!(view.savedJava.path || view.savedJava.error)
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: view.savedJava.error || ("Java для этой сборки: " + view.savedJava.path)
                }
                Flow {
                    Layout.fillWidth: true; spacing: 6
                    visible: !view.showReadinessIssues && !view.checkingReadiness
                    Action {
                        objectName: "readinessChooseJava"
                        text: "Проверить папку Java…"
                        onClicked: javaHomePicker.open()
                    }
                    Action {
                        objectName: "readinessSaveJava"
                        visible: view.canSaveJava
                        text: "Сохранить для сборки"
                        onClicked: view.changeJavaSelection(false)
                    }
                    Action {
                        objectName: "readinessForgetJava"
                        visible: !!view.savedJava.folder
                        text: "Сбросить выбор"
                        onClicked: view.changeJavaSelection(true)
                    }
                }
                Note {
                    visible: !view.showReadinessIssues && !view.checkingReadiness && !!view.inspectedJava.message
                    text: view.inspectedJava.message || ""
                }
                Note { visible: !view.showReadinessIssues && !!view.readiness.platform; text: "Платформа проверки: " + view.readiness.platform }
                Note { visible: !view.showReadinessIssues && !!view.readiness.notice; text: view.readiness.notice || "" }
                Action {
                    objectName: "readinessCopyFolder"
                    visible: view.showReadinessIssues && !view.checkingReadiness && view.readinessFolderKeys.length>0
                    text: "Восстановить из папки…"
                    onClicked: readinessFolderPicker.open()
                    WitherHint { visible: parent.hovered; text: "Выбери папку Minecraft, в которой лежат versions, libraries и assets. Существующие файлы не заменяются." }
                }
                Flow {
                    Layout.fillWidth: true; spacing: 6
                    visible: view.showReadinessIssues && !view.checkingReadiness && !!(view.readiness.copyClient || view.readiness.copyIndex)
                    Action {
                        objectName: "readinessCopyClient"
                        visible: !!view.readiness.copyClient
                        text: "Выбрать JAR клиента…"
                        onClicked: view.pickReadinessFile("client")
                    }
                    Action {
                        objectName: "readinessCopyIndex"
                        visible: !!view.readiness.copyIndex
                        text: "Выбрать индекс ресурсов…"
                        onClicked: view.pickReadinessFile("assetIndex")
                    }
                }
                ColumnLayout {
                    visible: view.showReadinessIssues && !view.checkingReadiness && view.readinessCopyPaths.length>0
                    Layout.fillWidth: true
                    Note { text: "Отсутствующие библиотеки и ресурсы, которые можно восстановить" }
                    RowLayout {
                        Layout.fillWidth: true
                        Pick {
                            id: readinessFileList
                            objectName: "readinessFileList"
                            Accessible.name: "Отсутствующий файл"
                            model: view.readinessCopyPaths
                            Layout.minimumWidth: 140
                            WitherHint { visible: parent.hovered && !!parent.currentText; text: parent.currentText }
                        }
                        Action {
                            text: "Выбрать копию…"
                            enabled: !!readinessFileList.currentText
                            onClicked: view.pickReadinessFile(readinessFileList.currentText)
                        }
                    }
                }
                Note {
                    visible: view.showReadinessIssues && !!(view.readiness.copyClient || view.readiness.copyIndex || view.readinessCopyPaths.length)
                    text: "Wither скопирует только отсутствующий файл и только если совпадут размер и SHA-1."
                }
                ColumnLayout {
                    visible: view.showReadinessIssues && !view.checkingReadiness && view.damagedFilePaths.length>0
                    Layout.fillWidth: true
                    Note { text: "Повреждённые или нечитаемые файлы" }
                    RowLayout {
                        Layout.fillWidth: true
                        Pick {
                            id: damagedFilesList
                            enabled: !view.damagedCopy.toString()
                            Accessible.name: "Повреждённый файл"
                            model: view.damagedFilePaths
                            Layout.minimumWidth: 140
                            WitherHint { visible: parent.hovered && !!parent.currentText; text: parent.currentText }
                        }
                        Action {
                            text: "Выбрать замену…"
                            enabled: !!damagedFilesList.currentText
                            onClicked: {
                                view.damagedPath=damagedFilesList.currentText
                                view.damagedCopy=""
                                damagedFilePicker.open()
                            }
                        }
                    }
                    Note {
                        visible: !!view.damagedCopy.toString()
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: "Заменить " + view.damagedPath + "? Прежний файл сохранится в копии."
                    }
                    RowLayout {
                        visible: !!view.damagedCopy.toString()
                        Action {
                            text: "Не заменять"
                            onClicked: {view.damagedPath="";view.damagedCopy=""}
                        }
                        Action {
                            objectName: "readinessConfirmReplace"
                            highlightedAction: true
                            text: "Заменить файл"
                            onClicked: view.confirmDamagedCopy()
                        }
                    }
                }
                Note { visible: view.showReadinessIssues; text: "Пути относительно папки игры. Текст можно выделить и скопировать." }
                ScrollView {
                    visible: view.showReadinessIssues
                    Layout.fillWidth: true
                    Layout.preferredHeight: 235
                    contentWidth: availableWidth
                    TextArea {
                        objectName: "readinessIssueText"
                        readOnly: true; selectByMouse: true; textFormat: TextEdit.PlainText
                        wrapMode: TextEdit.WrapAnywhere; color: view.theme[14]
                        text: view.readinessIssues.map(row=>row.state + ": " + row.path).join("\n")
                        background: Rectangle { radius: 8; color: view.theme[11]; border.color: view.theme[5] }
                    }
                }
                Note { visible: view.showReadinessIssues && !!view.readiness.omitted; text: "Лимит списка: 60. Ещё строк: " + view.readiness.omitted }
            }
            ColumnLayout {
                visible: view.mode === "pendingFiles"
                Layout.fillWidth: true; spacing: 9
                Heading { text: view.packName; Layout.fillWidth: true }
                Note { visible: !view.showRepairPoints; text: "Выбери файл или папку с файлами. Wither сверит SHA-512 и размер. В подпапки не заходит; ничего не скачивает." }
                Note {
                    visible: !view.showRepairPoints
                    text: view.pendingData.available === false ? "Список Modrinth не удалось прочитать." :
                        view.pendingRows.length ? "Осталось проверить: " + view.pendingRows.length : "По сохранённым отметкам все файлы на месте. Для проверки содержимого нажми «Сверить установленные»."
                }
                Pick {
                    objectName: "pendingPackTarget"
                    visible: !!view.pendingRows.length && !view.showRepairPoints
                    enabled: !view.addingPending && !view.repairSource.toString()
                    Accessible.name: "Недостающий файл Modrinth"
                    model: view.pendingRows.map(r => r.path + " · " + r.size)
                    currentIndex: view.pendingRows.length ? view.pendingIndex : -1
                    onActivated: choice => view.pendingIndex = choice
                }
                RowLayout {
                    visible: !!view.pendingRows.length && !view.repairSource.toString() && !view.showRepairPoints
                    Action { text: "Выбрать файл…"; enabled: !view.addingPending
                        onClicked: {
                            view.pendingKey = view.pendingRows[view.pendingIndex]?.path || ""
                            if (view.pendingKey) pendingPicker.open()
                        }
                    }
                    Action { objectName: "pendingFolderButton"; text: "Проверить папку…"; enabled: !view.addingPending
                        onClicked: pendingFolderPicker.open()
                    }
                    Action {
                        objectName: "pickPendingRepair"
                        text: "Заменить из файла…"
                        visible: view.pendingSelected.replaceable === true
                        enabled: !view.addingPending
                        onClicked: { view.repairKey = view.pendingSelected.path; repairPicker.open() }
                    }
                }
                Note {
                    visible: !!view.repairSource.toString()
                    text: "Заменить «" + view.repairKey + "»? Wither проверит SHA-512 и сохранит исходный файл отдельно."
                }
                RowLayout {
                    visible: !!view.repairSource.toString()
                    Action {
                        objectName: "cancelPendingRepair"
                        text: "Не заменять"
                        onClicked: { view.repairKey = ""; view.repairSource = "" }
                    }
                    Action {
                        objectName: "confirmPendingRepair"
                        text: "Подтвердить замену"
                        highlightedAction: true
                        onClicked: view.confirmPendingRepair()
                    }
                }
                ColumnLayout {
                    visible: view.showRepairPoints
                    Layout.fillWidth: true; spacing: 9
                    Note { text: "Выбери сохранённую копию. Wither проверит её и не перезапишет файл, который менялся после замены." }
                    Pick {
                        objectName: "pendingRollbackTarget"
                        Accessible.name: "Копия прежнего файла"
                        model: view.repairPoints.map(p => p.path + " · " + p.date)
                        currentIndex: view.repairPoints.length ? view.repairPointIndex : -1
                        enabled: !view.addingPending && !view.rollbackKey
                        onActivated: choice => view.repairPointIndex = choice
                    }
                    Note { visible: !!view.rollbackKey; text: "Вернуть прежний файл? Текущий будет сохранён отдельно. У сборки снова появится неподтверждённый файл." }
                    RowLayout {
                        Action {
                            objectName: "preparePendingRollback"
                            visible: !view.rollbackKey
                            enabled: !view.addingPending && !!view.repairPoints.length
                            text: "Вернуть прежний файл…"
                            onClicked: { view.status = ""; view.rollbackKey = view.repairPoints[view.repairPointIndex]?.key || "" }
                        }
                        Action {
                            objectName: "cancelPendingRollback"
                            visible: !!view.rollbackKey
                            text: "Не возвращать"
                            onClicked: view.rollbackKey = ""
                        }
                        Action {
                            objectName: "confirmPendingRollback"
                            visible: !!view.rollbackKey
                            highlightedAction: true
                            text: "Подтвердить откат"
                            onClicked: view.confirmPendingRollback()
                        }
                    }
                }
                Note { visible: view.addingPending; text: "Проверяется содержимое файлов…" }
                ProgressBar { visible: view.addingPending; Layout.fillWidth: true; indeterminate: true; palette.highlight: view.theme[16] }
            }
            ColumnLayout {
                visible: view.mode === "localHistory"
                Layout.fillWidth: true; spacing: 9
                Heading { text: view.packName; Layout.fillWidth: true }
                Note { text: "Действия на этом ПК. Запуски игры и обновления из сети здесь не подставляются." }
                Pick {
                    objectName: "packHistoryFilter"; Accessible.name: "Тип действия"
                    model: ["Все действия", "Сборка", "Файлы", "Резервные копии"]
                    currentIndex: view.historyFilter
                    function selectHistoryFilter(index: int) { if (index >= 0 && index < 4) view.historyFilter = index }
                    onActivated: choice => selectHistoryFilter(choice)
                }
                Note {
                    visible: !view.historyRows.length || view.historyData.available === false
                    text: view.historyData.available === false ? "Не удалось прочитать журнал. Файл не перезаписан." :
                        view.historyFilter ? "В этой категории событий пока нет." : "История пока пуста. Здесь появятся новые действия."
                }
                Rectangle {
                    visible: !!view.historyRows.length
                    Layout.fillWidth: true; Layout.preferredHeight: 230
                    radius: 8; color: view.theme[4]; border.color: view.theme[5]
                    ListView {
                        objectName: "localPackHistoryRows"
                        anchors.fill: parent; anchors.margins: 7; clip: true
                        model: view.historyRows
                        ScrollBar.vertical: ScrollBar {}
                        delegate: ItemDelegate {
                            required property var modelData
                            width: ListView.view.width - 9; height: 45
                            background: Rectangle { radius: 6; color: index % 2 ? view.theme[8] : view.theme[10] }
                            required property int index
                            contentItem: ColumnLayout {
                                spacing: 1
                                Label { Layout.fillWidth: true; text: modelData.label; color: view.theme[14]; font.pixelSize: 13; elide: Text.ElideRight }
                                Label { Layout.fillWidth: true; text: modelData.time; color: view.theme[15]; font.pixelSize: 11; elide: Text.ElideRight }
                            }
                        }
                    }
                }
            }
            ColumnLayout {
                visible: view.mode === "restore"
                Layout.fillWidth: true; spacing: 9
                Note { text: view.packName; font.pixelSize: 13 }
                RowLayout {
                    visible: !!view.snapshots.length
                    Action { text: "Открыть папку с копиями"; flatRail: true; enabled: !view.managingBackup
                        onClicked: {
                            if (libraryModel.fixtureMode) view.status = "В предпросмотре нет реальной папки с копиями."
                            else if (!libraryModel.openBackupFolder(view.packId)) view.status = "Не удалось открыть папку копий."
                        }
                    }
                    Action { objectName: "verifyBackupButton"; visible: !libraryModel.fixtureMode; text: "Проверить ZIP"; flatRail: true
                        enabled: !view.managingBackup && !view.pendingRestoreKey && !!view.snapshots[view.snapshotIndex]?.key
                        onClicked: view.manageBackup(view.snapshots[view.snapshotIndex].key)
                    }
                }
                Pick {
                    objectName: "packSnapshotDate"
                    enabled: !!view.snapshots.length && !view.managingBackup && !view.pendingRestoreKey
                    model: view.snapshots.map(s=>s.label)
                    currentIndex: view.snapshots.length ? view.snapshotIndex : -1
                    Layout.topMargin: 5
                    background: Rectangle { radius: 8; color: view.theme[4]; border.color: view.theme[5] }
                    Accessible.name: "Дата копии"
                    onActivated: index => view.snapshotIndex = index
                }
                Note {
                    objectName: "packSnapshotResult"
                    text: !libraryModel.fixtureMode ? (view.snapshots.length ? "Результат запуска игры не записан." : "Копий пока нет. Можно создать ZIP вручную.") :
                        !view.snapshots.length ? "Копий пока нет. Включи ежедневное копирование в настройках сборки." :
                        "Последний завершённый запуск до копии: " + (view.snapshots[view.snapshotIndex]?.code === 0 ? "без ошибки." :
                        view.snapshots[view.snapshotIndex]?.code === null ? "нет данных." : "завершился с кодом " + view.snapshots[view.snapshotIndex]?.code + ".")
                }
                Note { visible: libraryModel.fixtureMode; text: view.busy ? "Закрой игру или дождись окончания операции с этой сборкой." :
                    "Миры, моды и настройки заменятся выбранной копией. Текущая сборка сохранится отдельно для возврата." }
                Note { visible: libraryModel.fixtureMode; text: "Демонстрационные даты. В предпросмотре файлы не меняются." }
                Note { visible: !libraryModel.fixtureMode; text: view.pendingRestoreKey ?
                    "Заменить миры, моды и игровые настройки копией от " + (view.snapshots[view.snapshotIndex]?.label || "") +
                    "? Текущие файлы сохранятся в отдельной папке." :
                    "При восстановлении файлы игры заменяются копией. Текущая папка сохраняется отдельно для возврата." }
                Action { visible: !libraryModel.fixtureMode && !view.pendingRestoreKey && view.recoveryAvailable; text: "Открыть прежние файлы"; flatRail: true; enabled: !view.managingBackup
                    onClicked: { if (!libraryModel.openRecoveryFolder(view.packId)) view.status = "Не удалось открыть папку прежних файлов." }
                }
                Note { visible: view.managingBackup; text: view.backupState.cancelling ? "Отменяем…" : view.backupState.total ? "Обработано · " + view.backupState.label : "Проверяем файлы…" }
                ProgressBar { visible: view.managingBackup; Layout.fillWidth: true; indeterminate: !view.backupState.total; value: view.backupState.fraction || 0; palette.highlight: view.theme[16] }
            }
            ColumnLayout {
                visible: view.mode === "clone"
                Layout.fillWidth: true; spacing: 8
                Note { font.pixelSize: 13; text: "Моды и настройки будут скопированы в отдельную папку. Изменения в копии не затронут оригинал." }
                Note { text: "Название копии"; Layout.topMargin: 8 }
                TextField {
                    objectName: "packCloneName"; text: view.copyName; Layout.fillWidth: true; Layout.preferredHeight: 35; Layout.topMargin: -3; maximumLength: 70; enabled: !view.cloning
                    color: view.theme[14]; onTextEdited: view.copyName = text
                    background: Rectangle { radius: 8; color: view.theme[4]; border.color: view.theme[5] }
                }
                CompactCheck { objectName: "packCloneWorlds"; Layout.topMargin: 2; enabled: !view.cloning; text: "Скопировать миры и их резервные копии"; checked: view.copyWorlds; palette.windowText: view.theme[14]; onToggled: view.copyWorlds = checked }
                CompactCheck { enabled: libraryModel.fixtureMode; Accessible.description: libraryModel.fixtureMode ? "" : "Запуск игры пока не подключён"; text: "Запустить копию после создания"; checked: view.launchCopy; palette.windowText: view.theme[14]; onToggled: view.launchCopy = checked }
                Note { visible: view.cloning; text: view.cloneState.cancelling ? "Отменяем копирование…" : view.cloneState.total ? "Копируем файлы · "+view.cloneState.label : "Проверяем файлы сборки…" }
                ProgressBar { visible: view.cloning; Layout.fillWidth: true; indeterminate: !view.cloneState.total; value: view.cloneState.fraction || 0; palette.highlight: view.theme[16] }
                Note { visible: libraryModel.fixtureMode; text: "В предпросмотре создаётся только карточка. Файлы не копируются и игра не запускается." }
            }
            ColumnLayout {
                visible: view.mode === "compare"
                Layout.fillWidth: true; spacing: 8
                Note { text: "Выбери уже импортированную сборку друга или его ZIP из Wither. Оригиналы не изменятся." }
                Heading { text: "Другая сборка" }
                Pick {
                    objectName: "packCompareTarget"
                    enabled: !view.comparing && !!view.otherPacks.length
                    model: view.otherPacks.map(p=>p.name+" · "+p.game+" · "+p.loader)
                    currentIndex: view.otherPacks.length ? view.compareIndex : -1
                    onActivated: index => { view.compareIndex = index; view.comparisonZip = ""; view.comparisonFile = "" }
                }
                Action { text: "Выбрать ZIP друга…"; enabled: !view.comparing; onClicked: comparisonPicker.open() }
                Note { visible: !!view.comparisonFile; text: view.comparisonFile; textFormat: Text.PlainText }
                Note { visible: view.comparing; text: view.comparisonState.cancelling ? "Отменяю…" : "Сравниваю версии и файлы…" }
                ProgressBar {
                    visible: view.comparing; Layout.fillWidth: true
                    indeterminate: !view.comparisonState.total; value: view.comparisonState.fraction || 0
                    palette.highlight: view.theme[16]
                }
                Note { visible: libraryModel.fixtureMode; text: "Показываются примеры различий. ZIP не открывается." }
            }
            ColumnLayout {
                visible: view.mode === "report"
                Layout.fillWidth: true; spacing: 13
                Note { text: "Твоя: " + view.packLabel(view.pack); textFormat: Text.PlainText }
                Note { text: "Друга: " + (libraryModel.fixtureMode ? view.comparisonFile || view.packLabel(view.other) : view.packLabel(view.comparisonResult.other || ({}))); textFormat: Text.PlainText }
                Note { text: "+ только у друга   − только у тебя   ≠ содержимое различается" }
                RowLayout {
                    Repeater {
                        model: ["Все","Моды","Настройки"]
                        delegate: Action {
                            required property int index
                            required property string modelData
                            text: modelData + " · " + view.diffCounts[index]; highlightedAction: view.diffFilter === index; font.bold: view.diffFilter === index
                            onClicked: { view.diffFilter = index; reportRows.cursorPosition = 0 }
                        }
                    }
                }
                Note { text: "Различия" }
                ScrollView {
                    Layout.fillWidth: true; Layout.preferredHeight: Math.min(260,Math.max(130,view.height-345))
                    contentWidth: availableWidth
                    clip: true
                    TextArea {
                        id: reportRows
                        objectName: "ComparisonRows"
                        readOnly: true; selectByMouse: true
                        textFormat: TextEdit.PlainText
                        wrapMode: TextEdit.Wrap
                        font.pixelSize: 12; font.family: Qt.platform.os === "windows" ? "Consolas" : (Qt.platform.os === "osx" ? "Menlo" : "monospace"); color: view.theme[14]
                        text: view.mode !== "report" ? "" : view.visibleDifferences.length ?
                            view.visibleDifferences.map(p=>view.line(p)).join("\n") +
                            (view.diffCounts[view.diffFilter]>view.visibleDifferences.length ? "\n… +" +
                             (view.diffCounts[view.diffFilter]-view.visibleDifferences.length) : "") :
                            "В этом разделе различий нет."
                        background: Rectangle { radius: 8; color: view.theme[4]; border.color: view.theme[5] }
                    }
                }
                Note { text: libraryModel.fixtureMode ? "Это тестовые строки." :
                    "Миры, аккаунты и содержимое конфигов не показываются и не отправляются." }
            }
            ColumnLayout {
                visible: view.mode === "share"
                Layout.fillWidth: true; spacing: 10
                RowLayout {
                    Layout.fillWidth: true; spacing: 11
                    Image {
                        Layout.preferredWidth: 52; Layout.preferredHeight: 52
                        readonly property string coverId: view.pack.cover || (view.pack.provider === "Modrinth" ? "mountains" : ({"Vanilla":"snow","Forge":"ruins","Fabric":"cherry","NeoForge":"pines"})[view.pack.loader] || "islands")
                        source: "assets/server/covers/" + coverId + "/sunset.jpg"
                        sourceSize.width: 104
                        fillMode: Image.PreserveAspectCrop
                    }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 4
                        Heading { text: view.packName; font.pixelSize: 17; Layout.fillWidth: true }
                        Note { text: "Minecraft " + (view.pack.game || "") + " · " + (view.pack.loader || "") }
                    }
                }
                Note { text: "В ZIP войдут моды и настройки, но не миры и скриншоты. Проверь конфиги на личные данные."; lineHeight: 1.2; Layout.topMargin: 3 }
                Action {
                    objectName: "WitherShareSaveZip"
                    text: "Сохранить ZIP"; Layout.fillWidth: true; implicitHeight: 36; font.bold: true
                    enabled: !view.busy && !libraryModel.fixtureMode && !libraryModel.readOnly &&
                             !libraryModel.packExportBusy && !libraryModel.contentImportBusy
                    onClicked: {
                        zipPicker.selectedFile = String(libraryModel.suggestedManifestFile(view.packId)).replace(/\.with$/i, ".zip")
                        zipPicker.open()
                    }
                }
                Action {
                    objectName: "WitherShareSaveManifest"
                    text: "Сохранить манифест .with"; Layout.fillWidth: true; implicitHeight: 36; font.bold: true
                    enabled: !view.busy && !libraryModel.fixtureMode && !libraryModel.readOnly && !view.savingZip
                    onClicked: {
                        manifestPicker.selectedFile = libraryModel.suggestedManifestFile(view.packId)
                        manifestPicker.open()
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 5
                    Note { text: "Кому отправить в Wither" }
                    Note { text: view.accountCanShare ? "Выбери друга перед отправкой." : "Войди через Microsoft, чтобы выбрать друга." }
                }
                Note { visible: !view.savingZip; text: "ZIP и .with можно сохранить без входа."; lineHeight: 1.2 }
                Note {
                    visible: view.savingZip
                    text: view.exportState.cancelling ? "Отмена…" : view.exportState.finishing ? "Сохраняю архив…" :
                          view.exportState.total > 0 ? "Копирование в ZIP · " + view.exportState.label : "Проверяю файлы сборки…"
                }
                ProgressBar {
                    visible: view.savingZip; Layout.fillWidth: true
                    indeterminate: !view.exportState.total || view.exportState.finishing
                    value: view.exportState.fraction || 0
                    palette.highlight: view.theme[16]; palette.dark: view.theme[5]
                }
            }
            ColumnLayout {
                visible: view.mode === "remove"
                Layout.fillWidth: true; spacing: 8
                Heading { objectName: "packRemoveName"; text: view.packName; textFormat: Text.PlainText
                    Layout.fillWidth: true; wrapMode: Text.Wrap }
                Note { objectName: "packRemovePath"
                    visible: view.removalPaths.length > 0
                    text: view.removalPaths.join("\n")
                    font.family: Qt.platform.os === "windows" ? "Consolas" : "monospace"
                    textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere
                }
                Note { objectName: "packRemoveExplanation"; text: view.removalPaths.length ? "Будут удалены миры, моды, настройки и все файлы этой сборки, включая её резервные копии, если они указаны выше. Файлы не попадут в корзину. Отменить удаление после подтверждения нельзя." : "Не удалось безопасно определить папку этой сборки или её резервные копии. Запись и файлы не будут удалены." }
                Note { visible: view.busy; text: "Дождись завершения операции со сборкой." }
            }
            Note { visible: !!view.status; text: view.status }
        }
    }
}
