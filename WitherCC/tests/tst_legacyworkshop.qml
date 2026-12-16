import QtQuick
import QtTest
import ".." as Wither

TestCase {
    id: harness
    name: "LegacyWorkshopFrames"
    when: windowShown
    width: 100; height: 100
    property url prefix: Qt.resolvedUrl("../")
    property var ids: ["rune-frame","frost-frame","ember-frame","honey-frame","eclipse-frame","founder-frame"]
    QtObject {
        id: fake
        property var shopState: ({balance:123, level:4, equipped:{"1":"frost-frame"}, items: harness.ids.map(
            id => ({id:id,slot:1,title:id,price:8,level:3,art:""}))})
    }
    Wither.WorkshopStore { id: store; live: true; service: fake; previewLevel: 1 }
    Image { id: sample; width: 80; height: 80; asynchronous: false; source: "" }
    function test_liveCatalogAndArt(){
        compare(store.catalog.length,ids.length)
        for(let i=0;i<ids.length;i++){
            const item=store.findForPreview(ids[i])
            verify(item.art.length>0,ids[i])
            compare(item.price,8)
            sample.source=String(prefix)+item.art
            tryCompare(sample,"status",Image.Ready)
            verify(sample.sourceSize.width>0)
        }
        compare(store.worn(1).art,"assets/cosmetics/frost-frame.png")
    }
}