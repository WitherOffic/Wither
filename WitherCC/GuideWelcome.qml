import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Shapes
import "GuideData.js" as Guide

Popup {
    id: view
    required property var theme
    // Keep the original violet artwork treatment on the default palette only.
    readonly property bool defaultPigments: Qt.colorEqual(theme[16], "#d9b8fa")
    readonly property color backdrop: defaultPigments ? "#241830" : theme[3]
    readonly property color artShade: defaultPigments ? "#2c2039" : theme[3]
    readonly property color lowerShade: defaultPigments ? "#24192c" : theme[4]
    property bool game: true
    property bool complete: false
    property bool motion: true
    signal choice(bool game)
    signal dismissed()
    objectName: "guideWelcome"
    parent: Overlay.overlay
    width: Math.min(740, parent ? parent.width - 32 : 740)
    height: Math.max(346, content.implicitHeight + 50)
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? Math.round((parent.height - height) / 2) : 0
    modal: true
    focus: true
    padding: 0
    closePolicy: Popup.NoAutoClose
    onOpened: primary.forceActiveFocus()
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: view.motion ? 260 : 0; easing.type: Easing.OutCubic } }
    background: Rectangle {
        radius: 16
        clip: true
        objectName: "guideWelcomeBackground"; color: view.backdrop
        Image {
            anchors.fill: parent; anchors.leftMargin: 160; opacity: 0.80; smooth: false
            source: "assets/training/" + (view.game ? view.complete ? "pines-night" : "mountains-sunset" : view.complete ? "desert-night" : "desert-sunset") + ".png"
            fillMode: Image.PreserveAspectCrop
            horizontalAlignment: Image.AlignHCenter
        }
        Rectangle {
            anchors.fill: parent; radius: 16
            gradient: Gradient { orientation: Gradient.Horizontal
                GradientStop { position: .08; color: Qt.alpha(view.artShade,1) }
                GradientStop { position: .34; color: Qt.alpha(view.artShade,245/255) }
                GradientStop { position: .60; color: Qt.alpha(view.artShade,138/255) }
                GradientStop { position: .89; color: Qt.alpha(view.artShade,33/255) }
            }
        }
        Rectangle {
            anchors.fill: parent; radius: 20
            gradient: Gradient { GradientStop { position: .42; color: Qt.alpha(view.lowerShade,0) } GradientStop { position: 1; color: Qt.alpha(view.lowerShade,154/255) } }
        }
        GuidePortal {
            anchors.right: parent.right; anchors.rightMargin: 22; anchors.verticalCenter: parent.verticalCenter
            width: Math.min(330,parent.width * .46); height: 300
            accent: view.theme[16]; motion: view.motion && view.visible
        }
        Rectangle { anchors.fill: parent; color: "transparent"; radius: 16; border.color: view.theme[6] }
    }
    contentItem: Item {
        Keys.onEscapePressed: event => { view.dismissed(); event.accepted = true }
        ColumnLayout {
            id: content
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.leftMargin: 25; anchors.rightMargin: 25; anchors.topMargin: 28; spacing: 8
            Rectangle {
                Layout.preferredHeight: 23; Layout.preferredWidth: kicker.implicitWidth + 16
                radius: 12; color: view.defaultPigments ? "#ad483257" : Qt.alpha(view.theme[12],173/255); border.color: view.defaultPigments ? "#9c8e6e9e" : Qt.alpha(view.theme[6],156/255)
                Label {
                    id: kicker; anchors.centerIn: parent
                    text: view.complete ? (view.game ? "ИГРА · ТУР ЗАВЕРШЁН" : "СЕРВЕРЫ · ТУР ЗАВЕРШЁН") : "ОБУЧЕНИЕ · СЕРВЕРЫ И ИГРА"
                    color: view.defaultPigments ? "#fcfcf9" : view.theme[14]; font.pixelSize: 10
                }
            }
            Label {
                text: view.complete ? (view.game ? "Всё, ты дома." : "Твой мир. Твои правила.") : "Привет! Ты в\nWither."
                color: view.defaultPigments ? "#fff3ff" : view.theme[14]; font.pixelSize: 47; font.bold: true; lineHeight: 52; lineHeightMode: Text.FixedHeight
                Layout.preferredWidth: 430; Layout.topMargin: 5; wrapMode: Text.WordWrap
            }
            Label {
                text: view.complete ? (view.game ? "Теперь можешь открыть свою сборку. Или позвать друга." : "Осталось открыть сервер или добавить свой мир.") :
                      "В самом лучшем лаунчере. По мнению его создателя, конечно."
                color: view.defaultPigments ? "#eed9f1" : view.theme[14]; font.pixelSize: 13; Layout.preferredWidth: 450; wrapMode: Text.WordWrap
            }
            Label {
                text: view.complete ? "Повторить тур: Настройки → Обучение → Начать обучение." :
                      "Два коротких тура по интерфейсу. Выбирай, что сейчас нужно: управлять мирами или играть."
                color: view.defaultPigments ? "#e5c9e8" : view.theme[15]; font.pixelSize: 11; Layout.preferredWidth: 385; wrapMode: Text.WordWrap
            }
            RowLayout {
                Layout.fillWidth: true; Layout.topMargin: 3; spacing: 7
                Rectangle {
                    Layout.preferredWidth: 24; Layout.preferredHeight: 24; radius: 7; color: view.defaultPigments ? "#b3392b48" : Qt.alpha(view.theme[12],179/255); border.color: view.theme[6]
                    Shape {
                        anchors.centerIn: parent; width: 12; height: 12; transform: Scale { xScale: .5; yScale: .5 }
                        ShapePath { strokeColor: view.theme[16]; strokeWidth: 1.7; fillColor: "transparent"; PathSvg { path: view.complete ? "M4,12 L9,17 L20,6" : Guide.paths.Cube } }
                    }
                }
                Label { text: "WITHER"; color: view.defaultPigments ? "#f1ddff" : view.theme[14]; font.bold: true; font.pixelSize: 10 }
            }
            RowLayout {
                Layout.fillWidth: true; Layout.topMargin: 7; spacing: 8
                WButton {
                    id: primary; objectName: "guideWelcomePrimary"; theme: view.theme; highlightedAction: true
                    text: view.game ? view.complete ? "Открыть библиотеку" : "Играть и звать друзей" :
                                      view.complete ? "Открыть серверы" : "Управлять сервером"
                    onClicked: view.choice(view.game)
                    KeyNavigation.tab: alternate
                }
                WButton {
                    id: alternate; objectName: "guideWelcomeAlternate"; theme: view.theme
                    text: view.game ? view.complete ? "Изучить серверы" : "Управлять сервером" :
                                      view.complete ? "Изучить игру" : "Играть и звать друзей"
                    onClicked: view.choice(!view.game)
                    KeyNavigation.tab: dismiss
                }
                WButton { id: dismiss; theme: view.theme; flatRail: true; text: "Пропустить"; onClicked: view.dismissed(); KeyNavigation.tab: primary }
                Item { Layout.fillWidth: true }
            }
        }
    }
}
