.pragma library

const kindNames = ["","Моды","Ресурспаки","Шейдеры","Миры"]
const summaries = ["","Включай и отключай моды этой сборки.","Включай установленные ресурспаки в настройках Minecraft.",
    "Добавь совместимый шейдер из каталога или с диска.","Миры появляются в меню одиночной игры этой сборки."]
const empty = ["","В этой сборке пока нет модов.","В этой сборке пока нет ресурспаков.","В этой сборке пока нет шейдеров.","Сохранённых миров пока нет."]

const installed = [
    {id:"sodium",name:"Sodium",file:"sodium-fabric-0.6.10.jar",version:"0.6.10",date:"2026-12-10",size:"1,2 МиБ",enabled:true,kind:1},
    {id:"iris",name:"Iris Shaders",file:"iris-fabric-1.8.8.jar",version:"1.8.8",date:"2026-12-09",size:"2,6 МиБ",enabled:true,kind:1},
    {id:"jade",name:"Jade",file:"jade-15.9.jar.disabled",version:"15.9",date:"2026-12-11",size:"608 КиБ",enabled:false,kind:1},
    {id:"faithful",name:"Faithful 32x",file:"faithful-32x.zip",version:"1.21",date:"2026-12-06",size:"7,1 МиБ",enabled:true,kind:2},
    {id:"complementary",name:"Complementary Reimagined",file:"ComplementaryReimagined_r5.5.zip",version:"r5.5",date:"2026-12-07",size:"440 КиБ",enabled:true,kind:3},
    {id:"local-world",name:"Демонстрационный мир",file:"Wither demo world",version:"1.21.1",date:"2026-12-08",size:"12 МиБ",enabled:true,kind:4}
]
const projects = [
    {id:"sodium",kind:1,name:"Sodium",source:"Modrinth",desc:"Оптимизация клиентской отрисовки.",loader:"Fabric",versions:["0.6.10","0.6.9"],game:"1.21.1",file:"sodium-fabric",size:"1,2 МиБ"},
    {id:"lithium",kind:1,name:"Lithium",source:"Modrinth",desc:"Оптимизация логики игры.",loader:"Fabric",versions:["0.14.8","0.14.7"],game:"1.21.1",file:"lithium-fabric",size:"720 КиБ"},
    {id:"ferrite",kind:1,name:"FerriteCore",source:"Modrinth",desc:"Снижение потребления памяти.",loader:"NeoForge",versions:["7.0.2"],game:"1.21.1",file:"ferritecore",size:"133 КиБ"},
    {id:"jade",kind:1,name:"Jade",source:"CurseForge",desc:"Информация о блоках и сущностях.",loader:"Fabric",versions:["15.9"],game:"1.21.1",file:"jade",size:"608 КиБ"},
    {id:"vanilla-tweaks",kind:2,name:"Vanilla Tweaks",source:"Modrinth",desc:"Небольшие изменения стандартных текстур.",loader:"",versions:["1.21.1","1.21"],game:"1.21.1",file:"vanilla-tweaks",size:"2,4 МиБ"},
    {id:"bsl",kind:3,name:"BSL Shaders",source:"Modrinth",desc:"Пакет шейдеров для освещения и воды.",loader:"",versions:["8.4","8.3"],game:"1.21.1",file:"bsl-shaders",size:"463 КиБ"},
    {id:"sample-world",kind:4,name:"Тестовый остров",source:"Modrinth",desc:"Демонстрационная запись каталога миров.",loader:"",versions:["1.0"],game:"1.21.1",file:"demo-island",size:"8 МиБ"}
]

function rowsFor(items, kind, query, sort) {
    return filteredRows(items,kind,query).sort((a,b)=>{
            if (sort===1 && a.modified!==undefined && b.modified!==undefined && a.modified!==b.modified) return b.modified-a.modified
            if (sort===1 && a.date!==b.date) return b.date.localeCompare(a.date)
            if (sort>=2 && a.enabled!==b.enabled) return sort===2 ? Number(b.enabled)-Number(a.enabled) : Number(a.enabled)-Number(b.enabled)
            return displayName(a).localeCompare(displayName(b)) || a.id.localeCompare(b.id)
        })
}
function filteredRows(items,kind,query) {
    const term=query.trim().toLowerCase()
    return items.filter(row=>row.kind===kind && !row.archived &&
        (row.name.toLowerCase().includes(term) || row.file.toLowerCase().includes(term)))
}
function displayName(row) {
    return row.kind!==1 && typeof row.modified==="number" ? row.file : row.name
}
function displayMetadata(row) {
    const changed = typeof row.modified==="number" && row.modified>0
        ? Qt.formatDateTime(new Date(row.modified), "dd.MM.yyyy HH:mm")
        : (row.date ? displayDate(row.date) : "")
    const version = !row.version || row.version==="—" ? "Версия не указана" : row.version
    return changed && changed!=="—" ? version+" · "+changed : version
}
function displayDate(date) {
    const chunks = date.split("-")
    return chunks.length === 3 ? chunks[2]+"."+chunks[1]+"."+chunks[0] : "—"
}
