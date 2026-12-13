import QtQuick

Item {
    id: view
    property url portrait: ""
    property url frameArt: ""
    readonly property bool portraitReady: face.status===Image.Ready
    Image {
        id: face
        anchors.centerIn: parent
        width: Math.round(Math.min(parent.width,parent.height)*(view.frameArt.toString()!=="" ? 0.72 : 0.875))
        height: width
        source: view.portrait
        visible: view.portraitReady
        fillMode: Image.PreserveAspectFit; smooth: false
    }
    Canvas {
        anchors.centerIn: parent
        visible: !view.portraitReady
        width: face.width; height: width
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onVisibleChanged: if (visible) requestPaint()
        onPaint: {
            const ctx=getContext("2d")
            // WPF's built-in PlayerHead placeholder, not a loaded player skin.
            const palette=["#223930","#365B49","#A3BB9D","#608068","#1F3334"]
            const rows=["00111100","01222210","12222221","12222221",
                        "12422421","12222221","01333310","00111100"]
            for (let y=0;y<8;++y) for (let x=0;x<8;++x) {
                const l=Math.round(x*width/8), t=Math.round(y*height/8)
                ctx.fillStyle=palette[Number(rows[y][x])]
                ctx.fillRect(l,t,Math.round((x+1)*width/8)-l,Math.round((y+1)*height/8)-t)
            }
        }
    }
    Image {
        objectName: "publicPortraitFrame"
        anchors.fill: parent; asynchronous: true; fillMode: Image.PreserveAspectFit
        source: view.frameArt
    }
}

