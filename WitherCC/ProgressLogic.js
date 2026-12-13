.pragma library
.import "ProgressCatalog.js" as Catalog

function rank(totalXp) {
    let remaining = Math.max(0, Math.floor(totalXp || 0))
    for (let level=1; level<100; ++level) {
        const target = 2500 + 325*(level-1)
        if (remaining < target) return {level:level,step:remaining,target:target,max:false}
        remaining -= target
    }
    return {level:100,step:1,target:1,max:true}
}
function hours(seconds) {
    const total = Math.max(0, seconds || 0)
    const tiers = Catalog.tiers
    let done=0
    while (done<tiers.length && total>=tiers[done]*3600) done++
    if (done===tiers.length) return {earned:done,target:tiers[tiers.length-1],fraction:1}
    const from = done ? tiers[done-1]*3600 : 0
    const to = tiers[done]*3600
    return {earned:done,target:tiers[done],fraction:Math.max(0,Math.min(1,(total-from)/(to-from)))}
}
function canonical(rows) {
    const packs={}
    for (const row of rows || []) {
        const key=String(row.key || "").toLowerCase()
        if (!/^(local|modrinth):.+$/.test(key) || !Number.isFinite(row.seconds) || row.seconds<0) continue
        packs[key]=Math.max(packs[key] || 0, Math.floor(row.seconds))
    }
    const values=Object.values(packs)
    return {used:values.filter(s=>s>=3600).length,longest:Math.max(0,...values)}
}
function duration(seconds) {
    const whole=Math.floor(Math.max(0,seconds)/3600)
    const minutes=Math.floor((Math.max(0,seconds)%3600)/60)
    return whole+" ч "+minutes+" мин"
}
function known(ids) {
    return (ids || []).map(id=>Catalog.awards.find(row=>row.id===id)).filter(Boolean)
}
