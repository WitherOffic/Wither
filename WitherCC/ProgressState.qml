import QtQuick
import "ProgressLogic.js" as Logic

QtObject {
    objectName: "progressState"
    required property var account
    property int demoXp: 46050
    property int demoSeconds: 432000
    readonly property var demoWeek: [0,3600,2400,0,1800,7200,5200]
    property var demoPacks: [{key:"modrinth:fixture-alpha",seconds:100800},{key:"Modrinth:fixture-alpha",seconds:7800},
                            {key:"local:fixture-beta",seconds:7200},{key:"local:fixture-gamma",seconds:3599},
                            {key:"unverified:fixture-delta",seconds:360000}]
    readonly property bool demoAvailable: account.onlineData
    readonly property var verified: account.online && witherTime ? witherTime.verifiedProfile : ({})
    readonly property var dates: demoAvailable ? ({"friend-first":"2 февр. 2026","chat-first":"4 февр. 2026"}) : (verified.dates || ({}))
    readonly property var rarity: demoAvailable ? ({"friend-first":25,"chat-first":12.5,"friend-five":12.5}) : (verified.rarity || ({}))
    readonly property var rank: demoAvailable ? Logic.rank(demoXp) : (verified.rank || null)
    readonly property int totalXp: demoAvailable ? demoXp : (rank?.totalXp || 0)
    readonly property bool available: !!rank
    readonly property bool awaitingWither: account.online && !available
    readonly property string progressNotice: account.online && witherTime ? witherTime.verifiedProgressNotice : ""
    property var witherTime: null
    readonly property var serverHours: account.online && witherTime ? witherTime.data : ({})
    readonly property bool timeAvailable: demoAvailable || serverHours.totalSeconds !== undefined
    readonly property real totalSeconds: demoAvailable ? demoSeconds : timeAvailable ? serverHours.totalSeconds : 0
    readonly property string timeNotice: account.online && witherTime ? witherTime.notice : ""
    readonly property var hours: demoAvailable ? Logic.hours(demoSeconds) : timeAvailable ? serverHours : Logic.hours(0)
    readonly property var packStats: timeAvailable && !demoAvailable ? serverHours : Logic.canonical(demoAvailable ? demoPacks : [])
    function track(seconds: int): var { return Logic.hours(seconds) }
    function rankAt(xp: int): var { return Logic.rank(xp) }
}
