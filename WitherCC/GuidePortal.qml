import QtQuick

Item {
    id: view
    required property color accent
    property bool motion: true
    readonly property bool animated: visible && motion
    property real phase: 0
    NumberAnimation on phase {
        running: view.animated
        from: 0; to: 1; duration: 7600; loops: Animation.Infinite
    }
    readonly property real artScale: Math.min(width/310,height/300)
    Canvas {
        id: drawing
        anchors.fill: parent
        readonly property color ink: view.accent
        onInkChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const c = getContext("2d"), s = view.artScale
            c.reset()
            c.clearRect(0,0,width,height)
            c.translate((width-310*s)/2,(height-300*s)/2)
            c.scale(s,s)
            function oval(x,y,rx,ry) { c.beginPath(); c.ellipse(x-rx,y-ry,2*rx,2*ry) }
            function tint(amount,bright,alpha) {
                const end = bright ? 255 : 0
                return "rgba(" + [view.accent.r,view.accent.g,view.accent.b].map(n=>Math.round(n*255*(1-amount)+end*amount)).join(",") + "," + alpha + ")"
            }
            const glow = c.createRadialGradient(177,147,0,177,147,140)
            glow.addColorStop(0,tint(0,true,0.5)); glow.addColorStop(1,tint(0,true,0))
            c.fillStyle = glow; oval(177,147,140,138); c.fill()
            c.save()
            c.translate(180,153); c.rotate(-13*Math.PI/180); c.translate(-180,-153)
            const rim = c.createLinearGradient(94,60,249,245)
            rim.addColorStop(0,tint(.62,true,1)); rim.addColorStop(.45,tint(0,true,1))
            rim.addColorStop(.8,tint(.26,false,1)); rim.addColorStop(1,tint(.38,true,1))
            c.strokeStyle = rim
            for (const spec of [[65,105,2.3,.84],[56,98,1.1,.75]]) {
                oval(176,148,spec[0],spec[1]); c.lineWidth=spec[2]; c.globalAlpha=spec[3]; c.stroke()
            }
            c.globalAlpha=.67;c.lineWidth=1
            for (let i=0;i<50;++i) {
                const from=i/50*2*Math.PI,to=from+.045
                c.beginPath()
                c.moveTo(176+74*Math.cos(from),148+112*Math.sin(from))
                c.lineTo(176+74*Math.cos(to),148+112*Math.sin(to));c.stroke()
            }
            c.globalAlpha=.65;c.beginPath();c.moveTo(56,167);c.bezierCurveTo(120,221,201,206,286,149);c.stroke()
            c.restore()
            c.save();c.translate(163,136)
            c.strokeStyle=tint(.55,true,1);c.lineJoin="round";c.lineWidth=1.5
            const faces = [[0,0,15,-8,30,0,15,8],[0,0,0,15,15,23,15,8],[15,8,15,23,30,15,30,0]]
            for (let i=0;i<faces.length;i++) {
                const p=faces[i]
                c.beginPath();c.moveTo(p[0],p[1]);c.lineTo(p[2],p[3]);c.lineTo(p[4],p[5]);c.lineTo(p[6],p[7]);c.closePath()
                c.fillStyle=i===0?tint(.68,true,1):tint(i===1?.24:.45,false,1);c.fill();c.stroke()
            }
            c.restore()
        }
        transformOrigin: Item.Center
        scale: view.animated ? .995 - .03*Math.cos(view.phase*2*Math.PI) : 1
    }
    Repeater {
        model: [[139,88,2],[235,52,2],[220,178,2],[112,227,1],[202,222,2],[264,133,2],[111,44,2],[243,250,1],[83,152,1],[266,208,2]]
        Rectangle {
            required property int index
            required property var modelData
            width: modelData[2]*2*view.artScale; height: width; radius: width/2
            x: (view.width-310*view.artScale)/2 + modelData[0]*view.artScale; y: (view.height-300*view.artScale)/2 + modelData[1]*view.artScale
            color: index%3 === 0 ? "#ffe0bf" : view.accent
            opacity: view.animated ? .55 + .35*Math.sin(view.phase*6*Math.PI + index*1.17) : .63
        }
    }
}
