import QtQuick

Item {
    id: snow
    property bool animated: true
    property real phase: 0
    readonly property real period: height + 20
    clip: true
    FrameAnimation {
        running: snow.visible && snow.animated && snow.width > 0 && snow.height > 0
        onTriggered: snow.phase += Math.min(frameTime, 0.1)
    }
    Repeater {
        model: [11,17,24,31]
        delegate: WinterTrim {
            required property int index
            required property int modelData
            style: 3
            flakeBand: index
            flakeHeight: snow.height
            width: snow.width
            height: snow.period * 2
            x: (5 + 2.5 * index) * Math.sin(snow.phase * (.31 + .019 * index))
            y: (snow.phase * modelData) % snow.period - snow.period
        }
    }
}
