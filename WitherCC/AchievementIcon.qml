import QtQuick
import "ProgressCatalog.js" as Catalog

Item {
    id: icon
    required property string shapeKey
    required property color ink
    readonly property string vector: Catalog.paths[icon.shapeKey] || "M1,4H23V9H20V15H23V20H1V15H4V9H1Z M9,7V10H11V7Z M9,13V17H11V13Z"

    WpfVectorPaint {
        anchors.centerIn: parent
        // WPF stretches the actual path bounds to 19 DIP within the 34 DIP tile.
        readonly property real bounds: ["star","house","cube"].includes(icon.shapeKey) ? 22 : 20
        width: Math.min(icon.width,icon.height) * 19/34 * 24/bounds
        height: width
        paths: [[icon.ink.toString(), icon.vector]]
    }
}
