import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

WDialog {
    id: view
    required property var libraryModel
    required property string packId
    required property bool available
    property bool english: false
    function words(ru: string, en: string): string { return english ? en : ru }
    closeCaption: words("Закрыть", "Close")
    dismissEnabled: !busy
    required property var installed
    objectName: "packModMaintenanceDialog"
    property string owner: ""
    property string step: ""
    property string job: ""
    property var picked: []
    property string copyKey: ""
    property var copies: []
    property var report: ({})
    property string notice: ""
    readonly property bool inScope: available && owner === packId
    readonly property bool busy: job.length > 0
    readonly property bool restoreMode: ["copies","restoreReview","restored"].includes(step)
    title: restoreMode ? view.words("Резервные копии модов","Mod backups") : view.words("Удаление модов","Remove mods")
    emblem: restoreMode ? "Archive" : "Trash"
    wrapHeading: true
    closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape

    function startRemoval(file) {
        if (!available || busy || visible) return
        owner=packId; step="choose"; picked=file ? [file] : []; copyKey=""; report=({}); notice=""
        open()
    }
    function startBackups() {
        if (!available || busy || visible) return
        owner=packId; step="copies"; picked=[]; copies=[]; copyKey=""; report=({}); notice=""
        open()
        request("removalBackups",[])
    }
    function request(action, selection) {
        if (!inScope || busy || !visible) return false
        notice=""
        if (!libraryModel.requestModUpdate(owner,action,selection)) {
            notice=english ? "Close the game and wait for any active modpack operations, then try again." : libraryModel.jobNotice
            return false
        }
        job=action
        return true
    }
    function chooseCopy(key: string): bool {
        if (step!=="copies" || !copies.some(row=>row.key===key)) return false
        copyKey=key
        return request("reviewRestore",[copyKey])
    }
    function stopIfScopeChanged() {
        if (!visible || inScope) return
        if (busy) libraryModel.cancelModUpdate(owner)
        close()
    }
    function errorText(code) {
        switch(code) {
        case "cancelled": return view.words("Отменено. Резервные копии не изменены.","Canceled. Backups were not changed.")
        case "unidentified": return view.words("Не удалось подтвердить происхождение или зависимости одного из модов. Для локальных файлов доступен обычный архив.","A mod or its dependencies could not be verified. Local files can still be moved to the standard archive.")
        case "lookup": case "metadata": return view.words("Не удалось сверить моды с Modrinth. Проверь подключение.","Could not verify mods with Modrinth. Check your connection.")
        case "receipt": case "backup-changed": case "sha512": return view.words("Резервная копия изменилась или повреждена.","The backup changed or is damaged.")
        case "collision": case "duplicate": case "project-conflict": return view.words("В сборке уже есть конфликтующий мод. Он не будет заменён.","This modpack already has a conflicting mod. It will not be replaced.")
        case "changed": case "stale": case "invalid-plan": return view.words("Файлы изменились после проверки. Проверь выбор заново.","Files changed after the check. Review your selection again.")
        case "interrupted": return view.words("Не завершена другая файловая операция. Перезапусти Wither и проверь состояние сборки.","Another file operation is incomplete. Restart Wither and check the modpack.")
        default: return view.words("Действие не завершилось. Проверь состояние сборки.","The operation did not finish. Check the modpack.")
        }
    }

    onPackIdChanged: stopIfScopeChanged()
    onAvailableChanged: stopIfScopeChanged()
    onClosed: {
        if (!busy) { libraryModel.clearModMaintenance(owner); owner="" }
    }
    Connections {
        target: view.libraryModel
        function onModUpdateFinished(id, action, result) {
            if (id!==view.owner || action!==view.job) return
            view.job=""
            if (!view.visible || !view.inScope) {
                view.libraryModel.clearModMaintenance(id)
                view.owner=""
                return
            }
            if (action==="removalBackups" && !result.error) {
                view.copies=Array.from(result.rows || [])
                view.notice=view.copies.length ? "" : view.words("Здесь появятся копии модов, удалённых с проверкой зависимостей.","Backups of mods removed after a dependency check will appear here.")
                return
            }
            if (action==="reviewRemoval" || action==="reviewRestore") {
                view.report=result
                if (!result.error) {
                    view.step=action==="reviewRemoval" ? "removeReview" : "restoreReview"
                    if (!result.verified && !(result.problems || []).length) view.notice=view.words("Действие не прошло проверку.","The operation did not pass verification.")
                    return
                }
            }
            if (result.done) {
                view.step=action==="removeMods" ? "removed" : "restored"
                view.notice=action==="removeMods" ? view.words("Моды убраны из сборки. Резервная копия сохранена.","Mods were removed from the modpack and backed up.")
                    : view.words("Моды возвращены в сборку. Резервная копия сохранена.","Mods were restored. The backup was kept.")
                return
            }
            view.notice=result.needsRecovery ? view.words("Не все файлы удалось вернуть автоматически. Копии сохранены; проверь журнал после перезапуска.","Some files could not be restored automatically. Backups were kept; restart Wither and check the journal.")
                                            : view.errorText(result.error)
            if (action==="removeMods") view.step="choose"
            if (action==="restoreMods") view.step="copies"
        }
    }

    contentItem: ColumnLayout {
        spacing: 10
        Label {
            Layout.fillWidth: true; Layout.minimumWidth: 0
            text: view.busy ? view.words("Проверяю файлы и зависимости…","Checking files and dependencies…") :
                view.step==="choose" ? view.words("Выбери моды. Wither проверит зависимости и сохранит исходные файлы в копии.","Select mods. Wither checks dependencies and backs up the original files.") :
                view.step==="removeReview" ? view.words("Выбранные моды перестанут загружаться. Их можно будет вернуть из копии.","Selected mods will no longer load. You can restore them from the backup.") :
                view.step==="restoreReview" ? view.words("Wither вернёт эти файлы, только если они не заменят установленные моды.","Wither restores these files only if this does not overwrite installed mods.") :
                view.step==="copies" ? view.words("Выбери копию для проверки и восстановления.","Select a backup to check and restore.") : ""
            visible: text.length>0
            wrapMode: Text.Wrap
            color: view.theme[14]
        }
        ListView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, Math.max(100, (view.parent?.height || 530) - 276))
            visible: count>0
            clip: true; spacing: 4; boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            model: view.step==="choose" ? view.installed : view.step==="copies" ? view.copies :
                ["removeReview","restoreReview"].includes(view.step) ? ((view.report.problems || []).length ? view.report.problems : (view.report.rows || [])) : []
            delegate: Item {
                id: row
                required property var modelData
                width: Math.max(0,ListView.view.width-13)
                height: rowCheck.visible ? rowCheck.implicitHeight : rowCopy.visible ? rowCopy.implicitHeight : rowText.implicitHeight+4
                CheckBox {
                    id: rowCheck
                    visible: view.step==="choose"
                    width: parent.width
                    enabled: !view.busy && (checked || view.picked.length<64)
                    text: row.modelData.file || ""
                    checked: view.picked.includes(row.modelData.file)
                    palette.text: view.theme[14]
                    contentItem: Label {
                        text: rowCheck.text; textFormat: Text.PlainText
                        color: view.theme[14]; verticalAlignment: Text.AlignVCenter
                        leftPadding: rowCheck.indicator.width+rowCheck.spacing
                        wrapMode: Text.WrapAnywhere
                    }
                    onToggled: view.picked=checked ? view.picked.concat([row.modelData.file]) : view.picked.filter(name=>name!==row.modelData.file)
                }
                WButton {
                    id: rowCopy
                    objectName: "packModMaintenanceCopy"
                    visible: view.step==="copies"
                    width: parent.width
                    theme: view.theme
                    enabled: !view.busy
                    text: visible ? ((row.modelData.savedLabel || view.words("Копия","Backup")) + view.words(" · Файлов: "," · Files: ") + (row.modelData.files || []).length) : ""
                    onClicked: view.chooseCopy(row.modelData.key)
                }
                Label {
                    id: rowText
                    visible: !rowCheck.visible && !rowCopy.visible
                    width: parent.width
                    text: row.modelData.code==="required" ? view.words("Нужен для «","Required by “")+(row.modelData.file || row.modelData.project)+view.words("»","”") :
                        row.modelData.code ? view.words("Конфликт зависимостей: ","Dependency conflict: ")+(row.modelData.file || row.modelData.project || row.modelData.code) :
                        (row.modelData.file || "")
                    color: view.theme[14]; textFormat: Text.PlainText; wrapMode: Text.Wrap
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: !!view.notice
            text: view.notice; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: view.theme[15]
        }
        RowLayout {
            id: actions
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            WButton {
                wrapCaption: true
                Layout.maximumWidth: Math.max(55,(actions.width-18)/3)
                theme: view.theme
                text: view.busy ? view.words("Отменить","Cancel") : view.words("Закрыть","Close")
                onClicked: view.busy ? view.libraryModel.cancelModUpdate(view.owner) : view.close()
            }
            WButton {
                objectName: "packModMaintenanceAction"
                wrapCaption: true
                Layout.maximumWidth: Math.max(55,(actions.width-18)/3)
                theme: view.theme
                visible: ["choose","removeReview","restoreReview"].includes(view.step)
                enabled: !view.busy && view.inScope && (view.step==="choose" ? view.picked.length>0 : !!view.report.verified)
                text: view.step==="choose" ? view.words("Проверить","Review") : (view.step==="removeReview" ? view.words("Удалить в копию","Remove and back up") : view.words("Восстановить","Restore"))
                onClicked: view.step==="choose" ? view.request("reviewRemoval",view.picked)
                    : view.step==="removeReview" ? view.request("removeMods",view.picked) : view.request("restoreMods",[view.copyKey])
            }
            WButton {
                visible: ["removeReview","restoreReview"].includes(view.step)
                wrapCaption: true
                Layout.maximumWidth: Math.max(55,(actions.width-18)/3)
                theme: view.theme; text: view.words("Назад","Back"); enabled: !view.busy
                onClicked: {
                    view.libraryModel.clearModMaintenance(view.owner)
                    view.step=view.restoreMode ? "copies" : "choose"; view.report=({}); view.notice=""
                }
            }
        }
    }
}
