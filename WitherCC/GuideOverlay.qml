import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "GuideData.js" as Guide

FocusScope {
    id: view
    objectName: "guideOverlay"
    required property var theme
    required property Item surface
    property bool active: false
    property bool game: true
    property bool emptyServers: false
    property bool friendTargetsAvailable: false
    property bool motion: true
    property int step: 0
    readonly property var targets: game ? Guide.gameTargets : emptyServers ?
        [["server-catalogue",0,"CreateCatalogueServer","+"],["server-catalogue",0,"ImportCatalogueServer","⇩"]] : Guide.serverTargets
    readonly property var copy: game ? Guide.gameCopy : emptyServers ? Guide.emptyserverCopy : Guide.serverCopy
    readonly property int count: targets.length
    readonly property int safeStep: Math.max(0, Math.min(step, count-1))
    readonly property string iconKey: (game ?
        ["Layers","World","Layers","Settings","Players","Players","Terminal","Players","Players","File","Add","Grid"][safeStep] :
        emptyServers ? ["Add","TrayDownload"][safeStep] : ["Grid","Play","Terminal","Settings","World","Players","Layers","File","Folder"][safeStep]) || "Grid"
    readonly property var row: game && emptyServers && step === 1 ?
        ["Серверы","Каталог пока пуст","Здесь будут твои серверы. Начни с кнопки «Создать сервер» или импортируй готовую сборку.","Консоль и настройки доступны после открытия сервера."] : (copy[Math.min(step,copy.length-1)] || ["","","",""])
    readonly property var anchorKeys: game && emptyServers && step === 1 ?
        ["CreateCatalogueServer"] : (targets[safeStep]?.[2] || "").split("|")
    readonly property string anchorKey: anchorKeys[0] || ""
    property var anchorItems: []
    readonly property Item firstTarget: anchorItems[0] || null
    readonly property Item secondTarget: anchorItems[1] || null
    readonly property Item scrollTarget: firstTarget ? containingScroll(firstTarget) : null
    property int stepRevision: 0
    property string geometryTrace: ""
    property rect targetBounds: Qt.rect(0,0,0,0)
    property real holeX: targetBounds.x
    property real holeY: targetBounds.y
    property real holeW: targetBounds.width
    property real holeH: targetBounds.height
    readonly property bool highlighted: targetBounds.width > 0 && targetBounds.height > 0
    signal ensureWorkspaceLayout()
    signal navigate(string pageKey, int tab)
    signal ended(bool completed)
    visible: active
    focus: active
    z: 90
    // Resolve only the requested names, once per page; do not polish every item on every timer tick.
    function resolveTargets(item: Item, keys: var, result: var) {
        if (!item || !item.visible || item === view) return
        const index = keys.indexOf(item.objectName)
        if (index >= 0 && !result[index] && (row.length <= 4 || item.enabled)) result[index] = item
        if (keys.every((_, i) => !!result[i])) return
        for (const child of item.children) {
            resolveTargets(child,keys,result)
            if (keys.every((_, i) => !!result[i])) break
        }
    }
    function containingScroll(target: Item): Item {
        for (let item = target.parent; item && item !== surface; item = item.parent)
            if (typeof item.contentY === "number" && item.contentItem) return item
        return null
    }
    function revealTarget(target: Item) {
        const scroller = containingScroll(target)
        if (!scroller) return
        const y = target.mapToItem(scroller.contentItem,0,0).y
        if (y < scroller.contentY || y + target.height > scroller.contentY + scroller.height)
            scroller.contentY = Math.max(scroller.originY, Math.min(scroller.originY + Math.max(0,scroller.contentHeight-scroller.height), y - 16))
    }
    function boundsFor(target: Item): rect {
        if (!target || !target.visible || target.width < 1 || target.height < 1) return Qt.rect(0,0,0,0)
        const box = target.mapToItem(view,0,0,target.width,target.height)
        let l = Math.max(2, box.x - 7), t = Math.max(2, box.y - 7)
        let r = Math.min(width-2, box.x + box.width + 7), b = Math.min(height-2, box.y + box.height + 7)
        for (let item = target.parent; item && item !== surface; item = item.parent) {
            if (!item.clip) continue
            const crop = item.mapToItem(view,0,0,item.width,item.height)
            l = Math.max(l,crop.x); t = Math.max(t,crop.y)
            r = Math.min(r,crop.x+crop.width); b = Math.min(b,crop.y+crop.height)
        }
        return r > l && b > t ? Qt.rect(l,t,r-l,b-t) : Qt.rect(0,0,0,0)
    }
    function updatePlacement() {
        if (!active) return
        let box = Qt.rect(0,0,0,0)
        for (const target of anchorItems) {
            const b = boundsFor(target)
            if (b.width < 1 || b.height < 1) continue
            if (box.width < 1) {
                box = b
                continue
            }
            const x = Math.min(box.x,b.x), y = Math.min(box.y,b.y)
            box = Qt.rect(x,y,Math.max(box.x+box.width,b.x+b.width)-x,Math.max(box.y+box.height,b.y+b.height)-y)
        }
        geometryTrace = box.width > 0 ? "" : "Guide target unavailable: " + anchorKeys.join(", ")
        if (box.width < 1 && highlighted)
            box = Qt.rect(holeX + holeW/2,holeY + holeH/2,0,0)
        targetBounds = box
    }
    function queuePlacement() {
        if (active) Qt.callLater(updatePlacement)
    }
    function resolveStep(revision: int) {
        if (!active || stepRevision !== revision) return
        const next = []
        if (!(game && !friendTargetsAvailable && row.length > 4)) {
            resolveTargets(surface,anchorKeys,next)
            for (const item of next) if (item) item.ensurePolished()
        }
        anchorItems = next.filter(item => !!item)
        if (firstTarget && settle.passes === 0) revealTarget(firstTarget)
        updatePlacement()
        if (highlighted && anchorItems.length === anchorKeys.length) {
            if (motion && settle.pulsedRevision !== revision) {
                settle.pulsedRevision = revision
                attention.restart()
            }
            settle.stop()
        } else if (row.length > 4 && !friendTargetsAvailable) {
            settle.stop()
        }
    }
    function go(index: int) {
        if (!active || index < 0) return
        if (index >= count) { ended(true); return }
        const revision = ++stepRevision
        attention.stop()
        pulse.value = 0
        anchorItems = []
        step = index
        const next = targets[index]
        navigate(next[0], next[1])
        ensureWorkspaceLayout()
        settle.passes = 0
        Qt.callLater(() => {
            if (!active || stepRevision !== revision) return
            settle.restart()
            resolveStep(revision)
        })
        nextButton.forceActiveFocus()
    }
    function begin(forGame: bool) {
        step = 0
        game = forGame
        targetBounds = Qt.rect(0,0,0,0)
        active = true
        go(0)
    }
    Timer {
        id: settle
        interval: 38
        repeat: true
        property int passes: 0
        property int pulsedRevision: -1
        onTriggered: {
            view.resolveStep(view.stepRevision)
            if (++passes >= 5) stop()
        }
    }
    onActiveChanged: if (!active) { settle.stop(); attention.stop(); pulse.value = 0; anchorItems = [] }
    onMotionChanged: if (!motion) { attention.stop(); pulse.value = 0 }
    onWidthChanged: queuePlacement()
    onHeightChanged: queuePlacement()
    component TargetWatcher: Connections {
        function onXChanged() { view.queuePlacement() }
        function onYChanged() { view.queuePlacement() }
        function onWidthChanged() { view.queuePlacement() }
        function onHeightChanged() { view.queuePlacement() }
        function onVisibleChanged() { view.queuePlacement() }
    }
    TargetWatcher { target: view.firstTarget }
    TargetWatcher { target: view.secondTarget }
    Connections {
        target: view.scrollTarget
        ignoreUnknownSignals: true
        function onContentXChanged() { view.queuePlacement() }
        function onContentYChanged() { view.queuePlacement() }
        function onContentHeightChanged() { view.queuePlacement() }
    }
    Behavior on holeX { enabled: view.active && view.motion; NumberAnimation { duration: 460; easing.type: Easing.InOutCubic } }
    Behavior on holeY { enabled: view.active && view.motion; NumberAnimation { duration: 460; easing.type: Easing.InOutCubic } }
    Behavior on holeW { enabled: view.active && view.motion; NumberAnimation { duration: 460; easing.type: Easing.InOutCubic } }
    Behavior on holeH { enabled: view.active && view.motion; NumberAnimation { duration: 460; easing.type: Easing.InOutCubic } }

    Keys.priority: Keys.BeforeItem
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab) {
            const chain = back.enabled ? [skip, back, nextButton] : [skip, nextButton]
            const at = chain.findIndex(button => button.activeFocus)
            const delta = event.key === Qt.Key_Backtab || (event.modifiers & Qt.ShiftModifier) ? -1 : 1
            chain[((at < 0 ? (delta > 0 ? -1 : 0) : at) + delta + chain.length) % chain.length].forceActiveFocus()
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_Escape) { if (!event.isAutoRepeat) view.ended(false); event.accepted = true }
        else if (event.key === Qt.Key_Right || event.key === Qt.Key_Left) {
            if (!event.isAutoRepeat) view.go(view.step + (event.key === Qt.Key_Right ? 1 : -1))
            event.accepted = true
        }
    }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }
    Rectangle { x: 0; y: 0; width: view.width; height: Math.max(0,view.holeY); color: "#ac08060c" }
    Rectangle { x: 0; y: view.holeY+view.holeH; width: view.width; height: Math.max(0,view.height-y); color: "#ac08060c" }
    Rectangle { x: 0; y: view.holeY; width: Math.max(0,view.holeX); height: view.holeH; color: "#ac08060c" }
    Rectangle { x: view.holeX+view.holeW; y: view.holeY; width: Math.max(0,view.width-x); height: view.holeH; color: "#ac08060c" }
    QtObject { id: pulse; objectName: "guidePulse"; property real value: 0 }
    SequentialAnimation {
        id: attention
        PauseAnimation { duration: 460 }
        SequentialAnimation {
            loops: 2
            NumberAnimation { target: pulse; property: "value"; from: 0; to: 1; duration: 300; easing.type: Easing.OutCubic }
            NumberAnimation { target: pulse; property: "value"; from: 1; to: 0; duration: 420; easing.type: Easing.InCubic }
        }
    }
    Rectangle {
        objectName: "guideSpotlight"
        x: view.holeX; y: view.holeY; width: view.holeW; height: view.holeH
        visible: width > 1 && height > 1
        color: "transparent"; radius: 8; border.color: view.theme[16]; border.width: 2
        Rectangle {
            anchors.fill: parent; anchors.margins: -Math.round(11*pulse.value)
            color: "transparent"; radius: 8+11*pulse.value
            border.color: view.theme[16]; border.width: 2
            opacity: pulse.value > 0 ? .8*(1-pulse.value) : 0
        }
    }
    Rectangle {
        id: card
        objectName: "guideCard"
        width: Math.min(view.width - 24, Math.max(390,Math.min(550,view.width*0.4)))
        height: layout.implicitHeight + 28
        readonly property real gap: 15
        readonly property rect target: view.targetBounds
        readonly property int side: !view.highlighted ? 0 :
            target.y + target.height + gap + height <= view.height - 12 ? 1 :
            target.y - gap - height >= 12 ? 2 :
            target.x + target.width + gap + width <= view.width - 12 ? 3 :
            target.x - gap - width >= 12 ? 4 : 5
        function fit(v, max) { return Math.round(Math.max(12, Math.min(Math.max(12,max - 12),v))) }
        readonly property real nextX: fit(side === 0 ? (view.width-width)/2 : side === 3 ? target.x+target.width+gap :
               side === 4 ? target.x-gap-width : target.x+(target.width-width)/2,view.width-width)
        readonly property real nextY: fit(side === 0 ? (view.height-height)/2 : side === 1 ? target.y+target.height+gap :
               side === 2 ? target.y-gap-height : side === 5 ? (target.y > view.height-target.y-target.height ? 12 : view.height-height-12) :
               target.y,view.height-height)
        property real glideX: nextX
        property real glideY: nextY
        x: fit(glideX,view.width-width); y: fit(glideY,view.height-height)
        Behavior on glideX { enabled: view.active && view.motion; NumberAnimation { duration: 460; easing.type: Easing.InOutCubic } }
        Behavior on glideY { enabled: view.active && view.motion; NumberAnimation { duration: 460; easing.type: Easing.InOutCubic } }
        color: view.theme[3]; border.color: view.theme[6]; radius: 16
        Accessible.name: view.row[1]
        ColumnLayout {
            id: layout
            spacing: 9
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            anchors.leftMargin: 18; anchors.rightMargin: 18; anchors.topMargin: 14
            RowLayout {
                Layout.fillWidth: true; spacing: 11
                Rectangle {
                    Layout.preferredWidth: 38; Layout.preferredHeight: 38
                    radius: 10; color: view.theme[11]; border.color: view.theme[5]
                    LibraryGlyph { anchors.centerIn: parent; width: 20; height: 20; name: view.iconKey; ink: view.theme[16] }
                }
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 1
                    Label { text: "Путеводитель Wither"; color: view.theme[16]; font.pixelSize: 11; font.weight: Font.DemiBold }
                    Label { text: view.row[0]; color: view.theme[14]; font.weight: Font.DemiBold; Layout.fillWidth: true; elide: Text.ElideRight }
                }
                Label { objectName: "guideCounter"; text: (view.step+1) + " / " + view.count; color: view.theme[15]; font.pixelSize: 12 }
            }
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 3; color: view.theme[11]; radius: 1
                Rectangle {
                    height: parent.height; width: parent.width * (view.step+1)/view.count
                    radius: 1; color: view.theme[16]
                    Behavior on width { enabled: view.active && view.motion; NumberAnimation { duration: 240 } }
                }
            }
            Label { text: view.row[1]; color: view.theme[14]; font.pixelSize: 23; font.bold: true; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { text: view.row[2]; color: view.theme[14]; wrapMode: Text.WordWrap; Layout.fillWidth: true; font.pixelSize: 13 }
            Label { text: view.row[3]; color: view.theme[15]; wrapMode: Text.WordWrap; Layout.fillWidth: true; font.pixelSize: 12 }
            Rectangle {
                visible: !view.highlighted && view.row.length > 4
                Layout.fillWidth: true; implicitHeight: fallback.implicitHeight + 14
                color: view.theme[11]; border.color: view.theme[5]; radius: 8
                Label {
                    id: fallback
                    anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 7
                    wrapMode: Text.WordWrap; text: view.row[4] || ""; color: view.theme[14]; font.pixelSize: 12
                }
            }
            RowLayout {
                Layout.fillWidth: true; spacing: 5
                WButton { id: skip; objectName: "guideSkip"; text: "Пропустить"; flatRail: true; theme: view.theme; onClicked: view.ended(false); KeyNavigation.tab: back.enabled ? back : nextButton }
                Item { Layout.fillWidth: true }
                WButton { id: back; objectName: "guideBack"; text: "‹  Назад"; enabled: view.step > 0; theme: view.theme; onClicked: view.go(view.step-1); KeyNavigation.tab: nextButton }
                WButton {
                    id: nextButton; objectName: "guideNext"
                    text: view.step === view.count-1 ? "Завершить" : "›  Дальше"; theme: view.theme
                    highlightedAction: true; onClicked: view.go(view.step+1); KeyNavigation.tab: skip
                }
            }
        }
    }
}
