import QtQuick

Item {
    id: tile
    required property string asset
    property bool cover: false
    property int decodeWidth: 256
    readonly property bool ears: asset.endsWith("/fox-ears-tail-frame.png")
    readonly property real side: Math.min(width,height)

    Loader {
        anchors.fill: parent
        active: !tile.ears && tile.asset!==""
        sourceComponent: Image {
            source: tile.asset
            fillMode: tile.cover ? Image.PreserveAspectCrop : Image.PreserveAspectFit
            asynchronous: true
            sourceSize.width: tile.decodeWidth
        }
    }

    // The WPF legacy texture stores the ears and the tail together.
    // Keep the original file but paint only the two ear regions.
    Loader {
        anchors.centerIn: parent
        width: tile.side; height: tile.side
        active: tile.ears
        sourceComponent: Item {
            id: earSquare
            Item {
                width: parent.width; height: parent.height*0.4; clip: true
                Image { width: earSquare.width; height: width; source: tile.asset; asynchronous: true; sourceSize.width: tile.decodeWidth }
            }
            Item {
                y: parent.height*0.4; width: parent.width*0.5; height: parent.height*0.033; clip: true
                Image { y: -parent.y; width: earSquare.width; height: width; source: tile.asset; asynchronous: true; sourceSize.width: tile.decodeWidth }
            }
        }
    }
}
