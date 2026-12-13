import QtQuick

QtObject {
    id: model
    objectName: "friendsState"
    property bool fixtureMode: true
    property var service: null
    readonly property int unreadTotal: !fixtureMode && service ? service.unreadTotal : 0
    readonly property var unreadByPeer: !fixtureMode && service ? service.unreadByPeer : ({})
    function unreadFor(id: string): int { return unreadByPeer[id] || 0 }
    function unreadLabel(count: int): string { return count>99 ? "99+" : String(count) }
    readonly property bool liveReady: !!service && service.friendsRoster.sharing !== undefined
    readonly property bool liveBusy: !!service && service.friendsBusy
    readonly property string liveNotice: service ? service.friendsNotice : ""
    function refresh() {
        if (fixtureMode) notice = "Тестовый список обновлён."
        else if (service) service.refreshFriends()
    }
    property var friends: !fixtureMode ? (liveReady ? service.friendsRoster.friends : []) : [
        {id:"atlas",nick:"Atlas",online:true,game:"Fabric 1.21.1",total:"12 ч 40 мин",level:3,xp:675,target:3150,week:[35,8,0,66,21,0,100],weekTotal:"4 ч 11 мин",awards:["friend-first","chat-first","invite-first","tenure-30","friend-five"],art:"assets/social/amethyst.jpg",last:"С нами с 1 декабря 2026 г."},
        {id:"lumen",nick:"Lumen",privateProfile:true,online:false,game:"",total:"4 ч 15 мин",art:"assets/social/frost.jpg",last:"С нами с 4 декабря 2026 г."}
    ]
    readonly property var directory: !fixtureMode ? [] : [
        {id:"nova",nick:"Nova",online:true,game:"",total:"0 сек",art:"assets/social/aurora.jpg",last:"С нами с 8 декабря 2026 г."},
        {id:"cedar",nick:"Cedar",online:false,game:"",total:"0 сек",art:"assets/social/profile.jpg",last:"С нами с 9 декабря 2026 г."}
    ]
    property var incoming: fixtureMode ? ["nova"] : []
    property var outgoing: []
    property string selectedId: "atlas"
    property bool activityVisible: fixtureMode || (liveReady && service.friendsRoster.sharing)
    property bool onlineOnly: false
    property string query: ""
    property string code: ""
    property string notice: ""
    property var gameInvites: fixtureMode ? [{id:"fixture-game",friendId:"atlas",pack:"Fabric 1.21.1"}] : []
    property var sentGame: []
    property var chats: !fixtureMode ? ({}) : ({
        atlas: [{text:"Сборка готова, залетаем вечером?", mine:false,time:"18:36",pack:"Fabric 1.21.1"},
                {text:"Да, давай после семи.",mine:true,time:"18:37"}],
        lumen: [{text:"Глянь новую сборку, когда будет время.",mine:false,time:"17:10"}]
    })
    property var olderShown: ({})
    property var drafts: ({})
    readonly property bool hasUnsentDraft: Object.keys(drafts).some(peer => drafts[peer].length > 0)
    function group(friend: var): int {
        if (friend.status==="playing" || (friend.status===undefined && !!friend.game)) return 0
        if (friend.status==="online" || friend.online) return 1
        return friend.status==="hidden" ? 3 : 2
    }
    readonly property var filtered: friends.filter(f=>(!onlineOnly || f.online) &&
        f.nick.toLowerCase().includes(query.trim().toLowerCase())).sort((a,b) => {
        const byState=group(a)-group(b)
        if(byState) return byState
        const n=a.nick.toLowerCase(), m=b.nick.toLowerCase()
        return n<m ? -1 : n>m ? 1 : 0
    })
    readonly property int onlineCount: friends.filter(f=>f.online).length
    readonly property int playingCount: friends.filter(f=>group(f)===0).length
    readonly property var selected: filtered.find(f=>f.id===selectedId) || filtered[0] || null
    function friend(id: string): var { return friends.find(f=>f.id===id) || null }
    function candidate(id: string): var { return directory.find(f=>f.id===id) || null }
    function select(id: string) { if (friend(id)) selectedId = id }
    function searchDirectory(nick: string): var {
        const name = nick.trim().toLowerCase()
        return name ? directory.find(f=>f.nick.toLowerCase()===name) || null : null
    }
    function sendRequest(id: string): bool {
        if (!fixtureMode) return false
        if (!candidate(id) || friend(id) || incoming.includes(id) || outgoing.includes(id)) return false
        outgoing = outgoing.concat(id)
        notice = "Заявка отправлена в предпросмотре."
        return true
    }
    function acceptIncoming(id: string): bool {
        if (!fixtureMode) return false
        if (!incoming.includes(id) || !candidate(id) || friend(id)) return false
        friends = friends.concat(candidate(id))
        incoming = incoming.filter(p=>p!==id)
        select(id)
        notice = "Друг добавлен."
        return true
    }
    function declineIncoming(id: string) { if (!fixtureMode) return; incoming = incoming.filter(p=>p!==id) }
    function cancelRequest(id: string) { if (!fixtureMode) return; outgoing = outgoing.filter(p=>p!==id) }
    function createCode() { if (!fixtureMode) return; code = "WITHER-PREVIEW-ATLAS" }
    function acceptCode(input: string): bool {
        if (!fixtureMode) return false
        const id = "cedar"
        if (input.trim().toUpperCase()!=="WITHER-PREVIEW-CEDAR" || friend(id)) return false
        outgoing = outgoing.filter(p=>p!==id)
        friends = friends.concat(candidate(id))
        select(id)
        notice = "Друг добавлен по тестовому коду."
        return true
    }
    function remove(id: string) {
        if (!fixtureMode) return
        if (!friend(id)) return
        friends = friends.filter(f=>f.id!==id)
        gameInvites = gameInvites.filter(i=>i.friendId!==id)
        sentGame = sentGame.filter(i=>i!==id)
        for (const key of ["chats","olderShown","drafts"]) {
            const values = Object.assign({},model[key])
            delete values[id]
            model[key] = values
        }
        if (selectedId===id) selectedId = friends[0] ? friends[0].id : ""
        notice = "Друг удалён."
    }
    function sendMessage(id: string, value: string): bool {
        if (!fixtureMode) return false
        const message = value.trim()
        if (!friend(id) || !message || message.length>500) return false
        const update = Object.assign({},chats)
        update[id] = (update[id] || []).concat({text:message,mine:true,time:"Сейчас"})
        chats = update
        setDraft(id,"")
        return true
    }
    function setDraft(id: string, value: string) {
        if (!friend(id)) return
        const values = Object.assign({},drafts)
        values[id] = value.slice(0,500)
        drafts = values
    }
    function showOlder(id: string) {
        if (id!=="atlas" || olderShown[id] || !friend(id)) return
        const values = Object.assign({},olderShown)
        values[id] = true
        olderShown = values
        const update = Object.assign({},chats)
        update[id]=[{text:"Привет! Проверил настройки Fabric.",mine:false,time:"Вчера"}].concat(update[id] || [])
        chats = update
    }
    function sendPack(id: string, pack: string) {
        if (!fixtureMode) return
        if (!friend(id) || !pack) return
        const update = Object.assign({},chats)
        update[id] = (update[id] || []).concat({text:"Сборка от друга",mine:true,time:"Сейчас",pack:pack})
        chats = update
        notice = "Карточка сборки добавлена в предпросмотре."
    }
    function sendScreenshot(id: string, shot: var) {
        if (!fixtureMode) return
        if (!friend(id) || !shot?.art) return
        const update=Object.assign({},chats)
        update[id]=(update[id] || []).concat({text:shot.filename,mine:true,time:"Сейчас",screenshot:shot.art})
        chats=update
    }
    function sendGameInvite(id: string) {
        if (!fixtureMode) return
        const person = friend(id)
        if (!person || !person.online || sentGame.includes(id)) return
        sentGame = sentGame.concat(id)
        notice = "Приглашение в игру добавлено в предпросмотре."
    }
    function resolveGame(invite: string, accept: bool) {
        if (!fixtureMode) return
        if (!gameInvites.some(i=>i.id===invite)) return
        gameInvites=gameInvites.filter(i=>i.id!==invite)
        notice=accept ? "Приглашение принято в предпросмотре. Minecraft не запущен." : "Приглашение отклонено."
    }
}
