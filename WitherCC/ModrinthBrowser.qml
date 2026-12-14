import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "LibraryArtwork.js" as Wpf

Item {
    id: view
    objectName: "modrinthPackBrowser"
    required property var theme
    property var rows: []
    property var project: null
    property string selectedKey: ""
    property int releaseIndex: -1
    property string query: ""
    property bool busy: false
    property bool stale: false
    property string notice: ""
    property bool hasNext: false
    property int pictureIndex: 0
    readonly property var pictures: project?.gallery || []
    readonly property var picture: pictures[pictureIndex] || null
    readonly property var versions: project?.versions || []
    readonly property var version: versions[releaseIndex] || null
    readonly property bool narrow: width < 680
    signal queryEdited(string text)
    signal querySubmitted()
    signal projectPicked(string key)
    signal releasePicked(int index)
    signal loadMore()

    readonly property bool canPick: !busy && !stale
    function focusSearch() { if (visible) queryField.forceActiveFocus() }
    function focusResults() {
        if (!canPick || !results.count) return
        const picked = rows.findIndex(row => row.slug === selectedKey)
        results.currentIndex = picked >= 0 ? picked : 0
        results.positionViewAtIndex(results.currentIndex, ListView.Contain)
        results.forceActiveFocus()
    }
    function activateResult() {
        const row = rows[results.currentIndex]
        if (canPick && row?.slug) projectPicked(row.slug)
    }
    Component.onCompleted: Qt.callLater(focusSearch)
    onProjectChanged: { pictureIndex=0; previewScroll.contentItem.contentY=0; zoom.close() }
    onVisibleChanged: if (!visible) zoom.close()
    function imageSource(raw, icon) {
        const url=String(raw || "")
        if (!/^https:\/\/cdn(?:-raw)?\.modrinth\.com\/data\/[A-Za-z0-9._~%+\/-]{1,2040}$/.test(url)) return ""
        return "image://modrinthart/" + (icon ? "icon/" : "gallery/") + url.slice(8)
    }
    function channel(raw: string): string {
        if (raw==="release") return "Релиз"
        if (raw==="beta") return "Бета"
        if (raw==="alpha") return "Альфа"
        return "—"
    }
    function bytes(n: real): string {
        if (!n || n<1) return ""
        const f=n>=1000000 ? 1000000 : n>=1000 ? 1000 : 1
        return Number((n/f).toFixed(2)).toLocaleString(Qt.locale("ru_RU"),'f',f===1?0:2) +
               " " + (f===1000000 ? "MB" : f===1000 ? "KB" : "B")
    }
    component Pane: Rectangle {
        color: Wpf.tone(view.theme,"#1a1722")
        border.color: view.theme[5]; radius: 16
        Layout.fillWidth: true; Layout.fillHeight: true
    }
    component Quiet: Text {
        color: view.theme[15]
        font.pixelSize: 12; textFormat: Text.PlainText
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    component ButtonFace: WButton {
        theme: view.theme; font.pixelSize: 12; font.weight: Font.DemiBold
        implicitHeight: 32; leftPadding: 9; rightPadding: 9; topPadding: 0; bottomPadding: 0
    }
    component DetailValue: ColumnLayout {
        property string keyText: ""
        property string value: ""
        Layout.fillWidth: true
        spacing: 3
        Quiet { text: parent.keyText; color: view.theme[16]; font.pixelSize: 11 }
        Quiet { text: parent.value || "—"; color: view.theme[14]; font.pixelSize: 13 }
    }

    ColumnLayout {
        anchors.fill: parent; spacing: 10
        Quiet { text: "Сборки Minecraft Java · Поиск по имени или автору"; font.pixelSize: 13 }
        GridLayout {
            columns: view.narrow ? 1 : 2
            columnSpacing: 14; rowSpacing: 10
            Layout.fillWidth: true; Layout.fillHeight: true
            Pane {
                objectName: "ContentCatalogLeftPanel"
                Layout.minimumWidth: view.narrow ? 0 : 174
                Layout.preferredWidth: view.narrow ? -1 : Math.max(174,Math.min(345,(view.width-14)*.305))
                Layout.maximumWidth: view.narrow ? Infinity : Layout.preferredWidth
                Layout.preferredHeight: view.narrow ? 4 : -1
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 13
                    spacing: 8
                    RowLayout {
                        spacing: 7
                        LibraryGlyph { name: "ModrinthMark"; ink: view.theme[16]; width: 16; height: 16 }
                        Quiet { text: "Modrinth"; color: view.theme[16]; font.weight: Font.DemiBold }
                    }
                    TextField {
                        id: queryField
                        objectName: "packEntrySearch"
                        Accessible.name: "Название проекта Modrinth"
                        Layout.fillWidth: true; implicitHeight: 34; maximumLength: 100
                        placeholderText: "Имя проекта"
                        text: view.query
                        color: view.theme[14]; placeholderTextColor: view.theme[15]
                        selectByMouse: true
                        background: Rectangle { radius: 9; color: view.theme[4]; border.color: queryField.activeFocus ? view.theme[16] : view.theme[5] }
                        onTextEdited: view.queryEdited(text)
                        onAccepted: view.querySubmitted()
                        Keys.onDownPressed: view.focusResults()
                    }
                    ListView {
                        id: results
                        objectName: "ContentCatalogResults"
                        Accessible.name: "Результаты Modrinth"
                        Layout.fillWidth: true; Layout.fillHeight: true
                        model: view.rows
                        keyNavigationEnabled: view.canPick
                        Keys.onUpPressed: event => {
                            if (currentIndex <= 0) { view.focusSearch(); event.accepted = true }
                            else event.accepted = false
                        }
                        Keys.onReturnPressed: view.activateResult()
                        Keys.onEnterPressed: view.activateResult()
                        clip: true; reuseItems: true; spacing: 4
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { width: 7 }
                        delegate: ItemDelegate {
                            id: row
                            required property var modelData
                            width: Math.max(0,results.width-8); implicitHeight: Math.max(61, rowContent.implicitHeight+22)
                            padding: 11; leftPadding: 15
                            text: modelData.name
                            Accessible.name: text + (modelData.author ? " · " + modelData.author : "")
                            required property int index
                            readonly property bool keyboardCurrent: results.activeFocus && results.currentIndex===index
                            highlighted: view.selectedKey===modelData.slug
                            enabled: view.canPick
                            hoverEnabled: true
                            onClicked: {
                                results.currentIndex=index
                                results.forceActiveFocus()
                                view.activateResult()
                            }
                            background: Rectangle {
                                radius: 8
                                color: row.highlighted ? view.theme[13] : row.hovered ? view.theme[11] : "transparent"
                                border.color: row.activeFocus || row.keyboardCurrent ? view.theme[16] : row.highlighted ? view.theme[6] : "transparent"
                            }
                            contentItem: RowLayout {
                                id: rowContent; spacing: 8
                                Item {
                                    Layout.preferredWidth: 32; Layout.preferredHeight: 32
                                    Rectangle {
                                        anchors.fill: parent; color: view.theme[11]; radius: 6
                                        visible: icon.status!==Image.Ready
                                        LibraryGlyph { anchors.centerIn: parent; name: "Layers"; ink: view.theme[16] }
                                    }
                                    Image {
                                        id: icon; anchors.fill: parent
                                        source: view.imageSource(row.modelData.icon,true)
                                        fillMode: Image.PreserveAspectFit; asynchronous: true
                                        sourceSize.width: 64; sourceSize.height: 64
                                    }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 3
                                    Quiet { text: row.modelData.name; color: view.theme[14]; font.pixelSize: 13; font.weight: Font.DemiBold; maximumLineCount: 2; elide: Text.ElideRight }
                                    Quiet { visible: !!row.modelData.author; text: row.modelData.author || ""; font.pixelSize: 11; maximumLineCount: 1; elide: Text.ElideRight }
                                }
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Quiet { objectName: "ContentCatalogStatus"; color: view.theme[16]; text: view.busy ? "Получаем данные Modrinth…" : view.notice ? view.notice : view.rows.length ? "Показано: "+view.rows.length : "Не найдено ни одной сборки." }
                        ButtonFace {
                            visible: view.hasNext
                            enabled: !view.busy && !view.stale
                            text: "Ещё"
                            Accessible.name: "Показать ещё проекты"
                            onClicked: view.loadMore()
                        }
                    }
                }
            }
            Pane {
                objectName: "ContentCatalogRightPanel"
                enabled: !view.stale
                Layout.minimumWidth: view.narrow ? 0 : 205
                Layout.preferredHeight: view.narrow ? 5 : -1
                ScrollView {
                    id: previewScroll
                    anchors.fill: parent; anchors.margins: 13
                    contentWidth: availableWidth
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    ColumnLayout {
                        width: previewScroll.availableWidth; spacing: 8
                        Quiet {
                            visible: !view.project
                            text: view.busy ? "Проверяем выпуски Modrinth…" : "Выбери проект слева, чтобы открыть его выпуски."
                        }
                        Quiet { visible: !!view.project; text: view.project?.name || ""; font.pixelSize: 23; font.weight: Font.DemiBold; color: view.theme[14] }
                        Quiet { visible: !!view.project?.summary; text: view.project?.summary || ""; color: view.theme[16] }
                        Rectangle {
                            id: gallery
                            objectName: "modrinthBrowserGallery"
                            visible: !!view.picture
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.min(424,Math.max(108,width*.572))
                            radius: 16; color: view.theme[11]; border.color: view.theme[5]; clip: true
                            Image {
                                id: galleryImage
                                anchors.fill: parent; anchors.margins: 7
                                source: view.imageSource(view.picture?.url,false)
                                fillMode: Image.PreserveAspectFit; asynchronous: true
                                sourceSize.width: 1120; sourceSize.height: 720
                            }
                            Quiet {
                                visible: galleryImage.status!==Image.Ready
                                anchors.centerIn: parent
                                text: galleryImage.status===Image.Loading ? "Загрузка изображения…" : "Изображение недоступно"
                            }
                        }
                        Flow {
                            visible: !!view.project
                            Layout.fillWidth: true; spacing: 7
                            ButtonFace { visible: view.pictures.length>0; implicitWidth: 35; wpfGlyph: "ChevronLeft"; enabled: view.pictureIndex>0; Accessible.name: "Предыдущий кадр"; onClicked: view.pictureIndex-- }
                            ButtonFace { visible: view.pictures.length>0; implicitWidth: 35; wpfGlyph: "Chevron"; enabled: view.pictureIndex+1<view.pictures.length; Accessible.name: "Следующий кадр"; onClicked: view.pictureIndex++ }
                            Quiet {
                                visible: view.pictures.length>0
                                verticalAlignment: Text.AlignVCenter; height: 32; color: view.theme[16]
                                maximumLineCount: 1; elide: Text.ElideRight
                                width: Math.min(implicitWidth,Math.max(90,parent.width*.42))
                                text: (view.pictureIndex+1)+" / "+view.pictures.length+(view.picture?.caption ? " · "+view.picture.caption : "")
                            }
                            ButtonFace { visible: view.pictures.length>0; enabled: galleryImage.status===Image.Ready; wpfGlyph: "Search"; text: "Увеличить"; onClicked: zoom.open() }
                            ButtonFace { enabled: /^[A-Za-z0-9]{8}$/.test(view.project?.id || ""); wpfGlyph: "Link"; text: "Открыть на Modrinth"; onClicked: Qt.openUrlExternally("https://modrinth.com/modpack/"+view.project.id) }
                        }
                        Quiet { text: "Версия для установки"; visible: !!view.project; color: view.theme[14]; font.pixelSize: 13; font.weight: Font.DemiBold }
                        WpfSettingsChoice {
                            objectName: "modrinthBrowserRelease"
                            theme: view.theme; Layout.fillWidth: true; implicitHeight: 35
                            visible: !!view.project; enabled: !view.busy && !view.stale && view.versions.length>0
                            model: view.versions.map(v=>(v.number || v.name)+"  ·  MC "+v.game+"  ·  "+view.channel(v.channel || ""))
                            currentIndex: view.releaseIndex
                            Accessible.name: "Версия для установки"
                            onActivated: index => view.releasePicked(index)
                        }
                        RowLayout {
                            visible: !!view.version; Layout.fillWidth: true; spacing: 7
                            DetailValue { keyText: "Minecraft"; value: view.version?.game || "" }
                            DetailValue { keyText: "Загрузчик"; value: view.version?.loader || "" }
                            DetailValue { keyText: "Канал"; value: view.channel(view.version?.channel || "") }
                        }
                        DetailValue {
                            visible: !!view.version?.filename
                            keyText: "Файл"; value: (view.version?.filename || "") + (view.version?.bytes ? "  ·  "+view.bytes(view.version.bytes) : "")
                        }
                        Quiet {
                            visible: !!view.project?.description && !view.pictures.length
                            text: view.project?.description || ""
                        }
                    }
                }
            }
        }
    }
    Dialog {
        id: zoom; modal: true; parent: Overlay.overlay
        title: view.picture?.caption || view.project?.name || ""
        anchors.centerIn: parent
        width: Math.min(1120,parent ? parent.width-34 : 800)
        height: Math.min(760,parent ? parent.height-36 : 560)
        standardButtons: Dialog.Close
        background: Rectangle { radius: 14; color: view.theme[3]; border.color: view.theme[6] }
        contentItem: Image {
            source: zoom.visible ? view.imageSource(view.picture?.url,false) : ""
            asynchronous: true; fillMode: Image.PreserveAspectFit; sourceSize.width: 1280; sourceSize.height: 800
        }
    }
}
