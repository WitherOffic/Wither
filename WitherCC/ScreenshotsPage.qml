import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: view
    objectName: "screenshotsPage"
    required property var theme
    required property var stateModel
    required property var friends
    required property bool signedIn
    property var galleryModel: null
    property bool liveShareAvailable: false
    signal liveShareRequested(string id)
    readonly property bool liveGallery: !!galleryModel
    readonly property var shotRows: liveGallery ? Array.from(galleryModel.shots) : stateModel.shots
    Component.onCompleted: if (liveGallery) galleryModel.refresh()
    Connections { target: view.galleryModel ?? null; function onTrashed(id) { view.notice="Скриншот перемещён в корзину." } }
    property string shareId: ""
    property int page: 0
    property string pack: ""
    property string currentId: ""
    property string deleteId: ""
    property string notice: ""
    readonly property int pageSize: 16
    readonly property var packs: ["Все сборки"].concat(Array.from(new Set(shotRows.map(s=>s.pack))).sort())
    readonly property var matches: shotRows.filter(shot=>!pack || shot.pack===pack)
    readonly property int pages: Math.max(1,Math.ceil(matches.length/pageSize))
    readonly property var visibleShots: matches.slice(page*pageSize,(page+1)*pageSize)
    readonly property var shot: shotRows.find(s=>s.id===currentId) || null
    onPagesChanged: page=Math.min(page,pages-1)
    spacing: 10

    function choosePack(name: string) {
        pack=name==="Все сборки" ? "" : name
        page=0; notice=""
    }
    function pageBy(delta: int) { page=Math.max(0,Math.min(pages-1,page+delta)) }
    function reveal(id: string) {
        if (liveGallery) {
            notice = galleryModel.reveal(id) ? "" : "Папка снимка пока недоступна."
            return
        }
        notice="В предпросмотре снимки встроены в приложение. Папка игрока не открывается."
    }
    function openShot(id: string) {
        const candidate=shotRows.find(s=>s.id===id)
        if (!candidate || !candidate.art) { notice="Не удалось открыть изображение."; return }
        notice=""; currentId=id; viewer.open()
    }
    function askShare(id: string) {
        if (!signedIn || (!liveGallery && !friends.friends.length) || !shotRows.some(s=>s.id===id && !!s.art)) return
        if (liveGallery) { if (liveShareAvailable) liveShareRequested(id); return }
        shareId=id; friendPicker.currentIndex=0; shareDialog.open()
    }
    function sharePreview() {
        const sample=shotRows.find(s=>s.id===shareId)
        const target=friends.friends[friendPicker.currentIndex]
        if (liveGallery || !shareDialog.visible || !signedIn || !sample || !target) return
        friends.sendScreenshot(target.id,sample)
        notice="Тестовая карточка добавлена в переписку. Файл не отправлен."
        shareDialog.close()
    }
    function askDelete(id: string) {
        if ((liveGallery && galleryModel.busy) || !shotRows.some(s=>s.id===id)) return
        deleteId=id
        confirm.open()
    }
    function deletePreviewShot() {
        if (!confirm.visible || !deleteId) return
        if (liveGallery) {
            if (galleryModel.moveToTrash(deleteId)) { notice=""; confirm.close() }
            return
        }
        if (deleteId===currentId && viewer.visible) viewer.close()
        stateModel.trash(deleteId)
        if (pack && !packs.includes(pack)) choosePack("")
        confirm.close()
        notice="Тестовый снимок скрыт. Файлы не удалены."
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: galleryBanner.implicitHeight + 24
        radius: 13; color: view.theme[4]; border.color: view.theme[7]
        RowLayout {
            id: galleryBanner
            anchors.fill: parent; anchors.margins: 12
            spacing: 10
            Rectangle {
                Layout.preferredHeight: 34; Layout.preferredWidth: 34
                radius: 9; color: view.theme[11]
                LibraryGlyph { anchors.centerIn: parent; width: 18; height: 18; name: "Folder"; ink: view.theme[16] }
            }
            ColumnLayout {
                Layout.fillWidth: true; spacing: 5
                Copy { text: "MINECRAFT JAVA"; color: view.theme[16]; font.bold: true; font.letterSpacing: 1.2; font.pixelSize: 10 }
                Title { id: screenshotsHeading; text: "Скриншоты"; font.pixelSize: 25; font.letterSpacing: -.65; transform: HeadingShift { watched: screenshotsHeading } }
                Copy { text: view.liveGallery ? "Кадры из папок сборок Minecraft Java." : "Галерея сборок Minecraft Java. Ниже тестовые снимки." }
            }
            Label {
                visible: view.matches.length > 0
                text: view.matches.length.toLocaleString(Qt.locale("ru_RU"), 'f', 0)
                color: view.theme[14]; font.bold: true
                leftPadding: 8; rightPadding: 8; topPadding: 5; bottomPadding: 5
                background: Rectangle { radius: 8; color: view.theme[11] }
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true; spacing: 8
        WpfSettingsChoice { theme: view.theme;
            id: packsBox
            objectName: "screenshotPackFilter"
            model: view.packs
            currentIndex: Math.max(0,view.packs.indexOf(view.pack))
            Layout.preferredWidth: 172; Layout.preferredHeight: 34; Layout.alignment: Qt.AlignTop
            leftPadding: 10; rightPadding: 26
            indicator: LibraryGlyph { name: "ChevronDown"; ink: view.theme[15]; width: 15; height: 15; x: parent.width-23; anchors.verticalCenter: parent.verticalCenter }
            background: Rectangle { radius: 8; color: view.theme[4]; border.color: packsBox.activeFocus ? view.theme[16] : view.theme[5] }
            Accessible.name: "Фильтр по сборке"
            palette.button: view.theme[4]; palette.buttonText: view.theme[14]
            onActivated: view.choosePack(currentText)
        }
        WButton {
            objectName: "galleryRefreshButton"; theme: view.theme; text: "Обновить"; wpfGlyph: "Refresh"
            implicitHeight: 34; implicitWidth: Math.ceil(implicitContentWidth + leftPadding + rightPadding + 2); font.pixelSize: 12; font.weight: Font.DemiBold
            enabled: !view.liveGallery || !view.galleryModel.busy
            onClicked: {
                view.page=0
                if (view.liveGallery) { view.notice=""; view.galleryModel.refresh() }
                else view.notice="Тестовая галерея обновлена."
            }
        }
        Item { Layout.fillWidth: true }
    }
    Copy { text: view.notice || (view.liveGallery ? (view.galleryModel.notice || (view.galleryModel.busy ? "Ищем скриншоты в папках сборок…" : "")) : "") ||
                 (view.matches.length ? "Скриншотов: "+view.matches.length : "Скриншотов пока нет. Сделай снимок клавишей F2 в Minecraft Java.") }

    GridLayout {
        id: gallery
        objectName: "screenshotCards"
        Layout.fillWidth: true
        columns: Math.max(1,Math.min(4,Math.floor(width/233)))
        columnSpacing: 10; rowSpacing: 9
        Repeater {
            model: view.visibleShots
            delegate: Rectangle {
                id: card
                required property var modelData
                Layout.fillWidth: true; Layout.preferredWidth: 225
                Layout.preferredHeight: Math.max(245, shotMetadata.implicitHeight + 94)
                radius: 11; border.color: view.theme[5]; color: view.theme[3]
                ColumnLayout {
                    id: shotMetadata
                    anchors.fill: parent; anchors.margins: 8; spacing: 5
                    WButton {
                        id: thumb
                        objectName: "galleryThumb-" + card.modelData.id
                        Layout.fillWidth: true; Layout.fillHeight: true
                        theme: view.theme; padding: 2
                        Accessible.name: "Открыть скриншот: " + card.modelData.filename
                        contentItem: Item {
                            clip: true
                            Image { id: thumbImage; anchors.fill: parent; source: card.modelData.art; fillMode: Image.PreserveAspectCrop; cache: !view.liveGallery; sourceSize.width: 360; asynchronous: true }
                            Label { anchors.centerIn: parent; visible: !card.modelData.art || thumbImage.status===Image.Error; text: "Нет превью"; color: view.theme[15] }
                        }
                        onClicked: view.openShot(card.modelData.id)
                    }
                    Title { text: card.modelData.pack; textFormat: Text.PlainText; font.pixelSize: 12; elide: Text.ElideRight; wrapMode: Text.Wrap; maximumLineCount: 2; WitherHint { visible: packHover.hovered && parent.truncated; text: card.modelData.pack } HoverHandler { id: packHover } }
                    Copy { text: card.modelData.filename; textFormat: Text.PlainText; font.pixelSize: 11; elide: Text.ElideMiddle; wrapMode: Text.NoWrap; WitherHint { visible: fileHover.hovered && parent.truncated; text: card.modelData.filename } HoverHandler { id: fileHover } }
                    Copy { text: card.modelData.when+" · "+card.modelData.size; font.pixelSize: 10 }
                    Flow {
                        Layout.fillWidth: true; spacing: 4
                        WButton {
                            theme: view.theme; text: "Поделиться"; visible: !view.liveGallery || view.liveShareAvailable
                            enabled: view.signedIn && !!card.modelData.art && thumbImage.status!==Image.Error && (view.liveGallery || !!view.friends.friends.length)
                            implicitHeight: 27; leftPadding: 6; rightPadding: 6; font.pixelSize: 10
                            onClicked: view.askShare(card.modelData.id)
                        }
                        WButton { theme: view.theme; text: "Показать в папке"; implicitHeight: 27; leftPadding: 6; rightPadding: 6; font.pixelSize: 10; onClicked: view.reveal(card.modelData.id) }
                        WButton { objectName: "galleryDelete-" + card.modelData.id; enabled: !view.liveGallery || !view.galleryModel.busy; theme: view.theme; softDanger: true; text: "Удалить"; implicitHeight: 27; leftPadding: 6; rightPadding: 6; font.pixelSize: 10; onClicked: view.askDelete(card.modelData.id) }
                    }
                }
            }
        }
    }
    RowLayout {
        visible: view.pages>1; Layout.fillWidth: true
        WButton { theme: view.theme; text: "Назад"; enabled: view.page>0; onClicked: view.pageBy(-1) }
        Label { text: (view.page+1)+" / "+view.pages; color: view.theme[15] }
        WButton { theme: view.theme; text: "Дальше"; enabled: view.page+1<view.pages; onClicked: view.pageBy(1) }
    }
    Dialog {
        id: viewer
        objectName: "screenshotViewer"
        parent: Overlay.overlay; anchors.centerIn: parent
        width: Math.min(820,parent.width-30); height: Math.min(605,parent.height-30)
        modal: true; focus: true; padding: 12
        background: Rectangle { radius: 14; color: view.theme[3]; border.color: view.theme[5] }
        header: ColumnLayout {
            spacing: 3
            Label { Layout.fillWidth: true; leftPadding: 13; rightPadding: 13; topPadding: 12; text: view.shot?.pack || ""; font.pixelSize: 20; font.bold: true; color: view.theme[14]; elide: Text.ElideRight }
            Label { Layout.fillWidth: true; leftPadding: 13; rightPadding: 13; bottomPadding: 5; text: view.shot?.filename || ""; color: view.theme[15]; elide: Text.ElideRight }
        }
        contentItem: Item {
            Image { id: fullImage; anchors.fill: parent; source: view.shot?.fullArt || view.shot?.art || ""; cache: !view.liveGallery; asynchronous: true; fillMode: Image.PreserveAspectFit }
            Label { anchors.centerIn: parent; visible: view.liveGallery && (fullImage.status===Image.Error || !view.shot); color: view.theme[15]
                text: "Снимок изменён или недоступен. Обновите галерею." }
        }
        footer: RowLayout {
            spacing: 6
            Item { Layout.preferredWidth: 10; Layout.preferredHeight: 51 }
            WButton {
                theme: view.theme; text: "Поделиться с другом"
                visible: view.liveGallery && view.liveShareAvailable
                enabled: view.signedIn && fullImage.status===Image.Ready
                onClicked: { const id=view.currentId; viewer.close(); view.askShare(id) }
            }
            WButton { theme: view.theme; text: "Показать в папке"; onClicked: { view.reveal(view.currentId); viewer.close() } }
            Item { Layout.fillWidth: true }
            WButton { theme: view.theme; text: "Закрыть"; highlightedAction: true; onClicked: viewer.close() }
            Item { Layout.preferredWidth: 10 }
        }
        onClosed: view.currentId=""
    }
    Dialog {
        id: confirm
        objectName: "screenshotDelete"
        parent: Overlay.overlay; anchors.centerIn: parent
        width: Math.min(450,parent.width-28); implicitWidth: 450; modal: true; focus: true; padding: 15
        background: Rectangle { radius: 14; color: view.theme[3]; border.color: view.theme[5] }
        header: Label { padding: 15; text: "Удалить скриншот?"; color: view.theme[14]; font.bold: true; font.pixelSize: 21 }
        contentItem: Label {
            color: view.theme[15]; wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: (view.liveGallery ? "В корзину будет перемещён «" : "Из тестовой галереи исчезнет «") +
                (view.shotRows.find(s=>s.id===view.deleteId)?.filename || "") + "»." +
                (view.liveGallery ? "" : " Ни один файл на ПК не будет удалён.")
        }
        footer: RowLayout {
            spacing: 6
            Item { Layout.fillWidth: true }
            WButton { theme: view.theme; text: "Отмена"; onClicked: confirm.close() }
            WButton { theme: view.theme; text: view.liveGallery ? "В корзину" : "Убрать из галереи"; dangerAction: true; onClicked: view.deletePreviewShot() }
            Item { Layout.preferredWidth: 10; Layout.preferredHeight: 50 }
        }
        onClosed: view.deleteId=""
    }
    Dialog {
        id: shareDialog
        objectName: "screenshotShare"
        parent: Overlay.overlay; anchors.centerIn: parent
        width: Math.min(450,parent.width-28); implicitWidth: 450; modal: true; focus: true; padding: 15
        background: Rectangle { radius: 14; color: view.theme[3]; border.color: view.theme[5] }
        header: Label { padding: 15; text: "Поделиться с другом"; color: view.theme[14]; font.bold: true; font.pixelSize: 21 }
        contentItem: ColumnLayout {
            spacing: 7
            Copy { text: "Кому отправить этот снимок? Будет добавлена только тестовая карточка." }
            WpfSettingsChoice { theme: view.theme; id: friendPicker; Layout.fillWidth: true; model: view.friends.friends.map(p=>p.nick); palette.buttonText: view.theme[14]; palette.button: view.theme[4] }
        }
        footer: RowLayout {
            spacing: 6
            Item { Layout.fillWidth: true }
            WButton { theme: view.theme; text: "Отмена"; onClicked: shareDialog.close() }
            WButton { theme: view.theme; text: "Поделиться"; highlightedAction: true; onClicked: view.sharePreview() }
            Item { Layout.preferredWidth: 10; Layout.preferredHeight: 50 }
        }
        onClosed: view.shareId=""
    }
    component Title: Label { Layout.fillWidth: true; color: view.theme[14]; font.bold: true; font.pixelSize: 16; wrapMode: Text.Wrap }
    component Copy: Label { Layout.fillWidth: true; font.pixelSize: 12; color: view.theme[15]; wrapMode: Text.Wrap }
}
