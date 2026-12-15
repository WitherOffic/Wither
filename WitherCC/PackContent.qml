import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs
import "PackContentData.js" as Data

ColumnLayout {
    id: view
    required property var theme
    required property int kind
    required property bool locked
    required property string game
    required property string loader
    required property var draft
    required property var libraryModel
    required property string packId
    required property string packName
    property bool compactList: false
    property real panelHeight: 0
    readonly property bool fixture: libraryModel ? libraryModel.fixtureMode : true
    property var installedRows: []
    property double metadataRevision: 0
    property bool reconcilingRows: false
    property string modAuditPack: ""
    property bool modAuditBusy: false
    property var modAuditResult: ({})
    property string modAuditNavigationNotice: ""
    property string modReportText: ""
    property string modReportNotice: ""
    function loadModReport(): bool {
        if(!modAuditDialog.visible || modAuditBusy || packId!==modAuditPack || kind!==1) return false
        modReportNotice=""
        modReportText=libraryModel.packModAuditReport(modAuditPack,reportIncludeFiles.checked)
        return !!modReportText
    }
    function openModReport(): bool {
        reportIncludeFiles.checked=false
        if(!loadModReport()) return false
        modReportDialog.open()
        return true
    }
    function saveModReport(file: url): bool {
        if(!modReportDialog.visible || !modAuditDialog.visible || !modReportText || packId!==modAuditPack || kind!==1)
            return false
        const ok=libraryModel.savePackModAuditReport(modAuditPack,reportIncludeFiles.checked,file)
        modReportNotice=ok ? "Отчёт сохранён." : libraryModel.jobNotice
        return ok
    }
    readonly property bool canAuditMods: !fixture && kind===1 && ["fabric","quilt","forge","neoforge"].includes(String(loader).toLowerCase())
    readonly property bool canAuditDependencies: canAuditMods
    function showDisabledDependency(file: string): bool {
        if (!modAuditDialog.visible || modAuditBusy || !canAuditDependencies || kind!==1 || packId!==modAuditPack)
            return false
        refresh()
        const row=installedRows.find(item=>item.file===file && !item.enabled)
        if (!row) {
            modAuditNavigationNotice="Файл больше не отключён или отсутствует. Повтори проверку."
            return false
        }
        modAuditNavigationNotice=""
        modAuditDialog.close()
        queryEdited(file)
        selectedKey=row.id
        return true
    }
    function startModAudit(): bool {
        if (!canAuditMods || !visible || !packId || importing || modAuditBusy) return false
        if(modReportDialog.visible) modReportDialog.close()
        modAuditPack=packId
        modAuditBusy=libraryModel.auditPackMods(packId)
        if (!modAuditBusy) {notice=libraryModel.jobNotice; return false}
        modAuditResult=({})
        modAuditNavigationNotice=""
        if (!modAuditDialog.visible) modAuditDialog.open()
        return true
    }
    property bool worldZipBusy: false
    property string worldZipPack: ""
    property var worldZipInfo: ({})
    function previewWorldZip(file: url) {
        worldZipInfo=({})
        worldZipPack=packId
        worldZipBusy=libraryModel.beginWorldZipPreview(worldZipPack,file)
        if(worldZipBusy) worldZipPreviewDialog.open()
        else notice=libraryModel.jobNotice
    }
    function confirmWorldZip(): bool {
        if(!worldZipPreviewDialog.visible || worldZipBusy || !worldZipInfo.name || importing ||
           locked || kind!==4 || worldZipPack!==packId) return false
        const ok=libraryModel.installPreviewedWorldZip(packId)
        if(ok) worldZipPreviewDialog.close()
        else worldZipInfo=Object.assign({},worldZipInfo,{notice:libraryModel.jobNotice})
        return ok
    }
    readonly property bool importing: !fixture && libraryModel.contentImportBusy
    property var transfer: ({})
    function syncTransfer() {
        transfer=(!fixture && libraryModel && libraryModel.contentImportBusy && visible && packId && kind>0) ? libraryModel.contentTransferStatus(packId,kind) : ({})
    }
    function cancelTransfer() {
        if (transfer.active && libraryModel.cancelContentImport(packId,kind) && modDropPack===packId) {
            modDropSkipped+=modDropPending.length
            modDropPending=[]
        }
        syncTransfer()
    }
    onImportingChanged: syncTransfer()
    Timer { interval: 180; repeat: true; triggeredOnStart: true; running: view.visible && view.importing; onTriggered: view.syncTransfer() }
    property string pickerPack: ""
    property int pickerKind: 0
    readonly property var items: fixture ? draft : installedRows
    property string query: ""
    property int sortMode: 0
    property string selectedKey: ""
    property string notice: ""
    property var modDropPending: []
    property string modDropPack: ""
    property bool modDropInFlight: false
    property int modDropAdded: 0
    property int modDropSkipped: 0
    property var modDropErrors: []
    readonly property bool canDropMods: !fixture && kind===1 && !!packId && !locked && !importing && !modDropPack
    function modDropName(value): string {
        const uri=String(value)
        if (!/^file:\/\/\/[^?#]+$/i.test(uri)) return ""
        try { return decodeURIComponent(uri.substring(uri.lastIndexOf("/")+1)) }
        catch (_) { return "" }
    }
    function acceptedModFileName(value): string {
        const name=modDropName(value)
        return /\.jar$/i.test(name) && !/[/\\\x00-\x1f]/.test(name) ? name : ""
    }
    function canAcceptModDrop(files): bool {
        if (!canDropMods || !visible || !files || !files.length || files.length>64) return false
        for (const file of files)
            if (acceptedModFileName(file)) return true
        return false
    }
    function clearModDrop() {
        modDropPending=[]
        modDropPack=""
        modDropInFlight=false
    }
    function reportModDropIssue(message) {
        ++modDropSkipped
        if (modDropErrors.length<3 && !modDropErrors.includes(message))
            modDropErrors=modDropErrors.concat([message])
    }
    function beginModDrop(files): bool {
        if (!canDropMods || !visible || !files || !files.length) return false
        if (files.length>64) {notice="За один раз можно добавить до 64 файлов JAR."; return false}
        modDropAdded=0; modDropSkipped=0; modDropErrors=[]
        const items=[], names=new Set()
        for (const file of files) {
            const name=acceptedModFileName(file)
            if (!name) {
                reportModDropIssue("Поддерживаются только локальные файлы .jar.")
                continue
            }
            const key=name.toLowerCase()
            if (names.has(key)) {
                reportModDropIssue("Повтор в списке: "+name)
                continue
            }
            names.add(key)
            items.push({file:file,name:name})
        }
        modDropPack=packId
        modDropPending=items
        continueModDrop()
        return items.length>0
    }
    function continueModDrop() {
        if (!modDropPack || modDropPack!==packId || kind!==1 || !visible || locked) {
            clearModDrop(); return
        }
        if (modDropInFlight || importing) return
        while (modDropPending.length>0) {
            const item=modDropPending[0]
            modDropPending=modDropPending.slice(1)
            if (libraryModel.importPackContent(modDropPack,1,item.file)) {
                modDropInFlight=true
                notice="Копирую мод: "+item.name
                return
            }
            reportModDropIssue(item.name+": "+(libraryModel.jobNotice || "Не удалось добавить файл."))
        }
        notice="Добавлено: "+modDropAdded+" · Пропущено: "+modDropSkipped+
            (modDropErrors.length ? "\n"+modDropErrors.join("\n") : "")
        clearModDrop()
    }
    function finishModDrop(id,contentKind,ok,message): bool {
        if (contentKind!==1 || !modDropInFlight || modDropPack!==id) return false
        modDropInFlight=false
        if (ok) ++modDropAdded
        else reportModDropIssue(message || "Не удалось добавить файл.")
        Qt.callLater(continueModDrop)
        return true
    }
    property string pendingDelete: ""
    property string pendingPack: ""
    property int pendingKind: 0
    property var installedArchive: []
    property bool listingArchive: false
    property string archiveQuery: ""
    readonly property var visibleRows: fixture ? Data.rowsFor(items,kind,query,sortMode)
        : Array.from(libraryModel.orderPackContent(Data.filteredRows(items,kind,query),kind,sortMode))
    readonly property var selected: visibleRows.find(r=>r.id===selectedKey)
    readonly property var archived: fixture ? items.filter(r=>r.kind===4 && !!r.archived) : installedArchive
    readonly property var archivedFiltered: {
        const term=archiveQuery.trim().toLowerCase()
        return Array.from(archived).filter(r=>r.name.toLowerCase().includes(term)).sort((a,b)=>
            Number(b.modified || 0)-Number(a.modified || 0) || a.name.localeCompare(b.name))
    }
    readonly property int total: items.filter(r=>r.kind===kind && !r.archived).length
    readonly property int enabledCount: items.filter(r=>r.kind===kind && r.enabled && !r.archived).length
    signal draftEdited(var next)
    signal queryEdited(string text)
    objectName: "packContentPanel"
    Layout.fillWidth: true
    spacing: 8

    onListingArchiveChanged: if(!listingArchive) archiveQuery=""
    onKindChanged: { clearModDrop(); if(modrinthSearch.visible) modrinthSearch.close(); if(modrinthZip.visible) modrinthZip.close(); if(worldZipPreviewDialog.visible) worldZipPreviewDialog.close(); if(worldGitHub.visible) worldGitHub.close(); if(modAuditDialog.visible) modAuditDialog.close(); if(confirmation.visible) confirmation.close(); pendingDelete=""; selectedKey=""; installedRows=[]; sortMode=0; notice=""; listingArchive=false; refresh() }
    onVisibleChanged: { if(!visible) clearModDrop(); if(!visible && modrinthSearch.visible) modrinthSearch.close(); if(!visible && modrinthZip.visible) modrinthZip.close(); if(!visible && worldZipPreviewDialog.visible) worldZipPreviewDialog.close(); if(!visible && modAuditDialog.visible) modAuditDialog.close(); refresh() }
    onGameChanged: { if(modrinthSearch.visible) modrinthSearch.close(); if(modrinthZip.visible) modrinthZip.close() }
    onLoaderChanged: if(modrinthSearch.visible && modrinthSearch.kindSnapshot===1) modrinthSearch.close()
    onLockedChanged: if(locked && modrinthSearch.visible) modrinthSearch.close()
    onPackIdChanged: { clearModDrop(); if(modrinthSearch.visible) modrinthSearch.close(); if(modrinthZip.visible) modrinthZip.close(); if(worldZipPreviewDialog.visible) worldZipPreviewDialog.close(); if(worldGitHub.visible) worldGitHub.close(); if(modAuditDialog.visible) modAuditDialog.close(); if(confirmation.visible) confirmation.close(); pendingDelete=""; selectedKey=""; installedRows=[]; listingArchive=false; refresh() }
    Component.onDestruction: {
        if(modrinthSearch && modrinthSearch.packSnapshot && libraryModel) {
            libraryModel.clearModrinthSearch(modrinthSearch.packSnapshot,modrinthSearch.kindSnapshot)
            if(modrinthSearch.projectKey) libraryModel.clearModrinthPreview(modrinthSearch.packSnapshot,modrinthSearch.kindSnapshot)
        }
        if(modrinthZip && modrinthZip.packSnapshot && libraryModel)
            libraryModel.clearModrinthPreview(modrinthZip.packSnapshot,modrinthZip.kindSnapshot)
    }
    onFixtureChanged: refresh()
    function refresh() {
        syncTransfer()
        metadataRevision=0
        if (fixture || !visible || !packId || kind<=0) return
        const data=libraryModel.scanPackContent(packId,kind)
        const previous=new Map(installedRows.map(r=>[r.id,r]))
        reconcilingRows=true
        installedRows=(data.rows || []).map(r=>{
            const old=previous.get(r.id)
            return old && old.modified===r.modified && old.size===r.size
                ? Object.assign({},r,{baseName:r.name,name:old.name,version:old.version,thumbnail:old.thumbnail || ""})
                : Object.assign({},r,{baseName:r.name})
        })
        installedArchive=Array.from(libraryModel.scanContentArchive(packId,kind))
        notice=data.notice || ""
        if (installedRows.length) metadataRevision=libraryModel.requestContentLabels(packId,kind)
        reconcilingRows=false
        reconcileSelection(false)
    }
    function reconcileSelection(finalLabels: bool) {
        if (!selectedKey || reconcilingRows || visibleRows.some(r=>r.id===selectedKey)) return
        if (!fixture && !finalLabels && metadataRevision && installedRows.some(r=>r.id===selectedKey)) return
        selectedKey=""
    }
    onVisibleRowsChanged: reconcileSelection(false)
    function toggle(id: string) {
        if (locked || kind!==1 || !items.some(r=>r.id===id && r.kind===1)) return
        if (!fixture) {
            const choose=visibleRows.some(r=>r.id===id)
            if(choose) selectedKey=id
            const next=id.toLowerCase().endsWith(".disabled") ? id.slice(0,-9) : id+".disabled"
            const ok=libraryModel.togglePackMod(packId,id)
            refresh()
            if(ok && choose && installedRows.some(r=>r.id===next)) {
                if(visibleRows.some(r=>r.id===next) || metadataRevision) selectedKey=next
            }
            if(!ok) notice=libraryModel.jobNotice
            return
        }
        draftEdited(draft.map(r=>{
            if (r.id!==id || r.kind!==1) return r
            return Object.assign({},r,{enabled:!r.enabled,file:r.enabled ? r.file+".disabled" : r.file.replace(/\.disabled$/,"")})
        }))
        selectedKey=id
    }
    function askRemove(id: string) {
        if (locked || importing || !items.some(r=>r.id===id && r.kind===kind && !r.archived)) return
        pendingDelete=id
        pendingPack=packId
        pendingKind=kind
        confirmation.open()
    }
    function removeSelected() {
        if (locked || importing || !pendingDelete || pendingPack!==packId || pendingKind!==kind) return
        if (!fixture) {
            const ok=libraryModel.movePackContent(packId,kind,pendingDelete,false)
            pendingDelete=""
            confirmation.close()
            refresh()
            notice=ok ? (kind===4 ? "Мир перенесён в архив." : "Перенесено в архив сборки.") : libraryModel.jobNotice
            return
        }
        if (kind===4) {
            draftEdited(draft.map(r=>r.id===pendingDelete && r.kind===kind?Object.assign({},r,{archived:true}):r))
            notice="Карточка мира перемещена в тестовый архив."
        } else {
            draftEdited(draft.filter(r=>r.id!==pendingDelete || r.kind!==kind))
            notice="Запись убрана из предпросмотра."
        }
        pendingDelete=""
        confirmation.close()
    }
    function restoreWorld(id: string) { restoreItem(id) }
    function restoreItem(id: string) {
        if (locked || importing || !archived.some(r=>r.id===id) || (fixture && kind!==4)) return
        if (!fixture) {
            const ok=libraryModel.movePackContent(packId,kind,id,true)
            refresh()
            if(ok && visibleRows.some(row=>row.id===id)) selectedKey=id
            notice=ok ? (kind===4 ? "Мир возвращён в сборку." : "Возвращено в сборку.") : libraryModel.jobNotice
            return
        }
        draftEdited(draft.map(r=>r.id===id && r.kind===4?Object.assign({},r,{archived:false}):r))
        notice="Карточка мира возвращена. Файлы не изменены."
    }
    function appendProject(project, version) {
        if (!fixture || locked || project.kind!==kind || draft.some(r=>r.kind===kind && r.id===project.id)) return
        const extension=kind===1?".jar":".zip"
        draftEdited(draft.concat([{id:project.id,kind:kind,name:project.name,file:project.file+"-"+version+extension,
            version:version,enabled:true,date:"2026-12-11",size:project.size}]))
        selectedKey=project.id
        notice="Добавлено в тестовый список. Файлы не скачаны."
    }
    function attachChosen(file: url, folder: bool) {
        if (locked || importing) return
        if (!fixture) {
            if (pickerPack!==packId || pickerKind!==kind || !visible) return
            if(kind===4 && !folder) { previewWorldZip(file); return }
            const accepted=folder ? libraryModel.importPackFolder(packId,kind,file) : libraryModel.importPackContent(packId,kind,file)
            if (accepted) notice=folder ? "Копирую папку в сборку…" : "Копирую файл в сборку…"
            else notice=libraryModel.jobNotice
            return
        }
        const raw=file.toString()
        if (!raw.startsWith("file:///")) return
        const name=decodeURIComponent(raw.split("/").filter(Boolean).pop() || "").slice(0,100)
        if (!name || (!folder && !(kind===1?/\.jar$/i:/\.zip$/i).test(name))) {
            notice="Тип файла не подходит для выбранной вкладки."
            return
        }
        if (draft.some(r=>r.kind===kind && r.file.toLowerCase()===name.toLowerCase())) {
            notice="Такая запись уже в списке."
            return
        }
        const id="local:"+kind+":"+name.toLowerCase()
        draftEdited(draft.concat([{id:id,kind:kind,name:name,file:name,version:"—",enabled:true,date:"2026-12-11",size:"—"}]))
        selectedKey=id; notice="Имя добавлено в предпросмотр. Содержимое не открывалось."
    }
    function openCatalogue() { if (fixture && !locked && kind>0) catalogue.showFor(kind) }
    Connections {
        target: view.libraryModel
        function onPackModAuditFinished(id,result) {
            if(view.modAuditPack!==id) return
            view.modAuditBusy=false
            if (modAuditDialog.visible && view.packId===id && view.kind===1) view.modAuditResult=result
        }
        function onContentLabelsReady(id,revision,labels) {
            if (view.fixture || !view.visible || view.packId!==id || view.metadataRevision!==revision) return
            view.reconcilingRows=true
            view.installedRows=view.installedRows.map(r=>{
                const label=Object.prototype.hasOwnProperty.call(labels,r.file)?labels[r.file]:null
                if (label && r.modified!==label.modified) return r
                return Object.assign({},r,{name:label?.name || r.baseName || r.name,
                    version:label?.version || "—",thumbnail:label?.thumbnail || ""})
            })
            view.metadataRevision=0
            view.reconcilingRows=false
            view.reconcileSelection(true)
        }
        function onWorldZipPreviewFinished(id,result) {
            if(view.worldZipPack!==id || !worldZipPreviewDialog.visible) return
            view.worldZipBusy=false
            view.worldZipInfo=result
        }
        function onContentImportChanged() { view.syncTransfer() }
        function onContentImportFinished(id,kind,ok,message) {
            const queued=view.finishModDrop(id,kind,ok,message)
            if (view.packId!==id || view.kind!==kind || view.fixture || !view.visible) return
            view.refresh()
            if (!queued) view.notice=message
        }
    }
    component Head: Label { color: view.theme[14]; font.weight: Font.DemiBold; wrapMode: Text.WordWrap }
    component Note: Label { color: view.theme[15]; Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 12 }
    component Action: WButton { theme: view.theme; font.pixelSize: 12 }
    component Plate: Rectangle {
        id: plate
        default property alias entries: group.data
        Layout.fillWidth: true; implicitHeight: group.implicitHeight+22
        radius: 13; color: view.theme[3]; border.color: view.theme[5]
        ColumnLayout { id: group; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 13; spacing: 10 }
    }
    component Toolbar: Flow {
        id: tools
        function chooseLocalFiles() {
            view.pickerPack=view.packId; view.pickerKind=view.kind
            localFile.open()
        }
        spacing: 6
        readonly property bool mods: view.kind===1
        readonly property real idealWidth: !mods ? 70 + (liveCatalogueButton.visible ? liveCatalogueButton.implicitWidth+spacing : 0) : folderButton.implicitWidth + (liveCatalogueButton.visible ? liveCatalogueButton.implicitWidth+spacing : 0) + (catalogueButton.visible ? catalogueButton.implicitWidth+spacing : 0) + (addButton.visible ? addButton.implicitWidth+spacing : 0) + (modAuditButton.visible ? modAuditButton.implicitWidth+spacing : 0)
        Action {
            id: catalogueButton
            objectName: "packContentOpenCatalogue"
            text: view.kind===1 ? "Добавить моды" : "Найти на Modrinth"
            visible: view.fixture && tools.mods
            highlightedAction: true; enabled: view.fixture && !view.locked
            onClicked: view.openCatalogue()
        }
        Action {
            id: liveCatalogueButton
            objectName: "packContentModrinthSearchAction"
            visible: !view.fixture && view.kind>=1 && view.kind<=3
            text: tools.mods ? "Добавить моды" : "Найти на Modrinth"
            highlightedAction: tools.mods
            enabled: !view.locked && !view.importing
            onClicked: modrinthSearch.showFor()
        }
        Action {
            id: addButton
            objectName: "packContentAdd"
            visible: tools.mods
            text: view.transfer.active ? "Копирование…" : view.fixture ? "Добавить…" : "Выбрать JAR…"
            enabled: !view.locked && !view.importing
            onClicked: {
                view.pickerPack=view.packId; view.pickerKind=view.kind
                if(view.fixture || (view.kind>=2 && view.kind<=3)) importMenu.popup(addButton,0,addButton.height)
                else localFile.open()
            }
        }
        Action {
            id: refreshButton
            objectName: "packContentRefresh"
            visible: !tools.mods
            width: 32; implicitWidth: 32; implicitHeight: 32
            enabled: !view.importing
            Accessible.name: view.kind===4 ? "Обновить список миров" : "Обновить список"
            WitherHint { visible: parent.hovered; text: parent.Accessible.name }
            contentItem: Item { LibraryGlyph { anchors.centerIn: parent; name: "Refresh"; ink: view.theme[14] } }
            onClicked: view.refreshList()
        }
        Action {
            id: modAuditButton
            objectName: "packContentAuditMods"
            visible: view.canAuditMods
            text: view.canAuditDependencies ? "Проверить моды" : "Проверить дубликаты"
            enabled: !view.modAuditBusy && !view.importing
            onClicked: view.startModAudit()
        }
        Action {
            id: folderButton
            objectName: "packContentFolderButton"
            text: tools.mods ? "Папка модов" : ""
            Accessible.name: view.kind===4 ? "Открыть папку миров" : tools.mods ? "Папка модов" : "Открыть папку"
            width: tools.mods ? implicitWidth : 32
            implicitHeight: tools.mods ? 34 : 32
            WitherHint { visible: parent.hovered; text: parent.Accessible.name }
            contentItem: Item {
                implicitWidth: tools.mods ? folderMark.implicitWidth+7+title.implicitWidth : 16
                Row {
                    anchors.centerIn: parent; spacing: 7
                    LibraryGlyph { id: folderMark; anchors.verticalCenter: parent.verticalCenter; name: "Folder"; ink: view.theme[14] }
                    Label { id: title; visible: tools.mods; text: folderButton.text; font: folderButton.font; color: view.theme[14] }
                }
            }
            onClicked: {
                if (view.fixture) view.notice="В предпросмотре нет привязки к папке сборки."
                else if(view.libraryModel.openPackContentFolder(view.packId,view.kind)) view.refresh()
                else view.notice=view.libraryModel.jobNotice
            }
        }
        WMenu { theme: view.theme;
            id: importMenu; width: 215
            MenuItem { visible: view.fixture || view.kind!==4; text: view.kind===1 ? "Выбрать JAR" : "Импортировать ZIP"; onTriggered: { view.pickerPack=view.packId; view.pickerKind=view.kind; localFile.open() } }
            MenuItem { visible: view.kind!==1; text: "Импортировать папку"; onTriggered: { view.pickerPack=view.packId; view.pickerKind=view.kind; localFolder.open() } }
        }
        FileDialog {
            id: localFile
            title: view.kind===1 ? "Выбрать мод" : "Выбрать архив"
            nameFilters: view.kind===1 ? ["Моды (*.jar)"] : ["Архив ZIP (*.zip)"]
            fileMode: view.kind===1 && !view.fixture ? FileDialog.OpenFiles : FileDialog.OpenFile
            onAccepted: {
                if (view.kind===1 && !view.fixture) {
                    if (view.pickerPack===view.packId && view.pickerKind===view.kind) view.beginModDrop(selectedFiles)
                } else view.attachChosen(selectedFile,false)
            }
        }
        FolderDialog {
            id: localFolder; title: view.kind===4 ? "Выбрать папку мира" : "Выбрать папку для импорта"
            onAccepted: view.attachChosen(selectedFolder,true)
        }
    }
    function refreshList() {
        if (fixture) notice="Показаны данные предпросмотра."
        else refresh()
    }
    ColumnLayout {
        visible: view.kind>1
        Layout.fillWidth: true
        spacing: 7
        Note {
            objectName: "packContentKindHint"
            text: view.kind===4 ? "Миры появляются в меню одиночной игры этой сборки."
                : view.kind===2 ? "Включай установленные ресурспаки в настройках Minecraft."
                : "Чтобы включить шейдер, нужен загрузчик шейдеров, например Iris или OptiFine."
        }
        Action {
            id: addWorldButton
            objectName: view.kind===4 ? "packContentAddWorld" : "packContentAddOther"
            text: view.kind===4 ? "Импортировать мир…" : "Добавить…"
            implicitHeight: 32
            enabled: !view.locked && !view.importing
            onClicked: {
                view.pickerPack=view.packId; view.pickerKind=view.kind
                worldMenu.popup(addWorldButton,0,addWorldButton.height)
            }
        }
        WMenu { theme: view.theme;
            id: worldMenu; objectName: "packContentOtherMenu"; width: 260
            MenuItem { objectName: "packContentModrinthZipAction"; text: "Открыть ссылку Modrinth"
                visible: !view.fixture && (view.kind===2 || view.kind===3)
                height: visible ? implicitHeight : 0
                enabled: visible && !view.importing && !view.locked; onTriggered: modrinthZip.open() }
            MenuItem { text: "Импортировать ZIP"; onTriggered: worldZip.open() }
            MenuItem { text: "Импортировать папку"; onTriggered: worldFolder.open() }
            MenuItem { objectName: "packContentGitHubWorldAction"; text: "Скачать по ссылке GitHub"; visible: view.kind===4; height: visible ? implicitHeight : 0; enabled: visible && !view.fixture && !view.importing && !view.locked; onTriggered: worldGitHub.open() }
        }
        FileDialog {
            id: worldZip
            title: view.kind===4 ? "Выбрать ZIP-архив мира" : "Выбрать ZIP-архив"
            nameFilters: ["Архив ZIP (*.zip)"]
            onAccepted: view.attachChosen(selectedFile,false)
        }
        FolderDialog {
            id: worldFolder
            title: view.kind===4 ? "Выбрать папку мира с файлом level.dat" : "Выбрать папку для импорта"
            onAccepted: view.attachChosen(selectedFolder,true)
        }
    }
    RowLayout {
        visible: !!view.transfer.active
        Layout.fillWidth: true
        ColumnLayout {
            Layout.fillWidth: true
            Note {
                text: view.transfer.cancelling ? "Отменяю импорт…" : view.transfer.finishing ? "Завершаю импорт…" :
                    view.transfer.verifying ? "Проверяю ZIP…" : (view.transfer.downloading ? "Скачиваю ZIP · " : "Копирую в сборку · ")+(view.transfer.copiedLabel || "")
            }
            ProgressBar {
                Layout.fillWidth: true
                Accessible.name: "Копирование содержимого сборки"
                indeterminate: !(view.transfer.total>0) && !view.transfer.cancelling
                value: view.transfer.fraction || 0
            }
        }
        Action {
            objectName: "packCancelContentImport"
            text: "Отменить импорт"
            enabled: !!view.transfer.active && !view.transfer.cancelling && !view.transfer.finishing
            onClicked: view.cancelTransfer()
        }
    }
    Plate {
        GridLayout {
            id: listHeader
            Layout.fillWidth: true
            columns: view.width>=545 ? 2 : 1
            columnSpacing: 8; rowSpacing: 6
            Note {
                text: view.kind===1 ? "Всего: "+view.total+" · Включено: "+view.enabledCount :
                    (view.kind===4 ? "Сохранённые миры · " : "Установлено · ")+view.total
            }
            Toolbar { id: packToolbar; Layout.alignment: Qt.AlignRight; Layout.preferredWidth: idealWidth; Layout.maximumWidth: Math.max(0, view.width - 26) }
        }
        Action {
            id: jarDrop
            objectName: "packContentDropJar"
            visible: !view.fixture && view.kind===1
            enabled: view.canDropMods
            Layout.fillWidth: true
            implicitHeight: 34
            text: "Перетащи JAR-файлы сюда или выбери их"
            Accessible.description: "Добавляет локальные моды в текущую сборку. Существующие файлы не заменяются."
            background: Rectangle {
                radius: 8
                color: dropJar.containsDrag ? view.theme[13] : view.theme[11]
                border.color: dropJar.containsDrag || jarDrop.activeFocus ? view.theme[16] : view.theme[7]
                Behavior on color { enabled: jarDrop.animateControl; ColorAnimation { duration: 160 } }
            }
            onClicked: packToolbar.chooseLocalFiles()
            DropArea {
                id: dropJar
                anchors.fill: parent
                enabled: jarDrop.enabled
                onEntered: drag => {
                    drag.accepted = drag.hasUrls && (drag.supportedActions & Qt.CopyAction) && view.canAcceptModDrop(drag.urls)
                }
                onDropped: drop => {
                    if (drop.hasUrls && (drop.supportedActions & Qt.CopyAction) &&
                        view.canAcceptModDrop(drop.urls) && view.beginModDrop(drop.urls))
                        drop.accept(Qt.CopyAction)
                }
            }
        }
        GridLayout {
            Layout.fillWidth: true
            columns: view.compactList && width >= 390 ? 2 : 1
            columnSpacing: 7; rowSpacing: 6
        TextField {
            objectName: "packContentSearch"
            visible: view.kind!==4 || view.total>0
            Layout.fillWidth: true; implicitHeight: 34
            placeholderText: view.kind===1 ? "Найти мод" : "Найти по названию"
            color: view.theme[14]; placeholderTextColor: view.theme[15]; text: view.query
            onTextEdited: view.queryEdited(text)
            background: Rectangle { radius: 8; color: view.theme[11]; border.color: parent.activeFocus? view.theme[16]:view.theme[5] }
        }
        WpfSettingsChoice { theme: view.theme;
            id: sorter
            Layout.fillWidth: parent.columns === 1; implicitHeight: 32
            Layout.preferredWidth: parent.columns === 2 ? 170 : -1
            objectName: "packContentSort"
            visible: view.kind!==4 || view.total>0
            Accessible.name: "Сортировка"
            model: view.kind===1 ? ["По названию","Сначала новые","Сначала включённые","Сначала выключенные"] : ["По названию","Сначала новые"]
            currentIndex: view.sortMode
            onActivated: index => view.sortMode=index
            palette.text: view.theme[14]; palette.buttonText: view.theme[14]; palette.window: view.theme[3]; palette.base: view.theme[3]
            background: Rectangle { radius: 8; color: view.theme[11]; border.color: view.theme[5] }
        }
        }
        Note {
            objectName:"packContentEmpty"
            visible: !view.visibleRows.length
            text: view.total ? "Ничего не найдено." : Data.empty[view.kind]
        }
        ListView {
            objectName: "packContentItems"
            visible: count>0
            Layout.fillWidth: true
            Layout.preferredHeight: view.compactList ? Math.min(count*36,Math.max(108,view.panelHeight-192)) :
                Math.min(view.kind===1 ? 261 : 216, count*52)
            pressDelay: 0
            flickDeceleration: 3600
            boundsBehavior: Flickable.StopAtBounds
            clip: true; spacing: view.compactList ? 2 : 4; model: view.visibleRows
            ScrollBar.vertical: ScrollBar {}
            delegate: Action {
                id: tile
                required property var modelData
                width: Math.max(0,ListView.view.width-(view.compactList ? 9 : 0))
                height: view.compactList ? 34 : 48; flatRail: true
                topPadding: view.compactList ? 1 : 5
                bottomPadding: topPadding
                text: Data.displayName(modelData); selected: modelData.id===view.selectedKey
                WitherHint { visible: parent.hovered && !!parent.text; text: parent.text }
                onClicked: view.selectedKey=modelData.id
                contentItem: RowLayout {
                    spacing: 9
                    Rectangle {
                        Layout.preferredWidth: 24; Layout.preferredHeight: 24; radius: 6; color: view.theme[13]
                        Image {
                            id: contentThumb
                            objectName: "packContentThumbnail"
                            anchors.fill: parent; anchors.margins: 1
                            source: tile.modelData.thumbnail || ""
                            visible: status===Image.Ready; fillMode: Image.PreserveAspectFit
                            cache: false
                        }
                        LibraryGlyph {
                            anchors.centerIn: parent
                            visible: !contentThumb.visible
                            name: view.kind===4 ? "World" : view.kind===1 ? "Cube" : "Layers"
                            ink: view.theme[16]
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 2
                        Head { text: tile.text; Layout.fillWidth: true; maximumLineCount: 1; elide: Text.ElideRight }
                        Note {
                            objectName: "packContentRowMetadata"
                            text: Data.displayMetadata(tile.modelData)
                            font.pixelSize: view.compactList ? 10 : 11; maximumLineCount: 1; elide: Text.ElideRight
                        }
                    }
                    Action {
                        visible: view.kind===1; enabled: !view.locked && !view.importing
                        Layout.preferredWidth: 32; implicitHeight: 31
                        Accessible.name: (tile.modelData.enabled ? "Отключить мод: " : "Включить мод: ") + tile.text
                        WitherHint { visible: parent.hovered; text: parent.Accessible.name }
                        contentItem: Label {
                            text: tile.modelData.enabled ? "✓" : "×"; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                            color: tile.modelData.enabled ? view.theme[16] : view.theme[18]; font.bold: true; font.pixelSize: 17
                        }
                        onClicked: view.toggle(tile.modelData.id)
                    }
                }
            }
        }
        Note {
            text: view.selected ? (view.selected.file+" · "+(view.kind===1 ? (view.selected.enabled?"Включён":"Отключён")+" · " : "")+view.selected.size)
                                : (view.kind===1 ? "Выбери мод, чтобы увидеть его состояние." : "")
            visible: !!text
        }
        Flow {
            Layout.fillWidth: true; spacing: 6
            Action { objectName: "packContentRefreshMods"; visible: view.kind===1; text: "↻"; enabled: !view.importing; Accessible.name: "Обновить список модов"; onClicked: view.refreshList() }
            Action {
                visible: view.kind===4 || (!view.fixture && (view.archived.length || view.listingArchive))
                text: view.kind===4 ? "Архив удалённых миров" : "Архив удалённых"
                onClicked: view.listingArchive=!view.listingArchive
            }
            Action {
                objectName: "packContentOpenWorldFolder"
                visible: view.kind===4 && !view.fixture && !!view.selected
                text: "Папка мира"
                enabled: !view.importing
                onClicked: {
                    if(!view.libraryModel.openPackWorldFolder(view.packId,view.selectedKey))
                        view.notice=view.libraryModel.jobNotice
                }
            }
            Action {
                objectName: "packContentRemove"
                visible: view.fixture || !!view.selected
                text: !view.fixture && view.kind===4 ? "Перенести в архив" : "Удалить выбранное"; enabled: !!view.selected && !view.locked && !view.importing
                onClicked: view.askRemove(view.selectedKey)
            }
        }
        ColumnLayout {
            visible: view.listingArchive && (view.kind===4 || !view.fixture)
            Layout.fillWidth: true; spacing: 8
            RowLayout {
                Layout.fillWidth: true
                Head { Layout.fillWidth: true; text: "В архиве · " + view.archived.length }
                Action {
                    objectName: "packContentOpenArchiveFolder"
                    visible: !view.fixture
                    text: "Открыть папку архива"
                    enabled: !view.importing
                    onClicked: {
                        if(!view.libraryModel.openPackContentArchive(view.packId,view.kind))
                            view.notice=view.libraryModel.jobNotice
                    }
                }
            }
            TextField {
                objectName: "packContentArchiveSearch"
                visible: view.archived.length>0
                Layout.fillWidth: true; implicitHeight: 34
                placeholderText: "Найти в архиве"
                color: view.theme[14]; placeholderTextColor: view.theme[15]
                text: view.archiveQuery
                onTextEdited: view.archiveQuery=text
                background: Rectangle { radius: 8; color: view.theme[11]; border.color: parent.activeFocus ? view.theme[16] : view.theme[5] }
            }
            Note {
                visible: !view.archivedFiltered.length
                text: view.archived.length ? "Ничего не найдено."
                    : view.fixture ? "Тестовый архив пуст." : "Архив пуст."
            }
            ListView {
                objectName: "packContentArchivedRows"
                visible: count>0
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(196,count*49)
                clip: true; spacing: 4
                model: parent.visible ? view.archivedFiltered : []
                ScrollBar.vertical: ScrollBar {}
                delegate: RowLayout {
                    required property var modelData
                    width: ListView.view.width; height: 45
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 3
                        Head { Layout.fillWidth: true; text: modelData.name; textFormat: Text.PlainText
                            maximumLineCount: 1; elide: Text.ElideRight }
                        Note {
                            visible: !!modelData.modified
                            text: modelData.modified ? "Изменён " + Qt.formatDateTime(new Date(modelData.modified), "dd.MM.yyyy HH:mm") : ""
                            font.pixelSize: 11
                        }
                    }
                    Action { text: "Вернуть"; enabled: !view.locked && !view.importing; onClicked: view.restoreItem(modelData.id) }
                }
            }
        }
    }
    Note { visible: !view.fixture && !view.locked && view.kind===1; text: "Добавляй JAR только из источников, которым доверяешь." }
    Note { visible: view.locked; text: "Игра запущена. Изменения содержимого недоступны, список можно просматривать." }
    Note { visible: !!view.notice; text: view.notice }
    PackContentCatalogue {
        id: catalogue; theme: view.theme; game: view.game; loader: view.loader; locked: view.locked; rows: view.draft
        onInstallChosen: (project,version)=>view.appendProject(project,version)
    }
    Dialog {
        id: modAuditDialog
        objectName: "packContentModAudit"
        parent: Overlay.overlay
        modal: true; focus: true
        closePolicy: view.modAuditBusy ? Popup.NoAutoClose : Popup.CloseOnEscape
        title: view.canAuditDependencies ? "Проверка модов " + view.loader : "Проверка дубликатов модов"
        anchors.centerIn: parent
        width: Math.min(570,parent ? parent.width-28 : 570)
        height: Math.min(495,parent ? parent.height-24 : 495)
        padding: 16
        background: Rectangle { radius: 15; color: view.theme[10]; border.color: view.theme[6] }
        header: Item {
            implicitHeight: 55
            Head { anchors.left: parent.left; anchors.leftMargin: 16; anchors.verticalCenter: parent.verticalCenter
                text: modAuditDialog.title; font.pixelSize: 18 }
        }
        onClosed: {
            if(modReportDialog.visible) modReportDialog.close()
            if(view.modAuditBusy) view.libraryModel.cancelPackModAudit(view.modAuditPack)
        }
        footer: Item {
            implicitHeight: 52
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16; anchors.bottomMargin: 8
                spacing: 8
                Action {
                    objectName: "packContentModAuditRetry"
                    text: view.modAuditBusy ? "Отменить" : "Проверить снова"
                    onClicked: view.modAuditBusy ? view.libraryModel.cancelPackModAudit(view.modAuditPack) : view.startModAudit()
                }
                Action {
                    objectName: "packContentModAuditReportButton"
                    text: "Отчёт…"; visible: view.modAuditResult.checked !== undefined && !view.modAuditBusy
                    onClicked: view.openModReport()
                }
                Item { Layout.fillWidth: true }
                Action { text: "Закрыть"; enabled: !view.modAuditBusy; onClicked: modAuditDialog.close() }
            }
        }
        contentItem: ScrollView {
            id: modAuditScroll
            ScrollBar.vertical.policy: ScrollBar.AsNeeded
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                width: modAuditScroll.availableWidth
                spacing: 9
                Note { text: view.canAuditDependencies
                    ? "Проверяются дубликаты и обязательные зависимости среди включённых JAR. Файлы не меняются."
                    : "Проверяются идентификаторы включённых JAR. Вложенные моды и зависимости не проверяются. Файлы не меняются." }
                Note { visible: view.modAuditBusy; text: "Читаю описания модов…" }
                Note { visible: !!view.modAuditResult.notice; text: view.modAuditResult.notice || "" }
                Note { objectName: "packContentAuditNavigationNotice"; visible: !!view.modAuditNavigationNotice; text: view.modAuditNavigationNotice }
                Note {
                    visible: view.modAuditResult.checked !== undefined
                    text: "Проверено JAR: " + view.modAuditResult.checked + " · Отключено: " + view.modAuditResult.disabled +
                        " · Не распознано: " + view.modAuditResult.unknown
                }
                Note { visible: !!view.modAuditResult.limited; text: "Достигнут лимит проверки. Результат неполный." }
                Head {
                    visible: view.modAuditResult.groups !== undefined
                    text: view.modAuditResult.groups ? "Повторяющиеся ID: " + view.modAuditResult.groups : "В прочитанных описаниях дубликатов нет"
                }
                Repeater {
                    model: view.modAuditResult.duplicates || []
                    delegate: ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Head { text: modelData.id + " · " + modelData.count; textFormat: Text.PlainText }
                        Note { text: Array.from(modelData.files).join("\n"); textFormat: Text.PlainText; wrapMode: Text.Wrap }
                    }
                }
                Note {
                    visible: !!view.modAuditResult.checkDependencies
                    text: view.modAuditResult.nested
                        ? "Есть вложенные JAR. Они не проверяются и могут содержать нужный мод. Версии не сверяются."
                        : "Читаются только поддерживаемые описания в верхнеуровневых JAR. Версии и вложенные JAR не сверяются."
                }
                Note {
                    visible: !!view.modAuditResult.skippedRequirements
                    text: "Не проверены сложные или некорректные требования: " + view.modAuditResult.skippedRequirements
                }
                Note { visible: !!view.modAuditResult.dependencyLimited; text: "Список зависимостей неполный: достигнут лимит метаданных." }
                Head {
                    objectName: "packContentDependencySummary"
                    visible: !!view.modAuditResult.checkDependencies
                    text: !view.modAuditResult.clientDescriptors ? "Нет подходящих описаний для проверки зависимостей"
                        : view.modAuditResult.missingCount ? "Не найдены среди проверенных JAR: " + view.modAuditResult.missingCount
                        : "Среди прочитанных требований нет ненайденных ID"
                }
                Note { visible: !!view.modAuditResult.disabledMatches; text: "Из них найдены в отключённых JAR: " + view.modAuditResult.disabledMatches }
                Note { visible: !!view.modAuditResult.disabledLimited; text: "Проверены не все отключённые файлы." }
                Repeater {
                    model: view.modAuditResult.missingDependencies || []
                    delegate: ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Head { text: modelData.id; textFormat: Text.PlainText }
                        Note {
                            text: "Требуется файлам (" + modelData.count + "): " + Array.from(modelData.files).join(", ")
                            textFormat: Text.PlainText; wrapMode: Text.Wrap
                        }
                        Note {
                            visible: modelData.disabledCount > 0
                            text: "Найдено в отключённых JAR (" + modelData.disabledCount + "): " + Array.from(modelData.disabledFiles).join(", ")
                            textFormat: Text.PlainText; wrapMode: Text.Wrap
                        }
                        Action {
                            objectName: "packContentFindDisabledDependency"
                            visible: modelData.disabledCount === 1
                            text: "Найти отключённый файл"
                            onClicked: view.showDisabledDependency(String(modelData.disabledFiles[0]))
                        }
                    }
                }
                Note { visible: view.modAuditResult.missingCount > 50; text: "Показаны первые 50 ID." }
                Note {
                    visible: !!view.modAuditResult.unknown
                    text: "Не найдено подходящее описание: " + Array.from(view.modAuditResult.unknownFiles || []).join(", ")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    Dialog {
        id: modReportDialog
        objectName: "packContentModReport"
        parent: Overlay.overlay
        modal: true; focus:true
        closePolicy: Popup.CloseOnEscape
        title: "Отчёт о проверке модов"
        anchors.centerIn: parent
        width: Math.min(650,parent ? parent.width-28 : 650)
        height: Math.min(560,parent ? parent.height-24 : 560)
        padding: 16
        background: Rectangle { radius: 15; color: view.theme[10]; border.color: view.theme[6] }
        header: Item {
            implicitHeight: 55
            Head { anchors.left: parent.left; anchors.leftMargin: 16; anchors.verticalCenter: parent.verticalCenter
                text: modReportDialog.title; font.pixelSize: 18 }
        }
        footer: Item {
            implicitHeight: 52
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16; anchors.bottomMargin: 8
                spacing: 8
                Action {
                    objectName: "packContentModReportCopy"
                    text: "Скопировать"; enabled: !!view.modReportText
                    onClicked: view.modReportNotice=view.libraryModel.copyPackModAuditReport(view.modAuditPack,reportIncludeFiles.checked)
                        ? "Отчёт скопирован." : view.libraryModel.jobNotice
                }
                Action {
                    text: "Сохранить .txt…"; enabled: !!view.modReportText
                    onClicked: {
                        reportFile.snapshot=view.modReportText
                        reportFile.open()
                    }
                }
                Item { Layout.fillWidth: true }
                Action { text: "Назад"; onClicked: modReportDialog.close() }
            }
        }
        contentItem: ColumnLayout {
            spacing: 8
            Note { text: "Имена файлов скрыты по умолчанию. ID модов, числа и загрузчик остаются в отчёте." }
            CheckBox {
                id: reportIncludeFiles
                objectName: "packContentModReportIncludeFiles"
                text: "Добавить имена файлов"
                palette.windowText: view.theme[14]
                indicator: Rectangle {
                    implicitWidth: 19; implicitHeight: 19
                    x: reportIncludeFiles.leftPadding
                    y: (reportIncludeFiles.height-height)/2
                    radius: 5
                    color: reportIncludeFiles.checked ? view.theme[7] : view.theme[11]
                    border.color: reportIncludeFiles.activeFocus || reportIncludeFiles.hovered
                        ? view.theme[16] : view.theme[6]
                    Label {
                        anchors.centerIn: parent
                        text: "✓"; visible: reportIncludeFiles.checked
                        color: view.theme[14]; font.pixelSize: 13; font.bold: true
                    }
                }
                onToggled: view.loadModReport()
            }
            Note {
                visible: reportIncludeFiles.checked
                text: "Проверь имена перед отправкой: они могут содержать твой ник или другие личные данные."
            }
            Note { visible: !!view.modReportNotice; text: view.modReportNotice }
            ScrollView {
                Layout.fillWidth: true; Layout.fillHeight: true; clip: true
                ScrollBar.vertical.policy: ScrollBar.AsNeeded
                TextArea {
                    objectName: "packContentModReportText"
                    text: view.modReportText; textFormat: TextEdit.PlainText
                    readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere
                    color: view.theme[14]; selectionColor: view.theme[7]
                    background: Rectangle { radius: 8; color: view.theme[11] }
                }
            }
        }
        onClosed: {
            if(reportFile.visible) reportFile.close()
            reportFile.snapshot=""
            view.modReportText=""
            view.modReportNotice=""
        }
        FileDialog {
            id: reportFile
            property string snapshot: ""
            title: "Сохранить отчёт о модах"
            fileMode: FileDialog.SaveFile
            defaultSuffix: "txt"
            nameFilters: ["Текстовый отчёт (*.txt)"]
            onAccepted: {
                if(modReportDialog.visible && snapshot===view.modReportText) view.saveModReport(selectedFile)
                snapshot=""
            }
            onRejected: snapshot=""
        }
    }

    component ModrinthDetails: ColumnLayout {
                id: projectBody
                required property var cardState
                required property real availableHeight
                readonly property var versionChoice: versionSelect.currentIndex>=0 && versionSelect.currentIndex<cardState.choices.length ? cardState.choices[versionSelect.currentIndex] : null
                function focusVersion() { if(cardState.choices.length) versionSelect.forceActiveFocus() }
                function resetVersion(moveFocus) {
                    versionSelect.currentIndex=cardState.choices.length ? 0 : -1
                    if(moveFocus) focusVersion()
                }
                Layout.fillWidth: true
                Head { objectName: "packContentModrinthDetailsTitle"; text: projectBody.cardState.details.title || ""; textFormat: Text.PlainText
                    font.pixelSize: 23; Layout.fillWidth: true; maximumLineCount: 2; elide: Text.ElideRight }
                Note { text: projectBody.cardState.details.summary || ""; textFormat: Text.PlainText
                    visible: text.length>0; maximumLineCount: 2; elide: Text.ElideRight }
                Rectangle {
                    visible: projectBody.cardState.captions.length>0
                    Layout.fillWidth: true
                    implicitHeight: projectBody.availableHeight
                    radius: 8; color: view.theme[17]; border.color: view.theme[6]
                    Image {
                        anchors.fill: parent; anchors.margins: 6
                        source: projectBody.cardState.photoSource
                        fillMode: Image.PreserveAspectFit; cache: false
                        Accessible.name: "Скриншот проекта"
                    }
                    Note {
                        anchors.centerIn: parent; visible: !projectBody.cardState.photoSource
                        text: projectBody.cardState.photoPending ? "Загружаем изображение…" : "Изображение недоступно."
                    }
                }
                Flow {
                    Layout.fillWidth: true; spacing: 6
                    Action {
                        objectName: "packContentModrinthPreviousImage"; text: "‹"; implicitWidth: 35
                        visible: projectBody.cardState.captions.length>0; enabled: projectBody.cardState.photoIndex>0
                        Accessible.name: "Предыдущий скриншот"
                        onClicked: projectBody.cardState.showPhoto(projectBody.cardState.photoIndex-1)
                    }
                    Action {
                        objectName: "packContentModrinthNextImage"; text: "›"; implicitWidth: 35
                        visible: projectBody.cardState.captions.length>0; enabled: projectBody.cardState.photoIndex+1<projectBody.cardState.captions.length
                        Accessible.name: "Следующий скриншот"
                        onClicked: projectBody.cardState.showPhoto(projectBody.cardState.photoIndex+1)
                    }
                    Note {
                        objectName: "packContentModrinthImageCaption"
                        visible: projectBody.cardState.photoIndex>=0 && projectBody.cardState.photoIndex<projectBody.cardState.captions.length
                        width: Math.min(165,implicitWidth); height: 34; elide: Text.ElideRight
                        wrapMode: Text.NoWrap; verticalAlignment: Text.AlignVCenter; textFormat: Text.PlainText
                        text: visible ? (projectBody.cardState.photoIndex+1) + " / " + projectBody.cardState.captions.length +
                              (projectBody.cardState.captions[projectBody.cardState.photoIndex] ? " · " + projectBody.cardState.captions[projectBody.cardState.photoIndex] : "") : ""
                    }
                    Action {
                        objectName: "packContentModrinthEnlargeImage"
                        text: "Увеличить"; visible: projectBody.cardState.captions.length>0; enabled: !!projectBody.cardState.photoSource
                        onClicked: photoEnlarged.showPhoto(projectBody.cardState.photoSource)
                    }
                Action {
                    objectName: "packContentModrinthWebsite"
                    text: "Открыть на Modrinth"
                    enabled: /^[A-Za-z0-9]{8}$/.test(projectBody.cardState.details.project || "")
                    onClicked: {
                        if(!enabled || !projectBody.cardState.currentScope()) return
                        const kind = projectBody.cardState.kindSnapshot===1 ? "mod" : projectBody.cardState.kindSnapshot===3 ? "shader" : "resourcepack"
                        if(!Qt.openUrlExternally("https://modrinth.com/" + kind + "/" + projectBody.cardState.details.project))
                            projectBody.cardState.websiteError("Не удалось открыть браузер.")
                    }
                }
                }
                Head { text: "Версия для установки"; font.pixelSize: 13 }
                WpfSettingsChoice { theme: view.theme;
                    id: versionSelect; objectName: "packContentModrinthVersions"
                    Layout.fillWidth: true; implicitHeight: 35
                    enabled: projectBody.cardState.choices.length>0; textRole: "label"; model: projectBody.cardState.choices
                    Accessible.name: "Версия для установки"
                    palette.text: view.theme[14]; palette.buttonText: view.theme[14]; palette.window: view.theme[3]; palette.base: view.theme[3]
                    contentItem: Label { text: versionSelect.displayText; color: view.theme[14]; textFormat: Text.PlainText
                        verticalAlignment: Text.AlignVCenter; leftPadding: 8; rightPadding: 24; elide: Text.ElideRight }
                    indicator: Item {
                        x: versionSelect.width-24; width: 20; height: versionSelect.height
                        Label { anchors.centerIn: parent; text: "⌄"; font.pixelSize: 16; color: view.theme[14] }
                    }
                    background: Rectangle { radius: 8; color: view.theme[17]
                        border.color: versionSelect.activeFocus ? view.theme[16] : view.theme[6] }
                }
                RowLayout {
                    visible: !!projectBody.versionChoice; Layout.fillWidth: true
                    Note { text: "Minecraft\n" + view.game }
                    Note { text: "Загрузчик\n" + (projectBody.versionChoice ? (projectBody.versionChoice.loaders || "Не указан") : ""); textFormat: Text.PlainText }
                    Note { text: "Канал\n" + (projectBody.versionChoice ? projectBody.versionChoice.channel : "") }
                }
                Note { objectName: "packContentModrinthSelectedFile"; visible: !!projectBody.versionChoice; textFormat: Text.PlainText
                    text: projectBody.versionChoice ? "Файл\n" + projectBody.versionChoice.file + "  ·  " + projectBody.versionChoice.size : "" }
                Note { visible: !projectBody.cardState.choices.length; text: "Нет подходящей версии для скачивания." }
                Note { visible: !!projectBody.cardState.details.more; text: "Показаны первые 100 подходящих версий. Для другой версии вставь прямую ссылку." }
    }

    Dialog {
        id: modrinthSearch
        objectName: "packContentModrinthSearch"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true; focus: true; closePolicy: Popup.CloseOnEscape
        width: Math.min(1160,parent ? parent.width-28 : 1160)
        height: Math.min(720,parent ? parent.height-24 : 720)
        padding: 18
        property string packSnapshot: ""
        property string gameSnapshot: ""
        property string loaderSnapshot: ""
        property int kindSnapshot: 0
        readonly property bool forMods: kindSnapshot===1
        property bool cacheMode: false
        property string requestedVersion: ""
        property var reviewedVersion: null
        property var reviewRows: []
        property var reviewIssues: []
        property string reviewError: ""
        property bool reviewPending: false
        property bool reviewCanInstall: false
        property bool reviewVerified: false
        property bool pending: false
        property bool hasNext: false
        property bool searched: false
        property int page: 0
        property int requestedPage: 0
        property int failedPage: -1
        property bool manualMore: false
        property bool queryOutdated: false
        readonly property bool initialPending: pending && requestedPage===0
        property string errorNotice: ""
        property var results: []
        readonly property var choice: resultsList.currentIndex>=0 && resultsList.currentIndex<results.length ? results[resultsList.currentIndex] : null
        property string projectKey: ""
        property bool projectPending: false
        property string projectError: ""
        property var details: ({})
        property var choices: []
        readonly property var captions: details.captions || []
        property int photoIndex: -1
        property string photoSource: ""
        property bool photoPending: false
        onChoiceChanged: if(currentScope()) chooseProject(false)
        function clearProject() {
            if(modReview.visible) modReview.close()
            reviewedVersion=null
            if(projectKey && packSnapshot) view.libraryModel.clearModrinthPreview(packSnapshot,kindSnapshot)
            if(photoEnlarged.visible) photoEnlarged.close()
            projectKey=""; requestedVersion=""; projectPending=false; projectError=""; details=({}); choices=[]
            photoIndex=-1; photoSource=""; photoPending=false
        }
        function chooseProject(retry) {
            if(!currentScope() || initialPending || queryOutdated) return
            const key=choice?.id || ""
            if(!/^[A-Za-z0-9]{8}$/.test(key)) { clearProject(); return }
            const version=cacheMode ? choice.pinnedVersion || "" : ""
            if(key===projectKey && version===requestedVersion && !retry) return
            clearProject()
            projectKey=key; requestedVersion=version; projectPending=true
            const type=forMods ? "mod" : kindSnapshot===2 ? "resourcepack" : "shader"
            const started=cacheMode ? view.libraryModel.beginCachedModPreview(packSnapshot,key,version,choice.digestHex || "") :
                view.libraryModel.beginModrinthPreview(packSnapshot,kindSnapshot,"https://modrinth.com/"+type+"/"+key)
            if(!started) {
                projectPending=false
                projectError=view.libraryModel.jobNotice
            }
        }
        function websiteError(message) { projectError=message }
        function projectResult(data) {
            if(!visible || queryOutdated || !projectPending || !projectKey || (data.project && data.project!==projectKey)) return
            projectPending=false; projectError=data.error || ""; details=data; choices=data.versions || []
            searchDetails.resetVersion(false)
            if(captions.length) showPhoto(0)
        }
        function showPhoto(index) {
            if(!visible || !projectKey || index<0 || index>=captions.length) return
            photoIndex=index; photoSource=""
            photoPending=view.libraryModel.loadModrinthImage(packSnapshot,kindSnapshot,index)
        }
        function photoResult(index, source) {
            if(!visible || !projectKey || index!==photoIndex) return
            photoPending=false; photoSource=source
        }
        function reviewVersion() {
            if(!visible || !forMods || queryOutdated || initialPending || projectPending || !searchDetails.versionChoice) return
            reviewedVersion=Object.assign({},searchDetails.versionChoice,{title: details.title || ""})
            modReview.open()
            startReview()
        }
        function startReview() {
            if(!modReview.visible || !reviewedVersion) return
            reviewRows=[]; reviewIssues=[]; reviewPending=true; reviewError=""; reviewCanInstall=false; reviewVerified=false
            if(currentScope() && !view.libraryModel.beginModrinthModReview(packSnapshot,reviewedVersion.id)) {
                reviewPending=false
                reviewError=view.libraryModel.jobNotice
            }
        }
        function reviewResult(version,data) {
            if(!modReview.visible || !reviewPending || !reviewedVersion || version!==reviewedVersion.id) return
            reviewPending=false; reviewError=data.error || ""; reviewRows=data.rows || []; reviewIssues=data.issues || []
            reviewCanInstall=!!data.canInstall; reviewVerified=!!data.verified
            const problems=data.problems || []
            if(!reviewError && problems.length) reviewError=problems.some(p => p.code==="unidentified") ?
                "Не удалось определить часть модов в сборке. Установка остановлена, чтобы избежать конфликта." :
                "Обнаружено несовпадение или конфликт зависимостей. Установка остановлена."
        }
        function installVersion() {
            if(forMods || !currentScope() || queryOutdated || initialPending || projectPending || !searchDetails.versionChoice) return
            if(!view.libraryModel.installModrinthPreview(packSnapshot,kindSnapshot,searchDetails.versionChoice.id)) {
                projectError=view.libraryModel.jobNotice
                return
            }
            view.notice="Скачиваю выбранную версию Modrinth…"
            close()
        }
        function showFor() {
            if(view.fixture || view.locked || view.importing || view.kind<1 || view.kind>3) return
            if(view.kind===1 && !/^(fabric|quilt|forge|neoforge)$/i.test(view.loader)) {
                view.notice="Для модов нужна сборка с Fabric, Forge, NeoForge или Quilt."
                return
            }
            packSnapshot=view.packId; kindSnapshot=view.kind; gameSnapshot=view.game; loaderSnapshot=view.loader
            open()
        }
        function currentScope() {
            return visible && !!packSnapshot && view.packId===packSnapshot && view.game===gameSnapshot &&
                view.kind===kindSnapshot && (!forMods || view.loader===loaderSnapshot) && !view.fixture && !view.locked && !view.importing
        }
        ListModel { id: catalogueRows }
        property var seenIds: Object.create(null)
        property var imageOrder: []
        function thumbnailResults(images) {
            if(!visible) return
            for(const project of Object.keys(images)) {
                if(seenIds[project]===undefined) continue
                const image=images[project] || ""
                if(!image.startsWith("data:image/png;base64,") || image.length>88000) continue
                const row=seenIds[project]
                if(!catalogueRows.get(row).projectArt) imageOrder.push(row)
                catalogueRows.setProperty(row,"projectArt",image)
                while(imageOrder.length>192) catalogueRows.setProperty(imageOrder.shift(),"projectArt","")
            }
        }
        function resetResults() {
            clearProject()
            results=[]; seenIds=Object.create(null); imageOrder=[]; catalogueRows.clear()
            resultsList.currentIndex=-1; resultsList.positionViewAtBeginning()
            requestedPage=0; page=0; failedPage=-1; manualMore=false
            searched=false; hasNext=false; errorNotice=""
        }
        function changeSource(local) {
            if(!currentScope() || cacheMode===local) return
            view.libraryModel.clearModrinthSearch(packSnapshot,kindSnapshot)
            cacheMode=local
            resetResults()
            pending=false
            request(0)
        }
        function request(target) {
            if(!currentScope() || target<0 || target>249 || (target>0 && (pending || target!==page+1))) return
            debounce.stop()
            if(target===0) queryOutdated=true
            requestedPage=target; pending=true; failedPage=-1; errorNotice=""
            const started=cacheMode ? view.libraryModel.searchCachedMods(packSnapshot,searchField.text,target) :
                view.libraryModel.searchModrinthContent(packSnapshot,kindSnapshot,searchField.text,target)
            if(!started)
                searchResult({error: view.libraryModel.jobNotice || "Каталог не ответил."})
        }
        function tryAppend() {
            if(!currentScope() || queryOutdated || !hasNext || pending || failedPage>=0 || manualMore || page>=249 ||
               resultsList.height<=0 || resultsList.contentHeight-(resultsList.contentY-resultsList.originY)-resultsList.height>105) return
            request(page+1)
        }
        function searchResult(data) {
            if(!visible || !pending || (data.page!==undefined && data.page!==requestedPage)) return
            pending=false; searched=true
            errorNotice=data.error || ""
            if(errorNotice) { failedPage=requestedPage; return }
            const target=requestedPage
            if(target===0) resetResults()
            queryOutdated=false; searched=true; failedPage=-1; page=target
            const existing=results.length
            const next=results.slice()
            const hits=data.rows || []
            for(let i=0;i<hits.length;i++) {
                const hit=hits[i]
                const rowKey=cacheMode ? hit.pinnedVersion || "" : hit.id
                if(!/^[A-Za-z0-9]{8}$/.test(hit.id) || !/^[A-Za-z0-9]{8}$/.test(rowKey) || seenIds[rowKey]!==undefined) continue
                seenIds[rowKey]=next.length
                next.push(hit)
                catalogueRows.append({projectTitle: hit.title || "", projectAuthor: hit.author || "", projectArt:""})
            }
            results=next
            hasNext=!!data.hasNext && page<249
            manualMore=hasNext && existing===results.length
            if(!existing && results.length) resultsList.currentIndex=0
            if(currentScope()) chooseProject(false)
            if(!manualMore) Qt.callLater(tryAppend)
        }
        Timer { id: debounce; interval: 300; onTriggered: modrinthSearch.request(0) }
        onOpened: {
            searchField.forceActiveFocus()
            if(packSnapshot) request(0)
        }
        onClosed: {
            debounce.stop()
            if(packSnapshot) view.libraryModel.clearModrinthSearch(packSnapshot,kindSnapshot)
            resetResults()
            packSnapshot=""; gameSnapshot=""; kindSnapshot=0; loaderSnapshot=""; cacheMode=false
            searchField.clear()
            pending=false; queryOutdated=false
        }
        Connections {
            target: view.libraryModel
            function onModrinthPreviewFinished(id,kind,result) {
                if(modrinthSearch.currentScope() && modrinthSearch.packSnapshot===id && modrinthSearch.kindSnapshot===kind)
                    modrinthSearch.projectResult(result)
            }
            function onModrinthImageFinished(id,kind,index,source) {
                if(modrinthSearch.currentScope() && modrinthSearch.packSnapshot===id && modrinthSearch.kindSnapshot===kind)
                    modrinthSearch.photoResult(index,source)
            }
            function onModrinthModReviewFinished(id,version,result) {
                if(modrinthSearch.currentScope() && modrinthSearch.packSnapshot===id && modrinthSearch.forMods)
                    modrinthSearch.reviewResult(version,result)
            }
            function onModrinthThumbnailsFinished(id,kind,images) {
                if(modrinthSearch.currentScope() && modrinthSearch.packSnapshot===id && modrinthSearch.kindSnapshot===kind)
                    modrinthSearch.thumbnailResults(images)
            }
            function onModrinthSearchFinished(id,kind,result) {
                if(modrinthSearch.currentScope() && modrinthSearch.packSnapshot===id && modrinthSearch.kindSnapshot===kind)
                    modrinthSearch.searchResult(result)
            }
        }
        background: Rectangle { radius: 16; color: view.theme[10]; border.color: view.theme[6] }
        header: Item {
            implicitHeight: 96
            Rectangle {
                x: 18; y: 15; width: 40; height: 40; radius: 10
                color: view.theme[17]; border.color: view.theme[6]
                LibraryGlyph { anchors.centerIn: parent; name: "ModrinthMark"; ink: view.theme[16] }
            }
            Action { anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 11; implicitWidth: 32; implicitHeight: 30
                text: "×"; Accessible.name: "Закрыть"; onClicked: modrinthSearch.close() }
            Note { x: 69; y: 27; text: "Modrinth"; font.pixelSize: 13; color: view.theme[16] }
            Head { anchors.left: parent.left; anchors.leftMargin: 18; y: 71; text: modrinthSearch.forMods ? "Скачать моды" : "Каталог Modrinth"; font.pixelSize: 21 }
        }
        contentItem: ColumnLayout {
            spacing: 9
            Note { text: (modrinthSearch.forMods ? view.packName : modrinthSearch.kindSnapshot===3 ? "Шейдеры" : "Ресурспаки") +
                "  ·  Minecraft " + (modrinthSearch.gameSnapshot || view.game) + "  ·  " +
                (modrinthSearch.forMods ? modrinthSearch.loaderSnapshot || view.loader : view.packName); textFormat: Text.PlainText }
            Rectangle {
                visible: modrinthSearch.forMods
                Layout.fillWidth: true; implicitHeight: 44
                radius: 11; color: view.theme[11]; border.color: view.theme[6]
                RowLayout {
                    anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter; anchors.leftMargin: 7
                    spacing: 7
                    Accessible.name: "Источник модов"
                    Action {
                    objectName: "packContentModSourceModrinth"
                    selected: !modrinthSearch.cacheMode; text: "Modrinth"; Accessible.name: text
                    contentItem: RowLayout {
                        spacing: 8
                        LibraryGlyph { name: "ModrinthMark"; ink: view.theme[16] }
                        Head { text: "Modrinth"; font.pixelSize: 13 }
                    }
                    onClicked: { modrinthSearch.changeSource(false); searchField.forceActiveFocus() }
                }
                Action {
                    objectName: "packContentModSourceLibrary"
                    text: "Из библиотеки"; selected: modrinthSearch.cacheMode
                    onClicked: modrinthSearch.changeSource(true)
                }
                Action {
                    objectName: "packContentModSourceCurseForge"
                    enabled: false; text: "CurseForge · Скоро"
                    Accessible.name: text
                    contentItem: RowLayout {
                        spacing: 8
                        LibraryGlyph { name: "CurseForgeMark"; ink: view.theme[15] }
                        Head { text: "CurseForge"; font.pixelSize: 13; color: view.theme[15] }
                        Note { text: "Скоро"; font.pixelSize: 11 }
                    }
                    }
                }
            }
            GridLayout {
                id: catalogueSplit
                readonly property bool stacked: width<680
                columns: stacked ? 1 : 2
                columnSpacing: 14; rowSpacing: 10
                Layout.fillWidth: true; Layout.fillHeight: true
                Rectangle {
                    objectName: "packContentModrinthSearchLeft"
                    Layout.fillWidth: catalogueSplit.stacked
                    Layout.preferredWidth: Math.min(338,catalogueSplit.width*0.34)
                    Layout.preferredHeight: catalogueSplit.stacked ? 4 : 0
                    Layout.fillHeight: true; radius: 12; color: view.theme[3]; border.color: view.theme[5]
                    ColumnLayout {
                        anchors.fill: parent; anchors.margins: 13; spacing: 8
                        TextField {
                            id: searchField; objectName: "packContentModrinthSearchInput"; Layout.fillWidth: true
                            implicitHeight: 35; maximumLength: 120; selectByMouse: true
                            placeholderText: modrinthSearch.cacheMode ? "Имя файла или версия" : modrinthSearch.forMods ? "Название мода или автор" : "Имя проекта"
                            Accessible.name: "Название проекта Modrinth"
                            color: view.theme[14]; placeholderTextColor: view.theme[15]
                            background: Rectangle { radius: 8; color: view.theme[17]; border.color: parent.activeFocus ? view.theme[16] : view.theme[6] }
                            onAccepted: modrinthSearch.request(0)
                            onTextEdited: {
                                if(!modrinthSearch.currentScope()) return
                                view.libraryModel.clearModrinthSearch(modrinthSearch.packSnapshot,modrinthSearch.kindSnapshot)
                                if(modrinthSearch.projectKey) view.libraryModel.clearModrinthPreview(modrinthSearch.packSnapshot,modrinthSearch.kindSnapshot)
                                modrinthSearch.queryOutdated=true; modrinthSearch.requestedPage=0
                                modrinthSearch.pending=true
                                debounce.restart()
                            }
                            Keys.onDownPressed: if(resultsList.count>0) resultsList.forceActiveFocus()
                        }
                        ListView {
                            id: resultsList; objectName: "packContentModrinthSearchResults"
                            // Keep earlier results visible and scrollable while the text settles.
                            // The old rows cannot activate a project for the new query.
                            Layout.fillWidth: true; Layout.fillHeight: true; clip: true; spacing: 4
                            model: catalogueRows; keyNavigationEnabled: !modrinthSearch.queryOutdated
                            onContentYChanged: Qt.callLater(modrinthSearch.tryAppend)
                            onHeightChanged: Qt.callLater(modrinthSearch.tryAppend)
                            Accessible.name: "Результаты Modrinth"
                            ScrollBar.vertical: ScrollBar {}
                            Keys.onReturnPressed: if(!modrinthSearch.queryOutdated && searchDetails.versionChoice) searchDetails.focusVersion()
                            delegate: Action {
                                id: entry
                                required property int index
                                required property string projectTitle
                                required property string projectAuthor
                                required property string projectArt
                                selected: ListView.isCurrentItem
                                flatRail: true
                                width: ListView.view.width; height: 62
                                leftPadding: 14; rightPadding: 8
                                text: projectTitle
                                Accessible.name: projectTitle + (projectAuthor ? ", " + projectAuthor : "")
                                contentItem: RowLayout {
                                    spacing: 6
                                    Rectangle {
                                        Layout.preferredWidth: 34; Layout.preferredHeight: 34
                                        radius: 7; color: view.theme[11]
                                        Label { anchors.centerIn: parent; visible: searchArtwork.status!==Image.Ready
                                            text: "◇"; font.pixelSize: 20; color: view.theme[16] }
                                        Image {
                                            id: searchArtwork
                                            objectName: "packContentModrinthThumbnail-" + entry.index
                                            anchors.centerIn: parent; width: 32; height: 32
                                            fillMode: Image.PreserveAspectFit; cache: false
                                            source: entry.projectArt
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true; spacing: 2
                                        Head { text: entry.projectTitle; textFormat: Text.PlainText; Layout.fillWidth: true
                                            font.pixelSize: 13; wrapMode: Text.NoWrap; elide: Text.ElideRight }
                                        Note { text: entry.projectAuthor || ""; textFormat: Text.PlainText
                                            font.pixelSize: 11; wrapMode: Text.NoWrap; elide: Text.ElideRight }
                                    }
                                }
                                onClicked: {
                                    if(modrinthSearch.queryOutdated) return
                                    resultsList.currentIndex=index; resultsList.forceActiveFocus()
                                }
                                onDoubleClicked: {
                                    if(modrinthSearch.queryOutdated) return
                                    resultsList.currentIndex=index
                                    if(searchDetails.versionChoice) searchDetails.focusVersion()
                                }
                            }
                        }
                        Note {
                            objectName: "packContentModrinthSearchStatus"
                            Layout.fillWidth: true
                            text: modrinthSearch.pending ? (modrinthSearch.initialPending ? (searchField.text.trim() ? "Ищем проекты…" : "Загружаем каталог…") : "Загружаем ещё…") :
                                modrinthSearch.errorNotice || (modrinthSearch.searched ?
                                (modrinthSearch.results.length || modrinthSearch.hasNext ?
                                    "Показано: " + modrinthSearch.results.length :
                                    (modrinthSearch.cacheMode ? "В библиотеке нет подходящих сохранённых модов." : modrinthSearch.forMods ? "Моды для этой версии Minecraft и загрузчика не найдены." :
                                        "Ничего не найдено для этой версии Minecraft.")) : "")
                            visible: !!text
                        }
                        Action { objectName: "packContentModrinthSearchNext"; text: "Загрузить ещё"
                            visible: modrinthSearch.manualMore && modrinthSearch.hasNext && modrinthSearch.failedPage<0
                            enabled: visible && !modrinthSearch.pending
                            onClicked: modrinthSearch.request(modrinthSearch.page+1) }
                        Action { objectName: "packContentModrinthSearchRetry"; visible: modrinthSearch.failedPage>=0
                            text: "Повторить"; onClicked: modrinthSearch.request(modrinthSearch.failedPage) }
                    }
                }
                Rectangle {
                    objectName: "packContentModrinthSearchRight"
                    Layout.fillWidth: true; Layout.fillHeight: true; radius: 12
                    Layout.preferredHeight: catalogueSplit.stacked ? 5 : 0
                    color: view.theme[3]; border.color: view.theme[5]
                    ScrollView {
                        id: detailScroll
                        enabled: !modrinthSearch.queryOutdated
                        anchors.fill: parent; anchors.margins: 13; clip: true
                        contentWidth: availableWidth
                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                        ColumnLayout {
                            width: detailScroll.availableWidth; spacing: 8
                            Head { objectName: "packContentModrinthSearchTitle"; Layout.fillWidth: true
                                visible: !modrinthSearch.details.title
                                text: modrinthSearch.choice ? modrinthSearch.choice.title : "Выбери проект"
                                textFormat: Text.PlainText; font.pixelSize: 23; maximumLineCount: 2; elide: Text.ElideRight }
                            Note { visible: modrinthSearch.projectPending; text: "Загружаю страницу проекта…" }
                            Note { objectName: "packContentModrinthSearchProjectError"
                                visible: !!modrinthSearch.projectError; text: modrinthSearch.projectError }
                            Action { visible: !!modrinthSearch.projectError && !modrinthSearch.details.title
                                text: "Повторить"; onClicked: modrinthSearch.chooseProject(true) }
                            ModrinthDetails {
                                id: searchDetails
                                visible: !modrinthSearch.projectPending && !!modrinthSearch.details.title
                                cardState: modrinthSearch
                                availableHeight: Math.max(130,Math.min(390, detailScroll.availableHeight-270))
                            }
                        }
                    }
                }
            }
        }
        footer: Item {
            implicitHeight: 58
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 18; anchors.rightMargin: 18; anchors.bottomMargin: 10
                Item { Layout.fillWidth: true }
                Action { text: "Закрыть"; onClicked: modrinthSearch.close() }
                Action {
                    objectName: "packContentModrinthSearchProject"
                    text: modrinthSearch.forMods ? "Проверить версию" : "Установить версию"; highlightedAction: true
                    enabled: !modrinthSearch.queryOutdated && !modrinthSearch.initialPending && !modrinthSearch.projectPending && !!searchDetails.versionChoice
                    onClicked: modrinthSearch.forMods ? modrinthSearch.reviewVersion() : modrinthSearch.installVersion()
                }
            }
        }
    }

    Dialog {
        id: modReview
        objectName: "packContentModrinthModReview"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true; focus: true; closePolicy: Popup.CloseOnEscape
        width: Math.min(580,parent ? parent.width-28 : 580)
        height: Math.min(575,parent ? parent.height-24 : 575)
        padding: 18
        background: Rectangle { radius: 16; color: view.theme[10]; border.color: view.theme[6] }
        header: Item {
            implicitHeight: 59
            LibraryGlyph { x: 19; anchors.verticalCenter: parent.verticalCenter; name: "Cube"; ink: view.theme[16] }
            Head { anchors.left: parent.left; anchors.leftMargin: 46; anchors.verticalCenter: parent.verticalCenter
                text: "Установка мода"; font.pixelSize: 21 }
        }
        function kindText(kind) {
            return kind==="required" ? "Обязательная зависимость" : kind==="optional" ? "Необязательная зависимость" :
                kind==="incompatible" ? "Заявленная несовместимость" : "Выбранный мод"
        }
        function stateText(state) {
            switch(state) {
            case "present": return "Уже установлено"
            case "disabled": return "Файл отключён"
            case "duplicate": return "Несколько включённых копий"
            case "conflict": return "Имя файла уже занято"
            case "incompatible": return "Несовместимый мод установлен"
            case "not-found": return "Проверенные варианты не найдены в сборке"
            default: return "Не удалось подтвердить"
            }
        }
        contentItem: ColumnLayout {
            spacing: 9
            Head { text: modrinthSearch.reviewedVersion?.title || ""; textFormat: Text.PlainText; Layout.fillWidth: true }
            Note { objectName: "packContentModrinthModReviewFile"; textFormat: Text.PlainText
                text: (modrinthSearch.reviewedVersion?.file || "") + "  ·  " + (modrinthSearch.reviewedVersion?.size || "") }
            Note { objectName: "packContentModrinthModReviewDependencies"
                text: "Заявлено в Modrinth: обязательных зависимостей " + (modrinthSearch.reviewedVersion?.required || 0) +
                    ", необязательных " + (modrinthSearch.reviewedVersion?.optional || 0) +
                    ", несовместимых модов " + (modrinthSearch.reviewedVersion?.incompatible || 0) + "." }
            Note { visible: modrinthSearch.reviewPending; text: "Сверяем мод с файлами этой сборки…" }
            Note { visible: !!modrinthSearch.reviewError; text: modrinthSearch.reviewError }
            Note { visible: modrinthSearch.reviewIssues.length>0; text: modrinthSearch.reviewIssues.join("\n") }
            ListView {
                objectName: "packContentModrinthReviewRows"
                Layout.fillWidth: true; Layout.fillHeight: true; clip: true; spacing: 7
                model: modrinthSearch.reviewRows
                Accessible.name: "Проверенные моды и зависимости"
                ScrollBar.vertical: ScrollBar {}
                delegate: Rectangle {
                    id: reviewRow
                    required property var modelData
                    width: ListView.view.width; height: Math.max(64,reviewLine.implicitHeight+18)
                    radius: 10; color: view.theme[3]; border.color: view.theme[6]
                    RowLayout {
                        id: reviewLine
                        anchors.fill: parent; anchors.margins: 9
                        spacing: 10
                        Rectangle {
                            Layout.preferredWidth: 40; Layout.preferredHeight: 40
                            radius: 8; color: view.theme[11]
                            LibraryGlyph { anchors.centerIn: parent; name: "Cube"; ink: view.theme[16] }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 2
                            Head { text: reviewRow.modelData.title || modReview.kindText(reviewRow.modelData.type)
                                textFormat: Text.PlainText; Layout.fillWidth: true; font.pixelSize: 13; elide: Text.ElideRight }
                            Note { text: modReview.kindText(reviewRow.modelData.type) + " · " + modReview.stateText(reviewRow.modelData.state)
                                textFormat: Text.PlainText }
                            Note { visible: !!text; text: reviewRow.modelData.file || ""; textFormat: Text.PlainText;
                                wrapMode: Text.NoWrap; elide: Text.ElideRight }
                        }
                        Action { text: "Страница"; visible: /^[A-Za-z0-9]{8}$/.test(reviewRow.modelData.project)
                            onClicked: Qt.openUrlExternally("https://modrinth.com/mod/"+reviewRow.modelData.project) }
                    }
                }
            }
            Note { visible: modrinthSearch.reviewVerified && !modrinthSearch.reviewPending
                text: modrinthSearch.reviewCanInstall ? "Обязательные зависимости проверены. Если файла нет на диске, Wither скачает его." : "Эта версия и её зависимости уже установлены." }
        }
        footer: Item {
            implicitHeight: 55
            RowLayout {
                anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 12
                Action { objectName: "packContentInstallReviewedMod"; text: "Установить"; highlightedAction: true
                    visible: modrinthSearch.reviewCanInstall; enabled: visible && modrinthSearch.currentScope()
                    onClicked: {
                        if(!view.libraryModel.installModrinthPreview(modrinthSearch.packSnapshot,1,modrinthSearch.reviewedVersion.id)) {
                            modrinthSearch.reviewCanInstall=false; modrinthSearch.reviewError=view.libraryModel.jobNotice; return
                        }
                        view.notice="Устанавливаю мод и обязательные зависимости…"
                        modReview.close(); modrinthSearch.close()
                    }
                }
                Action { text: "Повторить"; visible: !modrinthSearch.reviewPending && !modrinthSearch.reviewCanInstall; onClicked: modrinthSearch.startReview() }
                Action { objectName: "packContentModrinthModReviewBack"; text: modrinthSearch.reviewPending ? "Отмена" : "Назад"
                    onClicked: modReview.close() }
            }
        }
        onClosed: {
            if(modrinthSearch.packSnapshot) view.libraryModel.clearModrinthModReview()
            modrinthSearch.reviewedVersion=null; modrinthSearch.reviewPending=false
            modrinthSearch.reviewRows=[]; modrinthSearch.reviewError=""; modrinthSearch.reviewIssues=[]
            modrinthSearch.reviewCanInstall=false; modrinthSearch.reviewVerified=false
        }
    }

    Dialog {
        id: photoEnlarged
        objectName: "packContentModrinthEnlargedDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true; focus: true; closePolicy: Popup.CloseOnEscape
        width: Math.min(1250,parent ? parent.width-32 : 800)
        height: Math.min(850,parent ? parent.height-32 : 500)
        padding: 10
        property string picture: ""
        function showPhoto(source) {
            if(!source) return
            picture=source
            open()
        }
        onClosed: picture=""
        background: Rectangle { radius: 16; color: view.theme[10]; border.color: view.theme[6] }
        contentItem: Image {
            source: photoEnlarged.picture
            fillMode: Image.PreserveAspectFit; cache: false
            Accessible.name: "Увеличенный скриншот проекта"
        }
        footer: Item {
            implicitHeight: 49
            Action { anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                text: "Закрыть"; onClicked: photoEnlarged.close() }
        }
    }

    Dialog {
        id: modrinthZip
        objectName: "packContentModrinthZipDialog"
        parent: Overlay.overlay
        modal: true; focus: true
        closePolicy: Popup.CloseOnEscape
        anchors.centerIn: parent
        width: Math.min(projectPage ? 940 : 510,parent ? parent.width-28 : 510)
        padding: 18
         property string packSnapshot: ""
        property int kindSnapshot: 0
        property string errorNotice: ""
        property bool projectPage: false
        property bool pending: false
        property var details: ({})
        property var choices: []
        property int photoIndex: -1
        property string photoSource: ""
        property bool photoPending: false
        readonly property var captions: details.captions || []
        function showPhoto(index) {
            if(!visible || !projectPage || index<0 || index>=captions.length) return
            photoIndex=index; photoSource=""
            photoPending=view.libraryModel.loadModrinthImage(packSnapshot,kindSnapshot,index)
        }
        function photoResult(index, source) {
            if(!visible || !projectPage || index!==photoIndex) return
            photoPending=false
            photoSource=source
        }
        function clearPhoto() {
            if (photoEnlarged.visible) photoEnlarged.close()
            photoIndex=-1; photoPending=false; photoSource=""
        }
        readonly property var choice: zipDetails.versionChoice
        function currentScope() {
            return visible && view.packId===packSnapshot && view.kind===kindSnapshot && !view.importing && !view.locked && !view.fixture
        }
        function websiteError(message) { errorNotice=message }
        function submitLink() {
            if(!currentScope() || pending) return
            if(!view.libraryModel.beginModrinthPreview(packSnapshot,kindSnapshot,modrinthLink.text)) {
                errorNotice=view.libraryModel.jobNotice
                return
            }
            projectPage=true; pending=true; errorNotice=""; details=({}); choices=[]
        }
        function projectResult(data) {
            if(!visible || !projectPage || !pending) return
            pending=false
            errorNotice=data.error || ""
            details=data
            choices=data.versions || []
            zipDetails.resetVersion(true)
            if (captions.length) showPhoto(0)
        }
        function goBack() {
            if(!projectPage) { close(); return }
            view.libraryModel.clearModrinthPreview(packSnapshot,kindSnapshot)
            clearPhoto()
            pending=false; projectPage=false; errorNotice=""; details=({}); choices=[]
            modrinthLink.forceActiveFocus()
        }
        function installVersion() {
            if(!currentScope() || pending || !choice) return
            if(!view.libraryModel.installModrinthPreview(packSnapshot,kindSnapshot,choice.id)) {
                errorNotice=view.libraryModel.jobNotice
                return
            }
            view.notice="Скачиваю выбранную версию Modrinth…"
            close()
        }
        onOpened: {
            packSnapshot=view.packId
            kindSnapshot=view.kind
            modrinthLink.forceActiveFocus()
        }
        onClosed: {
            if(packSnapshot) view.libraryModel.clearModrinthPreview(packSnapshot,kindSnapshot)
            clearPhoto()
            packSnapshot=""; kindSnapshot=0; errorNotice=""; modrinthLink.clear()
            projectPage=false; pending=false; details=({}); choices=[]
        }
        Connections {
            target: view.libraryModel
            function onModrinthImageFinished(id,kind,index,source) {
                if(modrinthZip.packSnapshot===id && modrinthZip.kindSnapshot===kind) modrinthZip.photoResult(index,source)
            }
            function onModrinthPreviewFinished(id,kind,result) {
                if(modrinthZip.packSnapshot===id && modrinthZip.kindSnapshot===kind) modrinthZip.projectResult(result)
            }
        }
        background: Rectangle { radius: 16; color: view.theme[10]; border.color: view.theme[6] }
        header: Item {
            implicitHeight: 100
            Rectangle {
                x: 18; y: 15; width: 40; height: 40; radius: 10
                color: view.theme[17]; border.color: view.theme[6]
                LibraryGlyph { anchors.centerIn: parent; width: 16; height: 16; name: modrinthZip.projectPage ? (modrinthZip.kindSnapshot===3 ? "Sun" : "Layers") : "Link"; ink: view.theme[14] }
            }
            Action { anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 11; implicitWidth: 32; implicitHeight: 30
                text: "×"; Accessible.name: "Закрыть"; onClicked: modrinthZip.close() }
            Head { anchors.left: parent.left; anchors.leftMargin: 18; y: 71
                text: modrinthZip.projectPage ? "Страница проекта" : "Скачать с Modrinth"; font.pixelSize: 21 }
        }
        contentItem: ScrollView {
            id: modrinthScroll
            implicitHeight: Math.min(modrinthBody.implicitHeight,Math.max(150,(modrinthZip.parent ? modrinthZip.parent.height : 790)-198))
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            clip: true
            ColumnLayout {
            id: modrinthBody
            width: modrinthScroll.availableWidth
            spacing: 9
            ColumnLayout {
                visible: !modrinthZip.projectPage
                Layout.fillWidth: true; spacing: 8
                Note { text: "Вставь ссылку на проект или конкретную версию. Wither проверит тип и версию Minecraft." }
                Note { text: "Ссылка Modrinth" }
                TextField {
                    id: modrinthLink; objectName: "packContentModrinthZipLink"
                    Layout.fillWidth: true; implicitHeight: 35; maximumLength: 2048; selectByMouse: true
                    Accessible.name: "Ссылка Modrinth"
                    color: view.theme[14]
                    background: Rectangle { radius: 8; color: view.theme[17]; border.color: view.theme[6] }
                    onAccepted: modrinthZip.submitLink()
                }
            }
            Note { visible: modrinthZip.projectPage; text: "MODRINTH  ·  " + (modrinthZip.kindSnapshot===3 ? "Шейдеры" : "Ресурспаки") + "  ·  Minecraft " + view.game }
            Note { visible: modrinthZip.pending; text: "Загружаю страницу проекта…" }
            Note { objectName: "packContentModrinthZipError"; visible: !!modrinthZip.errorNotice; text: modrinthZip.errorNotice }
            Action { visible: modrinthZip.projectPage && !modrinthZip.pending && !!modrinthZip.errorNotice && !modrinthZip.details.title
                text: "Повторить"; onClicked: modrinthZip.submitLink() }
            ModrinthDetails {
                id: zipDetails
                visible: modrinthZip.projectPage && !modrinthZip.pending && !!modrinthZip.details.title
                cardState: modrinthZip
                availableHeight: Math.max(100,Math.min(410, (modrinthZip.parent.height-485)*0.85))
            }
            }
        }
        footer: Item {
            implicitHeight: 58
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 18; anchors.rightMargin: 18; anchors.bottomMargin: 10
                Item { Layout.fillWidth: true }
                Action { text: modrinthZip.projectPage ? "Назад" : "Отмена"; onClicked: modrinthZip.goBack() }
                Action { objectName: "packContentModrinthZipSubmit"
                    text: modrinthZip.projectPage ? "Установить версию" : "Посмотреть проект"; highlightedAction:true
                    enabled: modrinthZip.currentScope() && !modrinthZip.pending &&
                        (modrinthZip.projectPage ? !!modrinthZip.choice : modrinthLink.text.trim().length>0)
                    onClicked: modrinthZip.projectPage ? modrinthZip.installVersion() : modrinthZip.submitLink() }
            }
        }
    }

    Dialog {
        id: worldGitHub
        objectName: "packContentGitHubWorldDialog"
        parent: Overlay.overlay
        modal: true; focus:true
        closePolicy: Popup.CloseOnEscape
        anchors.centerIn: parent
        width: Math.min(490,parent ? parent.width-28 : 490)
        padding: 16
        property string packSnapshot: ""
        property string errorNotice: ""
        function submitLink() {
            if(view.kind!==4 || view.packId!==packSnapshot || view.importing || view.locked || view.fixture || !visible) return
            if(!view.libraryModel.importWorldFromGitHub(packSnapshot,githubLink.text)) { errorNotice=view.libraryModel.jobNotice; return }
            view.notice="Скачиваю ZIP из GitHub…"
            close()
        }
        onOpened: { packSnapshot=view.packId; githubLink.forceActiveFocus() }
        onClosed: { packSnapshot=""; errorNotice=""; githubLink.clear() }
        background: Rectangle { radius: 15; color: view.theme[10]; border.color: view.theme[6] }
        header: Item {
            implicitHeight: 52
            Head { anchors.left: parent.left; anchors.leftMargin: 16; anchors.verticalCenter: parent.verticalCenter
                text: "Скачать по ссылке GitHub"; font.pixelSize: 18 }
        }
        contentItem: ColumnLayout {
            spacing: 9
            Note { text: "Вставь прямую ссылку на ZIP из публичного релиза GitHub. Лаунчер проверит контрольную сумму и добавит мир." }
            TextField {
                id: githubLink; objectName: "packContentGitHubWorldLink"
                Layout.fillWidth: true; maximumLength: 2048; selectByMouse: true
                Accessible.name: "Ссылка на ZIP в GitHub"
                placeholderText: "https://github.com/…/releases/download/…/world.zip"
                color: view.theme[14]; placeholderTextColor: view.theme[15]
                background: Rectangle { radius: 8; color: view.theme[17]; border.color: view.theme[6] }
                onAccepted: worldGitHub.submitLink()
            }
            Note { objectName: "packContentGitHubWorldError"; visible: !!worldGitHub.errorNotice; text: worldGitHub.errorNotice }
        }
        footer: Item {
            implicitHeight: 52
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16; anchors.bottomMargin: 8
                Item { Layout.fillWidth: true }
                Action { text: "Отмена"; onClicked: worldGitHub.close() }
                Action { objectName: "packContentGitHubWorldSubmit"; text: "Скачать"; highlightedAction:true
                    enabled: githubLink.text.trim().length>0 && !view.importing && !view.locked
                    onClicked: worldGitHub.submitLink() }
            }
        }
    }

    Dialog {
        id: worldZipPreviewDialog
        objectName: "packContentWorldZipPreview"
        parent: Overlay.overlay
        modal: true; focus:true
        closePolicy: Popup.CloseOnEscape
        anchors.centerIn: parent
        width: Math.min(490,parent ? parent.width-28 : 490)
        padding: 16
        background: Rectangle { radius: 15; color: view.theme[10]; border.color: view.theme[6] }
        header: Item {
            implicitHeight: 52
            Head { anchors.left: parent.left; anchors.leftMargin: 16; anchors.verticalCenter: parent.verticalCenter
                text: "Импорт мира из ZIP"; font.pixelSize: 18 }
        }
        contentItem: ColumnLayout {
            spacing: 9
            Note { visible: view.worldZipBusy; text: "Проверяю файлы мира. В сборку пока ничего не записывается." }
            ProgressBar { Layout.fillWidth: true; visible: view.worldZipBusy; indeterminate: view.worldZipBusy }
            Head {
                objectName: "packContentWorldZipName"
                Layout.fillWidth: true; visible: !!view.worldZipInfo.name
                text: view.worldZipInfo.name || ""; textFormat: Text.PlainText
            }
            Note {
                visible: !!view.worldZipInfo.name
                text: "Файлов: " + view.worldZipInfo.entries + " · После распаковки: " + view.worldZipInfo.size
            }
            Note {
                visible: !!view.worldZipInfo.name
                text: view.worldZipInfo.wrapped
                    ? "Будет импортирована только папка мира. Остальные файлы ZIP не попадут в сборку."
                    : "Мир ещё не импортирован. Файлы будут проверены при распаковке."
            }
            Note { objectName: "packContentWorldZipNotice"; visible: !!view.worldZipInfo.notice; text: view.worldZipInfo.notice || "" }
        }
        footer: Item {
            implicitHeight: 52
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16; anchors.bottomMargin: 8
                Item { Layout.fillWidth: true }
                Action { text: "Отмена"; onClicked: worldZipPreviewDialog.close() }
                Action {
                    objectName: "packContentWorldZipConfirm"
                    text: "Импортировать мир"
                    highlightedAction: true
                    enabled: !view.worldZipBusy && !!view.worldZipInfo.name && !view.worldZipInfo.occupied && !view.importing && !view.locked && view.worldZipPack===view.packId
                    onClicked: view.confirmWorldZip()
                }
            }
        }
        onClosed: {
            view.libraryModel.clearWorldZipPreview(view.worldZipPack)
            view.worldZipBusy=false
            view.worldZipPack=""
            view.worldZipInfo=({})
        }
    }

    Dialog {
        id: confirmation
        objectName: "packContentConfirmRemove"
        parent: Overlay.overlay
        modal: true; focus:true
        onAboutToHide: view.pendingDelete=""
        width: Math.min(420,parent?parent.width-24:420)
        x: parent ? Math.round((parent.width-width)/2) : 0
        y: parent ? Math.round((parent.height-height)/2) : 0
        padding: 14
        background: Rectangle { radius: 12; color: view.theme[10]; border.color: view.theme[6] }
        header: Head { text: !view.fixture ? "Перенести в архив?" : "Удалить из сборки?"; padding: 14; font.pixelSize: 18 }
        contentItem: Note {
            text: !view.fixture ? "«"+view.pendingDelete+"» исчезнет из сборки. Файлы останутся в её архиве, откуда их можно вернуть." :
                view.kind===4 ? "Мир попадёт в тестовый архив. На диске ничего не изменится." :
                "Запись исчезнет из списка предпросмотра. Файлы останутся на месте."
        }
        footer: RowLayout {
            Item { Layout.fillWidth: true }
            Action { text: "Отмена"; onClicked: confirmation.close() }
            Action { objectName:"packContentDeleteConfirm"; text: !view.fixture ? "В архив" : "Удалить"; dangerAction:true; enabled: !view.locked && !view.importing && !!view.pendingDelete; onClicked: view.removeSelected() }
        }
    }
}
