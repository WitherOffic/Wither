import QtQuick

QtObject {
    id: view
    objectName: "profileState"
    property var auth: null
    property Connections authEvents: Connections {
        target: view.auth || null
        function onChanged() {
            if (view.fixtureMode || !view.auth) return
            view.busy = view.auth.busy
            view.notice = view.auth.notice
            view.account = view.auth.nickname
            view.saved = view.account ? [view.account] : []
        }
        function onAuthenticated() {
            if (!view.fixtureMode) {
                if (view.offline) view.persist(view.offlineName,false,view.localSkin)
                view.offline = false
            }
        }
    }
    required property var storage
    property bool fixtureMode: true
    property var saved: fixtureMode ? ["Игрок Wither", "Игрок Java"] : []
    Component.onCompleted: restoreLocal()
    function restoreLocal() {
        if (fixtureMode) return
        const snapshot=storage.load()
        notice=snapshot.error || ""
        offlineName=snapshot.nickname || ""
        offline=!!snapshot.active
        localSkin=snapshot.skin || ({})
    }
    function persist(name: string, active: bool, skin: var): bool {
        if (storage.save(name,active,skin)) return true
        notice="Не удалось сохранить локальный профиль Wither."
        return false
    }
    property string account: saved[0] || ""
    property string offlineName: ""
    property bool offline: false
    property bool busy: false
    property string pending: ""
    property string notice: ""
    property var localSkin: ({})
    property var accountSkins: ({})
    readonly property var onlineSkin: !online ? ({}) : fixtureMode ? (accountSkins[account] || auth?.profileSkin || ({})) : (auth?.profileSkin || ({}))
    property var visibilityByAccount: ({})
    readonly property bool discoverable: onlineData && visibilityByAccount[account] !== false
    readonly property bool onlineData: fixtureMode && online
    function saveVisibility(show: bool) {
        if (!onlineData || busy) return
        const values = Object.assign({}, visibilityByAccount)
        values[account] = show
        visibilityByAccount = values
    }
    readonly property bool online: !offline && account !== ""
    readonly property string verifiedUuid: online && !fixtureMode && auth ? (auth.verifiedUuid || "") : ""
    readonly property string nickname: online ? account : offline ? offlineName : "Профиль не настроен"
    readonly property string status: offline ? "Локальный профиль" : online ? "Minecraft Java · Microsoft" : "Вход не выполнен"
    function validNick(name: string): bool { return /^[A-Za-z\u0410-\u044f\u0401\u04510-9_]{3,16}$/.test(name.trim()) }
    function saveLocal(name: string, activate: bool): bool {
        if (busy || !validNick(name)) return false
        const next=name.trim(), choose=activate || !account || offline
        if (!persist(next,choose,localSkin)) return false
        offlineName = next
        offline = choose
        notice = offline ? "Активен локальный профиль: " + offlineName : "Локальный ник сохранён: " + offlineName
        return true
    }
    function exitOffline() {
        if (busy || !offline || !persist("",false,({}))) return
        offlineName = ""
        localSkin = ({})
        offline = false
        account = ""
        notice = "Вы вышли из offline аккаунта. Локальный ник удалён."
    }
    function signOut() {
        if (busy || !online) return
        if (!fixtureMode && auth) {
            if (auth.signOut()) {
                offline = offlineName !== ""
                if (offline) persist(offlineName,true,localSkin)
            }
            return
        }
        const previous = account
        saved = saved.filter(item => item !== previous)
        const skins = Object.assign({}, accountSkins)
        delete skins[previous]
        accountSkins = skins
        account = ""
        offline = offlineName !== ""
        notice = "Сеанс Microsoft для выбранного аккаунта удалён с этого ПК."
    }
    function beginAccount(name: string) {
        if (busy) return
        if (!fixtureMode) {
            if (auth) auth.begin()
            else notice="Вход Microsoft недоступен."
            return
        }
        pending = saved.includes(name) ? name : ""
        busy = true
        notice = pending ? "Проверяем выбранный аккаунт…" : "Выберите аккаунт в системном браузере… (предпросмотр)"
    }
    function finishAccount() {
        if (!fixtureMode || !busy || !pending) return
        account = pending
        offline = false
        pending = ""
        busy = false
        notice = "Тестовый аккаунт выбран."
    }
    function cancelAccount() {
        if (!busy) return
        if (!fixtureMode && auth) { auth.cancel(); return }
        pending = ""
        busy = false
        notice = "Вход отменён."
    }
    function saveSkin(value: var): bool {
        if (busy) return false
        if (!fixtureMode && online) { notice="Изменение скина Microsoft ещё не подключено."; return false }
        if (!online) {
            if (!persist(offlineName,offline,value)) return false
            localSkin = value
        } else {
            const skins = Object.assign({}, accountSkins)
            skins[account] = value
            accountSkins = skins
        }
        notice = online ? "Предпросмотр скина обновлён." : "Локальный скин сохранён в Wither."
        return true
    }
}
