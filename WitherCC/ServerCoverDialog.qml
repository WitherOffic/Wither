import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "ServerCoverData.js" as CoverData

WDialog {
    id: view
    header: null
    property string serverName: ""
    property string currentCover: ""
    readonly property string currentCoverName: covers.find(c => c.id === currentCover)?.name ?? ""
    property int selected: 2
    property int phase: 5
    readonly property var covers: CoverData.covers
    readonly property var phaseNames: ["Рассвет", "Утро", "Полдень", "После полудня", "Золотой час", "Закат", "Сумерки", "Восход луны", "Глубокая ночь", "Перед рассветом"]
    readonly property var artPhases: ["dawn", "day", "day", "day", "day", "sunset", "sunset", "night", "night", "dawn"]
    readonly property string previewSource: artSource(covers[selected].id, artPhases[phase])
    signal coverApplied(string id, string label)
    function artSource(key, light) { return "assets/server/covers/" + key + "/" + light + ".jpg" }
    function showFor(key: string, label: string) {
        cycle.stop(); serverName = label; phase = 5
        currentCover = key
        selected = Math.max(0, covers.findIndex(c => c.id === key))
        open()
    }
    function applyChoice() { const picked = covers[selected]; coverApplied(picked.id, picked.name); close() }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(1080, parent ? parent.width - 26 : 1080)
    height: Math.min(706, parent ? parent.height - 26 : 706)
    modal: true
    focus: true
    padding: 18
    closePolicy: Popup.CloseOnEscape
    onClosed: cycle.stop()
    background: Rectangle { radius: 15; color: view.theme[0]; border.color: view.theme[6] }
    Timer { id: cycle; interval: 1300; repeat: true; onTriggered: view.phase = (view.phase + 1) % view.phaseNames.length }
    component Head: Label { Layout.fillWidth: true; color: view.theme[14]; font.weight: Font.DemiBold; wrapMode: Text.WordWrap }
    component Note: Label { Layout.fillWidth: true; color: view.theme[15]; wrapMode: Text.WordWrap }
    contentItem: ColumnLayout {
        spacing: 9
        Head { text: "Сменить обложку"; font.pixelSize: 28 }
        Note { text: view.serverName }
        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 12
            ColumnLayout {
                Layout.preferredWidth: view.width * 0.34; Layout.minimumWidth: 140; Layout.fillHeight: true
                Head { text: "Готовые обложки" }
                ScrollView {
                    id: coverScroll
                    Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
                    GridLayout {
                        width: coverScroll.availableWidth; columns: width < 220 ? 1 : 2; columnSpacing: 7; rowSpacing: 7
                        Repeater {
                            model: view.covers
                            delegate: WButton {
                                id: tile
                                required property int index
                                required property var modelData
                                Layout.fillWidth: true; Layout.preferredWidth: 120; Layout.preferredHeight: 77
                                theme: view.theme; text: modelData.name; selected: index === view.selected
                                onClicked: view.selected = index
                                contentItem: ColumnLayout {
                                    spacing: 4
                                    Image {
                                        Layout.fillWidth: true; Layout.preferredHeight: 47
                                        fillMode: Image.PreserveAspectCrop; clip: true; asynchronous: true
                                        source: view.artSource(tile.modelData.id, "sunset"); sourceSize.width: 250
                                    }
                                    Label { Layout.fillWidth: true; color: view.theme[14]; text: tile.text; elide: Text.ElideRight }
                                }
                            }
                        }
                    }
                }
            }
            ScrollView {
                id: previewScroll
                Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
                ColumnLayout {
                    width: previewScroll.availableWidth
                    Head { text: view.covers[view.selected].name; font.pixelSize: 21 }
                    Note { text: view.covers[view.selected].description }
                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: Math.min(258, width / 2.8)
                        radius: 9; color: view.theme[4]
                        Image {
                            objectName: "serverCoverImage"
                            anchors.fill: parent; fillMode: Image.PreserveAspectFit; asynchronous: true
                            Accessible.name: "Пейзаж выбранной обложки"; source: view.previewSource
                        }
                    }
                    Flow {
                        Layout.fillWidth: true; spacing: 6
                        Repeater {
                            model: [{name:"Рассвет",phase:0}, {name:"День",phase:2}, {name:"Закат",phase:5}, {name:"Ночь",phase:8}]
                            WButton {
                                required property var modelData
                                theme: view.theme; text: modelData.name; selected: view.phase === modelData.phase
                                onClicked: { cycle.stop(); view.phase = modelData.phase }
                            }
                        }
                        WButton { theme: view.theme; text: cycle.running ? "Остановить цикл" : "Запустить цикл"; onClicked: cycle.running ? cycle.stop() : cycle.start() }
                    }
                    Slider {
                        Layout.fillWidth: true; from: 0; to: 9; stepSize: 1; snapMode: Slider.SnapAlways; value: view.phase
                        Accessible.name: "Фаза дня"; onMoved: { cycle.stop(); view.phase = Math.round(value) }
                    }
                    Note { text: "Зима · " + view.phaseNames[view.phase] + " · " + (view.phase + 1) + " / 10" }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Note { text: "Установлена · " + view.currentCoverName; visible: view.currentCoverName !== "" }
            WButton { theme: view.theme; text: "Отмена"; onClicked: view.close() }
            WButton { theme: view.theme; text: "Применить обложку"; highlightedAction: true; onClicked: view.applyChoice() }
        }
    }
}

