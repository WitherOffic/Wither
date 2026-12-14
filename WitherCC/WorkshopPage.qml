import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: page
    required property var dialog
    readonly property var theme: dialog.theme
    readonly property var shop: dialog.storeModel
    spacing: 9

    RowLayout {
        Layout.fillWidth: true
        Title { text: "Мастерская профиля"; font.pixelSize: 26 }
        Label { text: page.shop.loaded ? page.shop.coins + (page.shop.live ? " монет" : " тестовых монет") : "—"; color: page.theme[16]; font.bold: true }
    }
    Copy { text: page.shop.live ? "Примеряй бесплатно. Баланс и коллекцию подтверждает Wither." : "Примеряй бесплатно. Покупки в предпросмотре не тратят настоящие монеты." }
    RowLayout {
        Layout.fillWidth: true; visible: page.shop.live && (page.shop.artOnly || !!page.shop.service?.shopNotice)
        Copy { text: page.shop.service?.shopNotice || (page.shop.loaded ? "Сервер не вернул предложения." : "Мастерская не загружена."); Layout.fillWidth: true }
        WButton { theme: page.theme; text: "Обновить"; enabled: !page.shop.busy; onClicked: page.shop.service?.watchShop(true) }
    }
    Copy {
        objectName: "workshopArtOnlyNotice"
        visible: page.shop.artOnly
        text: "Доступен просмотр оформлений. Покупки и коллекция появятся после загрузки витрины."
    }
    GridLayout {
        id: grid
        Layout.fillWidth: true; Layout.fillHeight: true
        columns: page.width>=730 ? 2 : 1
        columnSpacing: 12; rowSpacing: 8

        ColumnLayout {
            Layout.fillWidth: true
            Layout.preferredWidth: grid.columns===2 ? page.width*0.43 : page.width
            Layout.maximumWidth: Layout.preferredWidth
            Layout.alignment: Qt.AlignTop
            spacing: 7
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: grid.columns===1 ? 152 : 237
                radius: 11; border.color: page.theme[5]; color: page.theme[3]; clip: true
                Image {
                    anchors.fill: parent; source: page.dialog.previewBackground
                    asynchronous: true; fillMode: Image.PreserveAspectCrop
                }
                Rectangle { anchors.fill: parent; color: "#68191223"; visible: page.dialog.previewBackground!=="" }
                ColumnLayout {
                    anchors.centerIn: parent; width: parent.width-20; spacing: 5
                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: page.dialog.previewId ? "ПРИМЕРКА · НЕ СОХРАНЕНО" : "НА ПРОФИЛЕ"
                        color: page.dialog.previewBackground ? "#f8eeff" : page.theme[15]
                        font.letterSpacing: 1.1; font.pixelSize: 10
                    }
                    Rectangle {
                        Layout.preferredWidth: grid.columns===1 ? 65 : 106
                        Layout.preferredHeight: width; Layout.alignment: Qt.AlignHCenter
                        radius: 10; color: page.theme[4]
                        Image {
                            anchors.centerIn: parent; width: parent.width*0.62; height: width
                            source: page.dialog.playerFace; fillMode: Image.PreserveAspectFit; smooth: false
                        }
                        WorkshopArt { anchors.fill: parent; asset: page.dialog.previewFrame; decodeWidth: 180 }
                    }
                    Label {
                        Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter
                        text: page.shop.account || "Тестовый игрок"; elide: Text.ElideRight
                        color: page.dialog.previewBackground ? "#fff7ff" : page.theme[14]
                        font.pixelSize: 17; font.bold: true
                    }
                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        RankBadge { level: page.shop.level; Layout.preferredWidth: 24; Layout.preferredHeight: 24 }
                        Label { text: "Уровень " + page.shop.level; color: page.dialog.previewBackground ? "#f1e4ff" : page.theme[15] }
                    }
                }
            }
            Copy { visible: !!page.dialog.previewId; text: (page.dialog.previewOffer?.title || "") + " · монеты не потрачены" }
            WButton { visible: !!page.dialog.previewId; theme: page.theme; text: "Снять примерку"; onClicked: page.dialog.previewId="" }
            GridLayout {
                Layout.fillWidth: true
                columns: 2; columnSpacing: 6; rowSpacing: 6
                Repeater {
                    model: [1,2]
                    delegate: Rectangle {
                        required property int modelData
                        Layout.fillWidth: true; Layout.preferredHeight: 55
                        radius: 8; color: page.theme[3]; border.color: page.theme[5]
                        RowLayout {
                            anchors.fill: parent; anchors.margins: 6; spacing: 4
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 2
                                Copy { text: page.dialog.categories[modelData]; font.pixelSize: 10 }
                                Title { text: page.shop.worn(modelData)?.title || "Ничего"; font.pixelSize: 11; elide: Text.ElideRight; wrapMode: Text.NoWrap }
                            }
                            WButton {
                                visible: !!page.shop.worn(modelData); theme: page.theme
                                text: "×"; Accessible.name: "Снять: " + page.dialog.categories[modelData]
                                implicitWidth: 29; implicitHeight: 28; leftPadding: 6; rightPadding: 6
                                onClicked: page.dialog.unequip(modelData)
                            }
                        }
                    }
                }
            }
            Copy { visible: page.dialog.notice!==""; text: page.dialog.notice }
        }

        ColumnLayout {
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.preferredWidth: grid.columns===2 ? page.width*0.56 : page.width
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                WButton { theme: page.theme; text: "Витрина"; selected: !page.dialog.collection; onClicked: page.dialog.switchCollection(false) }
                WButton { theme: page.theme; text: "Моя коллекция"; selected: page.dialog.collection; onClicked: page.dialog.switchCollection(true) }
            }
            Flow {
                Layout.fillWidth: true; spacing: 4
                Repeater {
                    model: page.dialog.categories
                    delegate: WButton {
                        required property int index
                        required property string modelData
                        theme: page.theme; text: modelData; implicitHeight: 29; font.pixelSize: 11
                        selected: page.dialog.slot===index; onClicked: page.dialog.slot=index
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                WpfSettingsChoice { theme: page.theme;
                    model: page.dialog.rarities; currentIndex: page.dialog.rarity
                    Layout.preferredWidth: 175
                    palette.buttonText: page.theme[14]
                    background: Rectangle { radius: 7; color: page.theme[4]; border.color: page.theme[5] }
                    onActivated: page.dialog.rarity = currentIndex
                }
                Copy { text: page.dialog.filtered.length + " / " + page.dialog.catalog.length; horizontalAlignment: Text.AlignRight }
            }
            Copy {
                visible: !offers.count
                text: page.shop.artOnly && page.dialog.collection ? "Коллекция пока недоступна: нужны данные Wither." : page.dialog.slot>=3 ? "В этой категории пока нет перенесённых предложений." : "В этой категории ничего не найдено."
            }
            GridView {
                id: offers
                objectName: "workshopOfferGrid"
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.minimumHeight: 90; clip: true
                model: page.dialog.filtered
                cellWidth: Math.floor(width / (width >= 420 ? 2 : 1))
                cellHeight: 177
                boundsBehavior: Flickable.StopAtBounds
                reuseItems: true
                ScrollBar.vertical: ScrollBar {}
                onModelChanged: positionViewAtBeginning()
                delegate: Item {
                    id: tile
                    required property var modelData
                    readonly property bool worn: page.dialog.isEquipped(modelData)
                    readonly property bool mine: page.shop.owned(modelData.id)
                    width: offers.cellWidth; height: offers.cellHeight
                    Rectangle {
                        anchors.fill: parent; anchors.rightMargin: 7; anchors.bottomMargin: 7
                        radius: 8; color: tile.worn ? page.theme[13] : page.theme[3]; border.color: tile.worn ? page.theme[16] : page.theme[5]
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 6; spacing: 3
                            Rectangle {
                                Layout.fillWidth: true; Layout.preferredHeight: 65
                                color: page.theme[4]; radius: 6; clip: true
                                WorkshopArt { anchors.fill: parent; asset: tile.modelData.art; cover: tile.modelData.slot===2 }
                            }
                            Copy { text: page.dialog.rarities[tile.modelData.rarity]; font.pixelSize: 10 }
                            Title { text: tile.modelData.title; elide: Text.ElideRight; wrapMode: Text.NoWrap; font.pixelSize: 12 }
                            Copy {
                                text: page.shop.artOnly ? "Предпросмотр" : tile.mine ? (tile.worn ? "На профиле" : "В коллекции") :
                                      (tile.modelData.price===null ? "Награда" : tile.modelData.price+" монет")+" · ур. "+tile.modelData.level
                                font.pixelSize: 10; elide: Text.ElideRight; wrapMode: Text.NoWrap
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                WButton {
                                    visible: !tile.worn; enabled: !!page.shop.account
                                    theme: page.theme; font.pixelSize: 10; leftPadding: 6; rightPadding: 6; implicitHeight: 27
                                    text: page.dialog.previewId===tile.modelData.id ? "Снять примерку" : "Примерить"
                                    Accessible.name: text + ": " + tile.modelData.title
                                    onClicked: page.dialog.tryOffer(tile.modelData.id)
                                }
                                WButton {
                                    visible: !page.shop.artOnly
                                    theme: page.theme; font.pixelSize: 11; leftPadding: 7; rightPadding: 7; implicitHeight: 27
                                    text: tile.worn ? "Надето" : tile.mine ? "Надеть" : tile.modelData.price===null ? "Награда" : tile.modelData.level>page.shop.level ? "Ур. " + tile.modelData.level : tile.modelData.price>page.shop.coins ? "Мало монет" : "Купить"
                                    enabled: !!page.shop.account && !page.shop.busy && !tile.worn && (tile.mine || page.shop.canBuy(tile.modelData.id))
                                    Accessible.name: text + ": " + tile.modelData.title
                                    highlightedAction: enabled
                                    onClicked: { if (tile.mine) page.dialog.equipOffer(tile.modelData.id); else page.dialog.requestBuy(tile.modelData.id) }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    component Title: Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.theme[14]; font.bold: true }
    component Copy: Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.theme[15] }
}
