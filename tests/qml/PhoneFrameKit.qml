
import QtCore
import QtQuick
import QtTest
import App
import AppTest

PhoneKit {
    id: testCase
    name: "PhoneFrame"

    function test_zoomRootReachesOverTheBars_data() {
        return [{ tag: "67 %", zoom: 0.67 }]
    }

    function test_zoomRootReachesOverTheBars(data) {
        const main = loadMain()
        Theme.zoom = data.zoom
        main.testMobile = true
        main.testWindowSafe = { left: 20, top: 24, right: 10, bottom: 48 }
        main.width = 384
        main.height = 832
        verify(waitForPolish(main), "laid out")
        const root = find(main.contentItem, "zoomRoot")
        compare(root.y, -24, "starts over the top bar")
        fuzzyCompare(root.height * Theme.zoom, main.contentItem.height + 24 + 48, 0.01,
                     "ends under the bottom bar")
        compare(root.x, 0, "no side inset of its own")
        fuzzyCompare(root.width * Theme.zoom, main.contentItem.width, 0.01, "nor a side margin's width")
    }

    function test_thePhoneFormsEdgeIs600Dp_data() {
        return [{ tag: "599", h: 599, zoom: 1.0, tabs: true },
                { tag: "600", h: 600, zoom: 1.0, tabs: false },
                { tag: "a phone at 67 %", h: 384, zoom: 0.67, tabs: true }]
    }

    function test_thePhoneFormsEdgeIs600Dp(data) {
        const main = loadMain()
        Theme.zoom = data.zoom
        main.testMobile = true
        main.width = 832
        main.height = data.h
        verify(waitForPolish(main), "laid out")
        tryCompare(find(main.contentItem, "tabBar"), "visible", data.tabs)
    }

    function test_theHeightPicksTheMenusForm_data() {
        return [{ tag: "a desktop", w: 1280, h: 800, mobile: false, form: "rail" },
                { tag: "a phone upright", w: 384, h: 832, mobile: true, form: "bar" },
                { tag: "a phone on its side", w: 832, h: 384, mobile: true, form: "drawer" },
                { tag: "a short window", w: 1280, h: 400, mobile: false, form: "drawer" }]
    }

    function test_theHeightPicksTheMenusForm(data) {
        const main = loadMain()
        Theme.zoom = 1.0
        main.testMobile = data.mobile
        main.width = data.w
        main.height = data.h
        verify(waitForPolish(main), "laid out")
        tryCompare(main, "navForm", data.form)
        compare(find(main.contentItem, "navRail").visible, data.form === "rail", "the rail")
        compare(find(main.contentItem, "tabBar").visible, data.form === "bar", "the tab bar")
        compare(find(main.contentItem, "menuButton").visible, data.form === "drawer", "the menu button")
        const targets = ["menuButton", "rail_home", "railToggle", "tab_1"]
                        .map(n => find(main.contentItem, n)).filter(b => b.visible)
        verify(targets.length > 0, "a way in")
        if (!data.mobile)
            return
        for (const b of targets)
            verify(b.height >= 48 && b.width >= 48, b.objectName + " is a touch target")
    }

    function test_theDrawerOpensOnThePageShownAndClosesOnAPickOrBack() {
        const main = loadMain()
        Theme.zoom = 1.0
        main.testMobile = true
        main.width = 832
        main.height = 384
        verify(waitForPolish(main), "laid out")
        main.gotoPage(main.livePage)
        const drawer = find(main.contentItem, "navDrawer")
        mouseClick(find(main.contentItem, "menuButton"))
        tryVerify(() => drawer.visible, 2000, "the button opens it")
        verify(find(drawer, "drawer_live").focus, "the page shown takes the focus")
        mouseClick(find(drawer, "drawer_diagnostics"))
        compare(main.currentPage, main.diagnosticsPage)
        verify(!drawer.visible, "a pick closes it")
        main.menuOpen = true
        compare(Harness.pressBack(main), true, "Back is taken")
        verify(!drawer.visible, "Back closes it")
        compare(main.currentPage, main.diagnosticsPage, "and the page stays")
        verify(find(drawer, "drawer_home").height >= 48, "a touch target")
        main.menuOpen = true
        main.reviewScreen = { id: "demo.plugin", name: "Demo", version: "1.0", title: "Allow Demo?",
                              allow: "Allow", lines: [], changed: {}, terms: "",
                              publisher: { name: "Demo", contact: "", license: "MIT" },
                              fingerprint: "00", fingerprintShort: "0000", review: true }
        compare(Harness.pressBack(main), true, "Back is taken")
        verify(!main.consentOpen, "the consent above the drawer closes first")
        verify(drawer.visible, "the drawer under it stays")
        compare(Harness.pressBack(main), true)
        verify(!drawer.visible, "then the drawer")
    }

    function test_theRailsToggleWidensIt() {
        const main = mainAt(1280, 800)
        verify(waitForPolish(main), "laid out")
        const rail = find(main.contentItem, "navRail")
        compare(rail.width, 56)
        mouseClick(find(rail, "railToggle"))
        tryCompare(rail, "width", 184)
        mouseClick(find(rail, "railToggle"))
        tryCompare(rail, "width", 56)
    }

    function test_liveMaximizesItsChartByShape() {
        const main = loadMain()
        const live = openLive(main)
        const list = find(live, "signalList")
        main.width = 832
        main.height = 384
        tryVerify(() => Theme.shortLayout, 2000, "on its side")
        verify(live.chartMaximized, "on its side the chart has the page")
        verify(!list.visible, "the list gives way")
        verify(find(live, "chartWindowRow").visible, "the window row stays")
        find(live, "maximizeChart").clicked()
        verify(!live.chartMaximized && list.visible, "the list is back")

        main.width = 384
        main.height = 832
        tryVerify(() => !Theme.shortLayout, 2000, "upright")
        verify(!live.chartMaximized, "upright it starts with the list")
        find(live, "maximizeChart").clicked()
        verify(live.chartMaximized, "maximized upright on request")
        main.width = 832
        main.height = 384
        tryVerify(() => Theme.shortLayout, 2000, "on its side again")
        verify(!live.chartMaximized, "on its side, the choice made on its side holds")
        main.width = 384
        main.height = 832
        tryVerify(() => !Theme.shortLayout, 2000, "upright again")
        verify(live.chartMaximized, "and upright, the one made upright")
        find(live, "maximizeChart").clicked()
    }

    readonly property int kStampBase: 100000000

    function test_aDoubleTapOnLivesChartAllowsAThumbsDrift_data() {
        return [{ tag: "taps 30 px apart", gap: 30, late: false, mouse: false, toggles: true },
                { tag: "taps 100 px apart", gap: 100, late: false, mouse: false, toggles: false },
                { tag: "taps past the interval", gap: 0, late: true, mouse: false, toggles: false }]
    }
    function test_aDoubleTapOnLivesChartAllowsAThumbsDrift(data) {
        const main = mainAt(384, 832)
        const live = openLive(main)
        const frame = find(live, "chartFrame")
        tryVerify(() => frame.width > 300 && frame.height > 150, 3000, "the chart at its size")
        verify(waitForPolish(main), "laid out")
        const before = live.chartMaximized
        const x = frame.width / 2 - data.gap / 2
        const y = frame.height / 2
        const later = data.late ? Qt.styleHints.mouseDoubleClickInterval + 150 : 100
        Harness.clickStamped(frame, x, y, kStampBase, !data.mouse)
        Harness.clickStamped(frame, x + data.gap, y, kStampBase + later, !data.mouse)
        compare(live.chartMaximized, data.toggles ? !before : before)
    }

    function openSizedFindings() {
        const opened = openFindings(384, "raw")
        tryVerify(() => opened.chart.width > 300, 3000, "the chart is sized")
        return opened
    }

    function thumbsDouble(item) {
        Harness.clickStamped(item, item.width / 2 - 15, item.height / 2, kStampBase, true)
        Harness.clickStamped(item, item.width / 2 + 15, item.height / 2, kStampBase + 100, true)
    }

    function test_theViewersChartAndBothSplittersAllowAThumbsDrift() {
        const { main, page, chart } = openSizedFindings()
        const keptHeight = page.chartHeight
        page.chartHeight = 300
        const chartSplitter = find(page, "chartSplitter")
        tryVerify(() => chartSplitter.visible, 2000, "the viewer's splitter shows")
        verify(waitForPolish(main), "laid out")
        thumbsDouble(chartSplitter)
        compare(page.chartHeight, -1, "the viewer's splitter: taps 30 px apart give the page its own height")
        page.chartHeight = keptHeight
        verify(waitForPolish(main), "laid out")

        const before = page.chartMaximized
        thumbsDouble(chart)
        compare(page.chartMaximized, !before, "the viewer's chart: taps 30 px apart")

        const live = openLive(main)
        const list = find(live, "signalList")
        tryVerify(() => list.count > 3, 5000, "rows")
        const splitter = find(live, "listSplitter")
        tryVerify(() => splitter.visible, 2000, "the splitter shows")
        const kept = live.listShare
        live.listShare = 0.1
        verify(waitForPolish(main), "laid out")
        thumbsDouble(splitter)
        compare(live.listShare, -1, "Live's splitter: taps 30 px apart size the list to its rows")
        live.listShare = kept
    }

    function test_thePhonesEditControlsAreTouchTargets() {
        const main = mainAt(384, 832)
        const dash = find(main.contentItem, "dashboardPage")
        main.gotoPage(stackIndex(dash))
        dash.form = "phone"
        compare(Harness.connectNow("mock://demo"), "", "mock://demo connects")
        tryVerify(() => dash.compact && Theme.dense, 3000, "the phone's density")
        verify(waitForPolish(main), "laid out")
        for (const n of ["resetPeaks", "dashEdit"])
            verify(find(dash, n).height >= Theme.touchTarget - 0.5,
                   n + " is " + find(dash, n).height + " px tall")
        dash.startEditing()
        const bar = find(dash, "dashEditBar")
        compare(Array.from(bar.children).filter(c => c.visible && c.objectName !== "").length, 5,
                "five on the bar")
        const tall = names => {
            waitForRendering(main.contentItem)
            for (const n of names) {
                const item = find(dash, n)
                verify(item.visible, n + " shows")
                verify(item.height >= Theme.touchTarget - 0.5,
                       n + " is " + item.height + " px tall")
            }
        }
        tall(["dashUndo", "dashRedo", "dashAdd", "dashMore", "dashDone", "dashAddCell_0"])
        find(dash, "dashMore").clicked()
        tall(["moreRename", "moreAddPage", "moreRemovePage", "moreExport", "moreLoad", "moreReset"])
        dash.editsPart.addPage()
        tall(["moreLeft", "moreRight"])
        dash.editsPart.removePage()
        dash.confirmReset = true
        tall(["resetConfirm", "resetKeep"])
        dash.confirmReset = false
        dash.confirmRemovePage = true
        tall(["removePageConfirm", "removePageKeep"])
        dash.confirmRemovePage = false
        dash.moreShown = false
        dash.select(1)
        tall(["cellRemove", "panelClose", "panelLabel", "panelSignal", "panelFrom", "panelTo",
              "panelDecimals", "panelW", "panelH", "panelPeak", "panelEarlier", "panelLater",
              "panelStart", "panelEnd", "panelCopy", "panelPaste", "panelRemove"])
        dash.copySelected()
        tall(["dashAddCell_0", "dashPasteCell_0"])
        dash.addFlowPart.startAdd()
        tall(["addClose", "addKind_analog", "addKind_digital"])
        dash.addFlowPart.pickKind("analog")
        tall(["signalBack", "pickSignal_" + Bridge.gaugeSignals["rpm"][0]])
        dash.stopEditing()
    }

    function test_theDashboardsPickerFollowsSettingsOffline() {
        const main = loadMain()
        const dash = find(main.contentItem, "dashboardPage")
        const settings = find(main.contentItem, "settingsPage")
        settings.connectPart.uriField.text = ""
        settings.uriPart.chooseProfile("obd2")
        dash.startEditing()
        dash.addFlowPart.pickKind("ring")
        verify(dash.addFlowPart.profileRows.some(r => r.ref === Bridge.gaugeSignals["speed"][1]),
               "obd2's speed, with no URI typed")
        settings.connectPart.uriField.text = "mock://demo"
        tryVerify(() => dash.addFlowPart.profileRows.some(r => r.ref === Bridge.gaugeSignals["speed"][0]),
                  3000, "the list follows the field")
        dash.stopEditing()
    }

    function test_livesPinchAndWheelStepItsWindow() {
        const main = mainAt(384, 832)
        const live = openLive(main)
        const kept = live.chartWindowS
        const frame = find(live, "chartFrame")
        tryVerify(() => frame.width > 300 && frame.height > 150, 3000, "the chart at its size")
        waitForRendering(main.contentItem)

        live.stepWindow(-1); live.stepWindow(-1); live.stepWindow(-1)
        compare(live.chartWindowS, 10, "the shortest, and no further")
        live.stepWindow(1)
        compare(live.chartWindowS, 30)
        live.stepWindow(1); live.stepWindow(1); live.stepWindow(1)
        compare(live.chartWindowS, 120, "the longest, and no further")

        mouseWheel(frame, frame.width / 2, frame.height / 2, 0, 120)
        compare(live.chartWindowS, 60, "the wheel up: less time")
        mouseWheel(frame, frame.width / 2, frame.height / 2, 0, -120)
        compare(live.chartWindowS, 120, "the wheel down: more")
        for (let i = 0; i < 3; ++i)
            mouseWheel(frame, frame.width / 2, frame.height / 2, 0, 30)
        compare(live.chartWindowS, 120, "three quarters of a notch: no step yet")
        mouseWheel(frame, frame.width / 2, frame.height / 2, 0, 30)
        compare(live.chartWindowS, 60, "four quarters: one step")
        mouseWheel(frame, frame.width / 2, frame.height / 2, 120, 0)
        compare(live.chartWindowS, 60, "a sideways scroll leaves the window")
        mouseWheel(frame, frame.width / 2, frame.height / 2, 0, -120)
        compare(live.chartWindowS, 120)

        const cx = frame.width / 2
        const cy = frame.height / 2
        const pinch = (from, to) => {
            const seq = touchEvent(frame)
            seq.press(0, frame, cx - from, cy).press(1, frame, cx + from, cy).commit()
            const step = from < to ? 4 : -4
            for (let d = from + step; from < to ? d <= to : d >= to; d += step)
                seq.move(0, frame, cx - d, cy).move(1, frame, cx + d, cy).commit()
            seq.release(0, frame, cx - to, cy).release(1, frame, cx + to, cy).commit()
        }
        pinch(20, 80)
        verify(live.chartWindowS < 120, "spreading shows less time: " + live.chartWindowS + " s")
        const spread = live.chartWindowS
        pinch(80, 20)
        verify(live.chartWindowS > spread, "closing shows more: " + live.chartWindowS + " s")

        live.stepWindow(1)
        while (live.chartWindowS !== kept && live.chartWindowS !== 120)
            live.stepWindow(1)
    }

    function test_theHeadersMarkMarksTheRecording() {
        const main = mainAt(384, 800)
        main.font.pixelSize = 16
        const button = find(main.contentItem, "markButton")
        const title = find(main.contentItem, "headerTitle")
        const recording = find(main.contentItem, "linkPillRecording")
        verify(!button.visible, "nothing to mark yet")
        verify(!recording.visible, "nothing recorded yet")
        verify(title.visible)
        Bridge.recording = true
        compare(Harness.connectNow("mock://marked"), "", "mock://marked connects")
        verify(Bridge.recordingActive)
        verify(button.visible)
        compare(button.text, "Mark")
        verify(recording.visible, "the pill says why Mark is there")
        compare(recording.text, "· recording")
        button.clicked()
        compare(Bridge.markCount, 1)
        compare(button.text, "Mark (1)")
        waitForRendering(main.contentItem)
        verify(!title.visible, "the name gives way on a phone")
        const out = pastTheEdge(button.parent, main.contentItem, [])
        compare(out.length, 0, "past " + main.contentItem.width + " px: " + out.join(", "))
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        verify(!button.visible, "the recording ended")
        verify(!recording.visible)
        verify(title.visible)
    }

    function armedConditions(bound) {
        return '{"havne_conditions":1,"conditions":[{"key":"rec","name":"Engine stopped",'
               + '"when":{"signal":["id:3001"],"unit":"km/h",' + bound + '},'
               + '"record":{"before":0.2,"after":0.2}}]}'
    }
    function rowFits(main, row, when) {
        main.width = 320
        waitForRendering(main.contentItem)
        const out = pastTheEdge(row, main.contentItem, [])
        compare(out.length, 0, when + " at 320 px: " + out.join(", "))
    }
    function test_theHeadersArmedHasItsStatesAndFitsAPhone() {
        const main = mainAt(384, 800)
        main.font.pixelSize = 16
        const armed = find(main.contentItem, "armedButton")
        const mark = find(main.contentItem, "markButton")
        const start = find(main.contentItem, "startLogButton")
        const row = find(main.contentItem, "headerRow")
        verify(!armed.visible, "nothing to arm before a connect")
        verify(Bridge.saveConditions(armedConditions('"above":90000')).ok, "a set that records")
        Bridge.saveConditions('{"havne_conditions":1,"conditions":[{"key":"c","name":"C",'
                              + '"when":{"signal":["id:1001"],"unit":"RPM","above":90000},"mark":true}]}')
        compare(Harness.connectNow("mock://armed"), "", "mock://armed connects")
        tryVerify(() => armed.visible, 5000, "Armed once connected")
        verify(!armed.enabled, "no condition records")
        compare(armed.text, "Arm", "off, it says what a press does")
        compare(Bridge.armedWhy, "no condition records")
        compare(armed.Accessible.description, "no condition records")
        const host = find(main.contentItem, "armedHost")
        Bridge.clearLogNotice()
        waitForRendering(main.contentItem)
        mouseClick(host)
        tryCompare(Bridge, "logNotice", "Armed not started: no condition records", 3000)
        verify(!Bridge.armedActive, "a tap on the explanation arms nothing")
        rowFits(main, row, "idle")
        main.width = 384
        verify(Bridge.saveConditions(armedConditions('"above":90000')).ok)
        tryVerify(() => armed.enabled, 3000, "a condition records")
        Bridge.clearLogNotice()
        mouseClick(host)
        tryVerify(() => Bridge.armedActive, 3000, "a press arms; the explanation stays out of it")
        compare(Bridge.logNotice, "", "no refusal while it can start")
        verify(armed.checked, "shown as on")
        compare(armed.text, "Armed")
        verify(!start.visible, "Start log steps aside: one recorder")
        verify(!mark.visible, "Mark only inside a window")
        rowFits(main, row, "waiting")
        main.width = 384
        armed.clicked()
        verify(!Bridge.armedActive, "a second press disarms")
        tryVerify(() => start.visible, 2000, "Start log is back")
        verify(Bridge.saveConditions(armedConditions('"below":1')).ok)
        tryVerify(() => armed.enabled, 3000)
        armed.clicked()
        tryVerify(() => Bridge.armedRecording, 10000, "a window opens")
        compare(armed.text, "Window 1", "a phone's header has no room for more")
        verify(mark.visible, "Mark inside a window")
        rowFits(main, row, "in a window")
        compare(armed.text, "Window 1")
        main.width = 600
        waitForRendering(main.contentItem)
        compare(armed.text, "Recording (window 1)")
        compare(pastTheEdge(row, main.contentItem, []).length, 0, "in a window at 600 px")
        main.width = 384
        armed.clicked()
        verify(!Bridge.armedActive)
        verify(!mark.visible, "Mark goes with the recorder")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000)
    }

    function test_aKeptWindowPutBackAsNewMatchesANewOne() {
        const kept = phoneMain()
        const dash = find(kept.contentItem, "dashboardPage")
        const live = find(kept.contentItem, "livePage")
        const log = find(kept.contentItem, "logPage")
        const recordings = find(kept.contentItem, "recordingsPage")
        const settings = find(kept.contentItem, "settingsPage")
        Theme.developerMode = true
        dash.startEditing()
        dash.doc = { format: 2, pages: [{ name: "Only", cells: [] }] }
        dash.copied = { kind: "digital" }
        dash.alertNote = "note"
        dash.setupOffer = true
        dash.connectTapped = "mock://demo"
        live.maximizedTall = true
        live.maximizedShort = false
        recordings.maximizedTall = true
        recordings.maximizedShort = false
        log.view = "frames"
        log.byId = true
        log.filterOpen = true
        settings.vehicles = VehicleBook.add(VehicleBook.empty(), "Desk car")
        settings.connectFromPart.recentUris = ["elm327://COM1"]
        settings.connectPart.uriField.text = "elm327://COM1?profile=raw"
        settings.serialPorts = [{ name: "COM1", device: "" }]
        settings.bluetoothAdapters = [{ name: "Headset", address: "AA:BB:CC:DD:EE:FF", kind: "bt" }]
        settings.connectPart.errorLabel.text = "refused"
        settings.connectPart.errorLabel.visible = true
        settings.connectPart.logExplains = true
        settings.autoPending = true
        settings.connectLastOffer = true
        settings.lastActivity = "Connected"
        settings.open("connection")
        kept.gotoPage(kept.recordingsPage)
        recordings.openPart.open({ title: "Findings", uri: "replay://x?profile=raw", source: "",
                                   folder: Harness.recordingFixtures + "/findings", profile: "raw" })
        tryVerify(() => find(recordings, "chartFrame").visible, 10000, "the recording opens")
        recordings.cursorMs = 1000
        storeSpanHintSeen(true)
        recordings.detailView = "frames"
        kept.width = 832
        kept.height = 384
        kept.menuOpen = true
        kept.replayPending = "replay://x"
        kept.writeAsked = "quit"
        kept.reviewSha = "00"
        kept.gotoPage(kept.settingsPage)
        try {
            asNew(kept)
            compare(recordings.spanHintSeen, true, "the stored span hint stays seen, as a new window reads it")
            const fresh = createTemporaryObject(mainComponent, testCase)
            verify(fresh, "Main loads")
            verify(waitForPolish(fresh), "laid out")
            verify(waitForPolish(kept), "laid out")
            wait(0)
            const left = differences(windowState(kept), windowState(fresh), "")
            compare(left.join(", "), "", "properties a kept window keeps from the case before")
        } finally {
            dropKept()
            wait(50)
            storeSpanHintSeen(false)
        }
    }
}
