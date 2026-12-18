import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Shapes
import "LibraryArtwork.js" as Wpf

ColumnLayout {
    id: page
    objectName: "ownProfile"
    required property var theme
    required property var modelState
    required property var renderer
    required property var libraryModel
    required property var progress

    property string artwork: ""
    property url portraitFrame: ""
    readonly property bool founderArt: artwork.endsWith("/founders-horizon-background.jpg")
    property var worn: ({})
    property var overview: ({})
    readonly property bool creatorBadge: progress.rank?.badge === "creator" || worn["1"] === "founder-frame" || worn["5"] === "nick-founder"
    readonly property bool creatorName: worn["5"] === "nick-founder"
    readonly property color backdrop: theme[0]
    property bool winter: false
    property bool english: false
    readonly property int portraitEdge: width < 1000 ? 88 : 108
    readonly property int heroInset: width < 760 ? 13 : 18
    function l(ru: string, en: string): string { return english ? en : ru }
    readonly property bool compact: width < 680
    readonly property bool stackHeader: width < 840
    signal action(string title, string kind)
    function fullDuration(seconds: real): string {
        const s=Math.floor(seconds)
        const sec=english ? " s" : " сек"
        if (s < 60) return s + sec
        const h=Math.floor(s/3600), m=Math.floor(s/60)%60, rest=s%60
        return (h ? h + (english ? " h " : " ч ") : "") + m + (english ? " m" : " мин") + (rest ? " " + rest + sec : "")
    }
    readonly property color plateColor: theme[3]
    readonly property var demoSkin: renderer.fixture(false)
    readonly property var selectedSkin: modelState.online ? (modelState.fixtureMode && !modelState.onlineSkin.face ? demoSkin : modelState.onlineSkin) : modelState.localSkin
    readonly property var playPacks: {
        const refresh = libraryModel.total + libraryModel.playtimeRevision
        return modelState.online ? libraryModel.previewPacksExcept("").filter(p => p.played > 0) : []
    }
    readonly property var localFavorite: playPacks.length ? playPacks.reduce((a,b)=>a.played>=b.played?a:b) : null
    readonly property bool serverFavorite: !!overview.nick
    readonly property string favoriteName: serverFavorite ? overview.game || "" : localFavorite?.name || ""
    readonly property string favoriteTime: serverFavorite ? overview.gameTime || "" : localFavorite ? duration(localFavorite.played) : ""
    readonly property var weekSeconds: overview.weekSeconds || (modelState.onlineData ? progress.demoWeek : [])
    readonly property var weekDays: overview.weekDays || (modelState.onlineData ? ["Пн","Вт","Ср","Чт","Пт","Сб","Вс"] : [])
    readonly property real weekPeak: weekSeconds.reduce((peak,n)=>Math.max(peak,n),1)
    readonly property string weekTotal: (overview.weekSumSeconds === 0 ? "0 мин" : overview.weekTotal) || (modelState.onlineData ?
        duration(weekSeconds.reduce((sum,n)=>sum+n,0)) : "")
    readonly property int overviewStatus: progress.witherTime?.ownOverviewStatus || 0
    spacing: 13
    function duration(seconds: real): string { return seconds >= 3600 ? Math.floor(seconds/3600) + " ч" : seconds >= 60 ? Math.floor(seconds/60) + " мин" : Math.floor(seconds) + " сек" }
    function openForm(kind: string) { form.showMode(kind) }
    function grouped(value: int): string { return Number(value).toLocaleString(Qt.locale("ru_RU"),"f",0) }

    AccountDialogs { id: form; theme: page.theme; modelState: page.modelState; renderer: page.renderer; currentSkin: page.selectedSkin }
    Dialog {
        id: visibilityForm
        objectName: "liveProfileVisibility"
        readonly property var service: page.progress.witherTime
        readonly property bool ready: page.modelState.online && !!service && service.profileVisibility >= 0
        readonly property bool busy: service?.profileVisibilityBusy || false
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 30,540)
        modal: true
        padding: 18
        closePolicy: Popup.CloseOnEscape
        background: Rectangle { radius: 15; color: page.theme[3]; border.color: page.theme[7] }
        onOpened: if (service) service.watchProfileVisibility(true)
        onClosed: if (service) service.watchProfileVisibility(false)
        Connections {
            target: page.modelState
            function onOnlineChanged() { if (!page.modelState.online && visibilityForm.visible) visibilityForm.close() }
        }
        Connections {
            target: visibilityForm.service || null
            function onProfileVisibilityChanged() {
                if (visibilityForm.service.profileVisibility >= 0 && !visibilityForm.service.profileVisibilityBusy)
                    visibilityDraft.checked = visibilityForm.service.profileVisibility === 1
            }
        }
        header: Label { padding: 18; text: page.l("Видимость профиля", "Profile visibility"); color: page.theme[14]; font.bold: true; font.pixelSize: 24 }
        contentItem: ColumnLayout {
            spacing: 9
            Quiet { Layout.fillWidth: true; text: "Новые профили открыты по умолчанию. Отключи показ, если не хочешь, чтобы другие игроки Wither находили твой профиль по нику." }
            Quiet { Layout.fillWidth: true; text: "Видны уровень, XP, достижения, игровое время, любимая сборка и активность за семь дней. Переписка, друзья, файлы и адреса серверов не показываются." }
            WitherCheck { theme: page.theme;
                id: visibilityDraft
                objectName: "liveProfileVisibilityDraft"
                text: "Показывать мой публичный профиль"
                visible: visibilityForm.ready
                enabled: !visibilityForm.busy
                palette.windowText: page.theme[14]
            }
            Quiet { objectName: "liveProfileVisibilityNotice"; Layout.fillWidth: true; text: visibilityForm.service?.profileVisibilityNotice || "" }
            Flow {
                Layout.fillWidth: true; spacing: 7
                WButton {
                    objectName: "SavePublicVisibility"; theme: page.theme; text: "Сохранить"; highlightedAction: true
                    enabled: visibilityForm.ready && !visibilityForm.busy &&
                             visibilityDraft.checked !== (visibilityForm.service.profileVisibility === 1)
                    onClicked: visibilityForm.service.saveProfileVisibility(visibilityDraft.checked)
                }
                WButton {
                    objectName: "RefreshPublicVisibility"; theme: page.theme; text: "Обновить"
                    enabled: page.modelState.online && !!visibilityForm.service && !visibilityForm.busy
                    onClicked: visibilityForm.service.refreshProfileVisibility()
                }
                WButton {
                    objectName: "PreviewPublicVisibility"; theme: page.theme; text: "Предпросмотр"
                    enabled: page.modelState.online && !!visibilityForm.service && !visibilityForm.busy
                    onClicked: page.action("","publicOwn")
                }
            }
        }
        footer: RowLayout {
            spacing: 6
            Item { Layout.fillWidth: true }
            WButton { theme: page.theme; text: "Закрыть"; onClicked: visibilityForm.close() }
            Item { Layout.preferredWidth: 13; Layout.preferredHeight: 55 }
        }
    }

    GridLayout {
        objectName: "profileHeader"
        Layout.fillWidth: true
        Layout.bottomMargin: 3
        columns: page.stackHeader ? 1 : 2
        columnSpacing: 10; rowSpacing: 9
        ColumnLayout {
            id: profileHeading
            transform: HeadingShift { watched: profileHeading }
            Layout.fillWidth: true; spacing: 6; Layout.topMargin: 0
            Label { text: page.l("ИГРА / МОЙ ПРОФИЛЬ", "GAME / MY PROFILE"); color: page.theme[16]; font.bold: true; font.letterSpacing: 1.4; font.pixelSize: 10 }
            Label { objectName: "ProfileStatus"; text: page.l("Мой профиль", "My profile"); color: page.theme[14]; font.bold: true; font.pixelSize: 34; font.letterSpacing: -1.35; Layout.topMargin: 2; Layout.bottomMargin: -2; Layout.fillWidth: true; wrapMode: Text.WordWrap }
            Quiet { text: page.l("Общее время Minecraft и статистика по каждой сборке.", "Minecraft playtime and statistics for each modpack.") }
        }
        Flow {

            objectName: "profileHeaderActions"
            Layout.preferredWidth: page.stackHeader ? page.width : Math.ceil(workshopButton.width+visibilityButton.width+microsoftButton.width+offlineButton.width+3*spacing)
            Layout.preferredHeight: childrenRect.height
            Layout.alignment: page.stackHeader ? Qt.AlignLeft : Qt.AlignBottom | Qt.AlignRight
            Layout.bottomMargin: page.stackHeader ? 0 : 7
            spacing: 8
            Action { id: workshopButton; objectName: "profileWorkshop"; text: page.l("Мастерская профиля", "Profile Workshop"); enabled: page.modelState.online && (page.modelState.fixtureMode || !!page.progress.witherTime); onClicked: page.action(text,"workshop") }
            Action {
                id: visibilityButton; objectName: "profileVisibility"; text: page.l("Видимость профиля", "Profile visibility")
                enabled: (page.modelState.onlineData || (page.modelState.online && !!page.progress.witherTime)) && !page.modelState.busy
                WitherHint { visible: parent.hovered && !page.modelState.online; text: "Войди через Microsoft, чтобы изменить видимость." }
                onClicked: if (page.modelState.fixtureMode) page.openForm("visibility"); else visibilityForm.open()
            }
            Action { id: microsoftButton; objectName: "profileMicrosoft"; glyph: "Windows"; text: page.modelState.online ? page.l("Повторить вход", "Sign in again") : page.l("Войти в Microsoft", "Sign in with Microsoft"); highlightedAction: true; enabled: !page.modelState.busy; onClicked: page.modelState.beginAccount("") }
            Action { id: offlineButton; objectName: "profileOffline"; glyph: "Players"; text: "Offline"; enabled: !page.modelState.busy; onClicked: page.openForm("local") }
        }
    }
    Rectangle {
        objectName: "profileHero"
        Layout.fillWidth: true; Layout.preferredHeight: Math.max(identity.implicitHeight + 28 + 2 * page.heroInset, Math.max(190, Math.min(290, Math.round(width * .24))))
        radius: 15; color: page.theme[3]; border.color: page.theme[5]; clip: true
        Image {
            // ProfileBackgroundLayer.Immersive uses a 2.5 × height right-hand lane for the founders' panorama.
            id: heroArt
            objectName: "ownWpfArtworkLane"
            anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.right: parent.right; anchors.margins: 1
            width: page.founderArt ? Math.min(parent.width-2,height*2.5) : parent.width-2
            source: page.artwork || "assets/social/profile.jpg"
            fillMode: Image.PreserveAspectCrop; verticalAlignment: Image.AlignTop; asynchronous: true
            Rectangle {
                visible: page.founderArt
                anchors.fill: parent
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: page.theme[3] }
                    GradientStop { position: .22; color: Qt.alpha(page.theme[3],.812) }
                    GradientStop { position: .46; color: Qt.alpha(page.theme[3],.333) }
                    GradientStop { position: .72; color: Qt.alpha(page.theme[3],0) }
                    GradientStop { position: 1; color: Qt.alpha(page.theme[3],0) }
                }
            }
        }
        WinterTrim { visible: page.winter; height: 10; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.leftMargin: 8; anchors.rightMargin: 8 }
        Repeater {
            model: 4
            delegate: Shape {
                required property int index
                width: 15; height: 15
                x: index % 2 ? parent.width - width : 0
                y: index >= 2 ? parent.height - height : 0
                transform: Scale { origin.x: 7.5; origin.y: 7.5; xScale: index % 2 ? -1 : 1; yScale: index >= 2 ? -1 : 1 }
                ShapePath {
                    strokeWidth: -1; fillColor: page.backdrop
                    startX: 0; startY: 0
                    PathLine { x: 15; y: 0 }
                    PathArc { x: 0; y: 15; radiusX: 15; radiusY: 15; direction: PathArc.Counterclockwise }
                    PathLine { x: 0; y: 0 }
                }
            }
        }
        Rectangle {
            anchors.left: parent.left; anchors.bottom: parent.bottom; anchors.margins: page.heroInset
            objectName: "profileIdentityPlate"
            width: Math.min(parent.width - 2 * page.heroInset, page.modelState.online ? 390 : 366); height: identity.implicitHeight + 28
            color: Qt.rgba(page.plateColor.r,page.plateColor.g,page.plateColor.b,0.88)
            border.color: page.theme[7]; radius: 12
            ColumnLayout {
                id: identity
                anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 14; anchors.topMargin: 12
                spacing: 8
                Quiet { text: page.l("ПРОФИЛЬ ИГРОКА", "PLAYER PROFILE"); color: page.theme[16]; font.bold: true; font.letterSpacing: 1.2; font.pixelSize: 10 }
                RowLayout {
                    spacing: 9; Layout.bottomMargin: 7
                    Rectangle {
                        Layout.preferredWidth: page.portraitEdge; Layout.preferredHeight: page.portraitEdge
                        color: Qt.alpha(page.theme[13],.72); border.color: page.theme[6]; radius: 10
                        Image { id: ownFace; objectName: "ownProfileSkin"; anchors.centerIn: parent; width: page.worn["1"]==="founder-frame" ? parent.width*.73 : parent.width; height: width; source: page.selectedSkin?.face || ""; fillMode: Image.PreserveAspectFit; smooth: false; visible: status===Image.Ready }
                        LibraryGlyph { anchors.centerIn: parent; visible: !ownFace.visible; name: "Players"; width: 27; height: 27; ink: page.theme[16] }
                        WorkshopArt { anchors.fill: parent; asset: String(page.portraitFrame) }
                        RankBadge { logicalEdge: page.portraitEdge; anchors.fill: parent; visible: page.worn["1"]==="founder-frame" && !String(page.portraitFrame); creatorFrame: true; level: 1 }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 0
                        RowLayout {
                            spacing: 5
                            Layout.fillWidth: true
                            Heading {
                                objectName: "profileNickname"; text: page.modelState.nickname; textFormat: Text.PlainText
                                Layout.fillWidth: false; Layout.minimumWidth: 0
                                // Width comes from the fixed identity plate, not from this row's own measured content.
                                Layout.maximumWidth: Math.max(1, identity.width - page.portraitEdge - 9 -
                                    (page.progress.available ? 28 + 5 : 0) - (page.creatorBadge ? 24 + 5 : 0))
                                font.pixelSize: 23; font.weight: Font.Bold; wrapMode: Text.Wrap
                                color: page.creatorName ? "#FFCF85" : page.theme[14]
                            }
                            WButton {
                                objectName: "profileOpenAchievements"
                                visible: page.progress.available
                                theme: page.theme; flatRail: true; padding: 0; leftPadding: 0; rightPadding: 0
                                Layout.preferredWidth: 28; Layout.preferredHeight: 28
                                Accessible.name: page.l("Открыть достижения", "Open achievements")
                                contentItem: Item { RankBadge { objectName: "ownProfileRankBadge"; logicalEdge: 28; anchors.fill: parent; level: page.progress.rank?.level || 0 } }
                                onClicked: page.action("Достижения","achievements")
                            }
                            RankBadge {
                                objectName: "profileCreatorSeal"; visible: page.creatorBadge
                                creator: true; level: 1; Layout.preferredWidth: 24; Layout.preferredHeight: 24
                            }
                            Item { Layout.fillWidth: true }
                        }
                        Quiet { objectName: "profileIdentity"; text: page.modelState.status }
                        Quiet { objectName: "profileJoinedDate"; visible: !!text; text: page.overview.last || ""; font.pixelSize: 11; Layout.topMargin: 3 }
                    }
                }
                RowLayout {
                    spacing: 12; Layout.rightMargin: 6
                    ColumnLayout {
                        Layout.fillWidth: true; Layout.alignment: Qt.AlignTop; spacing: 0
                        Heading { objectName: "ownVerifiedRankTitle"; text: page.l("Уровень Wither", "Wither level") + (page.progress.available ? " " + page.progress.rank.level : ""); font.pixelSize: 18 }
                        Rectangle {
                            objectName: "profileXpMeter"
                            visible: page.progress.available; Layout.fillWidth: true; Layout.preferredHeight: 7; Layout.topMargin: 7; Layout.bottomMargin: 5
                            color: page.theme[11]; radius: 3; Accessible.name: "Опыт Wither"
                            Rectangle {
                                width: parent.width*(page.progress.rank ? page.progress.rank.step/page.progress.rank.target : 0)
                                height: parent.height; radius: 3; color: page.theme[16]
                            }
                        }
                        Quiet { text: page.progress.rank ? (page.progress.rank.max ? "Максимальный уровень" : page.grouped(page.progress.rank.step)+" / "+page.grouped(page.progress.rank.target)+" XP до следующего уровня") + " · "+page.grouped(page.progress.totalXp)+" XP всего" : page.progress.awaitingWither ? (page.progress.progressNotice || "Уровень Wither пока недоступен.") : "Войди через Microsoft, чтобы увидеть уровень."; font.pixelSize: 11; font.letterSpacing: -.12 }
                    }
                    Rectangle {
                        Layout.preferredWidth: Math.max(81,totalTime.implicitWidth+24,page.modelState.offline ? 104 : 0); Layout.preferredHeight: 57
                        color: Wpf.tone(page.theme,"#282132"); radius: 9; border.color: Wpf.tone(page.theme,"#51445E")
                        Column {
                            anchors.left: parent.left; anchors.leftMargin: 11; anchors.verticalCenter: parent.verticalCenter
                            Label { id: totalTime; objectName: "witherProfilePlaytime"; text: page.modelState.offline || (page.modelState.online && !page.progress.timeAvailable) ? "—" : (page.modelState.fixtureMode ? page.duration(page.progress.totalSeconds) : page.fullDuration(page.progress.totalSeconds)); color: page.theme[14]; font.bold: true; font.pixelSize: 18 }
                            Label { text: page.modelState.offline ? "Не учитывается" : page.modelState.online ? "Наиграно" : "На этом ПК"; color: page.theme[15]; font.pixelSize: 11 }
                        }
                    }
                }
            }
        }
    }
    GridLayout {
        Layout.fillWidth: true
        columns: page.compact ? 1 : 2
        columnSpacing: 14; rowSpacing: 12
        ColumnLayout {
            Layout.fillWidth: true; Layout.preferredWidth: page.compact ? page.width : (page.width-14)*.6; Layout.minimumWidth: 0; Layout.alignment: Qt.AlignTop
            spacing: 12
            Card {
                Heading { text: "Активность"; font.weight: Font.Bold }
                Quiet {
                    objectName: "profileWeekSummary"
                    text: page.weekSeconds.length === 7 ? page.weekTotal + " за 7 дней · оценка по сессиям, UTC" +
                              (page.overviewStatus===3 ? " · последние сохранённые данные" : "") :
                          !page.modelState.online ? "Войди через Microsoft, чтобы увидеть активность на всех ПК." :
                          page.overviewStatus >= 2 ? "Данные за неделю пока недоступны." : "Загружаем время за последние 7 дней…"
                    Layout.bottomMargin: 0
                }
                RowLayout {
                    visible: page.weekSeconds.length === 7
                    Layout.fillWidth: true
                    Repeater {
                        model: page.weekDays
                        delegate: ColumnLayout {
                            id: day
                            required property string modelData
                            required property int index
                            readonly property real seconds: page.weekSeconds[index] || 0
                            Layout.fillWidth: true
                            Accessible.name: (page.overview.weekLabels?.[index] || modelData) + " · " + page.duration(seconds)
                            Rectangle {
                                Layout.fillWidth: true; Layout.preferredHeight: 64; radius: 5; color: page.theme[11]
                                Rectangle { width: parent.width; height: day.seconds ? Math.max(2,64*day.seconds/page.weekPeak) : 0; anchors.bottom: parent.bottom; radius: 5; color: page.theme[16] }
                                HoverHandler { id: dayHover }
                                WitherHint { visible: dayHover.hovered; text: day.Accessible.name }
                            }
                            Quiet { text: modelData; horizontalAlignment: Text.AlignHCenter; font.pixelSize: 11 }
                        }
                    }
                }
            }
            Card {
                Heading { text: "Недавно играл"; font.pixelSize: 14; font.weight: Font.Bold }
                Quiet { text: "Время по данным сервера"; font.pixelSize: 11; Layout.bottomMargin: 4 }
                Rule {}
                Quiet { visible: !page.playPacks.length; Layout.topMargin: 6; Layout.bottomMargin: 8; text: "Здесь появятся сборки с подтверждённым временем." }
                Repeater {
                    model: page.playPacks
                    delegate: WButton {
                        required property var modelData

                        id: historyRow
                        Layout.fillWidth: true; leadingText: true; theme: page.theme; flatRail: true; implicitHeight: 48
                        text: modelData.name + " · " + page.duration(modelData.played)
                        contentItem: RowLayout {
                            spacing: 8
                            ColumnLayout { Layout.fillWidth: true; Layout.preferredWidth: 140; spacing: 2
                                Label { Layout.fillWidth: true; text: historyRow.modelData.name; color: page.theme[14]; font.bold: true; font.pixelSize: 13; elide: Text.ElideRight }
                                Label { Layout.fillWidth: true; text: historyRow.modelData.game+" · "+historyRow.modelData.loader; elide: Text.ElideRight; color: page.theme[15]; font.pixelSize: 11 }
                            }
                            Rectangle {
                                visible: page.width>=500
                                Layout.fillWidth: true; Layout.preferredWidth: 70; Layout.preferredHeight: 6
                                radius: 3; color: page.theme[11]
                                Rectangle { width: parent.width*historyRow.modelData.played/Math.max(1,page.localFavorite?.played || 0); height: parent.height; radius: 3; color: page.theme[16] }
                            }
                            Label { text: page.duration(historyRow.modelData.played); color: page.theme[14]; font.pixelSize: 12 }
                            Label { text: "›"; color: page.theme[15]; font.pixelSize: 16 }
                        }
                        onClicked: page.action(modelData.id,"profile-pack")
                    }
                }
            }
        }
        ColumnLayout {
            Layout.fillWidth: true; Layout.preferredWidth: page.compact ? page.width : (page.width-14)*.4; Layout.minimumWidth: 0; Layout.alignment: Qt.AlignTop
            spacing: 12
            Card {
                Heading { text: "Любимая сборка"; font.weight: Font.Bold }
                Quiet { text: page.serverFavorite ? "Больше всего часов за всё время · все ПК" : "Больше всего часов на этом ПК"; font.pixelSize: 11; Layout.bottomMargin: 5 }
                Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 90; visible: !page.serverFavorite && !!page.localFavorite?.cover; radius: 10; clip: true; color: page.theme[4]
                    Image { anchors.fill: parent; source: page.localFavorite?.cover ? "assets/server/covers/"+page.localFavorite.cover+"/sunset.jpg" : ""; fillMode: Image.PreserveAspectCrop; horizontalAlignment: Image.AlignRight }
                    Rectangle { anchors.fill: parent; radius: 10; gradient: Gradient { GradientStop { position: .45; color: "transparent" } GradientStop { position: 1; color: "#b2171124" } } }
                }
                Heading { objectName: "profileFavoriteName"; text: page.favoriteName || "Пока нет данных"; textFormat: Text.PlainText; font.pixelSize: 15; Layout.bottomMargin: page.favoriteName ? 0 : 20 }
                Quiet { visible: !!page.favoriteTime; text: page.favoriteTime }
                Action { visible: !page.serverFavorite && !!page.localFavorite; text: "Открыть сборку"; implicitHeight: 30; onClicked: page.action(page.localFavorite.id,"profile-pack") }
            }

            Card {
                Heading { text: "Аккаунт"; font.weight: Font.Bold; font.pixelSize: 14; Layout.bottomMargin: 7 }
                Rule {}
                RowLayout {
                    Layout.fillWidth: true; Layout.topMargin: 7; spacing: 9
                    Tile { glyph: "Shield"; Layout.preferredWidth: 37; Layout.preferredHeight: 37 }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 6
                        Quiet { text: page.modelState.notice || (page.modelState.online || page.modelState.offline ? page.modelState.status : "Вход открывается в системном браузере.") }
                        Quiet {
                            objectName: "profileVerifiedUuid"
                            visible: !!page.modelState.verifiedUuid
                            text: visible ? "UUID " + page.modelState.verifiedUuid : ""
                            Accessible.name: "Подтверждённый UUID Minecraft Java"
                            textFormat: Text.PlainText
                        }
                        Quiet { objectName: "profileLocalAccountNote"; visible: page.modelState.offlineName !== ""; text: visible ? "Локальный ник: " + page.modelState.offlineName : "" }
                        Flow {
                            Layout.fillWidth: true; Layout.preferredHeight: childrenRect.height; spacing: 6
                            Action { objectName: "profileAccounts"; text: "Аккаунты"; implicitHeight: 30; enabled: !page.modelState.busy; onClicked: page.openForm("accounts") }
                            Action { text: "Выйти"; implicitHeight: 30; visible: page.modelState.online; enabled: !page.modelState.busy; onClicked: page.modelState.signOut() }
                            Action { objectName: "ExitOfflineAccount"; text: "Выйти из offline аккаунта"; implicitHeight: 30; visible: !page.modelState.online; enabled: page.modelState.offline && !page.modelState.busy; onClicked: page.modelState.exitOffline() }
                            Action { text: "Отмена"; implicitHeight: 30; visible: page.modelState.busy; onClicked: page.modelState.cancelAccount() }
                        }
                    }
                }
            }
            Card {
                RowLayout {
                    Layout.fillWidth: true
                    Heading { text: "Скин"; font.weight: Font.Bold; font.pixelSize: 14 }
                    Action { glyph: "Players"; text: "Сменить скин"; implicitHeight: 32; enabled: !page.modelState.busy; onClicked: page.openForm("skin") }
                }
                Rule {}
                RowLayout { Layout.fillWidth: true; Layout.topMargin: 8; spacing: 9
                    Tile { glyph: "Players"; Layout.preferredWidth: 43; Layout.preferredHeight: 43
                        Image { visible: !!page.selectedSkin.face; anchors.fill: parent; anchors.margins: 4; source: page.selectedSkin.face || ""; fillMode: Image.PreserveAspectFit; smooth: false }
                    }
                    ColumnLayout { Layout.fillWidth: true
                        Heading { text: page.selectedSkin.face ? "Текущий скин" : "Скин не выбран"; font.pixelSize: 13; font.weight: Font.Bold }
                        Quiet { text: page.modelState.online ? "Скин аккаунта Minecraft Java" : "Локальный скин отображается в Wither" }
                    }
                }
            }
        }
    }
    component Action: WButton {
        id: b
        theme: page.theme; font.pixelSize: 12; font.weight: Font.Bold; gameStyle: true
        implicitHeight: 36; implicitWidth: Math.ceil(contentItem.implicitWidth+25)
        property string glyph: ""
        contentItem: RowLayout {
            spacing: 7
            LibraryGlyph { visible: !!b.glyph; name: b.glyph; ink: b.highlightedAction ? page.theme[17] : page.theme[14] }
            Label { text: b.text; font: b.font; color: b.highlightedAction ? page.theme[17] : page.theme[14]; opacity: b.enabled ? 1 : .48 }
        }
    }
    component Tile: Rectangle {
        property string glyph
        radius: 10; color: page.theme[13]; border.color: page.theme[6]
        LibraryGlyph { anchors.centerIn: parent; name: parent.glyph; ink: page.theme[16] }
    }
    component Rule: Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; Layout.leftMargin: -14; Layout.rightMargin: -14; color: page.theme[5] }
    component Heading: Label { Layout.fillWidth: true; color: page.theme[14]; font.pixelSize: 16; font.weight: Font.DemiBold; wrapMode: Text.Wrap }
    component Quiet: Label { Layout.fillWidth: true; color: page.theme[15]; font.pixelSize: 12; wrapMode: Text.Wrap }
    component Card: Rectangle {
        default property alias content: body.data
        Layout.fillWidth: true
        color: Wpf.tone(page.theme,"#211c2a"); radius: 15; border.color: Wpf.tone(page.theme,"#433850")
        implicitHeight: body.implicitHeight + 28
        ColumnLayout { id: body; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 14; spacing: 5 }
    }
}
