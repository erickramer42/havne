
import QtCore
import QtQuick
import QtTest
import App
import AppTest

DriveViewKit {
    id: testCase
    name: "DriveView"

    Component { id: spyComponent; SignalSpy {} }

    function drivenOnTheFake(knob, value, query) {
        if (Harness.fakeDllPath === "")
            skip("needs the fake J2534 DLL (Windows)")
        Harness.armFakeKnob(knob, value)
        const s = phoneMain()
        connect("j2534://" + Harness.fakeDllPath + query)
        return s
    }

    function faulted() {
        const s = drivenOnTheFake("ECUIO_FAKE_READ_STATUS", "7", "?profile=raw&filter=0x7E8")
        enterOn(s)
        tryCompare(Bridge, "linkState", "fault", 5000)
        tryVerify(() => s.dash.drivePart.barsUp, 2000, "the fault raises them")
        return s
    }

    function raiseANotice() {
        tryVerify(() => Bridge.signalModel.subscribedCount > 0, 3000, "signals ticked")
        compare(Bridge.startLog(), true)
        compare(Bridge.startLog(), false)
        verify(Bridge.logNotice !== "", "the refusal is the notice")
    }

    function hideTimer(s) { return find(s.dash, "driveHideTimer") }

    function test_driveIsOffWithoutASession() {
        const s = phoneMain()
        const drive = find(s.dash, "dashDrive")
        verify(drive.visible, "on the phone's row")
        compare(drive.enabled, false)
        compare(drive.text, "Connect first", "and it says what it waits for")
        compare(drive.Accessible.name, "Connect first: a session shows the gauges full screen")
        s.dash.drivePart.enterDrive()
        compare(s.dash.drivePart.driving, false, "and nothing else enters it")
    }

    function test_theDesktopFormHasNoDriveButton() {
        const s = phoneMain()
        s.dash.form = "desktop"
        verify(!find(s.dash, "dashDrive").visible)
    }

    function test_theDesktopFormNeverEnters() {
        dashStore.setValue("phoneDrive", true)
        dashStore.sync()
        const s = phoneMain()
        s.dash.form = "desktop"
        connect("mock://demo")
        tryCompare(s.main, "currentPage", s.main.dashboardPage, 2000)
        wait(0)
        compare(s.dash.drivePart.driving, false, "a remembered view stays on the phone")
        s.dash.drivePart.enterDrive()
        compare(s.dash.drivePart.driving, false, "and nothing else enters it")
    }

    function test_aPartWrittenModuleIsSaidInTheDriveView() {
        const s = driven()
        const band = find(s.main.contentItem, "heldBand")
        band.held = [{ channel: 0, ecu: "0x7E8", state: "needed", restore: false, image: "", words: "" }]
        enterOn(s)
        verify(band.shown)
        verify(band.visible, "the one view made for driving says it")
        band.held = []
        verify(!band.visible)
    }

    function test_enterHidesTheBarsAndKeepsTheStatusLine() {
        const s = driven()
        const b = bars(s)
        verify(b.head.visible && b.tab.visible, "both show before")
        verify(!find(s.dash, "driveStatusLine").visible, "no line outside the view")
        mouseClick(find(s.dash, "dashDrive"))
        verify(s.dash.drivePart.driving, "Drive enters")
        tryCompare(b.head, "visible", false, 2000, "the top bar goes")
        tryCompare(b.tab, "visible", false, 2000, "the tab bar goes")
        verify(!find(s.dash, "resetPeaks").visible, "the tool row goes")
        verify(!b.tools.visible, "no sheet")
        verify(!find(s.dash, "dashIndicator").visible, "the page indicator goes")
        const line = find(s.dash, "driveStatusLine")
        verify(line.visible, "the status line stays")
        compare(line.height, 28)
        compare(s.stand.visibility, Window.FullScreen, "the system bars go")
    }

    function test_thePanelReachesTheScreensEdgesAndKeepsItsSeams() {
        const s = driven()
        const swipe = find(s.dash, "dashPages")
        const before = swipe.height
        enterOn(s)
        verify(swipe.height > before + 100, "more height: " + before + " to " + swipe.height)
        compare(swipe.y, 28, "right under the status line")
        const surface = find(s.dash, "dashPanelSurface")
        tryVerify(() => surface.width > 0, 2000, "the panel is laid out")
        const left = surface.mapToItem(s.main.contentItem, 0, 0).x
        compare(left, 0, "to the left edge")
        compare(surface.width, s.main.contentItem.width, "and the whole width")
        compare(surface.radius, 0, "square corners at the screen's edge")
        compare(surface.border.width, 0, "no edge of its own")
        verify(findChild(s.dash, "dashSeam"), "the hairlines between cells stay")
    }

    function test_editModeIsNotReachable() {
        const s = driven()
        enterOn(s)
        revealedOn(s)
        verify(!find(s.dash, "dashEdit").visible, "Edit isn't offered")
        s.dash.drivePart.driveTap()    // back to the gauges alone
        tryCompare(s.dash.drivePart, "barsShown", 0, 2000)
        const cell = find(s.dash, "dashCell_0_0")
        verify(waitForPolish(s.main))
        const tap = find(cell, "cellTap")
        tap.pressAndHoldInterval = 100
        const held = createTemporaryQmlObject("import QtTest; SignalSpy { signalName: 'pressAndHold' }", testCase)
        held.target = tap
        mousePress(cell)
        held.wait(3000)
        compare(s.dash.held, -1, "the hold lifts nothing")
        mouseRelease(cell)
        compare(s.dash.panel, "", "and opens no menu")
        verify(!s.dash.drivePart.barsUp, "nor counts as a tap")
    }

    function statusWords(s) {
        return find(s.dash, "driveStatusWord").text + "|" + find(s.dash, "driveStatusAddress").text
    }

    function test_theStatusLineNamesTheStateAndTheAddress() {
        const s = driven("mock://demo?profile=mock")
        enterOn(s)
        tryCompare(Bridge, "linkState", "ok", 3000)
        compare(statusWords(s), Theme.linkShortLabel("ok") + "|· " + "mock://demo")
        compare(find(s.dash, "driveStatusDot").color, Theme.linkColor("ok"))
        verify(!find(s.dash, "driveStatusRun").visible, "nothing runs, so it never says No log")
    }

    function test_theStatusLineShowsALog() {
        const s = driven()
        enterOn(s)
        tryVerify(() => Bridge.signalModel.subscribedCount > 0, 3000, "signals ticked")
        Bridge.startLog()
        tryCompare(Bridge, "logActive", true, 3000)
        verify(waitForPolish(s.main))
        compare(find(s.dash, "driveStatusRun").text, qsTr("Log"))
        verify(find(s.dash, "driveStatusTime").visible, "the elapsed time")
        tryVerify(() => find(s.dash, "driveStatusTime").text === s.main.logTimeText(Bridge.logElapsedMs),
                  2500, "the label agrees with the elapsed time")
        const detail = find(s.dash, "driveStatusDetail")
        compare(detail.detail, s.main.logSizeText(Bridge.logBytes))
        compare(detail.visible, detail.detail !== "")
        compare(s.main.logSizeText(104857), "", "none under 0.1 MB")
        compare(s.main.logSizeText(104858), "0.1 MB")
        Bridge.stopLog()
        tryCompare(Bridge, "logActive", false, 5000)
    }

    function test_stopLogSaysSoOnTheStatusLineAlone() {
        const s = driven()
        enterOn(s)
        tryVerify(() => Bridge.signalModel.subscribedCount > 0, 3000, "signals ticked")
        compare(Bridge.startLog(), true)
        tryCompare(Bridge, "logActive", true, 3000)
        const run = find(s.dash, "driveStatusRun")
        Bridge.stopLog()
        tryCompare(run, "text", qsTr("Log ended"), 5000)
        verify(run.visible, "it shows")
        verify(!s.dash.drivePart.barsUp, "hidden bars stay hidden")
        compare(Bridge.logNotice, "", "no notice to dismiss")
        const timer = find(s.dash, "driveLogEndedTimer")
        compare(timer.interval, s.dash.driveHideMs, "for as long as the bars would stay")
        timer.triggered()
        verify(!run.visible, "then it goes")
        compare(s.main.currentPage, s.main.dashboardPage, "no jump to the viewer mid-drive")
        verify(s.dash.drivePart.driving, "the view stays on")
    }

    function test_aLogThatEndsByItselfRaisesTheNotice() {
        const s = driven()
        enterOn(s)
        tryVerify(() => Bridge.signalModel.subscribedCount > 0, 3000, "signals ticked")
        compare(Bridge.startLog(), true)
        tryCompare(Bridge, "logActive", true, 3000)
        verify(!s.dash.drivePart.barsUp, "hidden at first")
        Harness.failRecordingWrites()
        tryCompare(Bridge, "logActive", false, 5000)
        compare(Bridge.logNotice, "Log ended: the disk is full")
        tryVerify(() => s.dash.drivePart.barsUp, 2000, "the notice raises them")
        verify(s.dash.drivePart.barsHeld, "and holds them")
        verify(!s.dash.drivePart.driveLogEnded, "the status line's words are for Stop log")
        compare(s.main.currentPage, s.main.dashboardPage)
        verify(s.dash.drivePart.driving, "the view stays on")
    }

    function test_theStatusLineShowsARecordingAndItsMarks() {
        const s = phoneMain()
        Bridge.recording = true
        connect("mock://demo")
        tryCompare(Bridge, "recordingActive", true, 3000)
        enterOn(s)
        compare(find(s.dash, "driveStatusRun").text, qsTr("Recording"))
        verify(!find(s.dash, "driveStatusTime").visible, "a recording has no clock here")
        verify(!find(s.dash, "driveStatusDetail").visible, "no marks yet")
        Bridge.mark()
        tryCompare(Bridge, "markCount", 1, 3000)
        compare(find(s.dash, "driveStatusDetail").text, "· 1 mark")
        Bridge.mark()
        tryCompare(Bridge, "markCount", 2, 3000)
        compare(find(s.dash, "driveStatusDetail").text, "· 2 marks")
    }

    function test_aTapRevealsTheBarsOverTheGauges() {
        const s = driven()
        enterOn(s)
        const swipe = find(s.dash, "dashPages")
        const height = swipe.height
        const b = bars(s)
        mouseClick(find(s.dash, "dashCell_0_0"))
        verify(s.dash.drivePart.barsUp, "a tap on a gauge reveals")
        tryCompare(s.dash.drivePart, "barsShown", 1, 2000)
        verify(b.tab.visible && b.tools.visible, "the tab bar and the sheet show")
        verify(!b.head.visible, "the header stays hidden")
        compare(swipe.height, height, "the gauges don't reflow")
        compare(find(s.dash, "driveExit").text, qsTr("Exit drive"))
    }

    function test_theBarsHideAfterTheDelay() {
        const s = driven()
        enterOn(s)
        revealedOn(s)
        const timer = hideTimer(s)
        verify(timer.running, "the delay runs")
        compare(timer.interval, 4000, "the default")
        timer.triggered()
        verify(!s.dash.drivePart.barsUp, "they slide out")
        tryCompare(s.dash.drivePart, "barsShown", 0, 2000)
    }

    function test_neverKeepsTheBarsUp() {
        uiStore.setValue("driveHideMs", 0)
        uiStore.sync()
        const s = driven()
        compare(s.dash.driveHideMs, 0, "Settings' value reaches the page")
        enterOn(s)
        revealedOn(s)
        verify(!hideTimer(s).running, "no delay to run")
        verify(s.dash.drivePart.barsUp)
    }

    function test_aFaultRevealsAndHoldsTheBars() {
        const s = faulted()
        verify(!hideTimer(s).running, "and the delay is suspended")
        s.dash.drivePart.driveTap()
        verify(!s.dash.drivePart.barsUp, "tapped away")
        verify(!s.dash.drivePart.barsHeld, "the hold ends with it")
        s.dash.drivePart.driveTap()
        verify(s.dash.drivePart.barsUp, "revealed by hand")
        verify(hideTimer(s).running, "a tap's reveal has the delay, fault or no fault")
    }

    function test_aLogNoticeRevealsAndHoldsTheBars() {
        const s = driven()
        enterOn(s)
        raiseANotice()
        tryCompare(s.dash.drivePart, "barsUp", true, 2000, "a notice raises them")
        verify(!hideTimer(s).running, "held")
        tryCompare(s.dash.drivePart, "barsShown", 1, 2000)
        verify(find(s.dash, "driveLogNotice").visible, "with its row and Dismiss, in the sheet")
        verify(find(s.dash, "driveLogNoticeDismiss").visible)
        Bridge.clearLogNotice()
        tryCompare(s.dash.drivePart, "barsHeld", false, 2000, "its end lets the delay run")
        verify(hideTimer(s).running)
    }

}
