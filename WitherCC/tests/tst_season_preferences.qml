import QtQuick
import QtTest
import ".." as Launcher

TestCase {
    name: "SeasonalPreference"
    QtObject {
        id: storage
        property var saved: ({})
        property int writes: 0
        property bool writable: true
        function save(v) {
            if (!writable) return false
            saved=Object.assign({},v)
            writes++
            return true
        }
    }
    Component {
        id: fixture
        Launcher.LauncherSettingsState { bridge: storage; initial: Object.assign({},storage.saved) }
    }
    function init() {
        storage.saved=({})
        storage.writes=0
        storage.writable=true
    }
    function open() {
        const pane=createTemporaryObject(fixture,this)
        verify(pane !== null)
        return pane
    }
    function supply(pane,id,key) {
        pane.seasonInfo=({available:!!id,id:id,key:key})
        wait(10)
    }
    function find(pane,index) { compare(pane.appearanceDraftIndex,index) }
    function test_firstTrustedSeasonAndReconnect() {
        const p=open()
        compare(storage.writes,0)
        supply(p,"winter","winter-2026")
        compare(p.seasonalActive,true)
        compare(storage.saved.seasonalChoiceKey,"winter-2026")
        compare(storage.writes,1)
        supply(p,"","")
        compare(p.seasonalActive,false)
        supply(p,"winter","winter-2026")
        compare(p.seasonalActive,true)
        compare(storage.writes,1)
    }
    function test_manualSurvivesRestartReconnectAndEnd() {
        const p=open()
        supply(p,"winter","winter-2026")
        p.chooseAppearanceTheme(3)
        verify(p.save())
        find(p,3)
        compare(storage.saved.seasonalTheme,"")
        const restart=open()
        supply(restart,"winter","winter-2026")
        find(restart,3)
        supply(restart,"","")
        find(restart,3)
        supply(restart,"spring","spring-2027")
        verify(restart.seasonalActive)
        compare(storage.saved.theme,3)
        supply(restart,"","")
        find(restart,3)
    }
    function test_eachSeasonAutomaticallySelectedJustOnce() {
        const p=open()
        for (const [id,key] of [["winter","winter-2026"],["spring","spring-2027"],["summer","summer-2027"],["autumn","autumn-2027"]]) {
            supply(p,id,key)
            verify(p.seasonalActive)
            verify(p.setAppearance("theme",2))
            verify(!p.seasonalActive)
            const writes=storage.writes
            supply(p,"","")
            supply(p,id,key)
            verify(!p.seasonalActive)
            compare(storage.writes,writes)
        }
    }
    function test_offlineManualChoiceIsNotLostOnFirstSync() {
        const p=open()
        p.chooseAppearanceTheme(2)
        verify(p.save())
        compare(storage.saved.manualThemeWaiting,true)
        supply(p,"winter","winter-2026")
        verify(!p.seasonalActive)
        find(p,2)
        supply(p,"spring","spring-2027")
        verify(p.seasonalActive)
    }
    function test_offlineChangeAfterObservedSeasonAllowsNextSeason() {
        const p=open()
        supply(p,"winter","winter-2026")
        supply(p,"","")
        verify(p.setAppearance("theme",4))
        const restart=open()
        supply(restart,"winter","winter-2026")
        find(restart,4)
        verify(!restart.seasonalActive)
        supply(restart,"spring","spring-2027")
        verify(restart.seasonalActive)
        compare(storage.saved.theme,4)
    }
    function test_unsavedManualChoiceDoesNotGetReplaced() {
        const p=open()
        p.chooseAppearanceTheme(4)
        supply(p,"winter","winter-2026")
        find(p,4)
        compare(storage.writes,0)
        verify(p.save())
        verify(!p.seasonalActive)
        compare(storage.saved.theme,4)
        supply(p,"winter","winter-2026")
        compare(storage.writes,1)
    }
    function test_draftsAndPersistenceFailure() {
        const p=open()
        p.write("language",1)
        storage.writable=false
        supply(p,"winter","winter-2026")
        verify(!p.seasonalActive)
        compare(storage.writes,0)
        storage.writable=true
        supply(p,"","")
        supply(p,"winter","winter-2026")
        verify(p.seasonalActive)
        compare(p.draft.language,1)
        compare(p.committed.language,0)
        verify(p.save())
        compare(p.committed.language,1)
    }
    function test_manualSelectionDoesNotReturnAfterTemporaryOffline() {
        const p=open()
        supply(p,"winter","winter-2026")
        verify(p.setAppearance("theme",1))
        supply(p,"","")
        supply(p,"winter","winter-2026")
        compare(p.committed.theme,1)
        verify(!p.seasonalActive)
    }
    function test_expiredSeasonCannotBeManuallySelected() {
        const p=open()
        supply(p,"winter","winter-2026")
        p.chooseAppearanceTheme(1)
        verify(p.save())
        p.chooseAppearanceTheme(5)
        supply(p,"","")
        verify(!p.save())
        verify(!p.seasonalActive)
        compare(p.committed.theme,1)
    }
}