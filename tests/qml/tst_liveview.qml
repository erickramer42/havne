
import QtCore
import QtQuick
import QtTest
import App
import AppTest

LiveViewKit {
    id: testCase
    name: "LiveView"

    function rowValue(list, name) {
        for (let i = 0; i < list.count; ++i) {
            list.positionViewAtIndex(i, ListView.Contain)
            const row = list.itemAtIndex(i)
            if (row && row.name === name)
                return findChild(row, "valueLabel").text
        }
        return "no row " + name
    }

    Component {
        id: spyComponent
        SignalSpy { signalName: "painted" }
    }

    function test_theChartHoldsItsLayoutWhileASessionRuns() {
        const page = createTemporaryObject(pageComponent, testCase)
        const chart = findChild(page, "chart")
        verify(chart, "the chart is there")
        tryVerify(() => chart.available, 2000, "the canvas is ready")
        const spy = createTemporaryObject(spyComponent, testCase, { target: chart })
        usePalette("nightRed")
        spy.wait(2000)
        verify(spy.count >= 1, "painted again for the night theme")
        const before = spy.count
        usePalette("nightAmber")
        tryVerify(() => spy.count > before, 2000, "and again for the amber style")
        usePalette("dark")
        verify(chart.holds, "Live's chart holds")
        verify(chart.shownW * 0.4 > 300 + ChartLayout.swatchW + ChartLayout.labelGap,
               "a chart " + chart.shownW + " px wide")
        connectMock(page)
        tryVerify(() => chart.held !== null, 5000, "a paint keeps what it held")
        const plant = () => {
            tryVerify(() => chart.held !== null, 5000, "a paint keeps what it held")
            chart.held = { key: chart.held.key, labelW: 300, dense: chart.held.dense,
                           ranges: chart.held.ranges }
            tryVerify(() => chart.held.labelW === 300 && chart.drawn
                            && chart.drawn.plotW <= chart.shownW - 300, 5000,
                      "a paint keeps a held column")
        }
        const letGo = what => tryVerify(() => chart.held === null || chart.held.labelW < 300,
                                        5000, what + " lets it go")
        plant()
        const kept = page.chartWindowS
        findChild(page, "chartWindow_" + (kept === 60 ? 10 : 60)).clicked()
        letGo("a new window")
        findChild(page, "chartWindow_" + kept).clicked()
        compare(page.chartWindowS, kept)
        plant()
        page.pause()
        page.resume()
        letGo("a resume")
        plant()
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
        letGo("the session's end")
    }

    Component {
        id: batchSpy
        SignalSpy { signalName: "valuesUpdated" }
    }

    Component {
        id: clockComponent
        LiveClock {
            active: true
            staleMs: 2000
            property int frames: 0
            onFrame: frames += 1
        }
    }

    function test_liveNowMovesEvenlyBetweenSlowSamples() {
        let now = 1000
        const live = createTemporaryObject(clockComponent, testCase, { clock: () => now })
        compare(live.endMs(), -1, "no sample, no end")
        const ends = []
        const stepTo = (at, newest) => {
            now = at
            if (newest !== undefined)
                live.seen(newest)
            ends.push(live.endMs())
        }
        live.seen(10000)
        ends.push(live.endMs())
        for (let k = 0; k < 4; ++k) {
            for (let dt = 100; dt <= 400; dt += 100)
                stepTo(1000 + k * 500 + dt)
            stepTo(1000 + (k + 1) * 500, 10000 + (k + 1) * 500)
        }
        for (let i = 1; i < ends.length; ++i)
            compare(ends[i] - ends[i - 1], 100, "step " + i)
        compare(ends[ends.length - 1], 12000, "the last sample's time")
        verify(live.slow, "samples 500 ms apart are slower than the batch tick")
        verify(live.framing, "and the chart repaints per frame")

        stepTo(now + 1300)
        const ahead = ends[ends.length - 1]
        compare(ahead, 12000 + 1300)
        stepTo(now, 12550)
        compare(ends[ends.length - 1], ahead, "the end never goes back")
        stepTo(now + 100)
        compare(ends[ends.length - 1], ahead, "and waits for the samples to catch up")

        stepTo(now + 5000)
        const stopped = ends[ends.length - 1]
        compare(stopped, 12550 + 2000, "it stops at staleMs past the newest sample")
        stepTo(now + 5000)
        compare(ends[ends.length - 1], stopped, "a stalled link does not scroll on")
        verify(live.stalled)
        verify(!live.framing, "and no frame repaints an unchanged chart")
        stepTo(now + 500, 12600)
        verify(!live.stalled && live.framing, "a new sample starts the frames again")

        live.painted(400)
        live.frames = 0
        wait(150)
        now += 1199
        wait(150)
        compare(live.frames, 0, "a frame repaint waits 3 times the last paint's time out")
        now += 1
        tryVerify(() => live.frames > 0, 1000, "and comes when it has passed")
        live.painted(1)
        live.frames = 0
        now += 3
        tryVerify(() => live.frames > 0, 1000, "a short paint frames again at once")

        live.active = false
        compare(live.endMs(), -1, "a paused or hidden Live keeps no clock")
        verify(!live.framing)
    }

    function test_aFastSourceKeepsItsOwnRepaints() {
        let now = 0
        const live = createTemporaryObject(clockComponent, testCase, { clock: () => now })
        for (let k = 0; k < 6; ++k) {
            now = k * 100
            live.seen(5000 + k * 100)
        }
        verify(!live.slow, "a sample in every batch is not slow")
        verify(!live.framing, "no repaint per frame")
    }

    function test_theEndOfAReplayLeavesTheWindowAtTheNewestSample() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        const chart = findChild(page, "chart")
        const live = findChild(page, "liveClock")
        compare(Harness.connectNow("replay://" + Harness.replayFixtures
                                   + "/2026-10-25-engine-start?profile=obd2&speed=max"), "",
                "the replay connects")
        tryVerify(() => live.newest >= 0, 5000, "the replay's samples come")
        tryCompare(Bridge, "replayFinished", true, 10000)
        verify(!live.active, "the clock stops at the end")
        compare(chart.windowEnd(), -1, "the window ends at the newest sample")
    }

    function test_pausingKeepsTheRunningEdge() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        const live = findChild(page, "liveClock")
        connectMock(page)
        tryVerify(() => live.newest >= 0, 2000, "samples come")
        live.clock = () => live.cameAt + 300
        tryVerify(() => live.edge === live.newest + 300, 2000, "the edge is 300 ms past the newest sample")
        const newest = live.newest
        page.pause()
        verify(page.paused, "paused")
        compare(page.viewEndMs, 300, "the paused view starts where the running edge was")
        compare(page.snapshotEndMs, newest, "at the newest sample")
        page.resume()
        compare(page.viewEndMs, 0, "a resume forgets it")
    }

    function test_theChartRepaintsPerFrameOnlyWhileLiveRuns() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        const chart = findChild(page, "chart")
        const live = findChild(page, "liveClock")
        tryVerify(() => chart.available, 2000, "the canvas is ready")
        verify(!live.framing, "not connected")
        connectMock(page)
        live.gapMs = 500
        verify(live.framing, "a slow source while Live shows")
        const before = chart.paints
        tryVerify(() => chart.paints >= before + 5, 3000, "painted on display frames")
        verify(isFinite(live.paintedAt), "a paint tells the clock when it ended")

        page.pause()
        verify(page.paused, "paused")
        verify(!live.framing, "paused: no frames")
        wait(100)
        const paused = chart.paints
        wait(400)
        compare(chart.paints, paused, "no repaint while paused")
        page.resume()
        live.gapMs = 500
        verify(live.framing)

        page.visible = false
        verify(!live.framing, "hidden: no frames")
        wait(100)
        const updates = createTemporaryObject(batchSpy, testCase, { target: Bridge.signalModel })
        const hidden = chart.paints
        wait(400)
        verify(updates.count > 0, "batches kept coming")
        verify(chart.paints - hidden <= updates.count + 2,
               "no frame repaints while hidden: " + (chart.paints - hidden) + " paints, "
               + updates.count + " batches")
    }

    function test_fTogglesTheChartButNotInTheFilter() {
        if (Theme.mobile)
            skip("F is a desktop's key")
        const page = createTemporaryObject(pageComponent, testCase.parent)
        connectMock(page)
        const field = findChild(page, "filterText")
        verify(field && field.visible, "the filter shows while connected")
        field.forceActiveFocus()
        verify(field.activeFocus, "the filter has the focus")
        const before = page.chartMaximized
        keyClick("f")
        compare(field.text, "f", "F goes into the filter")
        compare(page.chartMaximized, before, "and leaves the chart")
        Bridge.liveSignalModel.filter.clear()
        field.focus = false
        page.forceActiveFocus()
        verify(!field.activeFocus, "the page has the focus")
        keyClick("f")
        compare(page.chartMaximized, !before, "F on the page toggles the chart")
        keyClick("f")
        compare(page.chartMaximized, before, "and back")
    }

    function test_theFilterNarrowsTheList() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        const list = connectMock(page)
        const all = list.count
        const bar = findChild(page, "liveFilter")
        verify(bar && bar.visible, "the filter shows while connected")
        const field = findChild(bar, "filterText")
        field.insert(0, "temp")
        field.textEdited()
        tryCompare(list, "count", 4)
        verify(page.statusText().indexOf("Showing 4 of " + all + " signals") === 0,
               page.statusText())

        mouseClick(findChild(bar, "filterButton"))
        tryVerify(() => bar.options.opened, 2000, "the filter's options open")
        const boxes = bar.options.contentItem
        for (const code of [1, 2, 4, 6])
            verify(findChild(boxes, "group_" + code), "a box for group " + code)
        verify(!findChild(boxes, "group_3"), "no box for a group the list lacks")
        findChild(boxes, "group_2").toggled()
        tryCompare(list, "count", 2)
        tryVerify(() => list.itemAtIndex(0) !== null && list.itemAtIndex(0).name === "Intake Air Temp"
                        && list.itemAtIndex(1) !== null && list.itemAtIndex(1).name === "Ambient Air Temp",
                  2000, "the rows left are the intake and the ambient air's")
        verify(findChild(bar, "filterButton").checked, "a group chosen checks the button")

        findChild(boxes, "filterClear").clicked()
        tryCompare(list, "count", all)
        compare(field.text, "")
        verify(!findChild(boxes, "group_2").checked, "Clear unticks the group")

        const plottedOnly = findChild(boxes, "plottedOnly")
        plottedOnly.toggle()
        plottedOnly.toggled()
        compare(list.count, all, "the mock plots every row")
        Bridge.signalModel.toggleSubscribed(0)
        tryCompare(list, "count", all - 1)
        verify(page.statusText().indexOf("Showing " + (all - 1) + " of " + all) === 0,
               page.statusText())
        Bridge.signalModel.toggleSubscribed(0)
    }

    function test_theStatusLineSaysWhatALogRecords() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        connectMock(page)
        verify(page.statusText().endsWith(" · Start log records the ticked ones"), page.statusText())
        Bridge.startLog()
        verify(Bridge.logActive, "a log runs")
        compare(page.statusText(), "Logging the " + Bridge.signalModel.tickedCount + " ticked signals")
        Bridge.stopLog()
        verify(!Bridge.logActive)
        verify(page.statusText().endsWith("records the ticked ones"), page.statusText())

        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
        Bridge.recording = true
        try {
            compare(Harness.connectNow("mock://demo"), "")
            tryVerify(() => Bridge.recordingActive, 5000, "the session is recorded")
            verify(page.statusText().indexOf("Start log") < 0, page.statusText())
        } finally {
            Bridge.disconnectSession()
            tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
            Bridge.recording = false
        }
        const replay = Bridge.recordingRow(Harness.recordingFixtures + "/findings")
        compare(Harness.connectNow(replay.uri), "", "a replay connects")
        tryVerify(() => page.statusText().indexOf("Plotting") === 0
                        || page.statusText().indexOf(" of ") > 0, 5000, "its line")
        verify(page.statusText().indexOf("Start log") < 0, page.statusText())
    }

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

    function test_textRowShowsTextAndItsTickAsksIt() {
        const page = createTemporaryObject(pageComponent, testCase)
        compare(Harness.connectNow("mock://demo?profile=uds-generic&did=F190:text,1E1C:u16"),
                "", "uds-generic connects")
        const list = findChild(page, "signalList")
        compare(list.count, 2, "one row per DID")
        tryVerify(() => list.itemAtIndex(1) !== null, 2000, "both rows have delegates")
        const textRow = list.itemAtIndex(0)
        const numberRow = list.itemAtIndex(1)
        verify(textRow.isText, "F190:text is a text row")
        verify(!numberRow.isText, "1E1C:u16 is a number row")
        tryVerify(() => textRow.hasValue && numberRow.hasValue, 3000, "the mock answered both DIDs")

        const textValue = findChild(textRow, "valueLabel")
        verify(textValue.text.startsWith("MOCK F190 #"), "text shown: " + textValue.text)
        compare(textValue.text, textRow.text)
        const textBox = findChild(textRow, "plotCheck")
        verify(textBox.enabled, "a text row can be ticked")
        verify(!textRow.subscribed)
        verify(textBox.Accessible.name.startsWith("Ask "), textBox.Accessible.name)
        const plotted = Bridge.signalModel.subscribedCount
        const ticked = Bridge.signalModel.tickedCount
        textBox.toggle()
        textBox.toggled()
        tryVerify(() => textRow.subscribed, 1000, "the tick took")
        compare(Bridge.signalModel.subscribedCount, plotted, "a text row plots nothing")
        compare(Bridge.signalModel.tickedCount, ticked + 1, "a log counts it")
        compare(findChild(textRow, "swatch").color, Qt.rgba(0, 0, 0, 0), "no trace to fill")
        compare(Bridge.signalModel.plottedKeys().length, 1,
                "the vehicle keeps the text row's tick")
        const filter = Bridge.liveSignalModel.filter
        filter.plottedOnly = true
        tryCompare(list, "count", 1, 1000, "Plotted only leaves the text row out")
        filter.clear()
        tryCompare(list, "count", 2)
        tryVerify(() => list.itemAtIndex(1) !== null, 2000, "both rows again")

        Bridge.signalModel.toggleSubscribed(list.itemAtIndex(1).row)
        tryCompare(Bridge.signalModel, "subscribedCount", 0)
        compare(Bridge.signalModel.tickedCount, 1)
        Bridge.startLog()
        verify(Bridge.logActive, "a log of the text row runs")
        compare(page.statusText(), "Logging the 1 ticked signal")
        Bridge.stopLog()
        verify(!Bridge.logActive)
        Bridge.signalModel.toggleSubscribed(list.itemAtIndex(1).row)
        tryVerify(() => list.itemAtIndex(1) !== null && list.itemAtIndex(1).subscribed, 2000)

        const numberRowNow = list.itemAtIndex(1)
        const numberValue = findChild(numberRowNow, "valueLabel")
        verify(/^\d+/.test(numberValue.text.trim()), "a number shown: " + numberValue.text)
        verify(findChild(numberRowNow, "plotCheck").enabled, "a number row can be plotted")
        verify(findChild(numberRowNow, "plotCheck").Accessible.name.startsWith("Plot "))
    }

    function test_anUnaskedRowSaysSoAndIsCounted() {
        const page = createTemporaryObject(pageComponent, testCase.Window.window.contentItem)
        compare(Harness.connectNow("mock://demo?profile=uds-generic&did=F190:text,1E1C:u16"),
                "", "uds-generic connects")
        const list = findChild(page, "signalList")
        tryVerify(() => list.itemAtIndex(1) !== null, 2000, "both rows have delegates")
        const numberRow = list.itemAtIndex(1)
        tryVerify(() => numberRow.hasValue, 3000, "the mock answered 1E1C")
        const note = findChild(page, "unaskedNote")
        verify(!note.visible, "nothing unasked yet")

        Harness.markUnasked([numberRow.name])
        const value = findChild(numberRow, "valueLabel")
        tryCompare(value, "text", "Not asked")
        compare(value.color, Theme.textDim)
        tryVerify(() => note.visible, 1000, "the line shows")
        compare(note.text, "1 signal not asked: tick its row to ask it")
        Bridge.startLog()
        verify(Bridge.logActive, "a log runs")
        compare(note.text, "1 signal not asked while the log runs")
        Bridge.stopLog()
        verify(!Bridge.logActive)
        compare(note.text, "1 signal not asked: tick its row to ask it")

        const filter = Bridge.liveSignalModel.filter
        filter.askedOnly = true
        tryCompare(list, "count", 1)
        filter.clear()
        tryCompare(list, "count", 2)
        Harness.markUnasked([])
        tryVerify(() => !note.visible, 1000, "an asked row clears the line")
        tryVerify(() => {
            const row = list.itemAtIndex(1)
            return row !== null && /\d/.test(findChild(row, "valueLabel").text)
        }, 2000, "the row asked again shows its value")
    }

    function test_hidesThePidsTheEcuLacks() {
        if (Harness.fakeDllPath === "")
            skip("needs the fake J2534 DLL (Windows)")
        Harness.armFakeKnob("ECUIO_FAKE_WITHHELD_PIDS", "0A,5C")
        const page = createTemporaryObject(pageComponent, testCase.Window.window.contentItem)
        const note = findChild(page, "hiddenNote")
        verify(page.visible, "the page shows")
        verify(!note.visible, "no note before the ECU answers")
        const uri = "j2534://" + Harness.fakeDllPath + "?identify=0&diagnose=0"
        compare(Harness.connectNow(uri), "", uri + " connects")
        const list = findChild(page, "signalList")
        const all = Bridge.signalModel.rowCount()
        tryVerify(() => note.visible, 5000, "the note shows")
        tryCompare(note, "text", "2 signals hidden: the ECU doesn't send them", 5000)
        tryCompare(list, "count", all - 2, 5000, "Live lists the rest")
        compare(Bridge.signalModel.rowCount(), all, "the model keeps every row")
        for (let r = 0; r < list.count; ++r) {
            list.positionViewAtIndex(r, ListView.Contain)
            const row = list.itemAtIndex(r)
            verify(row, "row " + r + " has a delegate")
            verify(row.name !== "Engine Oil Temp" && row.name !== "Fuel Pressure",
                   "row " + r + " is " + row.name)
        }
    }

    function test_theHiddenNoteOpensTheRowsWithTheirReasons() {
        const page = createTemporaryObject(pageComponent, testCase.Window.window.contentItem)
        const note = findChild(page, "hiddenNote")
        const toggle = findChild(page, "hiddenToggle")
        const list = findChild(page, "hiddenList")
        const part = findChild(page, "hiddenSignals")
        compare(Harness.connectNow("mock://demo?profile=obd2"), "", "connects")
        tryVerify(() => note.visible && Bridge.signalModel.hiddenCount > 1, 5000, "the note shows")
        verify(!list.visible, "closed to start with")
        compare(toggle.text, "Show")
        mouseClick(toggle)
        tryVerify(() => list.visible, 2000, "the list opens")
        compare(toggle.text, "Hide")
        tryVerify(() => list.count === Bridge.signalModel.hiddenCount, 2000,
                  "the list holds the hidden rows: " + list.count + " of " + Bridge.signalModel.hiddenCount)
        list.positionViewAtBeginning()
        tryVerify(() => list.itemAtIndex(0) !== null, 2000, "the first row is drawn: " + list.height)
        const first = list.itemAtIndex(0)
        verify(findChild(first, "hiddenName").text !== "")
        compare(findChild(first, "hiddenWhy").text, "the ECU's supported-PID list leaves it out",
                "the demo car's missing PIDs are the bitmaps' doing")
        verify(!findChild(first, "hiddenModule").visible, "a set of one module names none")
        verify(!findChild(page, "silentModule"), "a module that answered is not said silent")
        compare(part.reasonText("unsupported"), "the ECU's supported-PID list leaves it out")
        compare(part.reasonText("absent"), "its replies come without this field")
        compare(part.reasonText(""), "")
        compare(part.reasonText("other"), "")
        mouseClick(toggle)
        tryVerify(() => !list.visible, 2000, "the list closes")
        compare(toggle.text, "Show")
        Bridge.disconnectSession()
    }

    function test_aModuleThatNeverAnswersIsNamedUnderTheHiddenNote() {
        if (Harness.fakeDllPath === "")
            skip("needs the fake J2534 DLL (Windows)")
        const signal = (key, ecu, did, at = 0) => '{"key": "' + key + '", "name": "' + key.toUpperCase()
            + '", "ecu": "' + ecu + '", "read": {"service": "22", "number": "' + did
            + '"}, "field": {"byte": ' + at + '}}'
        const plugin = '{"havne_plugin": 4, "id": "silent-car", "name": "Silent car", "version": "1.0.0",'
            + ' "requires": {"core": "0.1.0"}, "source": {"name": "t"}, "protocol": "uds", "target": "pcm",'
            + ' "ecus": [{"id": "pcm", "rx": "7E8"}, {"id": "tcm", "rx": "7E9"}],'
            + ' "expected": ["pcm", "tcm"], "variants": [{"id": "base", "files": ["a.json"]}],'
            + ' "files": {"a.json": {"havne_signals": 1, "signals": ['
            + signal("p", "pcm", "1000") + ", " + signal("t", "tcm", "1001") + ", "
            + signal("q", "pcm", "1002", 3) + "]}}}"
        const imported = Bridge.readImport(Harness.writeScratchFile("silent.havne-plugin.json", plugin))
        verify(imported.ok, imported.words)
        Harness.armFakeKnob("ECUIO_FAKE_MODULE_DIDS", "7E8:1000=11;7E8:1002=22;7E9:1001=12")
        Harness.armFakeKnob("ECUIO_FAKE_ABSENT_ECU", "7E9")
        const page = createTemporaryObject(pageComponent, testCase.Window.window.contentItem)
        const part = findChild(page, "hiddenSignals")
        const uri = "j2534://" + Harness.fakeDllPath + "?profile=plugin.silent-car.base"
        compare(Harness.connectNow(uri), "", uri + " connects")
        verify(!findChild(page, "silentModule"), "none while the ECU has had no turn")
        tryVerify(() => findChild(page, "silentModule") !== null, 15000, "the silent module is said")
        compare(findChild(page, "silentModule").text, "tcm: expected at 0x7E9, silent")
        verify(part.visible, "under the note, with or without hidden signals")
        compare(findChild(page, "hiddenNote").visible, Bridge.signalModel.hiddenCount > 0,
                "the note counts the hidden rows alone")
        const toggle = findChild(page, "hiddenToggle")
        const list = findChild(page, "hiddenList")
        tryVerify(() => Bridge.signalModel.hiddenCount > 0, 15000, "a signal the module's reply lacks is hidden")
        mouseClick(toggle)
        tryVerify(() => list.itemAtIndex(0) !== null, 2000, "the hidden row is drawn")
        const row = list.itemAtIndex(0)
        compare(findChild(row, "hiddenName").text, "Q")
        verify(findChild(row, "hiddenModule").visible, "two modules: the row names its module")
        compare(findChild(row, "hiddenModule").text, "PCM")
        compare(row.Accessible.name, "Q on PCM: its replies come without this field")
        Bridge.disconnectSession()
        tryVerify(() => findChild(page, "silentModule") === null, 2000, "no module is silent without a session")
    }

    function test_aRefusedDidSaysSo() {
        if (Harness.fakeDllPath === "")
            skip("needs the fake J2534 DLL (Windows)")
        const page = createTemporaryObject(pageComponent, testCase.Window.window.contentItem)
        const uri = "j2534://" + Harness.fakeDllPath
                    + "?profile=uds-generic&did=1E1C:u16,F1FE:u16&identify=0&diagnose=0"
        compare(Harness.connectNow(uri), "", uri + " connects")
        const list = findChild(page, "signalList")
        tryCompare(list, "count", 2, 5000)
        const valueOf = name => rowValue(list, name)
        tryVerify(() => valueOf("DID F1FE") === "Refused: request out of range (7F 22 31)", 5000,
                  "DID F1FE says it was refused: " + valueOf("DID F1FE"))
        tryVerify(() => valueOf("DID 1E1C").replace(/[^0-9]/g, "") === "4660", 5000,
                  "DID 1E1C shows its value: " + valueOf("DID 1E1C"))

        page.width = 360
        tryVerify(() => valueOf("DID F1FE") === "Refused (7F 22 31)", 5000,
                  "a narrow row's refusal: " + valueOf("DID F1FE"))
        let name = null
        for (let r = 0; r < list.count; ++r) {
            const row = list.itemAtIndex(r)
            if (row && row.name === "DID F1FE")
                name = row
        }
        verify(name !== null)
        const label = findChild(name, "valueLabel")
        verify(!label.truncated, "the short form fits")
        page.width = 1000
        tryVerify(() => valueOf("DID F1FE") === "Refused: request out of range (7F 22 31)", 5000,
                  "wide again, the words: " + valueOf("DID F1FE"))
    }

    function test_bannerText_data() {
        return [
            { tag: "refused", state: "refused", episodes: 0, code: 0,
              text: "Nothing left to read: the vehicle refused every request" },
            { tag: "stopped", state: "stopped", episodes: 1, code: 16,
              text: "Replay stopped: the recording changed after it was opened" },
            { tag: "degraded", state: "degraded", episodes: 0, code: 42,
              text: "Link degraded (error 42)" },
            { tag: "unknown", state: "a later state", episodes: 0, code: 43,
              text: "Link degraded (error 43)" },
        ]
    }

    function test_bannerText(data) {
        const page = createTemporaryObject(pageComponent, testCase)
        compare(page.bannerText(data.state, data.episodes, data.code), data.text)
    }
}
