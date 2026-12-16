import QtQuick
import "WorkshopCatalog.js" as Catalog

QtObject {
    id: model
    objectName: "workshopStore"
    property var service: null
    property bool live: false
    readonly property var snapshot: service?.shopState || ({})
    readonly property bool busy: live && !!service?.shopBusy
    readonly property bool loaded: !live || snapshot.balance !== undefined
    readonly property var catalog: !live ? Catalog.items : (snapshot.items || []).map(row => {
        const artwork = Catalog.items.find(item => item.id === row.id && item.slot === row.slot)
        return Object.assign({title:artwork?.title || row.id},row,{art:Catalog.artwork(row.id,row.slot) || row.art || ""})
    })
    // Keep bundled art viewable when the server is unavailable, but never treat it as current inventory or pricing.
    readonly property bool artOnly: live && (!loaded || !catalog.length)
    readonly property var displayCatalog: artOnly ? Catalog.items : catalog
    required property int previewLevel
    readonly property int level: live ? (snapshot.level || 1) : previewLevel
    property string account: ""
    property var ledgers: ({})
    readonly property var initial: ({coins:260,owned:["farmer-hat-frame"],worn:{}})
    readonly property var ledger: ledgers[account] || initial
    readonly property int coins: live ? (snapshot.balance ?? 0) : ledger.coins
    function find(id: string): var { return catalog.find(item=>item.id===id) || null }
    function findForPreview(id: string): var { return displayCatalog.find(item=>item.id===id) || null }
    function worn(slot: int): var { return find((live ? snapshot.equipped?.[slot] : ledger.worn[slot]) || "") }
    function owned(id: string): bool { return live ? !!find(id)?.owned : ledger.owned.includes(id) }
    function canBuy(id: string): bool {
        const item=find(id)
        return !!account && !!item && loaded && !busy && !owned(id) && Number.isInteger(item.price) && item.price>=0 && item.level<=level && coins>=item.price
    }
    function update(balance: int, items: var, equipped: var) {
        const next=Object.assign({},ledgers)
        next[account]={coins:balance,owned:items,worn:equipped}
        ledgers=next
    }
    function buy(id: string, shown: int): bool {
        if (!canBuy(id) || find(id).price !== shown) return false
        if (live) return !!service?.buyShopItem(id,shown)
        update(coins-find(id).price,ledger.owned.concat(id),ledger.worn)
        return true
    }
    function equip(id: string): bool {
        const item=find(id)
        if (!account || !item || !owned(id) || busy) return false
        if (live) return !!service?.setShopItem(item.slot,id)
        const next=Object.assign({},ledger.worn)
        next[item.slot]=id
        update(coins,ledger.owned,next)
        return true
    }
    function remove(slot: int) {
        if (live) {
            if (account && !busy && worn(slot)) service?.setShopItem(slot,"")
            return
        }
        if (!account || !ledger.worn[slot]) return
        const next=Object.assign({},ledger.worn)
        delete next[slot]
        update(coins,ledger.owned,next)
    }
}
