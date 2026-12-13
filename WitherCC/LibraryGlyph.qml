import QtQuick
import "LibraryArtwork.js" as Art

WpfVectorPaint {
    id: icon
    property string name: ""
    readonly property bool wpfVector: !!Art.controlVectors[name]
    paths: wpfVector ? [["",Art.controlVectors[name]]] : (Art.art[name] || [])
    penWidth: wpfVector ? 1.8 : 1.7
    implicitWidth: 17
    implicitHeight: 17
}
