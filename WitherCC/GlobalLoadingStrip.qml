import QtQuick

Item {
    id: strip
    objectName: "globalLoadingStrip"
    required property color accent
    required property color trackColor
    property bool motion: true
    property bool english: false
    property var operations: []
    // Labels of foreground jobs whose providers don't report a fraction.
    property var pending: []
    readonly property var job: selectJob(operations)
    readonly property bool measured: !!job && validFraction(job.fraction)
    readonly property real fraction: measured ? job.fraction : 0
    readonly property string label: job
        ? [job.title, job.phase].filter(function(part) { return !!part }).join(" · ")
        : (pending.find(function(part) { return !!part }) || "")
    readonly property bool active: !!job || label !== ""
    visible: active
    height: 3
    clip: true
    Accessible.role: Accessible.ProgressBar
    Accessible.name: label || (english ? "Launcher progress" : "Загрузка лаунчера")
    Accessible.description: measured
        ? Math.floor(fraction * 100) + "%"
        : (english ? "In progress" : "Выполняется")

    function validFraction(value) {
        return typeof value === "number" && Number.isFinite(value) && value >= 0 && value <= 1
    }
    function selectJob(rows) {
        const activeRows = rows.filter(function(row) { return row && row.active === true })
        return activeRows.find(function(row) { return validFraction(row.fraction) }) || activeRows[0] || null
    }

    Rectangle { anchors.fill: parent; color: strip.trackColor }
    Rectangle {
        id: fill
        objectName: "globalLoadingFill"
        anchors.verticalCenter: parent.verticalCenter
        height: parent.height
        width: strip.measured ? parent.width * strip.fraction : parent.width * .24
        x: strip.measured ? 0 : (parent.width - width) / 2
        color: strip.accent
        SequentialAnimation on x {
            running: strip.visible && !strip.measured && strip.motion
            loops: Animation.Infinite
            NumberAnimation { from: -fill.width; to: strip.width; duration: 1350; easing.type: Easing.InOutSine }
        }
        // Restore the bound position immediately when switching modes.
        Binding { target: fill; property: "x"; value: strip.measured ? 0 : (strip.width - fill.width) / 2; when: !strip.visible || strip.measured || !strip.motion }
    }
}
