import QtQuick

// WPF EnterNavigationHeading: only translate the title, never the main viewport.
Translate {
    id: shift
    objectName: "navigationHeadingShift"
    required property Item watched
    property string scopeKey: ""
    readonly property var host: watched.Window.window
    readonly property bool allowed: !!host?.navigationMotion && watched.visible
    readonly property int epoch: host?.navigationEpoch ?? 0
    readonly property bool running: entrance.running
    property bool ready: false
    property int pending: 0
    property bool queued: false
    function settle() { pending++; queued = false; entrance.stop(); y = 0 }
    function queue() {
        if (!ready || !allowed || queued || entrance.running) return
        // Set the start before the new heading can paint at its final position.
        queued = true
        y = 5
        const ticket = ++pending
        Qt.callLater(() => {
            if (ticket !== pending || !allowed) return
            queued = false
            entrance.start()
        })
    }
    property NumberAnimation animation: NumberAnimation {
        id: entrance; target: shift; property: "y"; to: 0; duration: 205; easing.type: Easing.OutCubic
    }
    onAllowedChanged: { if (!allowed) settle(); else if (epoch>0) queue() }
    onEpochChanged: queue()
    onScopeKeyChanged: queue()
    Component.onCompleted: {
        ready = true
        // Some headings are created by the page loader instead of already being in the stack.
        if (epoch > 0) queue()
    }
}
