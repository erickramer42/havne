// File/layer: tests/qml/tst_diagnostics.qml | Qt Quick Test, QML tier
// Testing: QML: QmlTest.diagnostics (test_qml)

import QtQuick
import QtTest
import App
import AppTest
TestCase {
    id: testCase
    name: "Diagnostics"
    when: windowShown

    Component {
        id: pageComponent
        // Tall enough that the whole card lays out; made in the test's
        // window (testCase.parent), so visible means shown
        DiagnosticsPage { width: 900; height: 1600 }
    }

    SignalSpy {
        id: logSpy
        target: Bridge
        signalName: "logMessage"
    }

    // A binding error in the app's QML fails the test
    function init() {
        failOnWarning(/^qrc:\/qt\/qml\/App\//)
        Bridge.unitSystem = 0
        logSpy.clear()
    }

    function cleanup() {
        DocumentPicker.setPickerForTesting(false)
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        Bridge.unitSystem = 0
        // A knob a failed case armed never reaches the next case
        Harness.clearFakeKnobs()
    }

    // The activity log's lines holding text, of those logged since init
    function logged(text) {
        const out = []
        for (let i = 0; i < logSpy.count; ++i) {
            const line = String(logSpy.signalArguments[i][0])
            if (line.indexOf(text) >= 0) out.push(line)
        }
        return out
    }

    function find(page, name) {
        const item = findChild(page, name)
        verify(item, name + " exists")
        return item
    }

    // Save report through the save picker: a picker with no document says so
    // in the report's note
    function test_theReportsPickerSaysWhyNothingWasSaved() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        verify(page)
        const dialog = find(page, "reportDialog")
        dialog.usePicker = true
        DocumentPicker.setPickerForTesting(true)
        dialog.open()
        compare(DocumentPicker.titleForTesting(), "health-report.txt")
        compare(DocumentPicker.mimeTypeForTesting(), "application/octet-stream",
                "two filters' suffixes: the name typed is kept")
        DocumentPicker.deliver(dialog.request, -1, "", "")
        compare(page.reportNote, "Report not saved: The picker returned no document")
        verify(page.reportFailed)
    }

    // The mock's one ECU, once its read has reached the page
    function connectAndRead(page, uri) {
        compare(Bridge.connectSession(uri), "", uri + " connects")
        tryVerify(() => Bridge.diagnostics.length === 1, 2000, "the report reaches the page")
        return find(page, "ecu_0x7E8")
    }

    function texts(item, name) {
        const out = []
        for (let i = 0; i < item.children.length; ++i) {
            const c = item.children[i]
            if (c.objectName === name) out.push(c.text)
            out.push(...texts(c, name))
        }
        return out
    }

    function diagnosticsLines() {
        let n = 0
        for (let i = 0; i < logSpy.count; ++i) {
            if (String(logSpy.signalArguments[i][0]).indexOf(" diagnostics: ") >= 0) ++n
        }
        return n
    }

    // Named to run first (Qt Quick Test runs a file's tests in name
    // order): the bridge keeps the last read after a disconnect, so the
    // empty state shows only before this process's first connect
    function test_beforeAnyConnectThePageOffersOne() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        compare(Bridge.diagnostics.length, 0)
        verify(find(page, "diagnosticsStatus").text.indexOf("Connect a session") === 0)
        verify(!find(page, "diagnosticsConnect").highlighted,
               "Connect… is secondary: the header holds the primary")
        verify(!find(page, "readAgain").visible, "no Read again without a session")
        verify(!find(page, "clearCodes").visible, "nor a clear")
    }

    // ADR-0044: each titled code on a line of its own under its list; a
    // chassis or a manufacturer's code stays in the codes line alone
    function test_codesCarryTheirTitles() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        const card = connectAndRead(page, "mock://demo")
        compare(find(card, "titles_stored").text,
                "P0301  Cylinder 1 Misfire Detected\n" +
                "P0420  Catalyst System Efficiency Below Threshold Bank 1\n" +
                "U0100  Lost Communication With ECM/PCM A")
        compare(find(card, "titles_pending").text, "P0171  System Too Lean Bank 1",
                "C0035 and B1001 have none")
        compare(find(card, "titles_permanent").text,
                "P0420  Catalyst System Efficiency Below Threshold Bank 1")
    }

    // ADR-0045: the car's verdict above the ECUs, hidden with nothing read
    // (the cases share the bridge, which keeps the last read: a session
    // that reads nothing empties it)
    function test_theInspectionLineJudgesTheCar() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        const card = find(page, "inspectionCard")
        connectAndRead(page, "mock://demo?diagnose=0")
        verify(!card.visible, "nothing read, nothing judged")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
        connectAndRead(page, "mock://demo")
        tryVerify(() => card.visible, 2000)
        compare(find(page, "inspectionText").text,
                "Would fail an emissions inspection: an ECU commands the " +
                "check-engine light on.")
        verify(find(page, "inspectionRule").text.indexOf("40 CFR 85.2222") > 0)
    }

    // ADR-0044: a typed code is named with or without a session
    function test_aTypedCodeIsNamed() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        const field = find(page, "dtcLookupField")
        const result = find(page, "dtcLookupResult")
        verify(!result.visible, "nothing typed, nothing said")
        field.text = "p 0301"
        compare(result.text, "P0301: Cylinder 1 Misfire Detected")
        field.text = "P1234"
        verify(result.text.indexOf("P1234: no title here") === 0, result.text)
        field.text = "P5301"
        verify(result.text.indexOf("Not a trouble code") === 0, result.text)
        field.text = ""
        verify(!result.visible)
        // The list's source and license are the packages' notices and the
        // release notes, not the page's
        const said = []
        const walk = item => {
            for (let i = 0; i < item.children.length; ++i) {
                const c = item.children[i]
                if (typeof c.text === "string") said.push(c.text)
                walk(c)
            }
        }
        walk(page)
        verify(!said.some(s => /Wal33D|MIT|license/i.test(s)), "no source or license on the page")
    }

    function test_theMocksReportFillsThePage() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        const card = connectAndRead(page, "mock://demo")
        compare(find(card, "ecuState").text, "Read")
        compare(find(card, "milLabel").text, "Check-engine light on · 3 confirmed codes")
        compare(find(card, "codes_stored").text, "P0301  P0420  U0100")
        compare(find(card, "codes_pending").text, "P0171  C0035  B1001")
        compare(find(card, "codes_permanent").text, "P0420")
        const states = texts(find(card, "monitors"), "monitorState")
        compare(states.length, 8, "the mock's eight monitors")
        verify(states.every(s => s === "Complete"), states.join(", "))
        const cycle = texts(find(card, "monitors"), "monitorCycle")
        compare(cycle.length, 8, "this drive cycle, beside each")
        verify(cycle.every(s => s === "Done"), cycle.join(", "))
        compare(find(card, "freezeLabel").text, "Stored by P0301 (Cylinder 1 Misfire Detected)")
        const values = texts(find(card, "freezeValues"), "freezeValue")
        compare(values, [page.valueText(0xB3 * 100 / 255, 1, "%"),
                         page.valueText(90, 0, "°C"),
                         page.valueText(3000, 0, "RPM"),
                         page.valueText(80, 0, "km/h")])
        compare(find(page, "diagnosticsStatus").text,
                "Read at connect · Clear codes… asks first and saves the report")
        verify(!find(card, "clearState").visible, "no clear yet")

        // Imperial: the freeze frame's values convert, as Live's do. The
        // entries are rebuilt, and with them the card
        Bridge.unitSystem = 1
        const shown = () => texts(find(find(page, "ecu_0x7E8"), "freezeValues"), "freezeValue")
        tryVerify(() => shown()[3].indexOf("mph") > 0, 1000, "speed in mph")
        verify(shown()[1].indexOf("°F") > 0, shown()[1])
    }

    // Save report (ADR-0054's appendix "the health report as built"):
    // offered only while connected, text by the first filter over a file
    // that exists, JSON by the second, one log line each; the picked
    // vehicle's baseline named, by its start; a folder isn't a file, and
    // the note says so in danger's color
    function test_saveReportWritesTheChosenFormat() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        const button = find(page, "saveReport")
        verify(!button.visible, "only while connected")
        connectAndRead(page, "mock://demo")
        verify(button.visible)
        verify(button.enabled, "whatever the read's state")
        const note = find(page, "reportNote")
        verify(!note.visible, "no note before a report")

        const txt = Harness.writeScratchFile("report.txt", "the old report")
        verify(txt.toString() !== "")
        verify(page.saveReportTo(txt, 0))
        const text = Harness.readScratchFile(txt)
        verify(text.indexOf("mock://<label>") >= 0, text)
        verify(text.indexOf("the old report") < 0, "replaced")
        verify(note.visible)
        verify(note.text.indexOf("Report saved: 1 ECU, ") === 0, note.text)
        verify(note.text.indexOf("trouble codes, 0 key values") > 0, note.text)
        compare(note.color, Theme.textDim)
        compare(logged("Health report saved: 1 ECU, ").length, 1)

        verify(page.saveReportTo(txt, 1))
        compare(JSON.parse(Harness.readScratchFile(txt)).havne_health, 1)
        compare(JSON.parse(Harness.readScratchFile(txt)).baseline, null, "no vehicle, none")
        compare(logged("Health report saved: ").length, 2)

        const findings = Harness.recordingFixtures + "/findings"
        page.vehicles = { salt: "", picked: "v1", list: [{
            id: "v1", label: "Daily driver", vinKey: "", uri: "", plotted: [], unplotted: [],
            picks: [], own: "", baseline: findings }] }
        compare(page.baselineFolder, findings)
        verify(page.saveReportTo(txt, 1))
        const named = Harness.readScratchFile(txt)
        const baseline = JSON.parse(named).baseline
        verify(baseline.read, named)
        compare(baseline.started, "2026-11-03T16:00:00Z")
        verify(named.indexOf("findings") < 0 && named.indexOf("Daily") < 0, "never its folder")

        const folder = txt.toString().replace(/\/report\.txt$/, "")
        verify(!page.saveReportTo(folder, 0))
        compare(note.text, "Report not saved: Couldn't write the file")
        compare(note.color, Theme.danger)
        compare(logged("Health report not saved: ").length, 1)

        find(page, "clearCodes").clicked()
        verify(!button.enabled, "not while the clear's question is open")
    }

    function test_readAgainReadsOnceMore() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        connectAndRead(page, "mock://demo")
        const button = find(page, "readAgain")
        tryVerify(() => button.enabled, 2000, "Read again once the read has settled")
        tryVerify(() => diagnosticsLines() === 1, 2000, "the first read is logged")
        button.clicked()
        tryVerify(() => diagnosticsLines() === 2, 2000, "Read again logs a second read")
    }

    // Clear codes... opens the confirmation in place and locks both buttons;
    // Cancel closes it and nothing is saved or sent
    function test_clearAsksFirstAndCancelSendsNothing() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        connectAndRead(page, "mock://demo")
        const clear = find(page, "clearCodes")
        tryVerify(() => clear.enabled, 2000, "Clear codes… once the read has settled")
        const panel = find(page, "clearConfirmPanel")
        verify(!panel.visible)
        clear.clicked()
        verify(panel.visible, "the confirmation opens")
        verify(!clear.enabled && !find(page, "readAgain").enabled, "both wait for it")
        compare(Bridge.clearTargets, ["0x7E8"], "the mock's one ECU")
        compare(find(page, "clearConfirmTitle").text,
                "Clear the trouble codes of ECU 0x7E8?",
                "the ECUs the bridge clears")
        const words = find(page, "clearConfirmText").text
        for (const part of ["stored and pending codes", "freeze frame",
                            "check-engine light off", "back to incomplete",
                            "Permanent codes stay", "emissions inspection",
                            "the engine off and the ignition on", "refuse it while the engine runs",
                            "asks once more before clearing a moving vehicle",
                            "saved to the recordings folder first"])
            verify(words.indexOf(part) >= 0, "the confirmation says: " + part)
        verify(words.indexOf("No codes are stored") < 0, "the mock has codes")
        find(page, "clearCancel").clicked()
        verify(!panel.visible)
        verify(clear.enabled)
        wait(300)
        compare(logged("Diagnostics saved").length, 0, "nothing saved")
        compare(logged(" clear: ").length, 0, "nothing sent")
        compare(find(find(page, "ecu_0x7E8"), "codes_stored").text, "P0301  P0420  U0100")
    }

    // The mock's engine is stopped for its first 15 s: Clear saves the
    // report once, clears, and the card shows the read after it
    function test_clearAtTheMocksStoppedEngineEmptiesTheCodes() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        connectAndRead(page, "mock://demo")
        const clear = find(page, "clearCodes")
        tryVerify(() => clear.enabled, 2000)
        clear.clicked()
        find(page, "clearConfirm").clicked()
        verify(!find(page, "clearConfirmPanel").visible, "the confirmation closes")
        compare(logged("Diagnostics saved before the clear: ").length, 1, "saved once")
        const card = () => find(page, "ecu_0x7E8")
        tryVerify(() => find(card(), "clearState").text.indexOf("Cleared") === 0, 3000,
                  "the clear's outcome on the card")
        compare(logged("ECU 0x7E8 clear: "), ["ECU 0x7E8 clear: cleared (0 rpm, 0 km/h)"], "sent once")
        compare(find(card(), "codes_stored").text, "None")
        compare(find(card(), "codes_stored").font.family, page.font.family,
                "the page's own face, not an empty family's bitmap one")
        compare(find(card(), "codes_pending").text, "None")
        compare(find(card(), "codes_permanent").text, "P0420", "permanent stays")
        compare(find(card(), "milLabel").text, "Check-engine light off")
        compare(find(card(), "freezeLabel").text, "None stored")
        const status = find(page, "diagnosticsStatus").text
        verify(status.indexOf("The report was saved before the clear: ") === 0, status)
        verify(status.endsWith(".jsonl"), status)
        tryVerify(() => clear.enabled, 2000, "a clear can run again")

        // Nothing left to erase: a clear can still go out, and says what
        // it would do
        tryVerify(() => Bridge.clearFindsNothing, 2000)
        clear.clicked()
        const words = find(page, "clearConfirmText").text
        verify(words.indexOf("No codes are stored and the check-engine light is off: a clear now only sets the readiness monitors back to incomplete") === 0,
               words)
        verify(find(page, "clearConfirm").enabled, "and can still be sent")
        find(page, "clearCancel").clicked()
    }

    // The fake J2534 DLL's engine turns (2000 rpm) and refuses to clear
    // running (ECUIO_FAKE_CLEAR_NRC 0x22): the clear goes out on the
    // confirmation's word, and the card says why nothing was erased
    function test_clearTheFakesRunningEngineRefusesSaysWhy() {
        if (Harness.fakeDllPath === "")
            skip("needs the fake J2534 DLL (Windows)")
        Harness.armFakeKnob("ECUIO_FAKE_CLEAR_NRC", "0x22")
        const page = createTemporaryObject(pageComponent, testCase.parent)
        connectAndRead(page, "j2534://" + Harness.fakeDllPath + "?probe=0&identify=0")
        const clear = find(page, "clearCodes")
        tryVerify(() => clear.enabled, 5000)
        clear.clicked()
        find(page, "clearConfirm").clicked()
        const card = () => find(page, "ecu_0x7E8")
        tryVerify(() => find(card(), "clearState").text !== "", 5000)
        compare(find(card(), "clearState").text,
                "This ECU won't clear with the engine running (7F 04 22): stop and turn it off, then try again. Nothing was erased")
        compare(find(card(), "codes_stored").text, "P0301  P0420  U0100")
    }

    // Moving (ECUIO_FAKE_SPEED_KMH 48): the clear stops at the speed and
    // the page asks once more, naming it in the unit system; Cancel sends
    // nothing more, and asked again, Clear while moving clears
    function test_clearOfAMovingVehicleAsksOnceMore() {
        if (Harness.fakeDllPath === "")
            skip("needs the fake J2534 DLL (Windows)")
        Harness.armFakeKnob("ECUIO_FAKE_SPEED_KMH", "48")
        Bridge.unitSystem = 0 /* metric; cleanup() restores it */
        const page = createTemporaryObject(pageComponent, testCase.parent)
        connectAndRead(page, "j2534://" + Harness.fakeDllPath + "?probe=0&identify=0")
        const panel = find(page, "clearMovingPanel")
        const card = () => find(page, "ecu_0x7E8")
        for (const word of [false, true]) {
            const clear = find(page, "clearCodes")
            tryVerify(() => clear.enabled, 5000, "a clear can run")
            clear.clicked()
            find(page, "clearConfirm").clicked()
            tryVerify(() => panel.visible, 5000, "asked once more")
            compare(find(page, "clearMovingTitle").text,
                    "The vehicle reads 48 km/h. Clear ECU 0x7E8 anyway?")
            verify(!clear.enabled, "no second clear while it asks")
            compare(find(card(), "clearState").text,
                    "Not sent: the vehicle was moving (48 km/h)")
            if (!word) {
                find(page, "clearMovingCancel").clicked()
                verify(!panel.visible)
                compare(find(card(), "codes_stored").text, "P0301  P0420  U0100")
                continue
            }
            find(page, "clearMovingConfirm").clicked()
            verify(!panel.visible)
            // A 04 reply past the engine's 100 ms wait (a loaded runner) ends
            // unanswered; the codes gone show it went out all the same
            const state = () => find(card(), "clearState").text
            tryVerify(() => state() !== "" && state().indexOf("Not sent: the vehicle") !== 0,
                      5000, "the clear ends")
            verify(/^(Cleared|No answer to the clear)/.test(state()), state())
            tryVerify(() => find(card(), "codes_stored").text === "None", 5000)
        }
    }

    // Items whose right edge lies past page's (a Label by what it paints)
    function pastTheEdge(item, page, out) {
        for (let i = 0; i < item.children.length; ++i) {
            const child = item.children[i]
            if (!child.visible || child.width <= 0)
                continue
            const painted = child.elide !== undefined && !child.clip
                            ? Math.max(child.width, child.contentWidth) : child.width
            const right = child.mapToItem(page, painted, 0).x
            if (right > page.width + 0.5)
                out.push((child.objectName || child.text || String(child))
                         + " at " + Math.round(right))
            pastTheEdge(child, page, out)
        }
        return out
    }

    // The narrowest phone, 320 px: the title's two actions and the
    // confirmation's wrap inside the page, which scrolls only up and down
    function test_theClearFitsAPhonesWidth() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        page.width = 320
        connectAndRead(page, "mock://demo")
        const clear = find(page, "clearCodes")
        tryVerify(() => clear.enabled, 2000)
        clear.clicked()
        waitForRendering(page)
        const out = pastTheEdge(page, page, [])
        compare(out.length, 0, "past 320 px: " + out.join(", "))
        find(page, "clearCancel").clicked()
    }

    // A short page, 320 x 400 (a phone on its side, or its text set
    // large): the confirmation scrolls with the page, so Clear and Cancel
    // can be reached however tall its text runs
    function test_theClearsButtonsCanBeReachedOnAShortPage() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        page.width = 320
        page.height = 400
        connectAndRead(page, "mock://demo")
        const clear = find(page, "clearCodes")
        tryVerify(() => clear.enabled, 2000)
        clear.clicked()
        waitForRendering(page)
        const flick = find(page, "diagnosticsFlick")
        for (const name of ["clearConfirm", "clearCancel"]) {
            const button = find(page, name)
            const y = button.mapToItem(flick.contentItem, 0, 0).y
            flick.contentY = Math.max(0, Math.min(y, flick.contentHeight - flick.height))
            waitForRendering(page)
            const top = button.mapToItem(page, 0, 0).y
            verify(top >= 0 && top + button.height <= page.height + 0.5,
                   name + " from " + Math.round(top) + " to "
                   + Math.round(top + button.height) + " of " + page.height)
        }
        find(page, "clearCancel").clicked()
    }

    function test_diagnoseOffSaysTheEcuIsNotRead() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        const card = connectAndRead(page, "mock://demo?diagnose=0")
        verify(find(card, "ecuState").text.indexOf("Not read") === 0)
        verify(!find(card, "milLabel").visible, "no report to show")
        verify(find(page, "readAgain").enabled, "the enhanced read is asked by the caller")
        verify(!find(page, "clearCodes").enabled, "nothing to clear")
    }

    function test_lastReadKeptAfterADisconnect() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        connectAndRead(page, "mock://demo")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
        compare(find(page, "diagnosticsStatus").text, "Disconnected: the last read is shown")
        compare(find(find(page, "ecu_0x7E8"), "codes_stored").text, "P0301  P0420  U0100")
        verify(!find(page, "readAgain").visible)
        verify(!find(page, "clearCodes").visible)
    }

    // The header's three actions: one row on a wide page, Clear codes at
    // the right; on a phone two rows chosen on purpose, Read again and
    // Clear codes above, Save report across the row below
    function test_theHeadersActionsTakeTwoRowsOnAPhone() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        page.width = 900
        connectAndRead(page, "mock://demo")
        const read = find(page, "readAgain"), clear = find(page, "clearCodes")
        const save = find(page, "saveReport")
        // One row when their heights overlap by more than half of either:
        // buttons of other heights centered in a row have other tops
        const y = b => b.mapToItem(page, 0, 0).y
        const sameRow = (a, b) => Math.min(y(a) + a.height, y(b) + b.height) - Math.max(y(a), y(b))
                                  > Math.min(a.height, b.height) / 2
        const right = b => b.mapToItem(page, b.width, 0).x
        waitForRendering(page)
        verify(sameRow(read, clear) && sameRow(clear, save), "one row wide")
        verify(right(clear) > right(read) && right(read) > right(save), "Save, Read again, Clear codes")
        tryVerify(() => right(clear) >= page.width - Theme.pageMargin - 0.5, 2000,
                  "at the right edge wide: " + right(clear) + " of " + page.width)
        page.width = 384
        waitForRendering(page)
        tryVerify(() => !sameRow(save, read) && y(save) > y(read), 2000, "Save report below")
        verify(sameRow(read, clear), "Read again and Clear codes share a row")
        verify(right(clear) > right(read), "Clear codes at the right")
        verify(right(clear) >= page.width - Theme.pageMargin - 0.5, "at the right edge: " + right(clear))
        fuzzyCompare(save.width, page.width - 2 * Theme.pageMargin, 0.5, "Save report takes the row")
        for (const b of [read, clear, save])
            verify(b.width >= b.implicitWidth - 0.5, b.text + " keeps its words: " + b.width + " of "
                   + b.implicitWidth)
        compare(pastTheEdge(page, page, []).length, 0, "inside the page")
    }

    function stubEcu(readiness, outcome, notOpened) {
        return { asked: true, complete: true, clearing: false, readiness: readiness, notOpened: notOpened,
                 lists: [{ outcome: outcome }, { outcome: outcome }, { outcome: outcome }] }
    }

    function test_aClosedModuleReadsNotRead() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        compare(page.ecuState(stubEcu("unasked", "unasked", false)), "Not read")
        compare(page.ecuState(stubEcu("answered", "answered", false)), "Read")
        const half = stubEcu("unasked", "unasked", false)
        half.lists[0].outcome = "answered"
        compare(page.ecuState(half), "Read", "a list read is a read")
    }

    function test_aModuleNotReadNeverSaysReading() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        const closed = stubEcu("unasked", "unasked", true)
        compare(page.milText(closed), "Readiness: not asked")
        closed.complete = false
        compare(page.milText(closed), "Reading…")
    }

    function test_noRoomAndNoResponseAreTheirOwnWords() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        compare(page.ecuState(stubEcu("unasked", "unasked", true)), "Not read: no room")
        compare(page.ecuState(stubEcu("unanswered", "unanswered", false)), "No response")
        const some = stubEcu("unanswered", "unanswered", false)
        some.lists[1].outcome = "answered"
        compare(page.ecuState(some), "Read")
    }

    Component {
        id: sectionComponent
        EnhancedCodesSection {}
    }

    function readEnhanced(page, uri) {
        connectAndRead(page, uri ?? "mock://demo")
        const button = find(page, "readAgain")
        tryVerify(() => button.enabled, 2000)
        button.clicked()
        tryVerify(() => Bridge.diagnostics[0].enhanced.codes.length > 0, 4000, "the enhanced codes arrive")
        return page
    }

    function stubEnhanced(over) {
        const e = {asked: true, reading: false, complete: true, outcome: "answered",
                   nrc: "", extendedOnly: false, sessionWay: "", codes: [],
                   titles: [], state: [], cls: [], lamp: [], emissions: [], more: 0}
        return Object.assign(e, over)
    }

    function test_enhanced_codes_section() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        readEnhanced(page)
        compare(find(page, "enhancedHeading").text, "Enhanced codes")
        verify(find(page, "enhancedCode_P0128-00") !== null)
        verify(find(page, "enhancedCode_U1123-45") !== null)
        verify(find(page, "enhancedCode_B1A01-1C") !== null)
    }

    function test_enhanced_codes_two_part_status() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        readEnhanced(page)
        compare(find(find(page, "enhancedCode_P0128-00"), "enhancedStatus").text, "Not now, history")
        compare(find(find(page, "enhancedCode_U1123-45"), "enhancedStatus").text, "Not now, pending")
        compare(find(find(page, "enhancedCode_B1A01-1C"), "enhancedStatus").text, "Active, stored")
        compare(find(find(page, "enhancedCode_B1A01-1C"), "enhancedNotes").text, "warning lamp requested")
    }

    function test_enhanced_codes_emissions_mark() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        readEnhanced(page)
        compare(find(find(page, "enhancedCode_P0301-00"), "enhancedNotes").text,
                "also an emissions code (stored)")
        verify(!find(find(page, "enhancedCode_P0128-00"), "enhancedNotes").visible)
    }

    function test_enhanced_stored_code_matches_the_standard_section() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        readEnhanced(page)
        verify(find(page, "codes_stored").text.indexOf("P0301") >= 0)
        compare(find(find(page, "enhancedCode_P0301-00"), "enhancedStatus").text, "Not now, stored")
    }

    function test_enhanced_status_words_are_stored_pending_history() {
        const e = stubEnhanced({codes: ["A", "B", "C", "D"], titles: ["", "", "", ""],
                                state: ["Not now", "Not now", "Not now", "Active"],
                                cls: ["Stored", "Pending", "History", ""],
                                lamp: [false, false, false, false],
                                emissions: [[], [], [], []]})
        const s = createTemporaryObject(sectionComponent, testCase.parent,
                                        {ecu: {enhanced: e}, plainFamily: "x"})
        compare(s.statusText(0), "Not now, stored")
        compare(s.statusText(1), "Not now, pending")
        compare(s.statusText(2), "Not now, history")
        compare(s.statusText(3), "Active")
    }

    function test_enhanced_codes_no_response() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        const outcomes = {no_response: "No response", not_read: "Not read",
                          not_opened: "Not read: no room", refused: "Refused (7F 19 11)"}
        for (const k in outcomes) {
            const s = createTemporaryObject(sectionComponent, testCase.parent,
                {ecu: {enhanced: stubEnhanced({outcome: k, nrc: "7F 19 11"})},
                 plainFamily: page.font.family})
            compare(find(s, "enhancedOutcome").text, outcomes[k])
        }
        const ext = createTemporaryObject(sectionComponent, testCase.parent,
            {ecu: {enhanced: stubEnhanced({outcome: "refused", nrc: "7F 19 7F", extendedOnly: true})},
             plainFamily: "x"})
        compare(find(ext, "enhancedOutcome").text,
                "Refused (7F 19 7F): the module reads its codes only in its extended session")
        const hint = createTemporaryObject(sectionComponent, testCase.parent,
            {ecu: {enhanced: stubEnhanced({outcome: "refused", nrc: "7F 19 7F", extendedOnly: true,
                                           sessionWay: "uri"})}, plainFamily: "x"})
        verify(find(hint, "enhancedOutcome").text.endsWith("connect with ?session=03"))
        const declared = createTemporaryObject(sectionComponent, testCase.parent,
            {ecu: {enhanced: stubEnhanced({outcome: "refused", nrc: "7F 19 7F", extendedOnly: true,
                                           sessionWay: "consent"})}, plainFamily: "x"})
        verify(find(declared, "enhancedOutcome").text.endsWith(
                   "allow the plugin that declares it in Settings, Plugins, then connect again"))
        const unread = createTemporaryObject(sectionComponent, testCase.parent,
            {ecu: {enhanced: stubEnhanced({outcome: "refused", nrc: "7F 19 7F", extendedOnly: true,
                                           sessionWay: "read"})}, plainFamily: "x"})
        verify(find(unread, "enhancedOutcome").text.endsWith("read one of its signals to open its session"))
        const none = createTemporaryObject(sectionComponent, testCase.parent,
            {ecu: {enhanced: stubEnhanced({})}, plainFamily: page.font.family})
        compare(find(none, "enhancedOutcome").text, "None")
        compare(find(none, "enhancedOutcome").font.family, page.font.family)
    }

    SignalSpy {
        id: clearWantedSpy
        signalName: "clearWanted"
    }

    function test_enhanced_clear_button_states() {
        const rows = [
            {asked: false, canClear: true, visible: false, enabled: true},
            {asked: true, canClear: false, visible: true, enabled: false},
            {asked: true, canClear: true, visible: true, enabled: true},
        ]
        for (const row of rows) {
            const s = createTemporaryObject(sectionComponent, testCase.parent,
                {ecu: {ecu: "0x7E8", enhanced: stubEnhanced({asked: row.asked})},
                 plainFamily: "x", showClear: true, canClear: row.canClear})
            const button = find(s, "enhancedClearCodes")
            compare(button.visible, row.visible, JSON.stringify(row))
            compare(button.enabled, row.enabled, JSON.stringify(row))
            clearWantedSpy.target = s
            clearWantedSpy.clear()
            button.clicked()
            compare(clearWantedSpy.count, 1)
        }
        const page = createTemporaryObject(pageComponent, testCase.parent)
        const words = [
            [{clear: "refused", clearNrc: "7F 14 22", clearRunning: false},
             "The ECU refused the clear (7F 14 22): nothing was erased"],
            [{clear: "refused", clearNrc: "7F 14 22", clearRunning: true},
             "This ECU won't clear with the engine running (7F 14 22): stop and turn it off, then try again. Nothing was erased"],
            [{clear: "notRead", clearNrc: ""}, "Not sent: its codes weren't read. Read, then clear again"],
        ]
        for (const [entry, text] of words) {
            const s = createTemporaryObject(sectionComponent, testCase.parent,
                {ecu: {ecu: "0x7E8", enhanced: stubEnhanced(entry)}, plainFamily: "x",
                 clearText: page.clearText(entry)})
            compare(find(s, "enhancedClear").text, text)
        }
    }

    function test_enhanced_clear_asks_first_and_shows_its_answer() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        const button = () => find(find(page, "ecu_0x7E8"), "enhancedClearCodes")
        compare(Bridge.connectSession("mock://demo"), "")
        tryVerify(() => Bridge.diagnostics.length === 1, 2000)
        verify(!button().enabled, "off until the module's codes are read")
        find(page, "readAgain").clicked()
        tryVerify(() => button().enabled, 4000, "on once its list is answered")
        logSpy.clear()
        button().clicked()
        const panel = find(page, "clearConfirmPanel")
        verify(panel.visible)
        compare(find(page, "clearConfirmTitle").text,
                "Clear the module's own trouble codes of ECU 0x7E8?")
        const words = find(page, "clearConfirmText").text
        for (const part of ["(UDS 14)", "The read after shows what remains",
                            "the engine off and the ignition on",
                            "asks once more before clearing a moving vehicle",
                            "saved to the recordings folder first"])
            verify(words.indexOf(part) >= 0, "the confirmation says: " + part)
        verify(!button().enabled && !find(page, "clearCodes").enabled &&
               !find(page, "readAgain").enabled, "all wait for it")
        find(page, "clearCancel").clicked()
        verify(!panel.visible)
        compare(logged("Diagnostics saved").length, 0, "Cancel saves nothing")
        verify(button().enabled)
        button().clicked()
        find(page, "clearConfirm").clicked()
        verify(!panel.visible)
        compare(logged("Diagnostics saved before the clear: ").length, 1, "saved once")
        const card = () => find(page, "ecu_0x7E8")
        tryVerify(() => find(card(), "enhancedClear").text.indexOf("Cleared. ") === 0, 6000,
                  "the answer on the card")
        compare(logged("ECU 0x7E8 clear (UDS 14): "), ["ECU 0x7E8 clear (UDS 14): cleared (0 rpm, 0 km/h)"])
        tryCompare(find(card(), "enhancedOutcome"), "text", "None", 6000)
        verify(find(page, "diagnosticsStatus").text.indexOf("The report was saved before the clear: ") === 0)
    }

    function test_enhanced_clear_of_a_moving_vehicle_asks_once_more() {
        if (Harness.fakeDllPath === "")
            skip("needs the fake J2534 DLL (Windows)")
        Harness.armFakeKnob("ECUIO_FAKE_SPEED_KMH", "48")
        const page = createTemporaryObject(pageComponent, testCase.parent)
        readEnhanced(page, "j2534://" + Harness.fakeDllPath + "?probe=0&identify=0")
        const card = () => find(page, "ecu_0x7E8")
        const button = () => find(card(), "enhancedClearCodes")
        tryVerify(() => button().enabled, 5000)
        button().clicked()
        find(page, "clearConfirm").clicked()
        const panel = find(page, "clearMovingPanel")
        tryVerify(() => panel.visible, 5000, "asked once more")
        compare(find(page, "clearMovingTitle").text,
                "The vehicle reads 48 km/h. Clear ECU 0x7E8 anyway?")
        compare(find(card(), "enhancedClear").text, "Not sent: the vehicle was moving (48 km/h)")
        verify(!button().enabled && !find(page, "clearCodes").enabled)
        logSpy.clear()
        find(page, "clearMovingConfirm").clicked()
        verify(!panel.visible)
        tryVerify(() => logged("ECU 0x7E8 clear (UDS 14): ").length === 1, 5000, "the 14 ends")
        verify(logged("ECU 0x7E8 clear (UDS 14): ")[0].indexOf("moving") < 0,
               logged("ECU 0x7E8 clear (UDS 14): ")[0])
    }
}
