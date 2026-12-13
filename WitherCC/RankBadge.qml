import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Image {
    id: badge
    required property int level
    property bool creator: false
    property bool creatorFrame: false
    // Original WPF WitherRankBadge.CreatorSealArt and 100-DIP founder frame contours.
    source: creatorFrame ? "assets/social/founder-frame.svg" : creator ? "assets/social/founder-seal.svg" : level >= 1 && level <= 100 ? "assets/ranks/" + level + ".png" : ""
    fillMode: Image.PreserveAspectFit
    // Decode at the final physical pixel size. Do not filter the result a second time.
    // The full-size original PNG and the original seal/frame paths stay unchanged.
    readonly property real scaleFactor: Screen.devicePixelRatio || 1
    // Layout sizes must not depend on the decoded image size, including on fractional DPI.
    property real logicalEdge: badge.Layout.preferredWidth > 0 && badge.Layout.preferredHeight > 0 ?
        Math.min(badge.Layout.preferredWidth,badge.Layout.preferredHeight) : 24
    readonly property int pixelEdge: Math.max(1, Math.round(logicalEdge * scaleFactor))
    // PNG orientation from the IHDR of original ranks/1.png … 100.png, not from rendered pixels.
    readonly property string wideOriginals: "0000000000000000000000000000001111111111111111111100000000000000000000000000000000000000001111111111"
    sourceSize: creator || creatorFrame || level<=0 || level>100 ? Qt.size(pixelEdge,pixelEdge) :
        wideOriginals.charAt(level-1)==="1" ? Qt.size(pixelEdge,-1) : Qt.size(-1,pixelEdge)
    smooth: false
    mipmap: false
    asynchronous: false
    Accessible.ignored: creatorFrame
    Accessible.name: creator ? "Создатель / разработчик Wither" : "Уровень Wither " + level
    WitherHint { visible: !badge.creatorFrame && pointer.hovered; text: badge.Accessible.name }
    HoverHandler { id: pointer }
}
