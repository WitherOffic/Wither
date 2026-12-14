import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "PackContentData.js" as Data

Dialog {
    id: view
    required property var theme
    required property string game
    required property string loader
    required property bool locked
    required property var rows
    objectName: "packContentCatalogue"
    property int kind: 1
    property int sourceIndex: 0
    property int versionIndex: 0
    property bool compatibleOnly: true
    property bool reviewing: false
    property string query: ""
    property string selectedKey: ""
    readonly property string provider: sourceIndex===0 ? "Modrinth" : "CurseForge"
    readonly property var matches: Data.projects.filter(p=>p.kind===kind && p.source===provider &&
        (!compatibleOnly || supports(p)) && (p.name.toLowerCase().includes(query.trim().toLowerCase()) ||
        p.id.includes(query.trim().toLowerCase())))
    readonly property var selected: matches.find(p=>p.id===selectedKey)
    readonly property bool installed: !!selected && rows.some(p=>p.kind===kind && p.id===selected.id)
    readonly property bool canInstall: !!selected && !installed && !locked && supports(selected) &&
        versionIndex>=0 && versionIndex<selected.versions.length
    signal installChosen(var project, string version)
    function supports(p) { return p.game===game && (!p.loader || p.loader.toLowerCase()===loader.toLowerCase()) }
    function showFor(k: int) {
        kind=k; query=""; sourceIndex=0; selectedKey=""; versionIndex=0
        compatibleOnly=true; reviewing=false
        open()
    }
    function choose(id: string) {
        if (!matches.some(p=>p.id===id)) return
        selectedKey=id; versionIndex=0; reviewing=false
    }
    function advance() {
        if (!canInstall) return
        if (!reviewing) { reviewing=true; return }
        const project=selected, version=project.versions[versionIndex]
        close()
        installChosen(project,version)
    }
    onSourceIndexChanged: { selectedKey=""; versionIndex=0; reviewing=false }
    onQueryChanged: if (!selected) reviewing=false
    parent: Overlay.overlay
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    width: Math.min(780,parent?parent.width-28:780)
    height: Math.min(550,parent?parent.height-24:550)
    x: parent ? Math.round((parent.width-width)/2) : 0
    y: parent ? Math.round((parent.height-height)/2) : 0
    padding: 14
    background: Rectangle { radius: 15; color: view.theme[10]; border.color: view.theme[6] }
    component Action: WButton { theme: view.theme; font.pixelSize: 12 }
    component Head: Label { color: view.theme[14]; font.bold: true; wrapMode: Text.WordWrap }
    component Note: Label { color: view.theme[15]; wrapMode: Text.WordWrap; Layout.fillWidth: true; font.pixelSize: 12 }
    header: Item {
        implicitHeight: 55
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: 15; anchors.rightMargin: 11; spacing: 9
            LibraryGlyph { name: view.reviewing ? "TrayDownload" : "Search"; ink: view.theme[16] }
            Head { text: view.reviewing ? "Проверка установки" : view.kind===1 ? "Скачать моды" : "Каталог Modrinth"; font.pixelSize: 20; Layout.fillWidth: true }
            Action { text: "×"; Accessible.name: "Закрыть"; flatRail: true; onClicked: view.close() }
        }
    }
    footer: Item {
        implicitHeight: 53
        RowLayout {
            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 12
            Item { Layout.fillWidth: true }
            Action { visible: view.reviewing; text: "Назад"; onClicked: view.reviewing=false }
            Action { text: "Отмена"; onClicked: view.close() }
            Action {
                objectName: "packCatalogueSubmit"
                text: view.reviewing ? "Установить" : view.kind===1 ? "Проверить версию" : "Установить версию"
                highlightedAction: true; enabled: view.canInstall
                onClicked: view.advance()
            }
        }
    }
    contentItem: ColumnLayout {
        spacing: 8
        Note { text: Data.kindNames[view.kind] + " · Minecraft " + view.game + " · " + view.loader + " · тестовый каталог, без сети" }
        RowLayout {
            visible: !view.reviewing && view.kind===1
            Action { text: "Modrinth"; selected: view.sourceIndex===0; onClicked: view.sourceIndex=0 }
            Action { text: "CurseForge"; selected: view.sourceIndex===1; onClicked: view.sourceIndex=1 }
        }
        RowLayout {
            visible: !view.reviewing
            Layout.fillWidth: true; spacing: 7
            TextField {
                objectName: "packCatalogueSearch"
                Layout.fillWidth: true
                maximumLength: 100; placeholderText: "Поиск проектов"
                text: view.query; onTextEdited: view.query=text
                color: view.theme[14]; placeholderTextColor: view.theme[15]
                background: Rectangle { radius: 8; color: view.theme[11]; border.color: parent.activeFocus?view.theme[16]:view.theme[5] }
            }
            Action {
                text: "Только совместимые"; selected: view.compatibleOnly; onClicked: view.compatibleOnly=!view.compatibleOnly
            }
        }
        RowLayout {
            visible: !view.reviewing
            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 8
            ListView {
                objectName: "packCatalogueResults"
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.preferredWidth: 350; clip: true; spacing: 5; model: view.matches
                ScrollBar.vertical: ScrollBar {}
                delegate: Action {
                    id: tile
                    required property var modelData
                    width: ListView.view.width; height: 57
                    text: modelData.name; selected: view.selectedKey===modelData.id
                    contentItem: RowLayout {
                        spacing: 8
                        LibraryGlyph { name: view.provider + "Mark" }
                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 3
                            Head { text: tile.text; Layout.fillWidth: true }
                            Note { text: tile.modelData.desc; maximumLineCount: 1; elide: Text.ElideRight }
                        }
                    }
                    onClicked: view.choose(modelData.id)
                }
                Label {
                    visible: parent.count===0
                    anchors.fill: parent; wrapMode: Text.WordWrap; color: view.theme[15]; text: "Подходящих проектов нет."
                }
            }
            Rectangle {
                Layout.fillHeight: true; Layout.preferredWidth: Math.min(255,view.width*0.42)
                color: view.theme[3]; border.color: view.theme[5]; radius: 10
                ColumnLayout {
                    anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right; anchors.margins: 10; spacing: 8
                    Head { Layout.fillWidth: true; text: view.selected?.name || "Выбери проект" }
                    Note { visible: !!view.selected; text: view.selected?.desc || "" }
                    Note { visible: !!view.selected; text: view.selected ? "Minecraft "+view.selected.game+" · "+(view.selected.loader || Data.kindNames[view.kind]) : "" }
                    WpfSettingsChoice { theme: view.theme;
                        id: versionPicker
                        visible: !!view.selected; Layout.fillWidth: true; objectName: "packCatalogueVersion"
                        model: view.selected?.versions || []; currentIndex: view.versionIndex
                        onActivated: index => view.versionIndex=index
                        palette.text: view.theme[14]; palette.buttonText: view.theme[14]; palette.base: view.theme[3]; palette.window: view.theme[3]
                        background: Rectangle { radius: 8; color: view.theme[11]; border.color: view.theme[5] }
                    }
                    Note { visible: view.installed || (!!view.selected && !view.supports(view.selected))
                           text: view.installed ? "Уже в сборке." : "Не подходит для версии Minecraft или загрузчика." }
                }
            }
        }
        Rectangle {
            visible: view.reviewing; Layout.fillWidth: true; Layout.fillHeight: true
            color: view.theme[3]; border.color: view.theme[5]; radius: 10
            ColumnLayout {
                anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right; anchors.margins: 14; spacing: 10
                Head { text: view.selected?.name || ""; font.pixelSize: 19 }
                Note { text: "Версия: " + (view.selected?.versions[view.versionIndex] || "—") }
                Note { text: "Для тестового выпуска обязательных дополнительных файлов нет." }
                Note { text: "В предпросмотре меняется только список дополнений. Файлы не скачиваются и не запускаются." }
            }
        }
    }
}
