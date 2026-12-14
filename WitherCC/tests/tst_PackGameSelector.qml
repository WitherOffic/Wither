import QtQuick
import QtTest
import ".." as Wither

Item {
    width: 800
    height: 530
    QtObject {
        id: library
        property bool fixtureMode: true
        property bool readOnly: false
        property bool archiveInspectBusy: false
        property bool sharedImportBusy: false
        signal archiveInspected(var file, var data, var error)
        signal sharedImportChanged()
        signal liveModpacksFinished(var result)
        signal liveModpackInspected(var result)
        signal sharedImportFinished(var id, var message)
        function clearLiveModpack() {}
    }
    Wither.PackEntry {
        id: dialog
        theme: Array(24).fill("#555577")
        english: true
        libraryModel: library
    }
    TestCase {
        name: "PackGameSelector"
        when: windowShown
        function typeVersion(text) { for (const ch of text) keyClick(ch) }
        function test_editable() {
            dialog.showEntry()
            dialog.chooseCreate()
            dialog.packName = "Fixture"
            const selector = findChild(dialog.contentItem,"packEntryGame")
            verify(selector !== null)
            verify(!findChild(dialog.contentItem,"packEntryVersionFilter"))
            const editor = findChild(selector,"packEntryGameEditor")
            verify(editor !== null)
            editor.forceActiveFocus()
            editor.selectAll()
            typeVersion("1.20")
            tryCompare(dialog,"gameFilter","1.20")
            compare(selector.count,1)
            verify(!dialog.createAvailable)
            verify(selector.popup.visible)
            keyClick(Qt.Key_Down)
            keyClick(Qt.Key_Return)
            tryCompare(dialog,"selectedGame","1.20.1")
            verify(dialog.createAvailable)
            verify(!selector.popup.visible)
            compare(selector.count,3)
            editor.forceActiveFocus()
            editor.selectAll()
            typeVersion("1.20")
            tryCompare(dialog,"gameFilter","1.20")
            verify(!dialog.createAvailable)
            const list = selector.popup.contentItem
            tryVerify(function() { return !!list.itemAtIndex(0) })
            mouseClick(list.itemAtIndex(0))
            tryCompare(dialog,"selectedGame","1.20.1")
            verify(dialog.createAvailable)
            editor.forceActiveFocus()
            editor.selectAll()
            typeVersion("xxx")
            tryCompare(dialog,"gameFilter","xxx")
            compare(selector.count,0)
            verify(!dialog.createAvailable)
            verify(!selector.popup.visible)
            editor.selectAll()
            typeVersion("1.12.2")
            tryCompare(dialog,"selectedGame","1.12.2")
            verify(dialog.createAvailable)
            verify(!findChild(dialog.contentItem,"packEntrySnapshots").enabled)
            verify(!findChild(dialog.contentItem,"packEntryArchived").enabled)
            dialog.close()
            dialog.showEntry()
            compare(dialog.gameFilter,"")
            dialog.close()
        }
    }
}


