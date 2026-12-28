
import QtCore
import QtQuick
import QtTest
import App
import AppTest

TestCase {
    id: testCase
    property alias mainComponent: mainComponent
    property alias dashStore: dashStore
    property alias uiStore: uiStore

    when: windowShown

    Component { id: mainComponent; Main {} }

    Component { id: windowComponent; QtObject { property int visibility: Window.Maximized } }

    Settings {
        id: dashStore
        category: "dashboards"
        property bool phoneDrive: false
        property int driveHints: 0
    }

    Settings {
        id: uiStore
        category: "ui"
        property int driveHideMs: 4000
        property string driveOrientation: "follow"
    }

    function resetStores() {
        dashStore.setValue("phoneDrive", false)
        dashStore.setValue("driveHints", 3)    // the hint has its own cases
        dashStore.sync()
        uiStore.setValue("driveHideMs", 4000)
        uiStore.setValue("driveOrientation", "follow")
        uiStore.sync()
    }

    function init() {
        failOnWarning(/^qrc:\/qt\/qml\/App\//)
        resetStores()
    }

    function cleanup() {
        Bridge.saveConditions('{"havne_conditions":1,"conditions":[{"key":"c","name":"C",'
                              + '"when":{"signal":["id:1001"],"unit":"RPM","above":90000},"mark":true}]}')
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        Bridge.recording = false
        Bridge.clearLogNotice()
        Harness.clearFakeKnobs()
        PhoneWindow.lockOrientation("follow")
        PhoneWindow.setKeepScreenOn(false)
        Immersive.leave()
        resetStores()
    }

    function find(within, name) {
        const item = findChild(within, name)
        verify(item, name + " is there")
        return item
    }

    property var keptMain: null

    function heldInResources(item, name) {
        if (!item)
            return null
        if (item.objectName === name)
            return item
        for (const list of [item.resources, item.children]) {
            for (let i = 0; list && i < list.length; ++i) {
                const found = heldInResources(list[i], name)
                if (found)
                    return found
            }
        }
        return null
    }

    function asNew(main) {
        const dash = find(main.contentItem, "dashboardPage")
        dash.stopEditing()
        dash.closePanel()
        dash.drivePart.leaveDrive(false)
        dash.drivePart.barsUp = false
        dash.drivePart.barsHeld = false
        dash.drivePart.driveHintUp = false
        dash.drivePart.driveLogEnded = false
        dash.drivePart.barTouches = 0
        const layout = find(dash, "dashStore")
        layout.phoneDrive = String(dashStore.value("phoneDrive", false)) === "true"
        layout.driveHints = Number(dashStore.value("driveHints", 0))
        const drive = heldInResources(find(main.contentItem, "settingsDisplayPage"), "driveSettings")
        verify(drive, "driveSettings is there")
        drive.driveHideMs = Number(uiStore.value("driveHideMs", 4000))
        drive.driveOrientation = String(uiStore.value("driveOrientation", "follow"))
        const recordings = find(main.contentItem, "recordingsPage")
        if (recordings.viewing)
            recordings.openPart.backToList()
        const settings = find(main.contentItem, "settingsPage")
        settings.closeShown()
        settings.pageKey = ""
        settings.backLeaves = false
        main.menuOpen = false
        dash.goTo(0)
        main.gotoPage(main.homePage)
        main.cameFrom = -1
        main.lastPage = 0
        main.cameFromBeforeLog = -1
        main.gotoPage(main.dashboardPage)
    }

    function phoneMain() {
        let main = keptMain
        if (main) {
            asNew(main)
        } else {
            main = mainComponent.createObject(testCase)
            keptMain = main
        }
        verify(main, "Main loads")
        main.testMobile = true
        main.width = 384
        main.height = 832
        main.font.pixelSize = 16
        const dash = find(main.contentItem, "dashboardPage")
        dash.form = "phone"
        dash.drivePart.driveWindow = createTemporaryObject(windowComponent, testCase)
        verify(waitForPolish(main), "laid out")
        return { main: main, dash: dash, stand: dash.drivePart.driveWindow }
    }

    function connect(uri) {
        compare(Harness.connectNow(uri), "", uri + " connects")
        tryVerify(() => Bridge.connected, 5000, "connected to " + uri)
    }

    function replayUri() {
        return "replay://" + Harness.replayFixtures + "/2026-10-25-engine-start?profile=obd2&speed=max"
    }

    function driven(uri) {
        const s = phoneMain()
        connect(uri === undefined ? "mock://demo" : uri)
        tryCompare(s.main, "currentPage", s.main.dashboardPage, 2000)
        return s
    }

    function enterOn(s) {
        s.dash.drivePart.enterDrive()
        verify(s.dash.drivePart.driving, "the view is on")
        verify(waitForPolish(s.main), "laid out")
    }

    function bars(s) {
        return { head: find(s.main.contentItem, "headerBar"), tab: find(s.main.contentItem, "tabBar"),
                 tools: find(s.dash, "driveSheet"), sheet: find(s.dash, "driveToolsBackdrop") }
    }

    function revealedOn(s) {
        s.dash.drivePart.driveTap()
        verify(s.dash.drivePart.barsUp, "revealed")
        tryCompare(s.dash.drivePart, "barsShown", 1, 2000, "slid in")
    }

    function focusReachesTheHandler(s) {
        for (let i = s.main.activeFocusItem; i; i = i.parent) {
            if (i.objectName === "zoomRoot")
                return true
        }
        return false
    }

    function back(s) {
        const taken = Harness.pressBack(s.main)
        verify(focusReachesTheHandler(s), "the next Back arrives too")
        return taken
    }
}
