// File/layer: tests/qml/tst_driveview_sheet.qml | Qt Quick Test, QML tier
// Testing: QML: QmlTest.driveview_sheet (test_qml)

import QtCore
import QtQuick
import QtTest
import App
import AppTest

DriveViewKit {
    id: testCase
    name: "DriveView"

    // ---- The sheet (ADR-0059's appendix "the fill and the reveal from the bottom")

    // The delay at Never, so a long case's presses find the sheet still up
    function neverHide() {
        uiStore.setValue("driveHideMs", 0)
        uiStore.sync()
    }

    function withTheBarsHeld() {
        neverHide()
        return driven()
    }

    // The top row and the status line stay in view: the sheet rises from
    // the foot and the header never comes down
    function test_theRevealCoversNoTopRow_data() {
        return [{ tag: "upright", w: 384, h: 832 }, { tag: "on its side", w: 832, h: 384 }]
    }

    function test_theRevealCoversNoTopRow(data) {
        const s = withTheBarsHeld()
        s.main.width = data.w
        s.main.height = data.h
        enterOn(s)
        revealedOn(s)
        const b = bars(s)
        verify(waitForPolish(s.main), "laid out")
        const top = item => item.mapToItem(s.main.contentItem, 0, 0).y
        const first = find(s.dash, "dashCell_0_0")
        const line = find(s.dash, "driveStatusLine")
        verify(line.visible, "the status line shows")
        verify(top(first) + first.height <= top(b.sheet),
               "the first cell " + top(first) + " ends above the sheet at " + top(b.sheet))
        verify(top(line) + line.height <= top(b.sheet), "nothing covers the status line")
        verify(!b.head.visible, "no header")
        fuzzyCompare(top(b.sheet) + b.sheet.height, top(b.tab), 0.5, "the sheet sits on the tab bar")
        // Each control a touch's size on the glass, 8 from its neighbor, inside the window
        waitForRendering(s.main.contentItem)
        const shown = []
        for (const row of ["driveSessionRow", "driveViewRow"]) {
            for (const c of find(s.dash, row).children) {
                if (!c.visible || c.objectName === "")
                    continue
                const item = c.objectName === "driveNight" ? c.item : c
                const at = item.mapToItem(s.main.contentItem, 0, 0)
                verify(item.width * Theme.zoom >= 47.5 && item.height * Theme.zoom >= 47.5,
                       c.objectName + " is " + item.width + " x " + item.height)
                verify(at.x >= 0 && at.x + item.width <= s.main.contentItem.width + 0.5,
                       c.objectName + " inside the window: " + at.x)
                shown.push({ name: c.objectName, x: at.x, y: at.y, right: at.x + item.width })
            }
        }
        shown.sort((a, b) => a.y - b.y || a.x - b.x)
        for (let i = 1; i < shown.length; ++i) {
            if (Math.abs(shown[i].y - shown[i - 1].y) > 0.5)
                continue
            verify(shown[i].x - shown[i - 1].right >= 7.5,
                   shown[i - 1].name + " and " + shown[i].name + " are 8 apart")
        }
    }

    // Upright the session's row over the view's, Exit drive nearest the
    // tabs; on its side one row. Each control is the header's or the tool
    // row's, bound to the same calls
    function test_theSheetHoldsTheSessionAndTheView_data() {
        return [{ tag: "upright", w: 384, h: 832, rows: 2 }, { tag: "narrowest", w: 320, h: 832, rows: 2 },
                { tag: "on its side", w: 832, h: 384, rows: 1 }]
    }

    function test_theSheetHoldsTheSessionAndTheView(data) {
        const s = withTheBarsHeld()
        s.main.width = data.w
        s.main.height = data.h
        enterOn(s)
        revealedOn(s)
        verify(waitForPolish(s.main), "laid out")
        const y = n => find(s.dash, n).mapToItem(s.main.contentItem, 0, 0).y
        if (data.rows === 2)
            verify(y("driveSessionRow") < y("driveViewRow"), "the view's row nearest the tabs")
        else
            fuzzyCompare(y("driveSessionRow"), y("driveViewRow"), 0.5, "one row")
        for (const n of ["driveStartLog", "driveDisconnect", "driveExit", "driveResetPeaks", "driveNight"])
            verify(find(s.dash, n).visible, n + " shows")
        verify(!find(s.dash, "driveStopLog").visible && !find(s.dash, "driveMark").visible)
        tryVerify(() => Bridge.signalModel.subscribedCount > 0, 3000, "signals ticked")
        mouseClick(find(s.dash, "driveStartLog"))
        tryCompare(Bridge, "logActive", true, 3000)
        verify(waitForPolish(s.main), "laid out")
        verify(find(s.dash, "driveStopLog").visible && find(s.dash, "driveLogReadout").visible)
        compare(find(s.dash, "driveLogReadout").text.indexOf(s.dash.driveLogTime), 0, "the log's time")
        verify(!find(s.dash, "driveStartLog").visible, "Stop log in its place")
        verify(!find(s.dash, "driveDisconnect").visible, "and in Disconnect's, as in the header")
        verify(s.dash.drivePart.driving, "Start log is no exit")
        // Mark offers itself during a log, and the row holds the readout, Stop log and
        // Mark inside the window, a touch's size and apart
        const mark = find(s.dash, "driveMark")
        verify(mark.visible, "Mark shows during a log")
        // The readout gives way first: Stop log and Mark keep their natural width
        const checkRow = () => {
            const placed = []
            for (const c of find(s.dash, "driveSessionRow").children) {
                if (!c.visible || c.objectName === "")
                    continue
                const at = c.mapToItem(s.main.contentItem, 0, 0)
                verify(at.x >= -0.5 && at.x + c.width <= s.main.contentItem.width + 0.5,
                       c.objectName + " inside the window: " + at.x + " + " + c.width)
                if (c.objectName !== "driveLogReadout") {
                    verify(c.width * Theme.zoom >= 47.5 && c.height * Theme.zoom >= 47.5,
                           c.objectName + " is " + c.width + " x " + c.height)
                    verify(c.width >= c.implicitWidth - 0.5, c.objectName + " keeps its width: "
                           + c.width + " of " + c.implicitWidth)
                }
                placed.push({ name: c.objectName, x: at.x, right: at.x + c.width })
            }
            placed.sort((a, b) => a.x - b.x)
            for (let i = 1; i < placed.length; ++i)
                verify(placed[i].x >= placed[i - 1].right - 0.5,
                       placed[i].name + " clear of " + placed[i - 1].name)
        }
        checkRow()
        compare(Bridge.markCount, 0, "a log starts from no marks")
        mouseClick(mark)
        tryCompare(Bridge, "markCount", 1, 3000)
        compare(mark.text, "Mark (1)")
        verify(waitForPolish(s.main), "laid out")
        checkRow()
        // A long readout (hours and a size) is the part that gives way
        s.dash.driveLogTime = "12:34:56"
        s.dash.driveLogSize = "1234.5 MB"
        verify(waitForPolish(s.main), "laid out")
        checkRow()
        Bridge.stopLog()
        tryCompare(Bridge, "logActive", false, 5000)
        verify(!find(s.dash, "driveMark").visible, "Mark goes with the log")
        verify(find(s.dash, "driveDisconnect").visible, "Disconnect comes back")
        verify(waitForPolish(s.main), "laid out")
        const d = find(s.dash, "driveDisconnect")
        mouseClick(d)
        tryCompare(s.dash.drivePart, "driving", false, 5000, "Disconnect ends the session and the view")
    }

    function test_theSheetMarksARecording() {
        neverHide()
        const s = phoneMain()
        Bridge.recording = true
        connect("mock://demo")
        tryCompare(Bridge, "recordingActive", true, 3000)
        enterOn(s)
        revealedOn(s)
        const mark = find(s.dash, "driveMark")
        verify(mark.visible, "Mark stands where Start log would")
        verify(!find(s.dash, "driveStartLog").visible)
        mouseClick(mark)
        tryCompare(Bridge, "markCount", 1, 3000)
        compare(mark.text, "Mark (1)")
    }

    // The armed recorder in the sheet (Main's armedButton is the header's): where
    // Start log stands, its states in words, Mark only inside a window
    function test_theSheetArmsTheRecorderAndMarksInAWindow() {
        neverHide()
        const s = phoneMain()
        const records = bound => '{"havne_conditions":1,"conditions":[{"key":"rec","name":"Engine stopped",'
                                + '"when":{"signal":["id:3001"],"unit":"km/h",' + bound + '},'
                                + '"record":{"before":0.2,"after":0.2}}]}'
        Bridge.saveConditions(records('"above":90000'))
        connect("mock://demo")
        enterOn(s)
        revealedOn(s)
        const armed = find(s.dash, "driveArmed")
        const mark = find(s.dash, "driveMark")
        verify(armed.visible && armed.enabled, "Armed offers itself")
        compare(armed.text, "Arm", "off, it says what a press does")
        verify(!mark.visible, "no Mark before a recorder")
        // Waiting: armed, between windows, no Mark
        mouseClick(armed)
        tryCompare(Bridge, "armedActive", true, 3000)
        compare(armed.text, "Armed")
        compare(find(s.dash, "driveStatusRun").text, "Armed")
        verify(!mark.visible, "no Mark between windows")
        mouseClick(armed)
        tryCompare(Bridge, "armedActive", false, 3000)
        Bridge.saveConditions(records('"below":1'))
        tryVerify(() => armed.enabled, 3000)
        mouseClick(armed)
        tryCompare(Bridge, "armedActive", true, 3000)
        tryVerify(() => Bridge.armedRecording, 10000, "a window opens")
        compare(armed.text, "Recording (window 1)")
        verify(mark.visible, "Mark inside the window")
        verify(!find(s.dash, "driveStartLog").visible, "Start log steps aside")
        compare(find(s.dash, "driveStatusRun").text, "Recording (window 1)")
        verify(waitForPolish(s.main), "laid out")
        for (const c of find(s.dash, "driveSessionRow").children) {
            if (!c.visible || c.objectName === "")
                continue
            const at = c.mapToItem(s.main.contentItem, 0, 0)
            verify(at.x >= -0.5 && at.x + c.width <= s.main.contentItem.width + 0.5,
                   c.objectName + " inside the window: " + at.x + " + " + c.width)
        }
        mouseClick(armed)
        tryCompare(Bridge, "armedActive", false, 3000)
        verify(!mark.visible, "Mark goes with the recorder")
    }

    // A tap on the disabled Armed says why in the notice, as a refused press does, in the sheet and in the header
    function test_aDisabledArmedExplainsItselfWhenTapped_data() {
        return [{ tag: "in the sheet", sheet: true }, { tag: "in the header", sheet: false }]
    }

    function test_aDisabledArmedExplainsItselfWhenTapped(data) {
        if (data.sheet)
            neverHide()
        const s = phoneMain()
        Bridge.saveConditions('{"havne_conditions":1,"conditions":[{"key":"c","name":"C",'
                              + '"when":{"signal":["id:1001"],"unit":"RPM","above":90000},"mark":true}]}')
        connect("mock://demo")
        if (data.sheet) {
            enterOn(s)
            revealedOn(s)
        }
        const root = data.sheet ? s.dash : s.main.contentItem
        const armed = find(root, data.sheet ? "driveArmed" : "armedButton")
        tryVerify(() => armed.visible, 5000, "Armed shows while connected")
        verify(!armed.enabled, "no condition records")
        Bridge.clearLogNotice()
        mouseClick(find(root, data.sheet ? "driveArmedHost" : "armedHost"))
        tryCompare(Bridge, "logNotice", "Armed not started: no condition records", 3000)
        verify(!Bridge.armedActive)
    }

    // ---- Leaving (sections 3 and 4)

    function test_disconnectingEndsTheViewAndKeepsTheSetting() {
        const s = driven()
        enterOn(s)
        verify(dashSaved(s), "remembered on entering")
        Bridge.disconnectSession()
        tryCompare(s.dash.drivePart, "driving", false, 5000)
        compare(s.stand.visibility, Window.Maximized, "the system bars return")
        verify(dashSaved(s), "the session's end doesn't clear it")
    }

    // The bridge's "Replay finished" line is the recording's end
    function test_aRecordingThatEndsKeepsTheView() {
        const s = phoneMain()
        let finished = false
        const heard = line => { if (line.indexOf("Replay finished") === 0) finished = true }
        Bridge.logMessage.connect(heard)
        connect(replayUri())
        enterOn(s)
        tryVerify(() => finished, 10000, "the replay plays to its end")
        Bridge.logMessage.disconnect(heard)
        verify(Bridge.connected, "still connected at the recording's end")
        verify(s.dash.drivePart.driving, "a replay user may rewind")
    }

    function dashSaved(s) { return find(s.dash, "dashStore").phoneDrive }

    function test_exitDriveLeavesAndClearsTheSetting() {
        const s = driven()
        enterOn(s)
        revealedOn(s)
        mouseClick(find(s.dash, "driveExit"))
        compare(s.dash.drivePart.driving, false)
        compare(s.stand.visibility, Window.Maximized)
        verify(!dashSaved(s), "Exit drive clears it")
        const b = bars(s)
        tryCompare(b.head, "visible", true, 2000, "the bars are back")
        compare(b.head.y, 0, "at their place")
        compare(find(s.dash, "dashDrive").text, qsTr("Drive"))
    }

    function test_aTabLeavesTheViewForGood_data() {
        return [{ tag: "another page", index: 1, page: 2 }, { tag: "Dash's own tab", index: 0, page: 1 }]
    }

    function test_aTabLeavesTheViewForGood(data) {
        const s = driven()
        enterOn(s)
        revealedOn(s)
        const bar = find(s.main.contentItem, "tabBar")
        mouseClick(bar.itemAt(data.index))
        compare(s.dash.drivePart.driving, false, "a tab is Exit drive")
        compare(s.main.currentPage, data.page)
        verify(!dashSaved(s))
    }

    function test_backRevealsThenLeaves() {
        const s = driven()
        enterOn(s)
        compare(back(s), true, "taken, never the launcher")
        verify(s.dash.drivePart.barsUp, "hidden bars: back reveals")
        verify(s.dash.drivePart.driving)
        compare(back(s), true)
        compare(s.dash.drivePart.driving, false, "revealed bars: back leaves")
        verify(!dashSaved(s))
    }

    // Edit mode is Dash's own view: Back closes a gauge's panel, then
    // leaves edit mode, then leaves the app
    function test_backClosesThePanelThenEditModeThenLeaves() {
        const s = driven()
        compare(back(s), false, "on Dash without the view: nowhere to go back to")
        verify(s.dash.shownCells.length > 0, "a gauge to edit")
        s.dash.startEditing()
        s.dash.select(0)
        compare(s.dash.panel, "cell", "its panel is open")
        compare(back(s), true, "taken")
        compare(s.dash.panel, "", "the panel closes first")
        verify(s.dash.editing, "edit mode stays")
        compare(s.dash.selected, 0, "and the gauge stays selected")
        compare(back(s), true, "taken")
        verify(!s.dash.editing, "then edit mode ends")
        compare(back(s), false, "then the system's")

        // A panel outside edit mode closes alone
        s.dash.select(0)
        compare(back(s), true)
        compare(s.dash.panel, "")
        compare(back(s), false)
    }

    Component { id: otherWindow; Window { width: 100; height: 100; visible: true } }

    Component { id: fieldComponent; TextInput { width: 100; height: 30 } }

    function fronted(s) {
        s.main.requestActivate()
        tryVerify(() => s.main.active, 3000, "the window is in front")
    }

    // ---- Remembered once connected (section 7)

    function test_aConnectEntersWithDashShowing() {
        dashStore.setValue("phoneDrive", true)
        dashStore.sync()
        const s = phoneMain()
        compare(s.dash.drivePart.driving, false, "never opens in the view")
        connect("mock://demo")
        tryVerify(() => s.dash.drivePart.driving, 3000, "it comes back with the session")
    }

    function test_aConnectThatDoesntEnter_data() {
        return [{ tag: "from another page", stored: true, page: 2 },
                { tag: "a replay", stored: true, replay: true },
                { tag: "in edit mode", stored: true, editing: true },
                { tag: "the setting left off", stored: false }]
    }
    function test_aConnectThatDoesntEnter(data) {
        dashStore.setValue("phoneDrive", data.stored)
        dashStore.sync()
        const s = phoneMain()
        if (data.page)
            s.main.gotoPage(data.page)
        if (data.editing)
            s.dash.startEditing()
        if (data.replay) {
            verify(s.dash.drivePart.isReplay("REPLAY://x"), "whatever its case")
            verify(!s.dash.drivePart.isReplay("mock://demo"))
        }
        connect(data.replay ? replayUri() : "mock://demo")
        wait(50)
        compare(s.dash.drivePart.driving, false)
        if (data.page)
            compare(s.main.currentPage, data.page)
        if (data.editing)
            s.dash.stopEditing()
    }

    // ---- The hint (section 3)

    function test_theHintShowsOnTheFirstThreeEntries() {
        dashStore.setValue("driveHints", 0)
        dashStore.sync()
        const s = driven()
        const hint = find(s.dash, "driveHint")
        for (let i = 1; i <= 3; ++i) {
            s.dash.drivePart.enterDrive()
            verify(hint.visible, "entry " + i)
            s.dash.drivePart.leaveDrive(true)
        }
        s.dash.drivePart.enterDrive()
        verify(!hint.visible, "not on the fourth")
    }

    function test_theHintLastsTheDelay_data() {
        return [{ tag: "two seconds", ms: 2000, want: 2000 }, { tag: "never", ms: 0, want: 4000 }]
    }

    function test_theHintLastsTheDelay(data) {
        dashStore.setValue("driveHints", 0)
        dashStore.sync()
        uiStore.setValue("driveHideMs", data.ms)
        uiStore.sync()
        const s = driven()
        s.dash.drivePart.enterDrive()
        compare(find(s.dash, "driveHintTimer").interval, data.want)
    }

    function test_theHintGoesAtItsTimeOrATap() {
        dashStore.setValue("driveHints", 0)
        dashStore.sync()
        const s = driven()
        s.dash.drivePart.enterDrive()
        const hint = find(s.dash, "driveHint")
        find(s.dash, "driveHintTimer").triggered()
        verify(!hint.visible, "its time")
        s.dash.drivePart.leaveDrive(true)
        dashStore.setValue("driveHints", 0)
        s.dash.drivePart.enterDrive()
        s.dash.drivePart.driveTap()
        verify(!hint.visible, "a tap")
    }

    // ---- The platform (sections 5, 6 and 8)

    function test_theOrientationIsLockedInTheViewAlone() {
        uiStore.setValue("driveOrientation", "side")
        uiStore.sync()
        const s = driven()
        compare(PhoneWindow.orientation, "follow", "before")
        s.dash.drivePart.enterDrive()
        compare(PhoneWindow.orientation, "side", "held while the view is on")
        s.dash.drivePart.leaveDrive(true)
        compare(PhoneWindow.orientation, "follow", "released on leaving")
    }

    // A tablet has the view but not the phone form's rule
    function test_aTabletStaysAwakeInTheView() {
        const s = driven()
        s.main.width = 1000
        s.main.height = 900
        verify(waitForPolish(s.main), "laid out")
        compare(s.main.phoneForm, false)
        tryCompare(PhoneWindow, "keepScreenOn", false, 2000, "not the phone form")
        enterOn(s)
        tryCompare(PhoneWindow, "keepScreenOn", true, 2000, "the view holds it")
        s.dash.drivePart.leaveDrive(true)
        tryCompare(PhoneWindow, "keepScreenOn", false, 2000)
    }

    function test_theKeepAwakeFormIsThePhonesAlone() {
        const main = createTemporaryObject(mainComponent, testCase)
        verify(main)
        main.gotoPage(main.dashboardPage)
        connect("mock://demo")
        wait(50)
        compare(PhoneWindow.keepScreenOn, false, "a desktop's Main never asks, even on Dash")
    }

    function test_theScreenSleepsWithoutASession() {
        const s = phoneMain()
        s.main.gotoPage(s.main.dashboardPage)
        wait(50)
        compare(PhoneWindow.keepScreenOn, false, "Dash alone doesn't hold it")
        connect("mock://demo")
        tryCompare(PhoneWindow, "keepScreenOn", true, 2000, "a session and Dash, on battery")
        s.main.gotoPage(2)
        tryCompare(PhoneWindow, "keepScreenOn", false, 2000, "another page on battery sleeps")
        s.main.gotoPage(s.main.dashboardPage)
        tryCompare(PhoneWindow, "keepScreenOn", true, 2000)
        Bridge.disconnectSession()
        tryCompare(PhoneWindow, "keepScreenOn", false, 5000, "the session's end lets it go")
    }

    function test_theInsetsBoundTheView_data() {
        return [{ tag: "gone", bottom: 0 }, { tag: "kept", bottom: 24 }]
    }

    function test_theInsetsBoundTheView(data) {
        const s = phoneMain({ testInsets: { left: 0, top: 34, right: 0, bottom: data.bottom } })
        connect("mock://demo")
        enterOn(s)
        const line = find(s.dash, "driveStatusLine")
        compare(line.mapToItem(s.main.contentItem, 0, 0).y, 34, "the status line sits under the cutout")
        const pages = find(s.dash, "dashPages")
        compare(pages.mapToItem(s.main.contentItem, 0, pages.height).y,
                s.main.contentItem.height - data.bottom, "the gauges reach the bottom inset")
    }

    function test_aRotationKeepsTheView() {
        const s = driven()
        enterOn(s)
        s.main.width = 832
        s.main.height = 384
        verify(waitForPolish(s.main), "laid out")
        verify(s.dash.drivePart.driving, "the view stays")
        tryVerify(() => find(s.dash, "dashPage_0").columns === 12, 2000, "twelve columns on its side")
        compare(find(s.dash, "driveStatusLine").y, 0, "the line stays at the top")
    }

    // ---- Android's Back

    function test_backFromTheLogReturnsToTheTabItCameFrom() {
        const s = phoneMain()
        const pill = find(s.main.contentItem, "linkPill")
        s.main.gotoPage(3)
        mouseClick(pill)
        compare(s.main.currentPage, s.main.logPage)
        compare(back(s), true)
        compare(s.main.currentPage, 3, "Codes, where it came from")
        compare(back(s), false, "and nothing further back")
    }

    function test_otherAddressBackReturnsToDash() {
        const s = phoneMain()
        const settings = find(s.main.contentItem, "settingsPage")
        compare(s.main.currentPage, s.main.dashboardPage)
        s.dash.otherAddressRequested()
        compare(s.main.currentPage, s.main.settingsPage)
        compare(settings.pageKey, "connection")
        compare(back(s), true)
        compare(s.main.currentPage, s.main.dashboardPage, "back where it came from")
        compare(settings.pageKey, "", "and Settings' list is what it opens to next")
        s.dash.otherAddressRequested()
        settings.pageKey = ""
        compare(settings.backLeaves, false, "the list ends it")
        settings.open("connection")
        compare(back(s), true)
        compare(s.main.currentPage, s.main.settingsPage, "Back closes Connection as usual")
    }

    function test_aSettingsSubpageClosesAfterALeaveAndReturn() {
        const s = phoneMain()
        const settings = find(s.main.contentItem, "settingsPage")
        s.main.gotoPage(s.main.settingsPage)
        settings.open("display")
        s.main.gotoPage(2)
        s.main.gotoPage(s.main.settingsPage)
        compare(back(s), true, "taken")
        compare(settings.pageKey, "")
        compare(back(s), false, "at the list: left to the system")
    }

    function test_aHeldBackIsOneBack() {
        const s = driven()
        enterOn(s)
        compare(Harness.pressBack(s.main), true)
        verify(s.dash.drivePart.barsUp, "the press reveals")
        compare(Harness.pressBack(s.main, true), true, "the repeat is taken, or the system would act on it")
        verify(s.dash.drivePart.driving, "and doesn't go on to leave")
        verify(s.dash.drivePart.barsUp)
    }

    function test_backFromAnOpenRecordingGoesToTheList() {
        const s = driven()
        const recordings = find(s.main.contentItem, "recordingsPage")
        tryVerify(() => Bridge.signalModel.subscribedCount > 0, 3000, "signals ticked")
        compare(Bridge.startLog(), true)
        tryCompare(Bridge, "logActive", true, 3000)
        Bridge.stopLog()
        tryVerify(() => recordings.viewing, 5000, "Stop log opens the viewer")
        compare(s.main.currentPage, s.main.recordingsPage)
        compare(back(s), true, "there's a list to go back to")
        compare(recordings.viewing, false)
        compare(s.main.currentPage, s.main.recordingsPage)
        compare(back(s), false, "at the list: left to the system")
    }

    // Two panes have no subpage to close: a phone on its side can be this wide
    function test_backInTwoPanesIsLeftToTheSystem() {
        const s = phoneMain()
        s.main.width = 1000
        s.main.height = 500
        const settings = find(s.main.contentItem, "settingsPage")
        s.main.gotoPage(s.main.settingsPage)
        settings.open("display")
        tryCompare(settings, "twoPane", true, 2000)
        compare(back(s), false, "nothing to close")
        compare(settings.pageKey, "display", "the page stays")
    }

    function test_keyFocusComesBackWhenNothingHoldsIt() {
        const s = phoneMain()
        const zoomRoot = find(s.main.contentItem, "zoomRoot")
        s.main.gotoPage(s.main.settingsPage)
        tryVerify(() => s.main.activeFocusItem !== null, 2000)
        // A control that takes the focus and goes away leaves nothing with it
        const settings = find(s.main.contentItem, "settingsPage")
        settings.open("display")
        settings.forceActiveFocus()
        tryVerify(() => settings.activeFocus, 2000)
        s.main.gotoPage(2)
        tryVerify(() => zoomRoot.activeFocus, 2000, "held where the back key is heard")
    }

    // Qt leaves the active focus on an item that hides
    function test_backStillWorksWithAFocusedControlHidden() {
        const s = phoneMain()
        fronted(s)
        s.main.gotoPage(s.main.logPage)
        const field = createTemporaryObject(fieldComponent, find(s.main.contentItem, "zoomRoot"))
        field.forceActiveFocus()
        tryVerify(() => field.activeFocus, 2000)
        field.visible = false
        compare(back(s), true, "with no page change")
        compare(s.main.currentPage, s.main.dashboardPage)
    }

    // A control that goes away drops the focus to the window's root
    function test_aFocusedControlDestroyedLeavesBackWorking() {
        const s = phoneMain()
        fronted(s)
        const field = fieldComponent.createObject(find(s.main.contentItem, "zoomRoot"))
        field.forceActiveFocus()
        tryVerify(() => field.activeFocus, 2000)
        field.destroy()
        wait(0)
        verify(s.main.activeFocusItem !== field, "gone")
        tryVerify(() => focusReachesTheHandler(s), 2000, "held where the back key is heard")
    }

    function test_leavingTheFrontKeepsAFieldsFocus() {
        const s = phoneMain()
        fronted(s)
        const field = createTemporaryObject(fieldComponent, s.dash)
        field.forceActiveFocus()
        tryVerify(() => field.activeFocus, 2000)
        // No parent: a window counts as active while a transient child of its parent is
        const other = otherWindow.createObject(null)
        other.requestActivate()
        tryVerify(() => !s.main.active, 3000, "another window in front")
        verify(!field.activeFocus)
        fronted(s)
        other.destroy()
        tryVerify(() => field.activeFocus, 2000, "the field has it again")
    }

    // ---- The alert band

    // In the view the band takes the page's top slot under the status line
    // and overlays the gauges' top: the pages stay where they were, the bars
    // stay down, Main's band is hidden; it goes with the view
    Component { id: alertRowsC; ListModel {} }

    function test_theDriveBandOverlaysTheGaugesTop() {
        const s = driven()
        enterOn(s)
        const pages = find(s.dash, "dashPages")
        const before = pages.mapToItem(s.main.contentItem, 0, 0).y
        const rows = createTemporaryObject(alertRowsC, testCase)
        const mainBand = find(s.main.contentItem, "alertBand")
        const band = find(s.dash, "driveAlertBand")
        mainBand.conditions = rows
        band.conditions = rows
        rows.append({ key: "a", name: "Coolant hot", enabled: true, level: "danger", banner: true,
                      live: true, state: "on", stale: false, unavailable: false, fired: 1,
                      value: 112, unit: "°C", decimals: 0, staleSinceMs: -1 })
        tryVerify(() => band.visible, 2000, "the drive view's band shows")
        verify(waitForPolish(s.main), "laid out")
        verify(!mainBand.visible, "Main's band is hidden in the view")
        const status = find(s.dash, "driveStatusLine")
        compare(band.mapToItem(s.dash, 0, 0).y, status.y + status.height, "under the status line")
        verify(band.z > pages.z, "over the gauges")
        compare(pages.mapToItem(s.main.contentItem, 0, 0).y, before, "the gauges didn't move")
        verify(!s.dash.drivePart.barsUp && !s.dash.drivePart.barsHeld, "an alert raises no bars")
        s.dash.drivePart.leaveDrive(true)
        verify(waitForPolish(s.main), "laid out")
        verify(!band.visible, "the view's band goes with it")
        verify(mainBand.visible, "and Main's shows")
    }
}
