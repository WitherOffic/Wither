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
    readonly property bool committing: liveJob==="apply" || liveJob==="rollback" || installingRelease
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
        pick:"Обновления", check:"Что обновить?", scan:"Проверка обновлений", mods:"Обновления модов",
        pack:"Обновление сборки", clean:"Обновления", confirmMods:"Подтверди обновление модов",
        result:"Обновления", history:"Что изменилось?", rollback:"Вернуть предыдущий выпуск",
        modBackups:"Резервные копии модов", confirmModRollback:"Вернуть предыдущие версии модов"
    })[phase] || "Обновления"

    function showFor(id: string) {
        if(liveJob) return
        if(live && packId) libraryModel.cancelPackRelease(packId)
        scanTimer.stop(); packId=id || packs[0]?.id || ""
        releaseCheckResult=({}); releaseName=""; newReleaseId=""
        marked=[]; notice=""; scanType=""; phase="pick"; liveRows=[]; backupRows=[]; rollbackRows=[]; backupKey=""; unknownCount=0; rejectedCount=0
        open()
    }
    function showHistory(id: string) { showFor(id); if(live) runLive("backups",[]); else phase="history" }
    function choosePack(id: string) {
        if (!liveJob && packs.some(p=>p.id===id)) { if(live && packId) libraryModel.cancelPackRelease(packId); packId=id; marked=[]; notice=""; liveRows=[]; backupRows=[]; backupKey="" }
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
        scanTimer.stop(); phase="check"; notice="Проверка отменена."
    }
    function runLive(action, keys) {
        if(liveJob || locked) return false
        notice=""
        if(!libraryModel.requestModUpdate(packId,action,keys)) { notice=libraryModel.jobNotice; return false }
        liveJob=action
        return true
    }
    function chooseModBackup(key: string) {
        if(phase!=="modBackups" || !backupRows.some(row=>row.key===key)) return
        backupKey=key
        runLive("reviewRollback",[key])
    }
    function liveError(code) {
        switch(code) {
        case "cancelled": return "Операция отменена."
        case "unidentified": return "Не удалось определить один или несколько включённых модов. Обновление остановлено."
        case "lookup": case "metadata": return "Не удалось сверить версии с Modrinth. Проверь подключение."
        case "selection": case "stale": case "changed": return "Сборка изменилась. Проверь версии снова."
        case "receipt": return "Резервная копия изменилась или недоступна."
        case "sha512": return "Скачанный файл не прошёл проверку SHA-512."
        case "busy": return "Другая операция уже меняет файлы этой сборки."
        default: return "Операция не выполнена. Проверь файлы сборки и повтори проверку."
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
            view.notice=inplace ? message : "Новый выпуск добавлен отдельно. Старая сборка, её миры и настройки остались на месте."
        }
        function onModUpdateFinished(id, action, result) {
            if(id!==view.packId || action!==view.liveJob) return
            view.liveJob=""
            if(!view.visible) return
            if(result.error || (result.problems || []).length) {
                view.notice=result.error ? view.liveError(result.error) : "Обнаружен конфликт обязательных зависимостей. Измени выбор модов."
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
                view.notice=(action==="rollback"?"Восстановлено модов: ":"Обновлено модов: ")+result.count+
                    (action==="rollback"?".":". Предыдущие версии сохранены в резервной копии.")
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
        marked=[]; notice="Обновлено в предпросмотре: "+batch.length+". Файлы не изменены."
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
        notice="Тестовый выпуск 1.1 выбран. Миры и файлы не изменены."
        phase="result"
    }
    function rollbackRelease() {
        if (phase!=="rollback" || locked || !olderRelease) return
        releaseVersions=Object.assign({},releaseVersions,{[packId]:olderRelease})
        const remaining=Object.assign({},releaseHistory); delete remaining[packId]; releaseHistory=remaining
        notice="Предыдущий выпуск восстановлен в предпросмотре."
        phase="result"
    }
    function back() {
        if (phase==="scan") cancelScan()
        else if (phase==="confirmMods") phase="mods"
        else if (phase==="rollback") phase="history"
        else if (phase==="confirmModRollback") phase="modBackups"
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
    }
    parent: Overlay.overlay
    modal:true; focus:true
    closePolicy: liveJob ? Popup.NoAutoClose : Popup.CloseOnEscape
    width: Math.min(["mods","confirmMods","modBackups","confirmModRollback"].includes(phase)?740:phase==="pick"?510:580,parent?parent.width-28:740)
    height: Math.min(["mods","confirmMods","modBackups","confirmModRollback"].includes(phase)?520:phase==="pick"?322:phase==="pack"||phase==="history"?480:360,parent?parent.height-24:570)
    x: parent?Math.round((parent.width-width)/2):0
    y: parent?Math.round((parent.height-height)/2):0
    padding: 16
    background: Rectangle { radius: 15; color: view.theme[10]; border.color: view.theme[6] }
    component Action: WButton { theme: view.theme; font.pixelSize: 12 }
    component Head: Label { color: view.theme[14]; font.bold:true; Layout.fillWidth:true; wrapMode:Text.WordWrap }
    component Note: Label { color: view.theme[15]; Layout.fillWidth:true; wrapMode:Text.WordWrap; font.pixelSize:12 }
    component Plate: Rectangle {
        default property alias entries: group.data
        Layout.fillWidth:true; radius:10; color:view.theme[3]; border.color:view.theme[5]; implicitHeight:group.implicitHeight+22
        ColumnLayout { id:group; anchors.top:parent.top; anchors.left:parent.left; anchors.right:parent.right; anchors.margins:11; spacing:6 }
    }
    header: Item {
        implicitHeight: 103
        Rectangle {
            x:18; y:16; width:40; height:40; radius:10; color:view.theme[12]; border.color:view.theme[5]
            LibraryGlyph { anchors.centerIn:parent; name:"Refresh"; ink:view.theme[16]; width:19; height:19 }
        }
        Head { x:18; y:69; text:view.label; font.pixelSize:21 }
        Action { anchors.top:parent.top; anchors.right:parent.right; anchors.margins:12; text:"×"; Accessible.name:"Закрыть"; enabled:!view.liveJob; flatRail:true; onClicked:view.close() }
    }
    footer: Item {
        implicitHeight: 57
        RowLayout {
            anchors.left:parent.left; anchors.right:parent.right; anchors.bottom:parent.bottom; anchors.margins:12; spacing:6
            Action {
                visible:view.phase==="mods"; text:"Проверить снова"; enabled:!view.locked&&!view.liveJob
                onClicked:view.beginScan("mods")
            }
            Action {
                objectName:"packUpdateSelectAll"
                visible:view.phase==="mods"; enabled:view.eligible.length>0&&!view.locked&&!view.liveJob
                text:view.selectedRows.length>0&&view.selectedRows.length===view.eligible.length?"Снять выбор":"Выбрать все"
                onClicked:view.selectAll()
            }
            Item { Layout.fillWidth:true }
            Action { visible:view.installingRelease; text:"Отменить загрузку"
                enabled:!view.releaseProgress.cancelling&&!view.releaseProgress.finishing
                onClicked:view.libraryModel.cancelSharedImport() }
            Action {
                visible: !["pick","history","result"].includes(view.phase)
                enabled: !view.liveJob || view.phase==="scan"
                text:view.phase==="scan"?"Отменить проверку":"Назад"
                onClicked:view.back()
            }
            Action { visible:["pick","check","mods","pack","confirmMods","rollback"].includes(view.phase); text:view.phase==="mods"?"Закрыть":view.phase==="pack"?"Не сейчас":"Отмена"; enabled:!view.liveJob; onClicked:view.close() }
            Action {
                objectName:"packUpdateSubmit"
                visible:!["check","scan"].includes(view.phase)
                enabled:!view.liveJob && (view.phase==="pick"?!!view.pack.id&&!view.locked:
                    ["mods","confirmMods"].includes(view.phase)?view.selectedRows.length>0&&!view.locked:
                    view.phase==="pack"?!view.locked&&view.published:view.phase==="rollback"?!view.locked&&!!view.olderRelease:true)
                highlightedAction:true; dangerAction:view.phase==="rollback"
                text:view.live&&view.phase==="pack"?"Обновить эту сборку":({pick:"Продолжить",mods:"Обновить",confirmMods:"Скачать и обновить",pack:"Скачать и обновить",rollback:"Вернуть выпуск",confirmModRollback:"Вернуть версии"})[view.phase]||"Закрыть"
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
                Note { text:"Сборка" }
                ComboBox {
                    id:packChoice
                    objectName:"packUpdateTarget"
                    Layout.fillWidth:true; enabled:!!view.packs.length
                    model:view.packs.map(p=>p.name)
                    currentIndex:view.packs.findIndex(p=>p.id===view.packId)
                    onActivated:index=>view.choosePack(view.packs[index].id)
                    palette.text:view.theme[14]; palette.buttonText:view.theme[14]; palette.base:view.theme[3]; palette.window:view.theme[3]
                    background: Rectangle { radius:8; color:view.theme[11]; border.color:view.theme[5] }
                }
                Note { objectName:"dailyPackOffer"; visible:!!view.dailyOffer; text:"Найден новый выпуск. Проверь его перед установкой."; textFormat:Text.PlainText }
                Note { text:"Выбери сборку, затем что проверить. Ничего не установится без подтверждения." }
                Note { visible:!view.packs.length; text:"Нет доступных сборок для проверки." }
                Note { visible:view.locked; text:"Закрой игру перед проверкой обновлений." }
            }
            ColumnLayout {
                visible:view.phase==="check"; Layout.fillWidth:true; spacing:8
                Head { text:view.pack.name || "" }
                Action {
                    objectName:"packUpdateCheckPack"; Layout.fillWidth:true
                    enabled:view.published&&!view.locked; text:"Проверить версию всей сборки"
                    onClicked:view.beginScan("pack")
                }
                Note { visible:!view.published; text:"У этой сборки нет подключённого источника выпусков. Отдельные моды всё равно можно проверить." }
                Action { objectName:"packUpdateModBackups"; visible:view.live; Layout.fillWidth:true; enabled:!!view.pack.id&&!view.locked&&!view.liveJob
                    text:"Резервные копии модов"; onClicked:view.runLive("backups",[]) }
                Action {
                    objectName:"packUpdateCheckMods"; Layout.fillWidth:true
                    enabled:!!view.pack.id&&!view.locked; text:"Проверить отдельные моды"
                    onClicked:view.beginScan("mods")
                }
            }
            ColumnLayout {
                visible:view.phase==="scan"; Layout.fillWidth:true; spacing:10
                Note { text:view.scanType==="mods"?"Проверяем список модов…":"Проверяем выпуск сборки…" }
                ProgressBar { Layout.fillWidth:true; indeterminate:view.phase==="scan" }
            }
            ColumnLayout {
                visible:view.phase==="mods"; Layout.fillWidth:true; spacing:8
                Note { text:"Можно обновить: "+view.eligible.length+" · Вручную: "+view.manualCount+" · Выбрано: "+view.selectedRows.length }
                Note { visible:!view.updates.length && !view.unknownCount && !view.rejectedCount; text:"Подходящих обновлений нет." }
                Note { visible:view.live && view.unknownCount>0; text:"Не удалось определить через Modrinth: "+view.unknownCount+". Они не будут обновлены." }
                Note { visible:view.live && view.rejectedCount>0; text:"Отклонены несовместимые или неоднозначные варианты: "+view.rejectedCount+"." }
                Repeater {
                    model:view.phase==="mods"?view.updates:[]
                    delegate: Plate {
                        required property var modelData
                        RowLayout {
                            Layout.fillWidth:true; spacing:8
                            CheckBox {
                                visible:!modelData.manual; enabled:!view.locked&&!view.liveJob; checked:view.marked.includes(modelData.id)
                                id: tick
                                Accessible.name:"Выбрать "+modelData.name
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
                                Note { visible:modelData.manual; text:"Требуется ручная установка. В пакетное обновление не входит." }
                            }
                        }
                    }
                }
            }
            ColumnLayout {
                visible:view.phase==="confirmMods"; Layout.fillWidth:true; spacing:8
                Note { text:"Будут обновлены только выбранные моды. Отключённые моды останутся отключёнными." }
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
                    Note { text:view.phase==="rollback"?"ПРЕДЫДУЩИЙ ВЫПУСК":view.phase==="pack"?"НОВАЯ ВЕРСИЯ · MODRINTH":"ВЫПУСК · MODRINTH"; color:view.theme[16] }
                    Head { text:view.pack.name || ""; font.pixelSize:21 }
                    Note { text:view.live ? (view.releaseCheckResult.current || "")+" → "+(view.releaseCheckResult.next?.name || "") : view.phase==="pack"?view.currentRelease+" → 1.1":
                        view.phase==="rollback"?view.currentRelease+" → "+(view.olderRelease||"—"):view.currentRelease }
                }
                Note {
                    visible:view.phase!=="history"
                    text:view.live?"Обновление на месте сохраняет миры и настройки, а предыдущую папку оставляет в резерве. При конфликте с локальным модом файлы не заменяются.":
                        "В настоящем обновлении миры, пользовательские файлы и изменённые настройки остаются на месте."
                }
                Note { visible:view.live; text:"Minecraft "+(view.releaseCheckResult.game || "")+" · "+(view.releaseCheckResult.loader || "") }
                TextField { objectName:"packReleaseSeparateName"; visible:view.live&&view.phase==="pack"&&!view.releaseCheckResult.already; enabled:!view.liveJob
                    Layout.fillWidth:true; maximumLength:84; text:view.releaseName; onTextEdited:view.releaseName=text
                    placeholderText:"Название новой сборки"; color:view.theme[14] }
                Action {
                    objectName:"packReleaseInstallSeparate"; visible:view.live&&view.phase==="pack"&&!view.releaseCheckResult.already; Layout.fillWidth:true
                    enabled:!view.locked&&!view.liveJob&&!!view.releaseName.trim()
                    text:"Установить отдельной сборкой"; onClicked:view.applyRelease(true)
                }
                Note { visible:view.live&&view.phase==="pack"&&!!view.releaseCheckResult.already
                    text:"Такая версия уже установлена отдельно: "+view.releaseCheckResult.already }
                ProgressBar { visible:view.installingRelease; Layout.fillWidth:true
                    indeterminate:!view.releaseProgress.total; value:view.releaseProgress.fraction || 0 }
                Head { visible:!view.live&&view.phase!=="rollback"; text:"Что изменилось" }
                TextArea {
                    visible:!view.live&&view.phase!=="rollback"; Layout.fillWidth:true; Layout.preferredHeight:100; readOnly:true
                    text:"Тестовый список выпуска 1.1\n• Обновлены зависимости.\n• Уточнены параметры совместимости."
                    color:view.theme[14]; wrapMode:Text.WordWrap
                    background: Rectangle { radius:8; color:view.theme[11]; border.color:view.theme[5] }
                }
                Action {
                    visible:view.phase==="history"&&!!view.olderRelease; text:"Вернуть предыдущий выпуск"; enabled:!view.locked
                    onClicked:view.phase="rollback"
                }
            }
            Note { visible:view.phase==="clean"; text:!view.live?"Тестовый выпуск уже актуален.":view.releaseCheckResult.already ?
                "Совместимый новый выпуск уже установлен отдельно: "+view.releaseCheckResult.already :
                "Нет более нового стабильного выпуска для той же версии Minecraft и загрузчика." }
            Action { visible:view.phase==="result"&&!!view.newReleaseId; text:"Открыть сборку"
                onClicked:{ const id=view.newReleaseId; view.close(); view.newReleaseAdded(id) } }
            Action { visible:view.phase==="result"&&!!view.olderRelease; text:"Что изменилось?"; onClicked:view.phase="history" }
            Note { visible:!!view.notice; text:view.notice }
            ColumnLayout {
                visible:view.phase==="modBackups"; Layout.fillWidth:true
                Note { visible:!view.backupRows.length; text:"Резервных копий модов ещё нет." }
                Repeater { model:view.phase==="modBackups"?view.backupRows:[]
                    delegate: Action {
                        required property var modelData
                        objectName:"packUpdateModBackupRow"; Layout.fillWidth:true; enabled:!view.liveJob&&!view.locked
                        text:Qt.formatDateTime(modelData.saved,"dd.MM.yyyy hh:mm:ss")+" · Модов: "+modelData.projects.length
                        onClicked:view.chooseModBackup(modelData.key)
                    }
                }
            }
            ColumnLayout {
                visible:view.phase==="confirmModRollback"; Layout.fillWidth:true
                Note { text:"Вернутся только файлы модов из этой копии. Миры и настройки не изменятся." }
                Repeater { model:view.phase==="confirmModRollback"?view.rollbackRows:[]
                    delegate:Note { required property var modelData; text:modelData.file+"  ·  "+modelData.current+" → "+modelData.target }
                }
            }
            Note { visible:view.live && !!view.liveJob && view.phase!=="scan" && !view.installingRelease; text:view.committing?"Проверяем и сохраняем файлы…":"Проверяем совместимость…" }
            Note { visible:!view.live; text:"Предпросмотр: никаких сетевых запросов, скачивания или записи файлов." }
        }
    }
}
