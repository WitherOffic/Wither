import QtQuick

// Codex HTML supplies the artwork and composition; the launcher owns all live
// controls. Keep the scene behind those controls and their actual game imagery.
Item {
    id: decor
    property string seasonId: ""
    property string scene: "chrome"
    property bool serverScene: false
    property bool selectedPack: false
    property bool animated: true
    readonly property int season: ["spring", "summer", "autumn", "winter"].indexOf(seasonId)
    readonly property bool rail: scene === "sidebar"
    readonly property bool sky: scene === "sky"
    readonly property bool moving: animated && visible && width > 0 && height > 0
    readonly property string resource: "assets/seasonal/" + seasonId + "-codex-"
    readonly property string sceneVariant: serverScene ? "server-scene" : selectedPack ? "pack-scene" : "scene"
    readonly property real artLeft: serverScene ? .348 : selectedPack ? .494 : 0
    readonly property int particleCount: season < 0 || !visible || scene === "chrome" ? 0
                                      : rail ? [6, 11, 5, 12][season]
                                             : [20, 33, 17, 39][season]
    readonly property var colors: [
        ["#ffb2da", "#fc8ba4", "#fff3eb"],
        ["#fde880", "#acffc2", "#ffde87"],
        ["#f7b755", "#ed8051", "#e6ac64"],
        ["#d1f6ff", "#d1f6ff", "#d1f6ff"]
    ]
    readonly property var seeds: {
        let v = 123456
        const values = []
        for (let i=0; i<40; ++i) {
            const row = []
            for (let j=0; j<8; ++j) {
                v = (Math.imul(v,1664525) + 1013904223) >>> 0
                row.push(v / 4294967296)
            }
            values.push(row)
        }
        return values
    }
    // Direct equivalents of the reference CSS cubic-bezier(.42,0,.58,1)
    // and keyframe percentages. Use one animation clock, no Canvas repaint.
    readonly property var easeTable: {
        const samples=[]
        for (let i=0;i<=128;++i) {
            let lo=0, hi=1, u=0
            for(let step=0;step<13;++step) {
                u=(lo+hi)*.5
                const x=3*(1-u)*(1-u)*u*.42+3*(1-u)*u*u*.58+u*u*u
                if(x<i/128) lo=u; else hi=u
            }
            samples.push(u*u*(3-2*u))
        }
        samples[0]=0; samples[128]=1
        return samples
    }
    function ease(t: real): real {
        const i=Math.max(0,Math.min(127,Math.floor(t*128)))
        return easeTable[i] + (easeTable[i+1]-easeTable[i])*(t*128-i)
    }
    function alt(period: real, offset: real): real {
        return 1-Math.abs(1-((phase+offset)/period)%2)
    }
    function tween(t: real, time: var, value: var, eased: bool): real {
        let i=0
        while(i<time.length-2 && t>time[i+1]) ++i
        const local=(t-time[i])/(time[i+1]-time[i])
        return value[i]+(value[i+1]-value[i])*(eased ? ease(local) : local)
    }
    readonly property var fireTimes: [0,.32,.72,1]
    readonly property var snowTimes: [0,.45,1]
    readonly property var petalTimes: [0,.35,.70,1]
    readonly property int variant: serverScene ? 1 : selectedPack ? 2 : 0
    readonly property var sceneCanvas: [[1130,246],[735,373],[528,241]][variant]
    readonly property var boats: [[575,144,41,56,597.05,200],[344,242,41,56,365.975,298],[223,139,41,56,244.88,195]]
    readonly property var chimneys: [[938,107,72,69,995.68,167.28],[543,234,72,69,600.68,294.28],[336,102,72,69,393.68,162.28]]
    readonly property real zenithCycle: ease(alt(17,0))
    property real phase: 0

    visible: season >= 0
    enabled: false
    clip: true
    onSeasonChanged: phase = 0

    FrameAnimation {
        running: decor.moving && scene !== "chrome"
        onTriggered: decor.phase += Math.min(frameTime, .075)
    }

    Image {
        id: ridge
        objectName: "seasonalRidgeImage"
        visible: decor.visible && decor.sky
        source: visible ? decor.resource + decor.sceneVariant + ".png" : ""
        x: parent.width * decor.artLeft
        width: parent.width - x
        height: Math.min(decor.serverScene ? 373 : decor.selectedPack ? 241 : 246,
                         parent.height * (decor.serverScene ? .62 : .43))
        anchors.bottom: parent.bottom
        fillMode: Image.Stretch
        asynchronous: true
    }
    Image {
        id: zenith
        objectName: "seasonalZenithImage"
        visible: decor.visible && decor.sky && !decor.serverScene
        source: visible ? decor.resource + "zenith.png" : ""
        x: Math.min(17.6, width * 17.6 / 832) * (2*decor.zenithCycle-1)
        width: parent.width - Math.min(304,parent.width * 304 / 1136)
        height: Math.min(176, parent.height * .44)
        anchors.top: parent.top
        fillMode: Image.Stretch
        opacity: .73 + .27 * decor.zenithCycle
        asynchronous: true
    }
    Image {
        id: riftMotionArt
        objectName: "seasonalRidgeMotionArt"
        readonly property bool smoke: decor.season === 2
        readonly property var box: (smoke ? decor.chimneys : decor.boats)[decor.variant]
        readonly property real sx: ridge.width/decor.sceneCanvas[0]
        readonly property real sy: ridge.height/decor.sceneCanvas[1]
        readonly property real flow: decor.ease(decor.alt(smoke ? 6.7 : 5,0))
        readonly property real pivotX: (box[4]-box[0])*sx
        readonly property real pivotY: (box[5]-box[1])*sy
        visible: ridge.visible && (decor.season === 1 || smoke)
        source: visible ? decor.resource + (decor.serverScene ? "server-" : decor.selectedPack ? "pack-" : "") +
                          (smoke ? "smoke.png" : "boat.png") : ""
        x: ridge.x + box[0]*sx + (smoke ? 0 : (-2 + 5*flow)*sx)
        y: ridge.y + box[1]*sy + (smoke ? 0 : (1 - 2*flow)*sy)
        width: box[2]*sx
        height: box[3]*sy
        opacity: smoke ? .2+.28*flow : 1
        fillMode: Image.Stretch
        asynchronous: true
        transform: [
            Rotation { origin.x: riftMotionArt.pivotX; origin.y: riftMotionArt.pivotY;
                       angle: riftMotionArt.smoke ? -5-18*riftMotionArt.flow : 1-3*riftMotionArt.flow },
            Scale { origin.x: riftMotionArt.pivotX; origin.y: riftMotionArt.pivotY;
                    xScale: riftMotionArt.smoke ? .8+.31*riftMotionArt.flow : 1; yScale: xScale }
        ]
    }
    Image {
        visible: decor.visible && decor.rail && parent.height > 55
        source: visible ? (decor.season === 3 ? "assets/seasonal/polar-fox.png" : decor.resource + "fox.png") : ""
        width: Math.min(decor.season === 3 ? 192 : 205, parent.width * .95)
        height: Math.min(parent.height - 8, width * 2/3)
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 8
        anchors.horizontalCenter: parent.horizontalCenter
        asynchronous: true
        sourceSize.width: 420
        fillMode: Image.PreserveAspectFit
    }
    Image {
        objectName: "seasonalFestoonImage"
        visible: decor.visible && scene === "chrome"
        source: visible ? decor.resource + "festoon.png" : ""
        width: Math.min(parent.width, 337)
        height: width*47/337
        anchors.left: parent.left
        anchors.top: parent.top
        fillMode: Image.PreserveAspectFit
        asynchronous: true
    }
    Repeater {
        model: decor.particleCount
        delegate: Item {
            id: mote
            required property int index
            readonly property var odds: decor.seeds[index]
            readonly property bool fly: decor.season === 1
            readonly property bool flake: decor.season === 3
            readonly property real duration: fly ? 4 + odds[3]*5 : flake ? 10 + odds[3]*15 : 11 + odds[3]*8
            readonly property real basePhase: (decor.phase + odds[4]*(flake ? 25 : 30)) / duration
            readonly property real t: fly ? 1 - Math.abs(1 - basePhase%2) : basePhase%1
            readonly property real horizontal: fly ? decor.tween(t,decor.fireTimes,[1,-9,7,12],true) :
                flake ? decor.tween(t,decor.snowTimes,[0,-9,13],false) :
                        decor.tween(t,decor.petalTimes,[0,odds[5]*74-42,-12,13],false)
            readonly property real alpha: (fly ? decor.tween(t,decor.fireTimes,[.2,.84,.32,1],true) :
                (flake ? odds[6]*.46+.23 : odds[6]*.44+.45) * Math.min(1,t*5,(1-t)*8)) * (decor.rail ? 1 : .73)
            readonly property color ink: decor.season >= 0 ? decor.colors[decor.season][index%3] : "transparent"
            width: fly ? 1.5+odds[0]*2.3 : flake ? 1+odds[0]*1.8 : 4+odds[0]*5.5
            height: fly || flake ? width : width*.6*decor.tween(t,decor.petalTimes,[1,.5,1,.8],false)
            x: odds[1] * decor.width * .98 + horizontal
            y: fly ? decor.height*(.09+odds[2]*.88) + decor.tween(t,decor.fireTimes,[4,12,-8,-3],true) :
                     t*(decor.height+20)-7
            opacity: alpha
            rotation: fly || flake ? 0 : decor.tween(t,decor.petalTimes,[23,150,277,433],false)

            Rectangle {
                visible: mote.fly
                anchors.centerIn: parent
                width: parent.width+7; height: width; radius: width/2
                color: mote.ink
                opacity: .15
            }
            Rectangle {
                anchors.fill: parent
                radius: mote.fly || mote.flake ? height/2 : 1
                topLeftRadius: height
                bottomRightRadius: height
                color: mote.ink
            }
        }
    }
}