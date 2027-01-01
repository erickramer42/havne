
import QtCore
import QtQuick
import QtTest
import App
import AppTest

DriveViewKit {
    id: testCase
    name: "DriveView"

    function neverHide() {
        uiStore.setValue("driveHideMs", 0)
        uiStore.sync()
    }

    function withTheBarsHeld() {
        neverHide()
        return driven()
    }

    function revealLayout(s) {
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
        verify(!b.tab.visible, "no tab bar in the reveal")
        fuzzyCompare(top(b.sheet) + b.sheet.height, s.main.contentItem.height, 0.5,
                     "the sheet sits on the bottom edge")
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
        revealLayout(s)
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
        const mark = find(s.dash, "driveMark")
        verify(mark.visible, "Mark shows during a log")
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

    function dashSaved(s) { return find(s.dash, "dashStore").phoneDrive }

    function test_exitDriveLeavesAndClearsTheSettingAndADisconnectKeepsIt() {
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
        enterOn(s)
        verify(dashSaved(s), "remembered on entering")
        Bridge.disconnectSession()
        tryCompare(s.dash.drivePart, "driving", false, 5000)
        compare(s.stand.visibility, Window.Maximized, "the system bars return")
        verify(dashSaved(s), "the session's end doesn't clear it")
    }

    function test_theExitChipLeavesWhileTheBarsAreDown() {
        const s = driven()
        enterOn(s)
        const chip = find(s.dash, "driveExitChip")
        verify(chip.visible, "the way out shows with the bars down")
        verify(chip.width * Theme.zoom >= 47.5 && chip.height * Theme.zoom >= 47.5,
               "48 dp: " + chip.width + " x " + chip.height)
        const chipBottom = chip.mapToItem(s.main.contentItem, 0, chip.height).y
        const cell = find(s.dash, "dashCell_0_0")
        tryVerify(() => cell.mapToItem(s.main.contentItem, 0, 0).y >= chipBottom, 2000, "no cell sits under the chip")
        for (let i = 0; i < s.dash.pages.length; ++i)
            verify(find(s.dash, "dashPage_" + i).topMargin >= chip.height - find(s.dash, "driveStatusLine").height,
                   "page " + i + " starts below the chip")
        revealedOn(s)
        verify(!chip.visible, "the sheet's own button takes over")
        s.dash.drivePart.barsUp = false
        tryCompare(s.dash.drivePart, "barsShown", 0, 2000)
        verify(chip.visible)
        mouseClick(chip)
        compare(s.dash.drivePart.driving, false, "one tap leaves")
        verify(!dashSaved(s), "and clears the setting")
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

        s.dash.select(0)
        compare(back(s), true)
        compare(s.dash.panel, "")
        compare(back(s), false)
    }

    function test_aConnectEntersWithDashShowingOrNot_data() {
        return [{ tag: "on Dash", stored: true, enters: true },
                { tag: "from another page", stored: true, page: 2 },
                { tag: "a replay", stored: true, replay: true },
                { tag: "in edit mode", stored: true, editing: true },
                { tag: "the setting left off", stored: false }]
    }
    function test_aConnectEntersWithDashShowingOrNot(data) {
        dashStore.setValue("phoneDrive", data.stored)
        dashStore.sync()
        const s = phoneMain()
        compare(s.dash.drivePart.driving, false, "never opens in the view")
        if (data.page)
            s.main.gotoPage(data.page)
        if (data.editing)
            s.dash.startEditing()
        if (data.replay) {
            verify(s.dash.drivePart.isReplay("REPLAY://x"), "whatever its case")
            verify(!s.dash.drivePart.isReplay("mock://demo"))
        }
        connect(data.replay ? replayUri() : "mock://demo")
        if (data.enters) {
            tryVerify(() => s.dash.drivePart.driving, 3000, "it comes back with the session")
            return
        }
        wait(50)
        compare(s.dash.drivePart.driving, false)
        if (data.page)
            compare(s.main.currentPage, data.page)
        if (data.editing)
            s.dash.stopEditing()
    }

    function test_theHintShowsOnTheFirstThreeEntriesAndTheOrientationIsLockedInTheViewAlone() {
        dashStore.setValue("driveHints", 0)
        dashStore.sync()
        uiStore.setValue("driveOrientation", "side")
        uiStore.sync()
        const s = driven()
        const address = find(s.dash, "driveStatusAddress")
        compare(PhoneWindow.orientation, "follow", "before")
        for (let i = 1; i <= 3; ++i) {
            s.dash.drivePart.enterDrive()
            compare(address.text, qsTr("Tap for the controls"), "entry " + i + ": the status line carries it")
            compare(PhoneWindow.orientation, "side", "held while the view is on")
            s.dash.drivePart.leaveDrive(true)
            compare(PhoneWindow.orientation, "follow", "released on leaving")
        }
        s.dash.drivePart.enterDrive()
        verify(address.text.startsWith("· "), "not on the fourth: the address")
    }

    function test_theGridFitsTheDriveViewAtPhoneSizes_data() {
        return [{ tag: "360x800", w: 360, h: 800 }, { tag: "412x915", w: 412, h: 915 },
                { tag: "800x360", w: 800, h: 360 }, { tag: "915x412", w: 915, h: 412 }]
    }

    function test_theGridFitsTheDriveViewAtPhoneSizes(data) {
        const s = driven()
        s.main.width = data.w
        s.main.height = data.h
        enterOn(s)
        const page = find(s.dash, "dashPage_0")
        tryVerify(() => page.contentHeight + page.topMargin <= page.height + 0.5, 2000,
                  "nothing scrolls: " + page.contentHeight + " + " + page.topMargin + " in " + page.height)
        revealedOn(s)
        const sh = bars(s)
        verify(!sh.tab.visible, "the reveal has no tab bar")
        const sheetTop = sh.sheet.mapToItem(s.main.contentItem, 0, 0).y
        verify(sheetTop >= 0, "the sheet is on screen: " + sheetTop)
        fuzzyCompare(sheetTop + sh.sheet.height, s.main.contentItem.height, 0.5, "on the bottom edge")
        verify(find(s.dash, "driveExit").height * Theme.zoom >= 47.5, "Exit drive is 48 dp")
    }

    function crowdPages(s, pages) {
        const d = JSON.parse(JSON.stringify(s.dash.doc))
        const cell = d.pages[0].cells[0]
        const base = d.pages[0]
        d.pages = []
        for (let p = 0; p < pages; ++p) {
            const cells = []
            for (let i = 0; i < 11; ++i)
                cells.push(Object.assign(JSON.parse(JSON.stringify(cell)), { w: 3, h: 16 }))
            d.pages.push(Object.assign(JSON.parse(JSON.stringify(base)), { cells: cells }))
        }
        s.dash.doc = d
        verify(waitForPolish(s.main), "laid out")
    }

    function test_aPageTooTallForTheFloorOpensBelowTheChip_data() {
        return [{ tag: "360x800", w: 360, h: 800 }, { tag: "412x915", w: 412, h: 915 }]
    }

    function test_aPageTooTallForTheFloorOpensBelowTheChip(data) {
        const s = driven()
        const kept = s.dash.doc
        s.main.width = data.w
        s.main.height = data.h
        crowdPages(s, 2)
        try {
            crowdedPagesOpenBelowTheChip(s)
        } finally {
            s.dash.doc = kept
        }
    }

    function crowdedPagesOpenBelowTheChip(s) {
        enterOn(s)
        const chip = find(s.dash, "driveExitChip")
        verify(chip.visible, "the chip shows")
        const below = (page, cell) => {
            const chipBottom = chip.mapToItem(s.main.contentItem, 0, chip.height).y
            tryVerify(() => find(s.dash, cell).mapToItem(s.main.contentItem, 0, 0).y >= chipBottom - 0.5,
                      2000, cell + " starts under the chip")
            fuzzyCompare(page.contentY, -page.topMargin, 0.5, "the page rests at its margin")
        }
        const first = find(s.dash, "dashPage_0")
        verify(first.contentHeight + first.topMargin > first.height + 1,
               "the page scrolls: " + first.contentHeight + " in " + first.height)
        below(first, "dashCell_0_0")
        s.dash.goTo(1)
        tryCompare(s.dash, "pageIndex", 1)
        below(find(s.dash, "dashPage_1"), "dashCell_1_0")
        s.dash.goTo(0)
        tryCompare(s.dash, "pageIndex", 0)
        pageHeldByAFingerStays(s, first)
    }

    function pageHeldByAFingerStays(s, page) {
        const x = page.width / 2
        const from = page.height - 20
        mousePress(page, x, from)
        for (let y = from; y > from - 24; y -= 2)
            mouseMove(page, x, y)
        tryVerify(() => page.dragging, 1000, "the finger drags the page")
        const at = page.contentY
        verify(at > -page.topMargin + 0.5, "the page is under the finger: " + at)
        page.restBelowTheChip()
        compare(page.contentY, at, "a dragged page isn't moved under the finger")
        mouseRelease(page, x, from - 24)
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
}
