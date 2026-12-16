import QtQuick

QtObject {
    id: state
    objectName: "launcherSettingsState"
    required property var bridge
    property var initial: ({})
    readonly property var defaults: ({theme:0,polarNight:false,seasonalTheme:"",seasonalChoiceKey:"",seasonalAppliedKeys:"",manualThemeWaiting:false,language:0,motion:0,memoryMode:0,memory:"4",winter:true,timer:true,notices:true,sound:true,dnd:false,dndGame:true,tray:true,prepare:true,skipMinecraftAccessibilityIntro:false,updates:2,discord:2,links:true,cadence:3})
    readonly property var presets: [512,2048,4096,8192,16384,32768]
    property var committed: normalized(initial)
    property var draft: Object.assign({}, committed)
    property string status: ""
    property int limit: 32768
    // The provider exposes a time-limited lease based on the first-party server clock.
    property var seasonInfo: ({available:false, id:"", key:""})
    readonly property var seasonNames: ({
        spring:["Цветение сакуры","Cherry Blossom"],
        summer:["Вечер светлячков","Firefly Evening"],
        autumn:["Янтарный лес","Amber Forest"],
        winter:["Полярная ночь","Polar Night"]
    })
    readonly property string currentSeasonId: seasonInfo.available && seasonNames[seasonInfo.id] ? seasonInfo.id : ""
    readonly property string currentSeasonKey: currentSeasonId && /^[a-z0-9-]{1,40}$/.test(seasonInfo.key) ? seasonInfo.key : ""
    readonly property bool seasonalAvailable: currentSeasonKey !== ""
    readonly property int seasonalIndex: 5
    readonly property bool seasonalActive: seasonalAvailable && committed.seasonalTheme === currentSeasonId
        && committed.seasonalChoiceKey === currentSeasonKey
    readonly property int appearanceDraftIndex: seasonalAvailable && draft.seasonalTheme === currentSeasonId
        && draft.seasonalChoiceKey === currentSeasonKey ? seasonalIndex : draft.theme
    readonly property string selectedSeasonName: seasonalAvailable ? seasonNames[currentSeasonId][0] : ""
    readonly property string selectedSeasonNameEn: seasonalAvailable ? seasonNames[currentSeasonId][1] : ""
    function seasonChoiceLabel(english: bool): string {
        const title = english ? selectedSeasonNameEn : selectedSeasonName
        const cutoff = Number(seasonInfo.endsUtcMs || 0)
        if (!seasonalAvailable || !Number.isFinite(cutoff) || cutoff <= 0) return title
        // Exclusive UTC cutoff; display the last included day in the event's UTC+07:00 calendar.
        const day = new Date(cutoff - 1 + 7 * 3600000)
        if (isNaN(day.getTime())) return title
        const months = english
            ? ["Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"]
            : ["января","февраля","марта","апреля","мая","июня","июля","августа","сентября","октября","ноября","декабря"]
        return title + (english ? " · available until " : " · доступна до ") + day.getUTCDate() + " " + months[day.getUTCMonth()]
    }
    property bool appearancePending: false
    onSeasonInfoChanged: Qt.callLater(applyCurrentSeason)
    Component.onCompleted: Qt.callLater(applyCurrentSeason)
    function addApplied(raw, key) {
        const previous = String(raw || "").split(",").filter(value => /^[a-z0-9-]{1,40}$/.test(value))
        if (key && !previous.includes(key)) previous.push(key)
        return previous.slice(-16).join(",")
    }
    function applyCurrentSeason() {
        const key = currentSeasonKey
        if (!key || appearancePending || String(committed.seasonalAppliedKeys).split(",").includes(key)) return
        const update = {seasonalAppliedKeys:addApplied(committed.seasonalAppliedKeys,key),manualThemeWaiting:false}
        if (committed.manualThemeWaiting) {
            Object.assign(update,{seasonalTheme:"",seasonalChoiceKey:"",polarNight:false})
        } else {
            Object.assign(update,{seasonalTheme:currentSeasonId,seasonalChoiceKey:key,polarNight:currentSeasonId==="winter"})
        }
        const candidate=Object.assign({},committed,update)
        if (!bridge.save(candidate)) return
        committed=candidate
        draft=Object.assign({},draft,update)
    }
    function appearanceUpdate(index, base) {
        const isSeason = index === seasonalIndex
        return {theme:isSeason ? base.theme : index,
            seasonalTheme:isSeason ? currentSeasonId : "",
            seasonalChoiceKey:isSeason ? currentSeasonKey : "",
            polarNight:isSeason && currentSeasonId==="winter",
            seasonalAppliedKeys:addApplied(base.seasonalAppliedKeys,currentSeasonKey),
            manualThemeWaiting:!currentSeasonKey && !base.seasonalAppliedKeys}
    }
    function chooseAppearanceTheme(index: int) {
        if (!Number.isInteger(index) || index < 0 || index > seasonalIndex ||
                (index === seasonalIndex && !seasonalAvailable) || index === appearanceDraftIndex) return
        appearancePending = true
        draft = Object.assign({},draft,appearanceUpdate(index,draft))
        status = ""
    }
    readonly property int amount: parse(draft.memory)
    readonly property bool invalid: draft.memoryMode === 1 && amount === 0
    readonly property bool dirty: Object.keys(defaults).some(k => k === "memory" ? draft.memoryMode === 1 && amount !== parse(committed.memory) : draft[k] !== committed[k])
    function normalized(values): var {
        const prefs=Object.assign({},defaults,values)
        if (!Number.isInteger(prefs.theme) || prefs.theme < 0 || prefs.theme >= seasonalIndex)
            prefs.theme=defaults.theme
        prefs.seasonalAppliedKeys=addApplied(prefs.seasonalAppliedKeys,"")
        prefs.seasonalTheme=seasonNames[prefs.seasonalTheme] ? prefs.seasonalTheme : ""
        prefs.seasonalChoiceKey=/^[a-z0-9-]{1,40}$/.test(prefs.seasonalChoiceKey) ? prefs.seasonalChoiceKey : ""
        prefs.polarNight=prefs.seasonalTheme==="winter"
        prefs.manualThemeWaiting=prefs.manualThemeWaiting === true
        prefs.skipMinecraftAccessibilityIntro=prefs.skipMinecraftAccessibilityIntro === true
        const n=inspectMemory(String(prefs.memory))
        if (n > limit) prefs.memory=String(limit/1024)
        return prefs
    }
    function parse(raw: string): int {
        const n=inspectMemory(raw)
        return n<=limit ? n : 0
    }
    function inspectMemory(raw: string): int {
        const s=raw.trim().replace(",",".")
        if (!/^(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)$/.test(s)) return 0
        const n=Number(s)*1024
        return Number.isInteger(n) && n>=512 && n<=2147483647 ? n : 0
    }
    function write(key: string, value: var) {
        if (draft[key] === value) return
        const change=Object.assign({},draft)
        change[key]=value
        draft=change
        status=""
    }
    function chooseRam(mib: int) { write("memory",String(Math.max(512,Math.min(mib,limit))/1024)) }
    function ramPosition(mib: int): real {
        for(let i=1;i<presets.length;++i) if(mib<=presets[i]) return (i-1)*100+100*(mib-presets[i-1])/(presets[i]-presets[i-1])
        return 500
    }
    function choosePosition(value: real) {
        const i=Math.min(4,Math.floor(value/100))
        chooseRam(Math.round((presets[i]+(value/100-i)*(presets[i+1]-presets[i]))/128)*128)
    }
    function reset() { appearancePending=false; draft=Object.assign({},committed); status=""; Qt.callLater(applyCurrentSeason) }
    function save(): bool {
        if (!dirty || invalid) return false
        const next=Object.assign({},draft)
        if (appearancePending) {
            if (next.seasonalTheme && (!seasonalAvailable || next.seasonalChoiceKey !== currentSeasonKey)) return false
            if (!next.seasonalTheme) Object.assign(next,appearanceUpdate(next.theme,next))
        }
        next.memory=draft.memoryMode===1 ? String(amount/1024) : committed.memory
        if (!bridge.save(next)) { status=committed.language===1 ? "Settings could not be saved." : "Не удалось сохранить настройки."; return false }
        committed=next; reset()
        status=committed.language===1 ? "Settings saved" : "Настройки сохранены"
        return true
    }
    function setAppearance(key: string, value: var): bool {
        if (key !== "theme" && key !== "language" && key !== "motion" && key !== "winter") return false
        if (key === "winter" ? typeof value !== "boolean" :
            !Number.isInteger(value) || value < 0 || value > (key === "theme" ? seasonalIndex : key === "motion" ? 2 : 1)) return false
        if (key === "theme" && value === seasonalIndex && !seasonalAvailable) return false
        const update = key === "theme" ? appearanceUpdate(value,committed) : {[key]:value}
        const candidate = Object.assign({},committed,update)
        if (!bridge.save(candidate)) { status = committed.language===1 ? "Settings could not be saved." : "Не удалось сохранить настройки."; return false }
        committed = candidate
        if (key === "theme") appearancePending=false
        draft = Object.assign({},draft,update)
        status = committed.language===1 ? "Settings saved" : "Настройки сохранены"
        return true
    }
    function setCadence(index: int) {
        if(index<0 || index>3) return
        const candidate=Object.assign({},committed,{cadence:index})
        if(!bridge.save(candidate)) return
        committed=candidate
        draft=Object.assign({},draft,{cadence:index})
    }
}
