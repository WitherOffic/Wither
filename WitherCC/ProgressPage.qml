import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "ProgressCatalog.js" as Catalog
import "ProgressLogic.js" as Logic
import "LibraryArtwork.js" as Wpf

ColumnLayout {
    id: center
    objectName: "progressPage"
    required property var theme
    required property var progress
    property bool english: false
    readonly property bool rankedRewards: progress.rank?.ranked === true
    readonly property int rankedAwardXp: 1000 // WPF 0.30.138 display policy; XP is awarded by the server.
    function l(ru: string, en: string): string { return english ? en : ru }
    function xpReward(n: int): string { return n > 0 ? "+" + grouped(n) + " XP" : "" }
    function displayDuration(seconds: real): string {
        return english ? Math.floor(seconds / 3600) + " h " + Math.floor(seconds % 3600 / 60) + " min" : Logic.duration(seconds)
    }
    property int filter: 0
    property string group: ""
    readonly property var groups: [["","Все категории"],["Social","Общение"],["Tenure","Стаж"],["Transfer","Передача"],
                                   ["Collection","Коллекция"],["Rank","Уровни"]]
    readonly property var visibleAwards: Catalog.awards.filter(row=>(group==="" || group===row.group || group==="Social" && !row.group) &&
            (filter===0 || (filter===1 && progress.available && !!progress.dates[row.id]) || (filter===2 && (!progress.available || !progress.dates[row.id]))))
    readonly property var tiers: Catalog.tiers
    readonly property bool pale: Qt.colorEqual(theme[16],"#00695e")
    readonly property color success: pale ? "#205941" : "#a9dec4"
    function grouped(n: int): string {return Number(n).toLocaleString(Qt.locale(english ? "en_US" : "ru_RU"),"f",0)}
    readonly property var packGoals: [
        {title:"Первые следы",en:"First Footprints",taskEn:"Play one hour in one modpack.",task:"Наиграй час в одной сборке.",now:progress.packStats.longest,goal:3600,icon:"cube"},
        {title:"Картограф миров",en:"World Cartographer",taskEn:"Play an hour each in three different modpacks.",task:"Наиграй по часу в трёх разных сборках.",now:progress.packStats.used,goal:3,icon:"map"},
        {title:"Пять горизонтов",en:"Five Horizons",taskEn:"Play an hour each in five different modpacks.",task:"Наиграй по часу в пяти разных сборках.",now:progress.packStats.used,goal:5,icon:"star"},
        {title:"Дом среди миров",en:"Home Among Worlds",taskEn:"Play 25 hours in one modpack.",task:"Наиграй 25 часов в одной сборке.",now:progress.packStats.longest,goal:90000,icon:"house"},
        {title:"Полиглот III",en:"Polyglot III",taskEn:"Play an hour each in ten different modpacks.",task:"Наиграй по часу в десяти разных сборках.",now:progress.packStats.used,goal:10,icon:"map"},
        {title:"Верность миру II",en:"Devotion II",taskEn:"Play 100 hours in one modpack.",task:"Наиграй 100 часов в одной сборке.",now:progress.packStats.longest,goal:360000,icon:"house"},
        {title:"Верность миру III",en:"Devotion III",taskEn:"Play 500 hours in one modpack.",task:"Наиграй 500 часов в одной сборке.",now:progress.packStats.longest,goal:1800000,icon:"house"}
    ]
    spacing: 9

    Note { visible: center.progress.account.offline; text: "В локальном профиле достижения не начисляются." }
    Card {
        visible: !center.progress.account.offline
        objectName: "WitherHoursAchievement"
        Layout.topMargin: 8
        color: center.theme[3]; inset: 15; gap: 0
        RowLayout {
            Layout.fillWidth: true; spacing: 9
            IconTile { shape: "clock"; tint: center.success; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
            ColumnLayout {
                Layout.fillWidth: true; spacing: 0
                Title { text: center.l("Долгий путь", "The Long Road"); font.pixelSize: 21; font.weight: Font.DemiBold; lineHeightMode: Text.FixedHeight; lineHeight: 28 }
                Note { text: center.l("Игровое время на всех ПК, засчитанное Wither.", "Playtime across all PCs counted by Wither."); color: center.theme[14]; lineHeightMode: Text.FixedHeight; lineHeight: 16 }
            }
        }
        Title {
            font.pixelSize: 12; font.weight: Font.DemiBold
            objectName: "witherAchievementPlaytime"
            Layout.topMargin: 10; Layout.bottomMargin: 7
            lineHeightMode: Text.FixedHeight; lineHeight: 16
            text: !center.progress.timeAvailable ? (center.progress.timeNotice || (center.progress.account.online ?
                  center.l("Игровое время Wither недоступно.", "Wither playtime is unavailable.") :
                  center.l("Войди через Microsoft, чтобы увидеть прогресс.", "Sign in with Microsoft to see your progress."))) :
                  center.progress.hours.earned===center.tiers.length ? center.l("Все этапы пройдены · ", "All milestones reached · ") + center.displayDuration(center.progress.totalSeconds) :
                  center.l("Наиграно: ", "Played: ") + center.displayDuration(center.progress.totalSeconds) +
                  center.l(" · цель ", " · target ") + center.grouped(center.progress.hours.target) + center.l(" ч", " h")
        }
        Note {
            objectName: "WitherHourlyXp"
            visible: center.progress.account.online || center.progress.demoAvailable
            text: center.l("+100 XP за каждый полный засчитанный час", "+100 XP for every full hour counted")
            font.pixelSize: 11; Layout.bottomMargin: 5
        }
        GridLayout {
            id: segments
            Layout.bottomMargin: 5; Layout.rightMargin: 1
            objectName: "WitherHourSegments"
            Layout.fillWidth: true
            columns: center.width >= 1110 ? 20 : 10
            columnSpacing: 3; rowSpacing: 4
            uniformCellWidths: true
            Repeater {
                model: center.tiers
                delegate: Rectangle {
                    id: segment
                    objectName: "WitherHours-" + modelData
                    required property int index
                    required property int modelData
                    readonly property real fraction: index<center.progress.hours.earned ? 1 :
                                                        index===center.progress.hours.earned ? center.progress.hours.fraction : 0
                    Layout.fillWidth: true; Layout.preferredWidth: 48; Layout.minimumWidth: 0; Layout.preferredHeight: 25
                    radius: 4; color: center.theme[11]; clip: true
                    Accessible.name: center.grouped(modelData) + center.l(" ч", " h") + (fraction===1 ? center.l(" · получено", " · earned") : "") + (center.rankedRewards ? " · " + center.xpReward(center.rankedAwardXp) : "")
                    Rectangle { width: Math.round(parent.width*segment.fraction); height: segment.fraction === 1 ? parent.height : 3; anchors.bottom: parent.bottom; color: center.success; radius: 4 }
                    Label {
                        anchors.fill: parent; anchors.margins: 3
                        font.weight: segment.index===center.progress.hours.earned ? Font.DemiBold : Font.Normal
                        visible: true
                        text: center.grouped(segment.modelData)+center.l(" ч", " h"); color: segment.fraction === 1 ? (center.pale ? "#ffffff" : "#172a21") : center.theme[14]; font.pixelSize: 11; minimumPixelSize: 9
                        fontSizeMode: Text.HorizontalFit; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                    }
                    WitherHint { visible: grain.hovered; text: parent.Accessible.name }
                    HoverHandler { id: grain }
                }
            }
        }
        Note {
            objectName: "WitherTierXp"
            visible: center.rankedRewards
            text: center.l("%1 за каждую ступень", "%1 per milestone").arg(center.xpReward(center.rankedAwardXp))
            font.pixelSize: 11; Layout.topMargin: 4
        }
    }
    Card {
        visible: !center.progress.account.offline
        inset: 14; gap: 5
        Title { text: center.l("Полиглот и Верность миру", "Polyglot and Devotion"); font.weight: Font.DemiBold; lineHeightMode: Text.FixedHeight; lineHeight: 21 }
        GridLayout {
            objectName: "WitherPackAwards"
            Layout.fillWidth: true; Layout.rightMargin: 5; Layout.bottomMargin: 5
            columns: width+5>=660 ? 2 : 1; columnSpacing: 5; rowSpacing: 5
            uniformCellWidths: true; uniformCellHeights: true
            Repeater {
                model: center.packGoals
                delegate: AwardTile {
                    required property var modelData
                    title: center.english ? modelData.en : modelData.title; task: center.english ? modelData.taskEn : modelData.task; glyph: modelData.icon
                    unlocked: center.progress.timeAvailable && modelData.now>=modelData.goal
                    statusText: !center.progress.timeAvailable ? center.l("Нет данных", "No data") : unlocked ? center.l("✓ Получено", "✓ Earned") : modelData.goal>=3600 ?
                        center.displayDuration(modelData.now)+" / "+Math.floor(modelData.goal/3600)+center.l(" ч", " h") : modelData.now+" / "+modelData.goal
                    reward: center.rankedRewards ? center.xpReward(center.rankedAwardXp) : ""
                    compactTile: true
                }
            }
        }
    }

    Card {
        visible: !center.progress.account.offline
        color: center.theme[13]; inset: 19; gap: 7
        Note { text: "ГЛОБАЛЬНЫЙ ПРОФИЛЬ"; color: center.theme[14]; font.pixelSize: 11 }
        Note { visible: !center.progress.available; text: center.progress.account.online ? (center.progress.progressNotice || "Уровень Wither недоступен.") : "Войди через Microsoft, чтобы увидеть уровень Wither."; color: center.theme[14] }
        ColumnLayout {
            visible: center.progress.available
            Layout.fillWidth: true; spacing: 4
            RowLayout {
                Layout.fillWidth: true
                Title { objectName: "verifiedRankTitle"; text: "Уровень Wither"; font.pixelSize: 26; Layout.fillWidth: false }
                RankBadge { objectName: "verifiedRankBadge"; level: center.progress.rank?.level || 1; Layout.preferredWidth: 34; Layout.preferredHeight: 34 }
                RankBadge {
                    objectName: "verifiedCreatorSeal"; visible: center.progress.rank?.badge === "creator"
                    creator: true; level: center.progress.rank?.level || 1
                    Layout.preferredWidth: 34; Layout.preferredHeight: 34
                }
                Item { Layout.fillWidth: true }
            }
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 5; radius: 3; color: center.theme[4]
                Rectangle {
                    width: parent.width * (center.progress.rank ? center.progress.rank.step/center.progress.rank.target : 0)
                    height: parent.height; radius: 3; color: center.theme[16]
                }
            }
            Note {
                text: !center.progress.rank ? "" : center.progress.rank.max ? "Максимальный уровень" :
                      center.grouped(center.progress.rank.step)+" / "+center.grouped(center.progress.rank.target)+" XP до следующего уровня · "+center.grouped(center.progress.totalXp)+" XP всего"
            }
        }
        Title { visible: center.progress.available; text: "Достижения профиля · " + (center.progress.available ? Object.keys(center.progress.dates).length : 0) + " из " + Catalog.awards.length }
        Note { visible: center.progress.demoAvailable || Object.keys(center.progress.rarity).length>0; text: center.progress.demoAvailable ? "Редкость на тестовых данных" : "Редкость среди игроков Wither" }
        Flow {
            visible: center.progress.available; Layout.fillWidth: true; spacing: 5
            Repeater {
                model: ["Все","Получены","Остались"]
                delegate: WButton {
                    required property int index
                    required property string modelData
                    theme: center.theme; text: modelData; selected: center.filter===index; onClicked: center.filter=index
                }
            }
        }
        Flow {
            visible: center.progress.available; Layout.fillWidth: true; spacing: 5
            Repeater {
                model: center.groups
                delegate: WButton {
                    required property var modelData
                    theme: center.theme; text: modelData[1]; selected: center.group===modelData[0]; onClicked: center.group=modelData[0]
                    implicitHeight: 29
                }
            }
        }
        Note { visible: center.progress.available && !center.visibleAwards.length; text: "Нет достижений по этому фильтру." }
        GridLayout {
            objectName: "WitherSocialAwards"
            visible: center.progress.available
            Layout.fillWidth: true; columns: width>=660 ? 2 : 1; columnSpacing: 6; rowSpacing: 5
            Repeater {
                model: center.visibleAwards
                delegate: AwardTile {
                    required property var modelData
                    title: modelData.title; task: modelData.task; glyph: modelData.icon; level: modelData.rank
                    unlocked: center.progress.available && !!center.progress.dates[modelData.id]
                    statusText: !center.progress.available ? "Нет данных" : unlocked ? "✓ Получено · "+center.progress.dates[modelData.id] :
                                modelData.group==="Transfer" ? "Отслеживание передач пока недоступно" : "Не получено"
                    reward: modelData.rank ? center.l("Эксклюзивное оформление профиля", "Exclusive profile style") :
                            modelData.group==="Transfer" && !unlocked ? "" :
                            center.xpReward(modelData.xp > 0 && center.rankedRewards ? center.rankedAwardXp : modelData.xp)
                    rarityText: center.progress.available && center.progress.rarity[modelData.id]!==undefined ?
                                String(center.progress.rarity[modelData.id]).replace(".",",")+" %" : ""
                }
            }
        }
    }

    component IconTile: Rectangle {
        required property string shape
        required property color tint
        Layout.preferredWidth: 34; Layout.preferredHeight: 34
        color: center.theme[11]; radius: 4
        AchievementIcon { anchors.fill: parent; shapeKey: parent.shape; ink: parent.tint }
    }
    component AwardTile: Card {
        id: award
        property string title
        property string task
        property string glyph
        property int level: 0
        property bool unlocked
        property string statusText
        property string reward
        property string rarityText: ""
        property bool compactTile: false
        inset: compactTile ? 9 : 10; gap: 2
        radius: 15
        Layout.alignment: Qt.AlignTop
        RowLayout {
            Layout.fillWidth: true; Layout.minimumHeight: award.compactTile ? 47 : 62; spacing: 9
            IconTile { visible: award.level===0; shape: award.glyph; tint: award.unlocked ? center.success : center.theme[16]; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
            RankBadge { visible: award.level>0; level: award.level; Layout.preferredWidth: 46; Layout.preferredHeight: 46; Layout.alignment: Qt.AlignTop }
            ColumnLayout {
                Layout.fillWidth: true; spacing: 0
                Title { text: title; font.pixelSize: 13; font.weight: Font.DemiBold; Layout.preferredHeight: 17*lineCount }
                Note { text: task; font.pixelSize: 11; color: center.theme[14]; Layout.preferredHeight: 15*lineCount }
                Note { text: statusText; font.pixelSize: 11; font.weight: Font.DemiBold; color: unlocked ? center.success : center.theme[15]; Layout.preferredHeight: 15*lineCount }
            }
            ColumnLayout {
                visible: award.reward!=="" || award.rarityText!==""; Layout.preferredWidth: Math.min(105, award.width / 4); spacing: 3
                Note { objectName: "awardXpReward"; visible: !!award.reward; text: award.reward; color: center.theme[14]; horizontalAlignment: Text.AlignRight; font.pixelSize: 11 }
                Note { visible: !!award.rarityText; text: award.rarityText; horizontalAlignment: Text.AlignRight; font.pixelSize: 11 }
            }
        }
    }
    component Card: Rectangle {
        id: card
        default property alias body: layout.data
        property int inset: 14
        property int gap: 6
        Layout.fillWidth: true; implicitHeight: layout.implicitHeight+2*inset
        radius: 15; color: center.theme[3]; border.color: Wpf.tone(center.theme,"#433850")
        ColumnLayout { id: layout; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: card.inset; spacing: card.gap }
    }
    component Title: Label { Layout.fillWidth: true; color: center.theme[14]; font.bold: true; font.pixelSize: 16; wrapMode: Text.Wrap }
    component Note: Label { Layout.fillWidth: true; color: center.theme[15]; font.pixelSize: 12; wrapMode: Text.Wrap }
}
