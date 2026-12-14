import QtQuick
import QtTest
import ".." as Wither

Item {
    width: 800
    height: 100
    Wither.GlobalLoadingStrip {
        id: strip
        width: parent.width
        accent: "#a7e8ff"
        trackColor: "#292044"
        english: true
        motion: false
    }
    TestCase {
        name: "GlobalLoadingStrip"
        when: windowShown
        function test_modes() {
            const fill = findChild(strip, "globalLoadingFill")
            verify(!strip.visible)
            strip.pending = ["", "Loading catalog"]
            verify(strip.visible)
            verify(!strip.measured)
            compare(strip.label, "Loading catalog")
            compare(fill.x, 304)
            strip.operations = [
                {active: true, title: "Unknown", fraction: -1},
                {active: false, title: "Queued", fraction: 0.9},
                {active: true, title: "Pack", phase: "Downloading", fraction: 0.37}
            ]
            verify(strip.measured)
            compare(strip.label, "Pack · Downloading")
            compare(fill.width, 296)
            compare(fill.x, 0)
            strip.width = 533 // 800 physical pixels at 150%
            fuzzyCompare(fill.width, 197.21, 0.01)
            strip.operations = [{active: true, title: "Verifying", fraction: NaN}]
            verify(!strip.measured)
            compare(strip.label, "Verifying")
            strip.operations = [{active: false, title: "Queued", fraction: 0}]
            compare(strip.label, "Loading catalog")
            strip.pending = []
            verify(!strip.visible)
        }
    }
}
