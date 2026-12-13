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
    property int filter: 0
    property string group: ""
    readonly property var groups: [["","Все категории"],["Social","Общение"],["Tenure","Стаж"],["Transfer","Передача"],
                                   ["Collection","Коллекция"],["Rank","Уровни"]]
    readonly property var visibleAwards: Catalog.awards.filter(row=>(group==="" || group===row.group || group==="Social" && !row.group) &&
            (filter===0 || (filter===1 && progress.available && !!progress.dates[row.id]) || (filter===2 && (!progress.available || !progress.dates[row.id]))))
    readonly property var tiers: Catalog.tiers
    readonly property bool pale: Qt.colorEqual(theme[16],"#00695e")
    readonly property color success: pale ? "#205941" : "#a9dec4"
    function grouped(n: int): string {return Number(n).toLocaleString(Qt.locale("ru_RU"),"f",0)}
    readonly property var packGoals: [
        {title:"Первые следы",task:"Наиграй час в одной сборке.",now:progress.packStats.longest,goal:3600,icon:"cube"},
        {title:"Картограф миров",task:"Наиграй по часу в трёх разных сборках.",now:progress.packStats.used,goal:3,icon:"map"},
        {title:"Пять горизонтов",task:"Наиграй по часу в пяти разных сборках.",now:progress.packStats.used,goal:5,icon:"star"},
        {title:"Дом среди миров",task:"Наиграй 25 часов в одной сборке.",now:progress.packStats.longest,goal:90000,icon:"house"},
        {title:"Полиглот III",task:"Наиграй по часу в десяти разных сборках.",now:progress.packStats.used,goal:10,icon:"map"},
        {title:"Верность миру II",task:"Наиграй 100 часов в одной сборке.",now:progress.packStats.longest,goal:360000,icon:"house"},
        {title:"Верность миру III",task:"Наиграй 500 часов в одной сборке.",now:progress.packStats.longest,goal:1800000,icon:"house"}
    ]
    spacing: 9

    Note { visible: center.progress.account.offline; text: "В локальном профиле достижения не начисляются." }
    Card {
        visible: !center.progress.account.offline
        objectName: "WitherHoursAchievement"
        Layout.topMargin: 8
        color: center.theme[13]; inset: 17; gap: 0
        RowLayout {
            Layout.fillWidth: true; spacing: 9
            IconTile { shape: "clock"; tint: center.success; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
            ColumnLayout {
                Layout.fillWidth: true; spacing: 0
                Title { text: "Долгий путь"; font.pixelSize: 21; font.weight: Font.DemiBold; lineHeightMode: Text.FixedHeight; lineHeight: 28 }
                Note { text: "Игровое время на всех ПК, засчитанное Wither."; color: center.theme[14]; lineHeightMode: Text.FixedHeight; lineHeight: 16 }
            }
        }
        Title {
            font.pixelSize: 12; font.weight: Font.DemiBold
            objectName: "witherAchievementPlaytime"
            Layout.topMargin: 10; Layout.bottomMargin: 7
            lineHeightMode: Text.FixedHeight; lineHeight: 16
            text: !center.progress.timeAvailable ? (center.progress.timeNotice || (center.progress.account.online ? "Игровое время Wither недоступно." : "Войди через Microsoft, чтобы увидеть прогресс.")) :
                  center.progress.hours.earned===20 ? "Все этапы пройдены · " + Logic.duration(center.progress.totalSeconds) :
                  "Наиграно: " + Logic.duration(center.progress.totalSeconds) + " · цель " + center.progress.hours.target + " ч"
        }
        GridLayout {
            id: segments
            Layout.bottomMargin: 5; Layout.rightMargin: 1
            objectName: "WitherHourSegments"
            Layout.fillWidth: true
            columns: 20
            columnSpacing: 2; rowSpacing: 4
            Repeater {
                model: center.tiers
                delegate: Rectangle {
                    id: segment
                    objectName: "WitherHours-" + modelData
                    required property int index
                    required property int modelData
                    readonly property real fraction: index<center.progress.hours.earned ? 1 :
                                                        index===center.progress.hours.earned ? center.progress.hours.fraction : 0
                    Layout.fillWidth: true; Layout.preferredWidth: 48; Layout.preferredHeight: 27
                    radius: 0; color: center.theme[11]; clip: true
                    Accessible.name: modelData + " ч" + (fraction===1 ? " · получено" : "")
                    Rectangle { width: Math.round(parent.width*segment.fraction); height: parent.height; color: center.success; radius: 4 }
                    Label {
                        anchors.fill: parent; anchors.margins: 2
                        font.weight: segment.index===center.progress.hours.earned ? Font.DemiBold : Font.Normal
                        visible: segment.index>=center.progress.hours.earned
                        text: Number(segment.modelData).toLocaleString(Qt.locale("ru_RU"), "f", 0)+" ч"; color: center.theme[14]; font.pixelSize: 11; minimumPixelSize: 6
                        fontSizeMode: Text.HorizontalFit; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                    }
                    WitherHint { visible: grain.hovered; text: parent.Accessible.name }
                    HoverHandler { id: grain }
                }
            }
        }
        Note { visible: center.progress.demoAvailable; Layout.topMargin: 7; text: "100 XP за полный час · 1 000 XP за каждую ступень"; font.pixelSize: 11 }
    }
    Card {
        visible: !center.progress.account.offline
        inset: 14; gap: 5
        Title { text: "Полиглот и Верность миру"; font.weight: Font.DemiBold; lineHeightMode: Text.FixedHeight; lineHeight: 21 }
        GridLayout {
            objectName: "WitherPackAwards"
            Layout.fillWidth: true; Layout.rightMargin: 5; Layout.bottomMargin: 5
            columns: width+5>=660 ? 2 : 1; columnSpacing: 5; rowSpacing: 5
            uniformCellWidths: true; uniformCellHeights: true
            Repeater {
                model: center.packGoals
                delegate: AwardTile {
                    required property var modelData
                    title: modelData.title; task: modelData.task; glyph: modelData.icon
                    unlocked: center.progress.timeAvailable && modelData.now>=modelData.goal
                    statusText: !center.progress.timeAvailable ? "Нет данных" : unlocked ? "✓ Получено" : modelData.goal>=3600 ?
                        Logic.duration(modelData.now)+" / "+Math.floor(modelData.goal/3600)+" ч" : modelData.now+" / "+modelData.goal
                    reward: ""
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
                    reward: modelData.rank ? "Эксклюзивное оформление профиля" : "+"+center.grouped(modelData.xp)+" XP"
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
                visible: !award.compactTile && (award.reward!=="" || award.rarityText!==""); Layout.preferredWidth: 105; spacing: 3
                Note { visible: !!award.reward; text: award.reward; color: center.theme[14]; horizontalAlignment: Text.AlignRight; font.pixelSize: 11 }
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
