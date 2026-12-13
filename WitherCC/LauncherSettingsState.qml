import QtQuick

QtObject {
    id: state
    objectName: "launcherSettingsState"
    required property var bridge
    property var initial: ({})
    readonly property var defaults: ({theme:0,language:0,motion:0,memoryMode:0,memory:"4",winter:true,timer:true,notices:true,sound:true,dnd:false,dndGame:true,tray:true,prepare:true,updates:2,discord:2,links:true,cadence:3})
    readonly property var presets: [512,2048,4096,8192,16384,32768]
    property var committed: Object.assign({}, defaults, initial)
    property var draft: Object.assign({}, committed)
    property string status: ""
    property int limit: 32768
    readonly property int amount: parse(draft.memory)
    readonly property bool invalid: draft.memoryMode === 1 && amount === 0
    readonly property bool dirty: Object.keys(defaults).some(k => k === "memory" ? draft.memoryMode === 1 && amount !== parse(committed.memory) : draft[k] !== committed[k])
    function parse(raw: string): int {
        const s=raw.trim().replace(",",".")
        if (!/^(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)$/.test(s)) return 0
        const n=Number(s)*1024
        return Number.isInteger(n) && n>=512 && n<=limit ? n : 0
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
    function reset() { draft=Object.assign({},committed); status="" }
    function save(): bool {
        if (!dirty || invalid) return false
        const next=Object.assign({},draft)
        next.memory=draft.memoryMode===1 ? String(amount/1024) : committed.memory
        if (!bridge.save(next)) { status=committed.language===1 ? "Settings could not be saved." : "Не удалось сохранить настройки."; return false }
        committed=next; reset()
        status=committed.language===1 ? "Settings saved" : "Настройки сохранены"
        return true
    }
    function setAppearance(key: string, value: var): bool {
        if (key !== "theme" && key !== "language" && key !== "motion" && key !== "winter") return false
        if (key === "winter" ? typeof value !== "boolean" :
            !Number.isInteger(value) || value < 0 || value > (key === "theme" ? 4 : key === "motion" ? 2 : 1)) return false
        const update = {}; update[key] = value
        const candidate = Object.assign({},committed,update)
        if (!bridge.save(candidate)) { status = committed.language===1 ? "Settings could not be saved." : "Не удалось сохранить настройки."; return false }
        committed = candidate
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
