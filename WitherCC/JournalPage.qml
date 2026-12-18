import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs as Native
import "LibraryArtwork.js" as Wpf

ColumnLayout {
    id: view
    objectName: "journalPage"
    required property var theme
    required property var stateModel
    required property var report
    property int channel: 0
    property bool important: false
    property string query: ""
    property string selectedKey: ""
    property string notice: ""
    property string pendingReport: ""
    readonly property var entries: stateModel.emptyFixture ? [] : stateModel.journal.filter(row=>row.channel===channel)
    readonly property var selected: entries.find(row=>row.id===selectedKey) || entries[0] || null
    readonly property string visibleText: {
        const input=query.trim().toLowerCase()
        return selected ? selected.text.split("\n").filter(line=>
            (!important || /WARN|ERROR|FATAL|SEVERE|Exception|ошибка/i.test(line)) &&
            (!input || line.toLowerCase().includes(input))).join("\n") : ""
    }
    readonly property string cleanText: visibleText ? report.clean(visibleText) : ""
    spacing: 12

    function chooseChannel(next: int) {
        if (next<0 || next>=stateModel.channels.length || channel===next) return
        selectedKey=""; channel=next; notice=""
    }
    function chooseEntry(key: string) {
        if (!entries.some(row=>row.id===key)) return
        selectedKey=key; notice=""
    }
    function prepareReport() {
        if (!cleanText) return
        pendingReport=cleanText
        reportDialog.open()
    }
    function openPreferences() {
        detailChoice.currentIndex=stateModel.detail
        retentionChoice.currentIndex=stateModel.retention
        crash.checked=stateModel.showCrash
        preferences.open()
    }
    function savePreferences() {
        stateModel.detail=detailChoice.currentIndex
        stateModel.retention=retentionChoice.currentIndex
        stateModel.showCrash=crash.checked
        notice="Тестовые настройки журналов сохранены."
        preferences.close()
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: journalBanner.implicitHeight + 24
        radius: 13; color: view.theme[4]; border.color: view.theme[7]
        RowLayout {
            id: journalBanner
            anchors.fill: parent; anchors.margins: 12
            spacing: 10
            Rectangle {
                Layout.preferredHeight: 34; Layout.preferredWidth: 34
                Layout.alignment: Qt.AlignVCenter
                radius: 9; color: view.theme[11]
                LibraryGlyph { anchors.centerIn: parent; width: 18; height: 18; name: "Terminal"; ink: view.theme[16] }
            }
        ColumnLayout {
            id: journalHeading
            transform: HeadingShift { watched: journalHeading }
            Layout.fillWidth: true; spacing: 7
            Copy { text: "ИГРА / ДИАГНОСТИКА"; color: view.theme[16]; font.bold: true; font.pixelSize: 10; font.letterSpacing: 1.2 }
            Title { objectName: "JournalSection"; text: "Журналы"; font.pixelSize: 25; font.letterSpacing: -.65 }
            Copy { text: "Запуски, ошибки и события клиента, сервера и лаунчера." }
        }
        Command { objectName: "journalSettingsButton"; text: "Настройки журналов"; wpfGlyph: "Settings"; implicitHeight: 36; onClicked: view.openPreferences() }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Rectangle {
            implicitWidth: channels.implicitWidth+6; implicitHeight: 35; radius: 9
            color: view.theme[4]; border.color: view.theme[7]
            Row {
                id: channels; anchors.centerIn: parent
                Repeater {
                    model: view.stateModel.channels
                    delegate: Command {
                        required property int index
                        required property string modelData
                        text: modelData; selected: view.channel===index; flatRail: true; implicitHeight: 29
                        onClicked: view.chooseChannel(index)
                    }
                }
            }
        }
        Item { Layout.fillWidth: true }
        Label { text: "Журналы только на ПК"; color: view.theme[14]; font.pixelSize: 11
            leftPadding: 8; rightPadding: 8; topPadding: 4; bottomPadding: 4
            background: Rectangle { radius: 12; color: view.theme[11]; border.color: view.theme[7] }
        }
    }
    GridLayout {
        id: grid
        objectName: "journalColumns"
        Layout.fillWidth: true
        columns: 2
        Layout.topMargin: 1
        columnSpacing: 12; rowSpacing: 9
        Card {
            Layout.preferredWidth: (view.width-12)*.44/1.44
            Layout.maximumWidth: Layout.preferredWidth; Layout.alignment: Qt.AlignTop
            Title { text: "Недавние события"; Layout.bottomMargin: 5 }
            Rule {}
            Copy { visible: !view.entries.length; text: "Записей пока нет." }
            Repeater {
                model: view.entries
                delegate: WButton {
                    id: entry
                    required property var modelData
                    Layout.fillWidth: true; Layout.minimumHeight: 50; Layout.preferredHeight: Math.max(50, implicitContentHeight + topPadding + bottomPadding)
                    theme: view.theme; selected: view.selected?.id===modelData.id
                    Accessible.name: modelData.title + ", " + modelData.when
                    contentItem: ColumnLayout {
                        spacing: 2
                        Label { Layout.fillWidth: true; text: entry.modelData.title; color: view.theme[14]; font.bold: true; wrapMode: Text.Wrap }
                        Label { Layout.fillWidth: true; text: entry.modelData.when+" · "+entry.modelData.tag; color: view.theme[15]; font.pixelSize: 10; wrapMode: Text.WordWrap }
                    }
                    onClicked: view.chooseEntry(modelData.id)
                }
            }
        }
        Card {
            Layout.preferredWidth: (view.width-12)/1.44
            Layout.alignment: Qt.AlignTop
            GridLayout {
                id: detailHeader
                objectName: "journalDetailHeader"
                Layout.fillWidth: true; Layout.topMargin: -5; Layout.bottomMargin: 2
                columns: width < 465 ? 1 : 2
                columnSpacing: 10; rowSpacing: 7
                Title { text: "Просмотр журнала" }
                Flow {
                    objectName: "journalDetailActions"
                    Layout.preferredWidth: Math.min(detailHeader.width, copyJournal.implicitWidth + reportJournal.implicitWidth + spacing)
                    Layout.preferredHeight: childrenRect.height
                    Layout.alignment: detailHeader.columns===1 ? Qt.AlignLeft : Qt.AlignRight
                    spacing: 8
                Command {
                    id: copyJournal; objectName: "journalCopyButton"; text: "Копировать"; wpfGlyph: "Copy"; implicitHeight: 32; enabled: !!view.cleanText
                    onClicked: view.notice=view.report.copyReport(view.visibleText) ? "Журнал скопирован." : "Не удалось скопировать журнал."
                }
                Command { id: reportJournal; objectName: "journalReportButton"; text: "Скачать отчёт"; wpfGlyph: "TrayDownload"; implicitHeight: 32; enabled: !!view.cleanText; onClicked: view.prepareReport() }
                }
            }
            Rule {}
            Copy { text: view.selected ? view.selected.title+" · "+view.selected.when : "Выберите запись журнала." }
            Flow {
                Layout.fillWidth: true; spacing: 5
                Command { text: "Всё"; selected: !view.important; onClicked: view.important=false }
                Command { text: "Важное"; selected: view.important; onClicked: view.important=true }
                TextField {
                    objectName: "journalQuery"
                    width: 190; height: 34; font.pixelSize: 12
                    placeholderText: "Поиск по логу"; Accessible.name: placeholderText
                    text: view.query; onTextEdited: view.query=text
                    color: view.theme[14]; placeholderTextColor: view.theme[15]; selectByMouse: true
                    background: Rectangle { radius: 7; color: view.theme[4]; border.color: parent.activeFocus ? view.theme[16] : view.theme[5] }
                }
            }
            ScrollView {
                Layout.fillWidth: true; Layout.minimumHeight: 190; Layout.preferredHeight: 190
                contentWidth: availableWidth
                clip: true
                background: Rectangle { color: Wpf.tone(view.theme,"#191522"); radius: 8; border.color: view.theme[5] }
                TextArea {
                    id: journalText
                    objectName: "journalText"
                    text: view.visibleText; readOnly: true; selectByMouse: true; wrapMode: Text.Wrap
                    Keys.onPressed: event => {
                        if (event.matches(StandardKey.Copy)) {
                            event.accepted=true
                            if (view.report.copyReport(journalText.selectedText || view.visibleText)) view.notice="Журнал скопирован."
                        }
                    }
                    color: view.theme[14]; font.family: Qt.platform.os === "osx" ? "Menlo" : "monospace"; font.pixelSize: 11
                    Accessible.name: "Содержимое журнала"
                }
            }
            Copy { visible: !!view.selected && !view.visibleText; text: "Нет строк по этому фильтру." }
            Copy { text: "При копировании и сохранении отчёта скрываются токены, адреса и локальные пути."; font.pixelSize: 10 }
            Copy { visible: !!view.notice; text: view.notice; color: view.theme[16] }
        }
    }

    Dialog {
        id: reportDialog
        objectName: "journalReportDialog"
        parent: Overlay.overlay; anchors.centerIn: parent
        width: Math.min(640,parent.width-30); implicitWidth: 640
        modal: true; focus: true; padding: 14
        background: Rectangle { color: view.theme[3]; radius: 13; border.color: view.theme[5] }
        header: Label { padding: 15; text: "Очищенный отчёт"; color: view.theme[14]; font.bold: true; font.pixelSize: 21 }
        contentItem: ScrollView {
            implicitHeight: 215; clip: true; contentWidth: availableWidth
            TextArea { text: view.pendingReport; color: view.theme[14]; readOnly: true; selectByMouse: true; wrapMode: Text.Wrap; font.family: Qt.platform.os === "osx" ? "Menlo" : "monospace"; font.pixelSize: 11 }
        }
        footer: RowLayout {
            spacing: 6
            Item { Layout.fillWidth: true }
            WButton { theme: view.theme; text: "Закрыть"; onClicked: reportDialog.close() }
            WButton {
                theme: view.theme; text: "Сохранить TXT"; highlightedAction: true
                onClicked: picker.open()
            }
            Item { Layout.preferredWidth: 12; Layout.preferredHeight: 50 }
        }
    }
    Native.FileDialog {
        id: picker
        title: "Сохранить очищенный отчёт"
        fileMode: Native.FileDialog.SaveFile
        defaultSuffix: "txt"
        nameFilters: ["Текстовый журнал (*.txt)"]
        onAccepted: {
            view.notice=view.report.saveReport(selectedFile,view.pendingReport) ? "Очищенный отчёт сохранён." : "Не удалось сохранить отчёт."
            reportDialog.close()
        }
    }
    Dialog {
        id: preferences
        objectName: "journalPreferences"
        parent: Overlay.overlay; anchors.centerIn: parent
        width: Math.min(460,parent.width-24); implicitWidth: 460
        modal: true; focus: true; padding: 14
        background: Rectangle { color: view.theme[3]; radius: 13; border.color: view.theme[5] }
        header: Label { padding: 15; text: "Настройки журналов"; color: view.theme[14]; font.bold: true; font.pixelSize: 21 }
        contentItem: ColumnLayout {
            spacing: 7
            Copy { text: "Клиент, сервер и лаунчер ведут отдельные журналы." }
            Copy { text: "Подробность" }
            WpfSettingsChoice { theme: view.theme; id: detailChoice; objectName: "journalDetail"; Layout.fillWidth: true; model: ["Предупреждения и ошибки","Обычная","С отладочными строками"]; palette.buttonText: view.theme[14]; palette.button: view.theme[4] }
            Copy { text: "Хранить архивы" }
            WpfSettingsChoice { theme: view.theme; id: retentionChoice; Layout.fillWidth: true; model: ["Без ограничения срока","7 дней","14 дней","30 дней"]; palette.buttonText: view.theme[14]; palette.button: view.theme[4] }
            WitherCheck { theme: view.theme; id: crash; text: "Открывать окно при вылете"; palette.windowText: view.theme[14] }
            Copy { text: "Настройки действуют только в предпросмотре." }
        }
        footer: RowLayout {
            spacing: 6
            Item { Layout.fillWidth: true }
            WButton { theme: view.theme; text: "Отмена"; onClicked: preferences.close() }
            WButton { theme: view.theme; text: "Сохранить"; highlightedAction: true; onClicked: view.savePreferences() }
            Item { Layout.preferredWidth: 12; Layout.preferredHeight: 50 }
        }
    }
    component Command: WButton {
        theme: view.theme; font.pixelSize: 12; font.weight: Font.DemiBold
        implicitWidth: Math.ceil(implicitContentWidth + leftPadding + rightPadding + 2)
        topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
    }
    component Rule: Rectangle {
        Layout.fillWidth: true; Layout.preferredHeight: 1
        Layout.leftMargin: -14; Layout.rightMargin: -14; Layout.bottomMargin: 5; color: view.theme[5]
    }
    component Card: Rectangle {
        default property alias body: layout.data
        Layout.fillWidth: true; implicitHeight: layout.implicitHeight+30
        radius: 15; color: view.theme[3]; border.color: view.theme[5]
        ColumnLayout { id: layout; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 15; spacing: 7 }
    }
    component Title: Label { Layout.fillWidth: true; color: view.theme[14]; font.bold: true; font.pixelSize: 14; wrapMode: Text.Wrap }
    component Copy: Label { Layout.fillWidth: true; color: view.theme[15]; font.pixelSize: 12; wrapMode: Text.Wrap }
}
