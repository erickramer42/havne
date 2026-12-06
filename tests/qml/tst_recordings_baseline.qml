
import QtQuick
import QtTest
import App
import AppTest

RecordingsKit {
    id: testCase
    name: "Recordings"

    SignalSpy {
        id: vehiclesSpy
        signalName: "vehiclesEdited"
    }

    function createBookPage(baseline) {
        const page = createPage()
        page.vehiclesEdited.connect(doc => { page.vehicles = doc })
        vehiclesSpy.target = page
        vehiclesSpy.clear()
        page.vehicles = vehicleBook(baseline)
        return page
    }

    function test_aRecordingBecomesTheVehiclesBaseline() {
        const page = createBookPage("")
        page.recordings = [startLateRow, startEarlyRow]
        openRow(page, startEarlyRow)
        const use = find(page, "useAsBaseline")
        const versus = find(page, "compareBaseline")
        const mine = find(page, "isBaseline")
        verify(use.visible)
        compare(use.text, "Use as Daily driver's baseline")
        verify(!versus.visible, "no baseline yet")
        verify(!mine.visible)
        mouseClick(use)
        compare(vehiclesSpy.count, 1)
        compare(VehicleBook.picked(page.vehicles).baseline, startEarlyRow.folder)
        compare(VehicleBook.find(page.vehicles, "v2").baseline, "", "only the picked vehicle's")
        verify(!use.visible)
        verify(mine.visible)
        compare(mine.text, "Daily driver's baseline")
        verify(!versus.visible, "never compared with itself")

        find(page, "backToList").clicked()
        page.recordings = [startLateRow, startEarlyRow]
        const list = find(page, "recordingList")
        tryVerify(() => list.itemAtIndex(1) !== null, 2000, "the rows have delegates")
        verify(find(list.itemAtIndex(1), "baselineBadge").visible)
        compare(find(list.itemAtIndex(1), "baselineBadge").text, "Baseline")
        verify(Qt.colorEqual(find(list.itemAtIndex(1), "baselineBadge").background.border.color,
                             Theme.textDim), "outlined in the dim tone")
        verify(!find(list.itemAtIndex(0), "baselineBadge").visible)

        openRow(page, startLateRow)
        verify(versus.visible)
        verify(use.visible, "this one can take its place")
        mouseClick(versus)
        tryVerify(() => page.compareAligned, 10000, "the baseline opens")
        compare(page.alignOn, "engine")
        compare(find(page, "alignChoice").currentValue, "engine")
        compare(page.compareTitle, "start-early", "its folder's name")
        compare(page.compareOffsetMs, 7000, "12.6 s here, 5.6 s there")

        page.vehicles = VehicleBook.pick(page.vehicles, "v2")
        verify(!versus.visible, "the other vehicle has none")
        compare(use.text, "Use as Weekend car's baseline")
        page.vehicles = VehicleBook.pick(page.vehicles, "")
        verify(!find(page, "baselineRow").visible, "no vehicle picked")
        compare(vehiclesSpy.count, 1)
    }

    function test_aBaselineWhoseFolderIsGoneSaysSo() {
        const page = createBookPage(Harness.recordingFixtures + "/no-such-recording")
        page.recordings = [startEarlyRow]
        const gone = find(page, "baselineGone")
        verify(gone.visible)
        compare(gone.text, "Daily driver's baseline recording is gone: its folder was moved or deleted.")
        openRow(page, startEarlyRow)
        verify(gone.visible, "in the viewer too")
        verify(!find(page, "compareBaseline").visible)
        verify(find(page, "useAsBaseline").visible)
        find(page, "clearBaseline").clicked()
        compare(vehiclesSpy.count, 1)
        compare(VehicleBook.picked(page.vehicles).baseline, "")
        verify(!gone.visible)
    }

    readonly property var conditionsRow: ({
        title: "2026-11-13 09:00:00 · Conditions", uri: "replay://x?profile=obd2",
        folder: Harness.recordingFixtures + "/conditions", source: "", profile: "obd2" })

    function openConditions() {
        const page = openOnly(conditionsRow)
        const button = find(page, "jumpConditions")
        verify(button.visible, "a recording with conditions offers the panel")
        button.clicked()
        verify(waitForPolish(page.Window.window), "laid out")
        return page
    }

    function test_theConditionsPanelListsTheRecordingsConditions() {
        const page = openConditions()
        verify(page.conditionsOpen)
        verify(find(page, "conditionsPanel").visible, "the panel is up")
        verify(find(page, "jumpConditions").checked, "its switch shows it open")
        verify(find(page, "chartFrame").visible, "the desktop keeps its chart")
        verify(!find(page, "conditionsCut").visible, "every entry is listed")
        const list = find(page, "conditionList")
        compare(list.count, 3)
        tryVerify(() => list.itemAtIndex(2) !== null, 2000, "the rows have delegates")
        const row = i => list.itemAtIndex(i)
        compare(find(row(0), "conditionTime").text, "7.3 s")
        compare(find(row(0), "conditionName").text, "Coolant high")
        compare(find(row(0), "conditionLevel").text, "warning")
        compare(find(row(0), "conditionLength").text, "ON for 10 s")
        compare(find(row(1), "conditionName").text, "Engine speed high")
        verify(!find(row(1), "conditionLevel").visible, "no alert, no level")
        compare(find(row(1), "conditionLength").text, "ON for 0.5 s")
        compare(find(row(2), "conditionName").text, "Engine speed high")
        compare(find(row(2), "conditionLength").text, "no new data for 3.1 s, to the end")

        compare(page.conditionsByLevel.map(s => s.key + (s.on ? ":on" : ":off")),
                ["rpm_high:off", "rpm_high:on", "coolant_high:on"])

        page.reportPart.openExport()
        verify(!find(page, "conditionsPanel").visible, "hidden under Export")
        page.reportPart.closeExport()
        verify(find(page, "conditionsPanel").visible, "back once Export closes")

        find(page, "jumpStretches").clicked()
        verify(page.stretchesOpen)
        verify(!page.conditionsOpen, "Stretches takes the panel's place")
        find(page, "jumpConditions").clicked()
        verify(page.conditionsOpen)
        verify(!page.stretchesOpen, "and Conditions takes it back")
        find(page, "conditionsClose").clicked()
        verify(!page.conditionsOpen)
    }

    function test_theChartPaintsThePagesCopiesOfFindingsAndMarkers() {
        const page = openOnly(conditionsRow)
        verify(Array.isArray(page.chartFindings) && Array.isArray(page.chartMarkers), "plain arrays")
        page.chartFindings = [{ kind: 1, atMs: 1000, lengthMs: 500 }]
        page.chartMarkers = [{ timeMs: 2000, label: "Planted" }]
        page.cursorsPart.setView(0, 4000)
        const ctx = {
            fillStyle: "", strokeStyle: "", lineWidth: 1, textAlign: "", textBaseline: "",
            rects: [], texts: [],
            fillRect(x, y, w, h) { this.rects.push({ x: x, y: y, w: w, h: h, style: String(this.fillStyle) }) },
            fillText(t, x, y) { this.texts.push(t) },
            setLineDash() {}, beginPath() {}, moveTo() {}, lineTo() {}, stroke() {}, arc() {}, fill() {}
        }
        find(page, "chart").decorate(ctx, { left: 0, top: 0, plotW: 401, plotH: 100, traces: [] })
        compare(ctx.texts, ["Planted"], "the planted marker alone")
        const foot = ctx.rects.filter(r => r.y === 96 && r.h === 4)
        compare(foot.length, 1, "the planted finding alone, at the plot's foot")
        verify(foot[0].x === 100 && foot[0].w === 50, JSON.stringify(foot[0]))
        compare(foot[0].style, String(Theme.danger))
    }

    function test_exportShowsAsSelectedAndNamesItsChoices() {
        const page = openFindings()
        const button = find(page, "exportButton")
        compare(button.text, "Export…")
        verify(!button.checked && !button.highlighted, "closed: a plain button")
        const panel = openExport(page)
        verify(button.checked, "open: selected")
        verify(!button.highlighted, "never primary: Save as… is the panel's")
        verify(find(panel, "exportGo").highlighted)
        const signals = find(panel, "exportColumnsLabel")
        compare(signals.text, "Signals:")
        compare(signals.visible, find(panel, "exportColumns_own").visible, "with the switch it names")
        const was = Theme.developerMode
        Theme.developerMode = true
        const hint = find(panel, "exportRawHint")
        verify(hint.visible, "the scrub's hint beside its box")
        verify(hint.text.indexOf("identification") >= 0, hint.text)
        Theme.developerMode = false
        verify(!hint.visible)
        Theme.developerMode = was
        button.clicked()
        tryVerify(() => !panel.visible, 2000, "closed again")
        verify(!button.checked)
    }

    function test_aComparedRecordingDrawsASignalTheFirstLacks() {
        const page = createPage()
        const events = "ecuio session recording, format 2 (ADR-0049)\n"
                       + "started  2026-11-03 09:00:00.000 (local time)\n"
                       + "profile  test\n"
                       + "signal  RPM,number,rpm,0,0\n"
                       + "signal  Quiet,number,rpm,0,0\n"
                       + "\n00:00:01.000  +1.000  end  test: 0 frames, 1 values, 0 records "
                       + "dropped, 0 notes dropped\n"
        const first = Harness.writeFramesRecording("lacks-quiet", 1, 10000)
        const second = Harness.writeFramesRecording("has-quiet", 1, 10000)
        verify(first !== "" && second !== "")
        verify(Harness.writeScratchFile("lacks-quiet/events.log", events).toString() !== "")
        verify(Harness.writeScratchFile("lacks-quiet/signals.csv",
                   "host_us,signal,value,unit\n100000,RPM,1000,rpm\n").toString() !== "")
        verify(Harness.writeScratchFile("has-quiet/events.log", events).toString() !== "")
        verify(Harness.writeScratchFile("has-quiet/signals.csv",
                   "host_us,signal,value,unit\n100000,RPM,900,rpm\n100000,Quiet,5,rpm\n"
                   + "200000,Quiet,7,rpm\n").toString() !== "")
        page.openPart.open({ title: "Lacks", uri: "replay://x?profile=test", source: "", folder: first,
                    profile: "test" })
        tryVerify(() => find(page, "exportButton").visible, 10000, "the viewer opens")
        const quiet = page.shownSignals.find(s => s.name === "Quiet")
        const rpm = page.shownSignals.find(s => s.name === "RPM")
        page.cursorsPart.togglePlotted(rpm.index)
        page.cursorsPart.togglePlotted(quiet.index)
        compare(page.plottedNoValues, ["Quiet"], "alone, it has nothing to draw")
        compare(page.seriesPart.series(400).length, 0)
        page.comparePart.compareWith({ title: "Has", folder: second })
        tryVerify(() => page.compareAligned, 10000, "the compared recording opens")
        compare(page.plottedNoValues, [], "the compared recording draws it")
        const all = page.seriesPart.series(400)
        compare(all.length, 1, "its dashed trace alone")
        verify(all[0].dash !== undefined, "dashed")
        compare(all[0].row, quiet.index)
        page.comparePart.stopComparing()
        compare(page.plottedNoValues, ["Quiet"], "alone again")
    }

}
