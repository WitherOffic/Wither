import QtQuick

// Qt port of the WPF WorkspaceRift snapshot, aperture, edge and particles.
Item {
    id: motion
    required property bool allowed
    required property Item sourceSurface
    required property int themeIndex
    property int duration: 800
    property bool edition: false
    property bool anchorWithinSurface: false
    property Item body: null
    property color backing: "transparent"
    property real bodyTop: 0
    property int direction: 1
    property int ticket: 0
    property var commit: null
    property real originX: 0
    property real originY: -2
    property bool committing: false
    readonly property alias phase: renderer.phase
    readonly property alias snapshotPixels: renderer.snapshotPixels
    readonly property alias reusedFrame: renderer.reusedFrame
    readonly property bool running: pass.running
    readonly property bool pending: commit !== null

    function settle() {
        ticket++
        commit = null
        timeout.stop()
        pass.stop()
        renderer.phase = 1
        renderer.clear()
    }
    function finishRequest(request: int, withFrame: bool) {
        if (request !== ticket || !commit) return
        const action = commit
        commit = null
        timeout.stop()
        pass.stop()
        const captured = withFrame && allowed && renderer.begin(request, originX, originY, direction, themeIndex, bodyTop, edition)
        if (!captured) { renderer.phase = 1; renderer.clear() }
        committing = true
        const applied = action()
        committing = false
        if (captured && applied) pass.start()
        else if (captured) settle()
    }
    function play(next: int, button: Item, action: var) {
        if (!allowed || !button) { settle(); action(); return }
        const anchor = button.mapToItem(sourceSurface, button.width/2, button.height*.72)
        originX = Math.max(0, Math.min(sourceSurface.width, anchor.x))
        originY = edition || anchorWithinSurface ? Math.max(0, Math.min(sourceSurface.height, anchor.y)) : Math.min(-2, anchor.y)
        bodyTop = body ? Math.max(0, Math.min(sourceSurface.height, body.mapToItem(sourceSurface,0,0).y)) : 0
        direction = next
        const request = ++ticket
        commit = action
        if (pass.running && !pass.paused) pass.pause()
        if (renderer.capture(sourceSurface,request,backing)) timeout.restart()
        else finishRequest(request,false)
    }
    onAllowedChanged: {
        if (!allowed && pending) finishRequest(ticket,false)
        else if (!allowed) settle()
    }
    onThemeIndexChanged: {
        if (pending) finishRequest(ticket,false)
        else settle()
    }
    onWidthChanged: { if (pending) finishRequest(ticket,false); else if (running) settle() }
    onHeightChanged: { if (pending) finishRequest(ticket,false); else if (running) settle() }
    Timer { id: timeout; interval: 185; onTriggered: motion.finishRequest(motion.ticket,false) }
    WorkspaceRiftPaint {
        id: renderer
        anchors.fill: parent
        visible: snapshotPixels > 0
        onCaptured: request => motion.finishRequest(request,true)
    }
    NumberAnimation {
        id: pass
        objectName: "workspaceAnimation"
        target: renderer; property: "phase"; from: 0; to: 1
        duration: motion.duration
        onFinished: renderer.clear()
    }
}
