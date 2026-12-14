import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "ProgressLogic.js" as Progress
import "WorkshopCatalog.js" as Cosmetics

Dialog {
    id: view
    required property var theme
    property string mode: "public"
    property string friendBackdrop: ""
    property string nickname: "Тестовый игрок"
    objectName: "profileDialog"
    property int slot: 0
    property int rarity: 0
    property bool collection: false
    required property string previewAccount
    required property int previewLevel
    property url playerFace: ""
    property var friendData: null
    property var service: null
    property bool livePublic: false
    readonly property var publicData: livePublic ? (service?.publicFriend || ({})) : friendData
    readonly property bool publicContent: livePublic ? !!publicData?.nick : !publicData?.privateProfile
    readonly property bool publicFounderFrame: publicContent && publicData?.cosmetics?.frame==="founder-frame"
    readonly property bool publicFounderName: publicContent && publicData?.cosmetics?.nickname==="nick-founder"
    readonly property bool publicFounderSeal: publicFounderFrame || publicFounderName
    function publicArt(kind: string, slot: int): string {
        const key=publicData?.cosmetics?.[kind]
        return key ? (Cosmetics.items.find(item => item.id===key && item.slot===slot)?.art || "") : ""
    }

    property string previewId: ""
    property string purchaseId: ""
    property int purchasePrice: 0
    property bool liveWorkshop: false
    property string notice: ""
    property bool allAchievements: false
    readonly property var earned: publicData?.privateProfile ? [] : Progress.known(publicData?.awards || [])
    readonly property alias storeModel: store
    WorkshopStore { id: store; account: view.previewAccount; previewLevel: view.previewLevel; live: view.liveWorkshop; service: view.service }
    readonly property var catalog: store.displayCatalog
    readonly property var previewOffer: store.findForPreview(previewId)
    readonly property var purchaseOffer: store.find(purchaseId)
    property var confirmedOutfit: ({})
    readonly property var outfit: liveWorkshop && previewAccount ? confirmedOutfit : ({})
    function equippedArt(slot: int): string {
        if (!liveWorkshop) return store.worn(slot)?.art || ""
        const key = outfit[slot]
        return key ? (Cosmetics.items.find(item => item.id===key && item.slot===slot)?.art || "") : ""
    }
    readonly property string equippedBackground: equippedArt(2)
    readonly property string equippedFrame: equippedArt(1)
    readonly property string previewBackground: previewOffer?.slot===2 ? previewOffer.art : equippedBackground
    readonly property string previewFrame: previewOffer?.slot===1 ? previewOffer.art : equippedFrame
    readonly property bool workshop: mode === "workshop"
    readonly property var categories: ["Всё", "Рамки", "Фоны", "Аксессуары", "Эффекты", "Ники"]
    readonly property var rarities: ["Любая редкость", "Обычная", "Редкая", "Эпическая", "Легендарная", "Мифическая", "Особая"]
    readonly property var filtered: catalog.filter(c=>(!slot || c.slot===slot) && (!rarity || c.rarity===rarity) && (!collection || store.owned(c.id)))
    function isEquipped(item: var): bool { return store.worn(item.slot)?.id===item.id }
    function tryOffer(id: string) {
        const item=store.findForPreview(id)
        if (!store.account || !item || isEquipped(item)) return
        previewId=previewId===id ? "" : id
    }
    function equipOffer(id: string) {
        if (store.equip(id)) { previewId=""; if (!store.live) notice="Оформление надето." }
    }
    function unequip(slot: int) { store.remove(slot); previewId=""; if (!store.live) notice="Оформление снято." }
    function requestBuy(id: string) {
        if (purchase.visible || !store.canBuy(id)) return
        purchaseId=id
        purchasePrice=store.find(id).price
        purchase.open()
    }
    function confirmBuy() {
        if (!purchase.visible) return
        if (store.buy(purchaseId,purchasePrice)) { if (!store.live) notice="Куплено. Можно надеть из коллекции."; previewId="" }
        purchase.close()
    }
    function switchCollection(mine: bool) { collection=mine; previewId="" }
    function resetControls() { slot=0; rarity=0; collection=false; previewId=""; notice=""; allAchievements=false }
    onPreviewAccountChanged: {
        resetControls()
        if (purchase && purchase.visible) purchase.close()
        if (visible && ((liveWorkshop && workshop) || livePublic)) close()
    }
    Dialog {
        id: purchase
        objectName: "workshopPurchase"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(440, parent.width-32); implicitWidth: 440
        modal: true; padding: 18
        closePolicy: Popup.CloseOnEscape
        background: Rectangle { radius: 13; color: view.theme[3]; border.color: view.theme[6] }
        header: Label { padding: 16; text: "Подтвердить покупку"; color: view.theme[14]; font.bold: true; font.pixelSize: 21 }
        contentItem: Label {
            objectName: "workshopPurchaseSummary"
            color: view.theme[15]; wrapMode: Text.Wrap
            text: view.purchaseOffer ? "«" + view.purchaseOffer.title + "» за " + view.purchasePrice + (store.live ? " монет." : " тестовых монет.") : ""
        }
        footer: RowLayout {
            spacing: 7
            Item { Layout.fillWidth: true }
            WButton { theme: view.theme; text: "Отмена"; onClicked: purchase.close() }
            WButton { theme: view.theme; text: "Купить"; highlightedAction: true; onClicked: view.confirmBuy() }
            Item { Layout.preferredWidth: 12; Layout.preferredHeight: 52 }
        }
        onClosed: view.purchaseId=""
    }
    onOpened: if (workshop && liveWorkshop) service?.watchShop(true)
    modal: true
    closePolicy: Popup.CloseOnEscape
    width: Math.min(workshop ? 1040 : livePublic ? 580 : 705, parent.width - 32)
    height: Math.min(workshop ? 822 : livePublic ? (publicLoader.item?.desiredHeight || 36)+176 : 620, parent.height - 32)
    x: (parent.width - width) / 2
    y: (parent.height - height) / 2
    padding: view.livePublic ? 19 : 14
    topPadding: view.livePublic ? 6 : 14
    onClosed: { if (workshop && liveWorkshop) service?.watchShop(false); if (livePublic && service) service.closePublicFriend(); livePublic=false; previewId=""; allAchievements=false; if (purchase && purchase.visible) purchase.close() }
    background: Rectangle { radius: view.livePublic ? 18 : 15; color: view.theme[view.livePublic ? 8 : 4]; border.color: view.theme[6] }
    header: Rectangle {
        implicitHeight: view.livePublic ? 102 : 50
        color: view.livePublic ? "transparent" : view.theme[10]
        radius: 13
        Rectangle {
            visible: view.livePublic; x: 19; y: 16; width: 41; height: 41; radius: 10
            color: view.theme[13]; border.color: view.theme[6]
            LibraryGlyph { anchors.centerIn: parent; width: 19; height: 19; name: "Players"; ink: view.theme[16] }
        }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: view.livePublic ? 19 : 15
            anchors.rightMargin: 15
            anchors.topMargin: view.livePublic ? 8 : 0
            Label {
                text: view.workshop ? "Wither" : "Публичный профиль"; color: view.theme[14]; font.weight: Font.Bold
                font.pixelSize: view.livePublic ? 22 : 14; Layout.alignment: view.livePublic ? Qt.AlignBottom : Qt.AlignVCenter
            }
            Item { Layout.fillWidth: true }
            WButton {
                theme: view.theme; text: "×"; Accessible.name: "Закрыть"; onClicked: view.close()
                Layout.alignment: view.livePublic ? Qt.AlignTop : Qt.AlignVCenter
            }
        }
    }
    footer: RowLayout {
        visible: view.livePublic
        implicitHeight: view.livePublic ? 51 : 0
        Item { Layout.fillWidth: true }
        WButton {
            visible: view.livePublic; theme: view.theme; text: "Закрыть"; highlightedAction: true
            Layout.rightMargin: 19; Layout.bottomMargin: 14
            implicitHeight: 32; font.pixelSize: 12; font.bold: true
            onClicked: view.close()
        }
    }
    contentItem: Loader {
        id: publicLoader
        active: view.visible
        sourceComponent: view.workshop ? workshopBody : publicBody
    }

    component Heading: Label { color: view.theme[14]; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WordWrap }
    component Caption: Label { color: view.theme[15]; Layout.fillWidth: true; wrapMode: Text.WordWrap }
    component Plate: Rectangle { Layout.fillWidth: true; radius: 11; border.color: view.theme[5]; color: view.theme[3] }
    component Art: Rectangle {
        id: artPanel
        required property string backdrop
        property string portraitFrame: ""
        property string person: view.livePublic ? (view.publicData?.nick || "") : view.nickname
        property bool centered: false
        Layout.fillWidth: true
        clip: true
        radius: 11
        color: view.theme[3]
        Image { anchors.fill: parent; source: artPanel.backdrop; fillMode: Image.PreserveAspectCrop; sourceSize.width: 1050; asynchronous: true }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                orientation: artPanel.centered ? Gradient.Vertical : Gradient.Horizontal
                GradientStop { position: 0; color: artPanel.centered ? "#16181520" : "#ee201927" }
                GradientStop { position: 1; color: artPanel.centered ? "#df14101d" : "#1d201927" }
            }
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            x: artPanel.centered ? Math.max(12,(artPanel.width - width) / 2) : 14
            spacing: 5
            Rectangle {
                anchors.horizontalCenter: artPanel.centered ? parent.horizontalCenter : undefined
                width: artPanel.centered ? 100 : 63
                height: width
                color: "#b021192d"
                radius: 10
                Image { anchors.centerIn: parent; width: parent.width*0.68; height: width; source: view.livePublic ? "" : view.playerFace; smooth: false; fillMode: Image.PreserveAspectFit }
                Image { anchors.fill: parent; source: artPanel.portraitFrame; visible: source.toString() !== ""; fillMode: Image.PreserveAspectFit; sourceSize.width: 150; asynchronous: true }
            }
            Label { text: artPanel.person; textFormat: Text.PlainText; font.pixelSize: 20; font.weight: Font.Bold; color: "#fbf7ff" }
            Row {
                spacing: 5
                RankBadge { level: view.publicData?.level || 1; logicalEdge: 23; width: 23; height: 23 }
                Label { anchors.verticalCenter: parent.verticalCenter; text: "Уровень Wither " + (view.publicData?.level || 1) + "  ·  Наиграно: " + (view.publicData?.total || "0 сек"); color: "#f0e2f5" }
            }
        }
    }
    Component {
        id: publicBody
        ScrollView {
            id: publicScroll
            readonly property real desiredHeight: publicStack.implicitHeight
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                id: publicStack
                width: publicScroll.availableWidth
                spacing: 8
                Caption { objectName: "publicFriendStatus"; visible: view.livePublic && !view.publicContent; text: view.service?.publicFriendNotice || "Профиль недоступен." }
                WButton {
                    objectName: "PublicProfileRetry"; visible: view.livePublic && !view.publicContent &&
                        !!view.service?.publicFriendNotice && !view.service?.publicFriendBusy
                    theme: view.theme; text: "Обновить"
                    onClicked: view.service.retryPublicProfile()
                }
                Art { visible: view.publicContent && !view.livePublic; Layout.preferredHeight: 150;
                    backdrop: view.friendBackdrop || "assets/social/amethyst.jpg"; portraitFrame: "assets/social/cherry.png" }
                Plate {
                    objectName: "publicFriendHero"
                    visible: view.publicContent && view.livePublic
                    radius: 13; clip: true
                    implicitHeight: identity.implicitHeight+31
                    Image {
                        objectName: "publicProfileCover"
                        anchors.fill: parent; fillMode: Image.PreserveAspectCrop
                        horizontalAlignment: Image.AlignRight
                        asynchronous: true; source: view.livePublic ? view.publicArt("background",2) : ""
                    }
                    Rectangle {
                        visible: view.livePublic && view.publicArt("background",2)!==""
                        anchors.fill: parent
                        gradient: Gradient { orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: view.theme[3] }
                            GradientStop { position: 0.9; color: Qt.alpha(view.theme[3],0.08) }
                        }
                    }
                    ColumnLayout {
                        id: identity
                        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
                        anchors.margins: 14; spacing: 8
                        Heading { text: "ПРОФИЛЬ ИГРОКА"; font.pixelSize: 10 }
                        RowLayout {
                            Layout.fillWidth: true; spacing: 11
                            Plate {
                                Layout.fillWidth: false; Layout.preferredWidth: 62; Layout.preferredHeight: 62; radius: 9
                                PlayerPortrait {
                                    objectName: "publicSkinFace"; anchors.fill: parent
                                    portrait: view.livePublic ? (view.service?.publicPortrait || "") : ""
                                    frameArt: view.publicFounderFrame ? "assets/social/founder-frame.svg" : view.publicArt("frame",1)
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 3
                                Heading {
                                    text: view.publicData?.nick || ""; textFormat: Text.PlainText; font.pixelSize: 23
                                    color: view.publicFounderName ? "#FFCF85" : view.theme[14]
                                }
                                RowLayout {
                                    spacing: 5
                                    RankBadge { objectName: "publicProfileRank"; visible: !!view.publicData?.level; level: view.publicData?.level || 0; Layout.preferredWidth: 25; Layout.preferredHeight: 25 }
                                    RankBadge { objectName: "publicProfileSeal"; visible: view.publicFounderSeal; creator: true; level: 1; Layout.preferredWidth: 24; Layout.preferredHeight: 24 }
                                    Heading { visible: !!view.publicData?.level; text: "Уровень Wither " + (view.publicData?.level || 0); font.pixelSize: 12 }
                                }
                            }
                        }
                        Flow {
                            Layout.fillWidth: true; spacing: 6
                            Repeater {
                                model: view.publicContent && view.livePublic ? [
                                    "Наиграно: " + view.publicData.total,
                                    typeof view.publicData.rankTotal === "number" ?
                                        Number(view.publicData.rankTotal).toLocaleString(Qt.locale("ru_RU"), "f", 0) + " XP всего" : "",
                                    view.publicData.last || ""
                                ].filter(chip => !!chip) : []
                                Label {
                                    required property string modelData
                                    text: modelData; textFormat: Text.PlainText; color: view.theme[14]; font.pixelSize: 11
                                    leftPadding: 8; rightPadding: 8; topPadding: 3; bottomPadding: 3
                                    background: Rectangle { radius: 7; color: view.theme[3]; border.color: view.theme[5] }
                                }
                            }
                        }
                    }
                }
                ColumnLayout {
                    readonly property var action: view.livePublic ? (view.service?.publicFriendAction || ({})) : ({})
                    visible: view.publicContent && (!!action.relationship || !!action.notice || !!action.busy)
                    spacing: 4
                    WButton {
                        objectName: "PublicProfileAddFriend"
                        visible: parent.action.relationship==="none"
                        enabled: visible && !parent.action.busy
                        theme: view.theme; text: "Добавить в друзья"; highlightedAction: true
                        implicitHeight: 32; font.pixelSize: 12; font.bold: true
                        onClicked: view.service.sendPublicFriendRequest()
                    }
                    Caption {
                        objectName: "PublicProfileFriendStatus"
                        text: parent.action.notice || (parent.action.busy ? "Проверяю, можно ли отправить заявку…" :
                            parent.action.relationship==="friend" ? "Уже в друзьях" :
                            parent.action.relationship==="pending" ? "Заявка уже есть. Проверь «Заявки от игроков»." :
                            parent.action.relationship==="none" ? "Игрок увидит заявку и сможет принять её." : "")
                        textFormat: Text.PlainText
                    }
                }
                Plate {
                    visible: view.publicContent
                    implicitHeight: xp.implicitHeight + 20
                    ColumnLayout {
                        id: xp
                        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 10
                        Heading { text: view.livePublic ? "Опыт до следующего уровня" : "Прогресс до следующего уровня"; font.pixelSize: 14 }
                        Rectangle { Layout.fillWidth: true; implicitHeight: 6; radius: 3; color: view.theme[11]
                            Rectangle { width: parent.width * Math.min(1,(view.publicData?.xp || 0)/(view.publicData?.target || 1)); height: parent.height; radius: 3; color: view.theme[16] }
                        }
                        Caption { text: view.publicData?.max ? "Максимальный уровень" : view.publicData?.target ? view.publicData.xp + " / " + view.publicData.target + " XP" : "Нет подтверждённых данных об опыте." }
                    }
                }
                Plate {
                    visible: view.publicContent
                    implicitHeight: weekly.implicitHeight + 20
                    ColumnLayout {
                        id: weekly
                        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 10
                        Heading { text: "Активность за 7 дней" }
                        Caption { text: view.publicData?.week ? view.publicData.weekTotal + " · оценка по сессиям, UTC" : "Данные за неделю недоступны."; font.pixelSize: 11 }
                        RowLayout {
                            Layout.fillWidth: true
                            Repeater {
                                model: view.publicData?.week ? (view.publicData.weekDays || view.publicData.weekLabels || ["Пн","Вт","Ср","Чт","Пт","Сб","Вс"]) : []
                                delegate: ColumnLayout {
                                    required property string modelData
                                    required property int index
                                    Layout.fillWidth: true
                                    Rectangle {
                                        Layout.fillWidth: true; implicitHeight: 44; radius: 5; color: view.theme[11]
                                        Rectangle {
                                            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                                            height: parent.height*Math.min(1,((view.publicData?.week || [])[index] || 0)/100)
                                            radius: 5; color: view.theme[16]
                                        }
                                    }
                                    Label { Layout.alignment: Qt.AlignHCenter; text: modelData; color: view.theme[15]; font.pixelSize: 10 }
                                }
                            }
                        }
                    }
                }
                Caption {
                    visible: !view.livePublic && !!view.publicData?.privateProfile
                    text: "Профиль закрыт."
                }
                Plate {
                    visible: view.publicContent && (!view.livePublic || !!view.publicData?.game || !!view.publicData?.awardsKnown)
                    implicitHeight: publicMeta.implicitHeight+20
                    ColumnLayout {
                        id: publicMeta
                        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 10
                        Heading { visible: !view.livePublic || !!view.publicData?.game; text: "Любимая сборка" }
                        Caption {
                            visible: !view.livePublic || !!view.publicData?.game
                            textFormat: Text.PlainText
                            text: view.publicData?.game ? view.publicData.game + (view.publicData?.gameTime ? " · " + view.publicData.gameTime : "") : "Пока нет данных"
                        }
                        Caption { visible: !view.livePublic && !!view.publicData?.last; text: view.publicData?.last || "" }
                        Heading { visible: !view.livePublic || !!view.publicData?.awardsKnown; text: "Достижения Wither" }
                        Caption { visible: !view.earned.length && (!view.livePublic || !!view.publicData?.awardsKnown); text: "Пока ничего не получено." }
                        GridLayout {
                            Layout.fillWidth: true; columns: width>=320 ? 2 : 1; rowSpacing: 4; columnSpacing: 5
                            Repeater {
                                model: view.allAchievements ? view.earned : view.earned.slice(0,4)
                                delegate: Rectangle {
                                    required property var modelData
                                    Layout.fillWidth: true; Layout.preferredHeight: 41
                                    radius: 7; color: view.theme[4]; border.color: view.theme[5]
                                    RowLayout {
                                        anchors.fill: parent; anchors.margins: 6
                                        AchievementIcon { shapeKey: modelData.icon; ink: view.theme[16]; Layout.preferredWidth: 29; Layout.preferredHeight: 29 }
                                        Heading { text: modelData.title; font.pixelSize: 11 }
                                    }
                                }
                            }
                        }
                        WButton { visible: view.earned.length>4; theme: view.theme; text: view.allAchievements ? "Свернуть" : "Показать все"; onClicked: view.allAchievements=!view.allAchievements }
                    }
                }
            }
        }
    }
    Component {
        id: workshopBody
        WorkshopPage { dialog: view }
    }
}
