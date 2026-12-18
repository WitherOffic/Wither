import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "PackContentData.js" as Content

Dialog {
    id: view
    required property var theme
    required property var libraryModel
    required property var editor
    objectName: "packUpdates"
    readonly property bool english: editor.detailsEnglish
    function words(ru: string, en: string): string { return english ? en : ru }
    readonly property var labelLocale: Qt.locale(english ? "en_US" : "ru_RU")
    property string phase: "pick"
    property string scanType: ""
    property string packId: ""
    property string notice: ""
    property var marked: []
    property var releaseVersions: ({})
    property var releaseHistory: ({})
    readonly property bool live: !libraryModel.fixtureMode
    property string liveJob: ""
    property var liveRows: []
    property var rollbackRows: []
    property var backupRows: []
    property var cleanupPreview: ({})
    readonly property bool reviewingCleanup: liveJob==="reviewCleanup"
    readonly property bool cleaningBackups: liveJob==="cleanupBackups"
    property string backupKey: ""
    property int unknownCount: 0
    property int rejectedCount: 0
    property var releaseCheckResult: ({})
    property string releaseName: ""
    property string newReleaseId: ""
    readonly property bool installingRelease: liveJob==="packInstall" || liveJob==="packReplace"
    property var releaseProgress: ({})
    signal newReleaseAdded(string id)
    Timer { interval: 180; repeat:true; running:view.visible && view.installingRelease
        onTriggered:view.releaseProgress=view.libraryModel.sharedImportStatus() }
    readonly property bool committing: liveJob==="apply" || liveJob==="rollback" || cleaningBackups || installingRelease
    readonly property int batchLimit: 12
    readonly property var packs: { const count=libraryModel.total; const jobs=libraryModel.runningJobs+libraryModel.queuedJobs+libraryModel.cleaningJobs; return libraryModel.previewPacksExcept("") }
    readonly property var pack: { const count=libraryModel.total; const jobs=libraryModel.runningJobs+libraryModel.queuedJobs+libraryModel.cleaningJobs; return libraryModel.previewPack(packId) }
    readonly property bool locked: !!pack.stage || (editor.running && editor.packId===packId)
    readonly property bool published: live ? libraryModel.canCheckPackRelease(packId) && !!pack.id : packId==="267aa26e-0057-43cb-bce1-56e7bc6c429b" && pack.provider==="Modrinth"
    readonly property string dailyOffer: {
        const revision=libraryModel.packOfferRevision
        return live && packId ? libraryModel.dailyPackVersion(packId) : ""
    }
    readonly property string currentRelease: releaseVersions[packId] || "1.0"
    readonly property var olderRelease: releaseHistory[packId]
    readonly property var rows: editor.contentFor(packId,pack.loader || "")
    readonly property var updates: live ? liveRows : [
        {id:"sodium",name:"Sodium",from:"0.6.10",to:"0.6.13",source:"Modrinth",manual:false},
        {id:"iris",name:"Iris Shaders",from:"1.8.8",to:"1.8.11",source:"Modrinth",manual:false},
        {id:"jade",name:"Jade",from:"15.9",to:"15.10",source:"CurseForge",manual:true}
    ].filter(x=>rows.some(row=>row.kind===1 && row.id===x.id && row.version===x.from))
    readonly property var eligible: updates.filter(x=>!x.manual)
    readonly property int manualCount: updates.length-eligible.length
    readonly property var selectedRows: eligible.filter(x=>marked.includes(x.id))
    readonly property string label: ({
        pick:view.words("Обновления","Updates"), check:view.words("Что обновить?","What do you want to update?"), scan:view.words("Проверка обновлений","Checking for updates"), mods:view.words("Обновления модов","Mod updates"),
        pack:view.words("Обновление сборки","Modpack update"), clean:view.words("Обновления","Updates"), confirmMods:view.words("Подтверди обновление модов","Confirm mod updates"),
        result:view.words("Обновления","Updates"), history:view.words("Что изменилось?","What's changed?"), rollback:view.words("Вернуть предыдущий выпуск","Restore the previous release"),
        cleanupPreview:view.words("Очистка старых копий","Clean up old backups"), modBackups:view.words("Резервные копии модов","Mod backups"), confirmModRollback:view.words("Вернуть предыдущие версии модов","Restore previous mod versions")
    })[phase] || view.words("Обновления","Updates")

    function showFor(id: string) {
        if(liveJob) return
        if(live && packId) { libraryModel.cancelPackRelease(packId); libraryModel.clearModMaintenance(packId) }
        cleanupPreview=({})
        scanTimer.stop(); packId=id || packs[0]?.id || ""
        releaseCheckResult=({}); releaseName=""; newReleaseId=""
        marked=[]; notice=""; scanType=""; phase="pick"; liveRows=[]; backupRows=[]; rollbackRows=[]; backupKey=""; unknownCount=0; rejectedCount=0
        open()
    }
    function showHistory(id: string) { showFor(id); if(live) runLive("backups",[]); else phase="history" }
    function choosePack(id: string) {
        if (!liveJob && packs.some(p=>p.id===id)) { if(live && packId) { libraryModel.cancelPackRelease(packId); libraryModel.clearModMaintenance(packId) }
            packId=id; cleanupPreview=({}); marked=[]; notice=""; liveRows=[]; backupRows=[]; backupKey="" }
    }
    function beginScan(kind: string) {
        if (locked || !pack.id || (kind==="pack"&&!published) || !["pack","mods"].includes(kind)) return
        scanType=kind; marked=[]; notice=""; phase="scan"
        if(live && kind==="pack") {
            releaseCheckResult=({}); releaseName=""; newReleaseId=""
            if(libraryModel.checkPackRelease(packId)) liveJob="packCheck"
            else { phase="check"; notice=libraryModel.jobNotice }
        } else if(live) { if(!runLive("scan",[])) phase="check" }
        else scanTimer.restart()
    }
    function finishScan() {
        if (phase!=="scan") return
        scanTimer.stop()
        phase=scanType==="mods"?"mods":currentRelease==="1.1"?"clean":"pack"
    }
    function cancelScan() {
        if(live) {
            if(liveJob==="packCheck") libraryModel.cancelPackRelease(packId)
            else if(liveJob) libraryModel.cancelModUpdate(packId)
            return
        }
        scanTimer.stop(); phase="check"; notice=view.words("Проверка отменена.","Check canceled.")
    }
    function runLive(action, keys) {
        if(liveJob || locked) return false
        notice=""
        if(!libraryModel.requestModUpdate(packId,action,keys)) { notice=english ? "Close the game and wait for any active modpack operations, then try again." : libraryModel.jobNotice; return false }
        liveJob=action
        return true
    }
    function chooseModBackup(key: string) {
        if(phase!=="modBackups" || !backupRows.some(row=>row.key===key)) return
        backupKey=key
        runLive("reviewRollback",[key])
    }
    function byteLabel(bytes) {
        if (bytes < 1024) return bytes+view.words(" Б"," B")
        if (bytes < 1048576) return (bytes/1024).toLocaleString(view.labelLocale,'f',1)+view.words(" КиБ"," KiB")
        if (bytes < 1073741824) return (bytes/1048576).toLocaleString(view.labelLocale,'f',1)+view.words(" МиБ"," MiB")
        return (bytes/1073741824).toLocaleString(view.labelLocale,'f',2)+view.words(" ГиБ"," GiB")
    }
    function cleanupReason(code) {
        switch(code) {
        case "expired": return view.words("Будет удалена","Will be deleted")
        case "rollback": return view.words("Останется для отката","Kept for rollback")
        case "recent": return view.words("Останется: моложе 30 дней","Kept: less than 30 days old")
        case "partial": return view.words("Останется: нужна для части модов","Kept: still needed for some mods")
        case "no-rollback": return view.words("Останется: нет замены для отката","Kept: no other usable rollback")
        default: return view.words("Останется: не прошла проверку","Kept: could not be verified")
        }
    }
    function liveError(code, detail) {
        switch(code) {
        case "cancelled": return view.words("Операция отменена.","Operation canceled.")
        case "unidentified": return detail ? view.words("Не удалось проверить зависимости включённого мода «","Could not verify dependencies for enabled mod “")+detail+view.words("». Обновление остановлено; файлы не изменены.","”. Update stopped; no files were changed.") : view.words("Не удалось определить один или несколько включённых модов. Обновление остановлено.","One or more enabled mods could not be identified. Update stopped.")
        case "lookup": case "metadata": return view.words("Не удалось сверить версии с Modrinth. Проверь подключение.","Could not verify versions with Modrinth. Check your connection.")
        case "selection": case "stale": case "changed": return view.words("Сборка изменилась. Проверь версии снова.","The modpack changed. Check again before proceeding.")
        case "receipt": return view.words("Резервная копия изменилась или недоступна.","The backup changed or is unavailable.")
        case "sha512": return view.words("Скачанный файл не прошёл проверку SHA-512.","The download did not pass the SHA-512 check.")
        case "busy": return view.words("Другая операция уже меняет файлы этой сборки.","Another operation is changing files in this modpack.")
        case "interrupted": return view.words("Не завершена другая файловая операция. Перезапусти Wither.","Another file operation is incomplete. Restart Wither.")
        case "invalid-plan": case "used-plan": return view.words("Проверь список копий заново перед очисткой.","Check the backups again before deleting them.")
        default: return view.words("Операция не выполнена. Проверь файлы сборки и повтори проверку.","The operation did not finish. Check the modpack files and try again.")
        }
    }
    Connections {
        target: view.libraryModel
        function onPackReleaseChecked(id, result) {
            if(id!==view.packId || view.liveJob!=="packCheck") return
            view.liveJob=""
            if(!view.visible) return
            if(result.error) {view.notice=result.error; view.phase="check"; return}
            view.releaseCheckResult=result
            view.releaseName=result.next?.suggested || ""
            view.phase=result.next?.id ? "pack" : "clean"
        }
        function onSharedImportFinished(id, message) {
            if(!view.installingRelease) return
            const inplace=view.liveJob==="packReplace"
            view.liveJob=""
            if(!view.visible) return
            if(!id) {view.notice=message; return}
            view.newReleaseId=id;view.phase="result"
            view.notice=inplace ? message : view.words("Новый выпуск добавлен отдельно. Старая сборка, её миры и настройки остались на месте.","The new release was added separately. The original modpack, its worlds, and settings are unchanged.")
        }
        function onModUpdateFinished(id, action, result) {
            if(id!==view.packId || action!==view.liveJob) return
            view.liveJob=""
            if(!view.visible) {
                if(action==="reviewCleanup" || action==="cleanupBackups") view.libraryModel.clearModMaintenance(id)
                return
            }
            if(action==="reviewCleanup") {
                view.cleanupPreview=result.error ? ({}) : result
                view.phase=result.error ? "modBackups" : "cleanupPreview"
                if(result.error) view.notice=view.liveError(result.error)
                return
            }
            if(action==="cleanupBackups") {
                view.cleanupPreview=({})
                view.backupRows=[]
                view.phase=result.done || result.needsRecovery ? "result" : "modBackups"
                if(result.done) view.notice=view.words("Удалено копий: ","Backups deleted: ")+result.count+view.words(". Размер удалённых файлов: ",". Size of deleted files: ")+view.byteLabel(result.bytes)+"."
                else if(result.needsRecovery) view.notice=view.words("Очистка не завершена. Перезапусти Wither: он проверит журнал и оставшиеся файлы.","Cleanup is incomplete. Restart Wither to check the journal and remaining files.")
                else {
                    view.phase="modBackups"
                    if(view.runLive("backups",[])) view.notice=view.liveError(result.error)
                }
                return
            }
            if(result.error || (result.problems || []).length) {
                view.notice=result.error ? view.liveError(result.error, result.detail || result.file || "") : view.words("Обнаружен конфликт обязательных зависимостей. Измени выбор модов.","Required dependencies conflict. Change your selection.")
                if(view.phase==="scan") view.phase="check"
                else if(view.phase==="confirmMods") view.phase="mods"
                else if(view.phase==="confirmModRollback") view.phase="modBackups"
                return
            }
            if(action==="scan") {
                view.liveRows=(result.rows || []).map(x=>({id:x.project,name:x.file,from:x.current,to:x.target,source:"Modrinth",manual:false}))
                view.unknownCount=(result.unknown || []).length; view.rejectedCount=(result.rejected || []).length
                view.phase="mods"
            } else if(action==="review" && result.verified) view.phase="confirmMods"
            else if(action==="backups") { view.backupRows=result.rows || []; view.phase="modBackups" }
            else if(action==="reviewRollback" && result.verified) { view.rollbackRows=result.rows || []; view.phase="confirmModRollback" }
            else if(result.done) {
                view.liveRows=[]; view.marked=[]; view.phase="result"
                view.notice=(action==="rollback"?view.words("Восстановлено модов: ","Mods restored: "):view.words("Обновлено модов: ","Mods updated: "))+result.count+
                    (action==="rollback"?".":view.words(". Предыдущие версии сохранены в резервной копии.",". Previous versions were backed up."))
            }
        }
    }
    function selectOne(id: string, value: bool) {
        if (locked || !eligible.some(row=>row.id===id)) return
        if (value && !marked.includes(id) && marked.length<batchLimit) marked=marked.concat([id])
        if (!value) marked=marked.filter(key=>key!==id)
    }
    function selectAll() {
        if (!locked) marked=selectedRows.length===Math.min(batchLimit,eligible.length)?[]:eligible.slice(0,batchLimit).map(x=>x.id)
    }
    function applyMods() {
        if (phase!=="confirmMods" || !selectedRows.length || locked) return
        if(live) { runLive("apply",marked); return }
        const batch=selectedRows
        const next=rows.map(row=>{
            const offer=row.kind===1 ? batch.find(x=>x.id===row.id && x.from===row.version) : null
            return offer ? Object.assign({},row,{version:offer.to,file:row.file.replace(offer.from,offer.to),date:"2026-12-11"}) : row
        })
        editor.saveContentFor(packId,next)
        marked=[]; notice=view.words("Обновлено в предпросмотре: ","Updated in preview: ")+batch.length+view.words(". Файлы не изменены.",". No files were changed.")
        phase="result"
    }
    function applyRelease(separate) {
        if(phase!=="pack" || locked || !published || liveJob) return
        if(live) {
            if(!releaseCheckResult.next?.id || (separate && (!releaseName.trim() || releaseCheckResult.already))) return
            const target=releaseCheckResult.next.id
            const started=separate ? libraryModel.installPackRelease(packId,target,releaseName) : libraryModel.replacePackRelease(packId,target)
            if(!started) {notice=libraryModel.jobNotice; return}
            notice=""; releaseProgress=libraryModel.sharedImportStatus(); liveJob=separate?"packInstall":"packReplace"; return
        }
        if(currentRelease==="1.1") return
        releaseHistory=Object.assign({},releaseHistory,{[packId]:currentRelease})
        releaseVersions=Object.assign({},releaseVersions,{[packId]:"1.1"})
        notice=view.words("Тестовый выпуск 1.1 выбран. Миры и файлы не изменены.","Preview release 1.1 selected. Worlds and files are unchanged.")
        phase="result"
    }
    function rollbackRelease() {
        if (phase!=="rollback" || locked || !olderRelease) return
        releaseVersions=Object.assign({},releaseVersions,{[packId]:olderRelease})
        const remaining=Object.assign({},releaseHistory); delete remaining[packId]; releaseHistory=remaining
        notice=view.words("Предыдущий выпуск восстановлен в предпросмотре.","Previous release restored in preview.")
        phase="result"
    }
    function back() {
        if (phase==="scan") cancelScan()
        else if (phase==="confirmMods") phase="mods"
        else if (phase==="rollback") phase="history"
        else if (phase==="confirmModRollback") phase="modBackups"
        else if (phase==="cleanupPreview") {
            libraryModel.clearModMaintenance(packId)
            cleanupPreview=({}); notice=""; phase="modBackups"
        }
        else if (phase==="check") phase="pick"
        else phase="check"
    }
    function submit() {
        if (phase==="pick" && pack.id && !locked) phase="check"
        else if (phase==="mods" && selectedRows.length && !locked) { if(live) runLive("review",marked); else phase="confirmMods" }
        else if (phase==="confirmModRollback") runLive("rollback",[backupKey])
        else if (phase==="confirmMods") applyMods()
        else if (phase==="pack") applyRelease()
        else if (phase==="rollback") rollbackRelease()
        else if (["clean","result","history","modBackups"].includes(phase)) close()
    }
    Timer { id: scanTimer; interval: 600; onTriggered: view.finishScan() }
    onClosed: {
        scanTimer.stop()
        if(live && packId) libraryModel.cancelPackRelease(packId)
        if(liveJob && liveJob!=="packCheck" && !committing) libraryModel.cancelModUpdate(packId)
        if(live && packId && !liveJob) libraryModel.clearModMaintenance(packId)
    }
    parent: Overlay.overlay
    modal:true; focus:true
    closePolicy: liveJob ? Popup.NoAutoClose : Popup.CloseOnEscape
    width: Math.min(["mods","confirmMods","modBackups","confirmModRollback","cleanupPreview"].includes(phase)?740:phase==="pick"?510:580,parent?parent.width-28:740)
    height: Math.min(["mods","confirmMods","modBackups","confirmModRollback","cleanupPreview"].includes(phase)?520:phase==="pick"?322:phase==="pack"||phase==="history"?480:360,parent?parent.height-24:570)
    x: parent?Math.round((parent.width-width)/2):0
    y: parent?Math.round((parent.height-height)/2):0
    padding: 16
    background: Rectangle { radius: 15; color: view.theme[10]; border.color: view.theme[6] }
    component Action: WButton { theme: view.theme; font.pixelSize: 12; wrapCaption:true }
    component Head: Label { color: view.theme[14]; font.bold:true; Layout.fillWidth:true; wrapMode:Text.WordWrap }
    component Note: Label { color: view.theme[15]; Layout.fillWidth:true; wrapMode:Text.WordWrap; font.pixelSize:12 }
    component Plate: Rectangle {
        default property alias entries: group.data
        Layout.fillWidth:true; radius:10; color:view.theme[3]; border.color:view.theme[5]; implicitHeight:group.implicitHeight+22
        ColumnLayout { id:group; anchors.top:parent.top; anchors.left:parent.left; anchors.right:parent.right; anchors.margins:11; spacing:6 }
    }
    header: Item {
        implicitHeight: Math.max(103, dialogHeading.y+dialogHeading.implicitHeight+5)
        Rectangle {
            x:18; y:16; width:40; height:40; radius:10; color:view.theme[12]; border.color:view.theme[5]
            LibraryGlyph { anchors.centerIn:parent; name:"Refresh"; ink:view.theme[16]; width:19; height:19 }
        }
        Head { id: dialogHeading; x:18; y:69; width:Math.max(1,parent.width-36); text:view.label; font.pixelSize:21 }
        Action { anchors.top:parent.top; anchors.right:parent.right; anchors.margins:12; text:"×"; Accessible.name:view.words("Закрыть","Close"); enabled:!view.liveJob; flatRail:true; onClicked:view.close() }
    }
    component FooterAction: Action {
        Layout.maximumWidth: Math.max(50, (footerRow.width-24)/(view.phase==="mods" ? 5 : 3))
    }
    footer: Item {
        implicitHeight: Math.max(57,footerRow.implicitHeight+24)
        RowLayout {
            id: footerRow
            anchors.left:parent.left; anchors.right:parent.right; anchors.bottom:parent.bottom; anchors.margins:12; spacing:6
            FooterAction {
                visible:view.phase==="mods"; text:view.words("Проверить снова","Check again"); enabled:!view.locked&&!view.liveJob
                onClicked:view.beginScan("mods")
            }
            FooterAction {
                objectName:"packUpdateSelectAll"
                visible:view.phase==="mods"; enabled:view.eligible.length>0&&!view.locked&&!view.liveJob
                text:view.selectedRows.length>0&&view.selectedRows.length===view.eligible.length?view.words("Снять выбор","Deselect all"):view.words("Выбрать все","Select all")
                onClicked:view.selectAll()
            }
            Item { Layout.fillWidth:true }
            FooterAction { visible:view.installingRelease; text:view.words("Отменить загрузку","Cancel download")
                enabled:!view.releaseProgress.cancelling&&!view.releaseProgress.finishing
                onClicked:view.libraryModel.cancelSharedImport() }
            FooterAction {
                visible: !["pick","history","result"].includes(view.phase)
                enabled: !view.liveJob || view.phase==="scan"
                text:view.phase==="scan"?view.words("Отменить проверку","Cancel check"):view.words("Назад","Back")
                onClicked:view.back()
            }
            FooterAction { visible:["pick","check","mods","pack","confirmMods","rollback"].includes(view.phase); text:view.phase==="mods"?view.words("Закрыть","Close"):view.phase==="pack"?view.words("Не сейчас","Not now"):view.words("Отмена","Cancel"); enabled:!view.liveJob; onClicked:view.close() }
            FooterAction {
                visible:view.reviewingCleanup; text:view.words("Отменить проверку","Cancel check")
                onClicked:view.libraryModel.cancelModUpdate(view.packId)
            }
            FooterAction {
                objectName:"packUpdateCleanupConfirm"
                visible:view.phase==="cleanupPreview" && !!view.cleanupPreview.verified
                enabled:visible && !view.liveJob && !view.locked
                dangerAction:true
                text:view.words("Удалить старые копии","Delete old backups")
                onClicked:if (view.phase==="cleanupPreview" && view.cleanupPreview.verified) view.runLive("cleanupBackups",[])
            }
            FooterAction {
                objectName:"packUpdateSubmit"
                visible:!["check","scan","cleanupPreview"].includes(view.phase)
                enabled:!view.liveJob && (view.phase==="pick"?!!view.pack.id&&!view.locked:
                    ["mods","confirmMods"].includes(view.phase)?view.selectedRows.length>0&&!view.locked:
                    view.phase==="pack"?!view.locked&&view.published:view.phase==="rollback"?!view.locked&&!!view.olderRelease:true)
                highlightedAction:true; dangerAction:view.phase==="rollback"
                text:view.live&&view.phase==="pack"?view.words("Обновить эту сборку","Update this modpack"):({pick:view.words("Продолжить","Continue"),mods:view.words("Обновить","Update"),confirmMods:view.words("Скачать и обновить","Download and update"),pack:view.words("Скачать и обновить","Download and update"),rollback:view.words("Вернуть выпуск","Restore release"),confirmModRollback:view.words("Вернуть версии","Restore versions")})[view.phase]||view.words("Закрыть","Close")
                onClicked:view.submit()
            }
        }
    }
    contentItem: ScrollView {
        id:scroll
        clip:true; contentWidth:availableWidth
        ColumnLayout {
            width:Math.max(0,scroll.availableWidth)
            spacing:9
            ColumnLayout {
                visible:view.phase==="pick"; Layout.fillWidth:true; spacing:8
                Note { text:view.words("Сборка","Modpack") }
                WpfSettingsChoice {
                    id:packChoice; theme:view.theme
                    objectName:"packUpdateTarget"
                    Layout.fillWidth:true; enabled:!!view.packs.length
                    model:view.packs.map(p=>p.name)
                    currentIndex:view.packs.findIndex(p=>p.id===view.packId)
                    onActivated:index=>view.choosePack(view.packs[index].id)
                }
                Note { objectName:"dailyPackOffer"; visible:!!view.dailyOffer; text:view.words("Найден новый выпуск. Проверь его перед установкой.","A new release is available. Review it before installing."); textFormat:Text.PlainText }
                Note { text:view.words("Выбери сборку, затем что проверить. Ничего не установится без подтверждения.","Select a modpack, then choose what to check. Nothing will install without your confirmation.") }
                Note { visible:!view.packs.length; text:view.words("Нет доступных сборок для проверки.","No modpacks are available to check.") }
                Note { visible:view.locked; text:view.words("Закрой игру перед проверкой обновлений.","Close the game before checking for updates.") }
            }
            ColumnLayout {
                visible:view.phase==="check"; Layout.fillWidth:true; spacing:8
                Head { text:view.pack.name || "" }
                Action {
                    objectName:"packUpdateCheckPack"; Layout.fillWidth:true
                    enabled:view.published&&!view.locked; text:view.words("Проверить версию всей сборки","Check for a modpack update")
                    onClicked:view.beginScan("pack")
                }
                Note { visible:!view.published; text:view.words("У этой сборки нет подключённого источника выпусков. Отдельные моды всё равно можно проверить.","This modpack has no linked release source. You can still check individual mods.") }
                Action { objectName:"packUpdateModBackups"; visible:view.live; Layout.fillWidth:true; enabled:!!view.pack.id&&!view.locked&&!view.liveJob
                    text:view.words("Резервные копии модов","Mod backups"); onClicked:view.runLive("backups",[]) }
                Action {
                    objectName:"packUpdateCheckMods"; Layout.fillWidth:true
                    enabled:!!view.pack.id&&!view.locked; text:view.words("Проверить отдельные моды","Check individual mods")
                    onClicked:view.beginScan("mods")
                }
            }
            ColumnLayout {
                visible:view.phase==="scan"; Layout.fillWidth:true; spacing:10
                Note { text:view.scanType==="mods"?view.words("Проверяем список модов…","Checking mods…"):view.words("Проверяем выпуск сборки…","Checking the modpack release…") }
                ProgressBar { Layout.fillWidth:true; indeterminate:view.phase==="scan" }
            }
            ColumnLayout {
                visible:view.phase==="mods"; Layout.fillWidth:true; spacing:8
                Note { text:view.words("Можно обновить: ","Updates available: ")+view.eligible.length+view.words(" · Вручную: "," · Manual: ")+view.manualCount+view.words(" · Выбрано: "," · Selected: ")+view.selectedRows.length }
                Note { visible:!view.updates.length && !view.unknownCount && !view.rejectedCount; text:view.words("Подходящих обновлений нет.","No compatible updates found.") }
                Note { visible:view.live && view.unknownCount>0; text:view.words("Не удалось определить через Modrinth: ","Mods not identified on Modrinth: ")+view.unknownCount+view.words(". Они не будут обновлены.",". These mods will not be updated.") }
                Note { visible:view.live && view.rejectedCount>0; text:view.words("Отклонены несовместимые или неоднозначные варианты: ","Incompatible or ambiguous updates skipped: ")+view.rejectedCount+"." }
                Repeater {
                    model:view.phase==="mods"?view.updates:[]
                    delegate: Plate {
                        required property var modelData
                        RowLayout {
                            Layout.fillWidth:true; spacing:8
                            CheckBox {
                                visible:!modelData.manual; enabled:!view.locked&&!view.liveJob; checked:view.marked.includes(modelData.id)
                                id: tick
                                Accessible.name:view.words("Выбрать ","Select ")+modelData.name
                                implicitWidth:30; implicitHeight:35
                                indicator: Rectangle {
                                    x:6; y:Math.round((tick.height-height)/2); width:18; height:18; radius:5
                                    color:tick.checked?view.theme[16]:view.theme[11]; border.color:tick.activeFocus?view.theme[16]:view.theme[6]
                                    Label { visible:tick.checked; anchors.centerIn:parent; text:"✓"; color:view.theme[17]; font.pixelSize:12 }
                                }
                                onToggled:view.selectOne(modelData.id,checked)
                            }
                            ColumnLayout {
                                Layout.fillWidth:true; spacing:2
                                Head { text:modelData.name }
                                Note { text:modelData.from+" → "+modelData.to+" · "+modelData.source }
                                Note { visible:modelData.manual; text:view.words("Требуется ручная установка. В пакетное обновление не входит.","Requires manual installation and is not included in the batch update.") }
                            }
                        }
                    }
                }
            }
            ColumnLayout {
                visible:view.phase==="confirmMods"; Layout.fillWidth:true; spacing:8
                Note { text:view.words("Будут обновлены только выбранные моды. Отключённые моды останутся отключёнными.","Only selected mods will update. Disabled mods stay disabled.") }
                Repeater {
                    model:view.phase==="confirmMods"?view.selectedRows:[]
                    delegate: Note {
                        required property var modelData
                        text:modelData.name+"  ·  "+modelData.from+" → "+modelData.to
                    }
                }
            }
            ColumnLayout {
                visible:view.phase==="pack" || view.phase==="history" || view.phase==="rollback"
                Layout.fillWidth:true; spacing:9
                Plate {
                    Note { text:view.phase==="rollback"?view.words("ПРЕДЫДУЩИЙ ВЫПУСК","PREVIOUS RELEASE"):view.phase==="pack"?view.words("НОВАЯ ВЕРСИЯ · MODRINTH","NEW VERSION · MODRINTH"):view.words("ВЫПУСК · MODRINTH","RELEASE · MODRINTH"); color:view.theme[16] }
                    Head { text:view.pack.name || ""; font.pixelSize:21 }
                    Note { text:view.live ? (view.releaseCheckResult.current || "")+" → "+(view.releaseCheckResult.next?.name || "") : view.phase==="pack"?view.currentRelease+" → 1.1":
                        view.phase==="rollback"?view.currentRelease+" → "+(view.olderRelease||"—"):view.currentRelease }
                }
                Note {
                    visible:view.phase!=="history"
                    text:view.live?view.words("Обновление на месте сохраняет миры и настройки, а предыдущую папку оставляет в резерве. При конфликте с локальным модом файлы не заменяются.","Updating in place keeps worlds and settings and backs up the old folder. Conflicting local mod files are not overwritten."):
                        view.words("В настоящем обновлении миры, пользовательские файлы и изменённые настройки остаются на месте.","An actual update keeps worlds, user files, and customized settings.")
                }
                Note { visible:view.live; text:"Minecraft "+(view.releaseCheckResult.game || "")+" · "+(view.releaseCheckResult.loader || "") }
                TextField { objectName:"packReleaseSeparateName"; visible:view.live&&view.phase==="pack"&&!view.releaseCheckResult.already; enabled:!view.liveJob
                    Layout.fillWidth:true; maximumLength:84; text:view.releaseName; onTextEdited:view.releaseName=text
                    placeholderText:view.words("Название новой сборки","Name for the new modpack"); color:view.theme[14] }
                Action {
                    objectName:"packReleaseInstallSeparate"; visible:view.live&&view.phase==="pack"&&!view.releaseCheckResult.already; Layout.fillWidth:true
                    enabled:!view.locked&&!view.liveJob&&!!view.releaseName.trim()
                    text:view.words("Установить отдельной сборкой","Install as a separate modpack"); onClicked:view.applyRelease(true)
                }
                Note { visible:view.live&&view.phase==="pack"&&!!view.releaseCheckResult.already
                    text:view.words("Такая версия уже установлена отдельно: ","Already installed separately: ")+view.releaseCheckResult.already }
                ProgressBar { visible:view.installingRelease; Layout.fillWidth:true
                    indeterminate:!view.releaseProgress.total; value:view.releaseProgress.fraction || 0 }
                Head { visible:!view.live&&view.phase!=="rollback"; text:view.words("Что изменилось","What's changed") }
                TextArea {
                    visible:!view.live&&view.phase!=="rollback"; Layout.fillWidth:true; Layout.preferredHeight:100; readOnly:true
                    text:view.words("Тестовый список выпуска 1.1\n• Обновлены зависимости.\n• Уточнены параметры совместимости.","Preview release 1.1\n• Updated dependencies.\n• Revised compatibility settings.")
                    color:view.theme[14]; wrapMode:Text.WordWrap
                    background: Rectangle { radius:8; color:view.theme[11]; border.color:view.theme[5] }
                }
                Action {
                    visible:view.phase==="history"&&!!view.olderRelease; text:view.words("Вернуть предыдущий выпуск","Restore the previous release"); enabled:!view.locked
                    onClicked:view.phase="rollback"
                }
            }
            Note { visible:view.phase==="clean"; text:!view.live?view.words("Тестовый выпуск уже актуален.","The preview release is up to date."):view.releaseCheckResult.already ?
                view.words("Совместимый новый выпуск уже установлен отдельно: ","A compatible newer release is already installed separately: ")+view.releaseCheckResult.already :
                view.words("Нет более нового стабильного выпуска для той же версии Minecraft и загрузчика.","No newer stable release for this Minecraft version and mod loader.") }
            Action { visible:view.phase==="result"&&!!view.newReleaseId; text:view.words("Открыть сборку","Open modpack")
                onClicked:{ const id=view.newReleaseId; view.close(); view.newReleaseAdded(id) } }
            Action { visible:view.phase==="result"&&!!view.olderRelease; text:view.words("Что изменилось?","What's changed?"); onClicked:view.phase="history" }
            Note { visible:!!view.notice; text:view.notice; textFormat:Text.PlainText }
            ColumnLayout {
                visible:view.phase==="modBackups"; Layout.fillWidth:true
                Note { visible:!view.backupRows.length; text:view.words("Резервных копий модов ещё нет.","There are no mod backups yet.") }
                Action {
                    objectName:"packUpdateReviewCleanup"; Layout.fillWidth:true
                    visible:view.live && !!view.backupRows.length && view.libraryModel.canMaintainMods(view.packId)
                    enabled:visible && !view.liveJob && !view.locked
                    text:view.words("Проверить старые копии","Check old backups")
                    onClicked:if (view.phase==="modBackups") view.runLive("reviewCleanup",[])
                }
                Repeater { model:view.phase==="modBackups"?view.backupRows:[]
                    delegate: Action {
                        required property var modelData
                        objectName:"packUpdateModBackupRow"; Layout.fillWidth:true; enabled:!view.liveJob&&!view.locked
                        text:view.labelLocale.toString(new Date(modelData.saved),Locale.ShortFormat)+view.words(" · Модов: "," · Mods: ")+modelData.projects.length
                        onClicked:view.chooseModBackup(modelData.key)
                    }
                }
            }
            ColumnLayout {
                visible:view.phase==="cleanupPreview"; Layout.fillWidth:true
                Head {
                    objectName:"packUpdateCleanupSummary"
                    text:view.cleanupPreview.verified ?
                        view.words("К удалению: ","To delete: ")+view.cleanupPreview.count+" · "+view.byteLabel(view.cleanupPreview.bytes) :
                        view.words("Нет старых копий, которые можно безопасно удалить.","No old backups can be deleted safely.")
                }
                Note { text:view.words("Проверяются копии старше 30 дней. Рабочие копии для отката, установленные моды и миры не удаляются.","Checks backups older than 30 days. Usable rollback backups, installed mods, and worlds are not deleted.") }
                Note { visible:!!view.cleanupPreview.verified; text:view.words("Удаление указанных ниже копий необратимо.","The listed deletions cannot be undone.") }
                ListView {
                    Layout.fillWidth:true
                    Layout.preferredHeight:180
                    clip:true; boundsBehavior:Flickable.StopAtBounds
                    model:view.phase==="cleanupPreview" ? (view.cleanupPreview.rows || []) : []
                    spacing:4
                    ScrollBar.vertical: ScrollBar { policy:ScrollBar.AsNeeded }
                    delegate:Label {
                        required property var modelData
                        width:Math.max(0,ListView.view.width-13)
                        wrapMode:Text.Wrap; textFormat:Text.PlainText
                        color:modelData.remove ? view.theme[14] : view.theme[15]
                        text:view.cleanupReason(modelData.reason)+" · "+
                            (modelData.saved ? view.labelLocale.toString(new Date(modelData.saved),Locale.ShortFormat) : view.words("дата неизвестна","unknown date"))+
                            (modelData.bytes ? " · "+view.byteLabel(modelData.bytes) : "")
                        topPadding:4; bottomPadding:4
                    }
                }
            }
            ColumnLayout {
                visible:view.phase==="confirmModRollback"; Layout.fillWidth:true
                Note { text:view.words("Вернутся только файлы модов из этой копии. Миры и настройки не изменятся.","Only mod files from this backup are restored. Worlds and settings are unchanged.") }
                Repeater { model:view.phase==="confirmModRollback"?view.rollbackRows:[]
                    delegate:Note { required property var modelData; text:modelData.file+"  ·  "+modelData.current+" → "+modelData.target }
                }
            }
            Note { visible:view.live && !!view.liveJob && view.phase!=="scan" && !view.installingRelease; text:view.cleaningBackups?view.words("Проверяем и удаляем старые копии…","Checking and deleting old backups…"):view.reviewingCleanup?view.words("Проверяем копии для отката…","Verifying rollback backups…"):view.committing?view.words("Проверяем и сохраняем файлы…","Checking and saving files…"):view.words("Проверяем совместимость…","Checking compatibility…") }
            Note { visible:!view.live; text:view.words("Предпросмотр: никаких сетевых запросов, скачивания или записи файлов.","Preview only: no network requests, downloads, or file changes.") }
        }
    }
}
