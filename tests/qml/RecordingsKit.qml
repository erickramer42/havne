
import QtQuick
import QtTest
import App
import AppTest

TestCase {
    id: testCase
    when: windowShown

    Component {
        id: pageComponent
        RecordingsPage { width: 900; height: 900 }
    }

    function init() {
        failOnWarning(/^qrc:\/qt\/qml\/App\//)
        setStoredRules("{}")
        setStoredViews("{}")
        setHintSeen(false)
    }

    function setStored(key, value) {
        const store = Qt.createQmlObject("import QtCore; Settings { category: \"recordings\" }", testCase)
        store.setValue(key, value)
        store.sync()
        store.destroy()
    }

    function setHintSeen(seen) { setStored("spanHintSeen", seen) }

    function setStoredRules(text) {
        setStored("stretchRules", text)
        setStored("stretchRulesUnits", 0)
    }

    function cleanup() {
        DocumentPicker.setPickerForTesting(false)
        Relay.stop()   // a failed case must not leave Replay off for the next
        Bridge.unitSystem = 0
        Theme.developerMode = false
        Bridge.recording = false
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
    }

    function createPage() {
        const page = createTemporaryObject(pageComponent, testCase.parent)
        verify(page)
        return page
    }

    function grouped(n) { return Number(n).toLocaleString(Qt.locale(), 'f', 0) }

    function find(item, name) {
        const found = findChild(item, name)
        verify(found, "no " + name)
        return found
    }

    function listRow(page, index) {
        const list = find(page, "recordingList")
        tryVerify(() => list.itemAtIndex(index) !== null, 2000, "the row has a delegate")
        verify(waitForPolish(page.Window.window), "the list laid out")
        const row = list.itemAtIndex(index)
        const middle = row.mapToItem(list, row.width / 2, row.height / 2).y
        verify(middle >= 0 && middle < list.height,
               "the row's middle is inside the list: " + middle + " of " + list.height)
        return row
    }

    readonly property var findingsRow: ({
        title: "2026-11-03 10:00:00 · Findings", uri: "replay://x?profile=obd2",
        folder: Harness.recordingFixtures + "/findings", source: "socketcan://vcan0?profile=obd2",
        profile: "obd2" })

    readonly property var earlyRow: ({
        title: "2026-11-03 10:00:00 · Early", uri: "replay://x?profile=obd2",
        folder: Harness.recordingFixtures + "/pull-early", source: "", profile: "obd2" })

    readonly property var lateRow: ({
        title: "2026-11-03 10:01:30 · Late", uri: "replay://y?profile=obd2",
        folder: Harness.recordingFixtures + "/pull-late", source: "", profile: "obd2" })

    function openEarly() {
        const page = createPage()
        page.recordings = [lateRow, earlyRow]
        page.openPart.open(earlyRow)
        tryVerify(() => find(page, "signalRows").visible, 10000, "the recording opens")
        verify(waitForPolish(page.Window.window), "the viewer laid out")
        return page
    }

    function openOnly(row) {
        const page = createPage()
        page.recordings = [row]
        openRow(page, row)
        return page
    }

    function openFindings() {
        const page = createPage()
        page.recordings = [findingsRow]
        const list = find(page, "recordingList")
        mouseClick(find(listRow(page, 0), "recordingRowArea"))
        verify(page.viewing, "the viewer replaces the list")
        verify(!list.visible)
        tryVerify(() => find(page, "signalRows").visible, 10000, "the recording opens")
        verify(waitForPolish(page.Window.window), "the viewer laid out")
        return page
    }

    function guessed(page) {
        tryVerify(() => !page.importGuessing && !Bridge.recordingImport.busy, 10000,
                  "the guess ends")
        return find(page, "guessPreview")
    }

    function openExport(page) {
        find(page, "exportButton").clicked()
        const panel = find(page, "exportPanel")
        tryVerify(() => panel.visible, 2000, "the panel opens")
        return panel
    }

    function growWindow(page) {
        const win = page.Window.window
        const size = [win.width, win.height]
        win.width = page.width
        win.height = page.height
        verify(waitForPolish(win), "the grown window laid out")
        return () => { win.width = size[0]; win.height = size[1] }
    }

    function panedChart(page) {
        const chart = find(page, "chart")
        tryVerify(() => chart.drawn && chart.drawn.panes.length === 3
                        && page.paneBoxes.length === 3, 5000, "three panes drawn")
        return chart
    }

    function inPlot(chart, i, share) {
        const p = chart.drawn.panes[i]
        return { x: Math.round(chart.x + chart.drawn.left + chart.drawn.plotW / 2),
                 y: Math.round(chart.y + p.top + p.h * (share === undefined ? 0.5 : share)) }
    }

    function rowOf(page, name) {
        const rows = find(page, "signalRows")
        const at = rows.model.findIndex(s => s.name === name)
        verify(at >= 0, "no row " + name)
        tryVerify(() => rows.itemAtIndex(at) !== null, 2000, "the row has a delegate")
        return { item: rows.itemAtIndex(at), index: rows.model[at].index }
    }

    function spanned(page, a, b) {
        page.cursorsPart.setCursor(a)
        page.cursorsPart.setCursorB(b)
        tryVerify(() => Object.keys(page.spanStats).length > 0, 5000, "the statistics arrive")
    }

    function sizesIn(panel) {
        tryVerify(() => panel.sizes.length >= 3, 10000, "the sizes come back")
    }

    function restoreExportChoices(panel) {
        panel.rowChoice = "sweep"
        panel.customText = ""
    }

    function storedViews() {
        const store = Qt.createQmlObject("import QtCore; Settings { category: \"recordings\" }", testCase)
        store.sync()
        const text = String(store.value("views", "{}"))
        store.destroy()
        return text
    }

    function setStoredViews(text) { setStored("views", text) }

    function valuesRecording(name, frames, spacingUs, header, rows, profile) {
        const folder = Harness.writeFramesRecording(name, frames, spacingUs)
        verify(folder !== "", "the folder is made")
        verify(Harness.writeScratchFile(name + "/events.log", header).toString() !== "")
        verify(Harness.writeScratchFile(name + "/signals.csv", rows.join("\n") + "\n").toString() !== "")
        return { title: name, uri: "replay://x?profile=" + profile, source: "", folder: folder,
                 profile: profile }
    }

    function swingRecording(name, shiftMs, plus, unit) {
        const header = "ecuio session recording, format 2 (ADR-0049)\n"
                       + "started  2026-11-03 09:00:00.000 (local time)\n"
                       + "profile  test\n"
                       + "signal  RPM,number," + unit + ",0,1\n"
                       + "\n00:10:01.000  +601.000  end  test: 0 frames, 0 values, 0 records "
                       + "dropped, 0 notes dropped\n"
        const rows = ["host_us,signal,value,unit"]
        let t = 1000
        for (let k = 0; t < 600000; ++k) {
            const v = Math.round(2500 + 1500 * Math.sin(t / 7000) + 300 * Math.sin(t / 900)) + plus
            rows.push(((t + shiftMs) * 1000) + ",RPM," + v + "," + unit)
            t += k % 3 === 0 ? 333 : 250
        }
        return valuesRecording(name, 1, 10000, header, rows, "test")
    }

    function swingCompared(name) {
        const here = swingRecording(name, 0, 0, "rpm")
        const higher = swingRecording(name + "-higher", 0, 100, "rpm")
        const page = createPage()
        page.recordings = [higher, here]
        openRow(page, here)
        const picks = {}
        picks[page.shownSignals.find(s => s.name === "RPM").index] = true
        page.plotted = picks
        page.comparePart.compareWith(higher)
        tryVerify(() => page.compareAligned, 10000, "the compared recording opens")
        compare(page.compareOffsetMs, 0)
        page.cursorsPart.showAll()
        return page
    }

    function differenceRead(page) {
        tryVerify(() => {
            page.seriesPart.series(400)
            return page.difference !== null && page.difference.key === page.differenceWanted.key
        }, 10000, "the view's difference is read")
    }

    readonly property var twiceRow: ({
        title: "2026-11-11 09:00:00 · Twice", uri: "", folder: Harness.recordingFixtures + "/pull-twice",
        source: "", profile: "test" })

    readonly property var startEarlyRow: ({
        title: "2026-11-06 09:00:00 · Start early", uri: "replay://s?profile=test",
        folder: Harness.recordingFixtures + "/start-early", source: "", profile: "test" })

    readonly property var startLateRow: ({
        title: "2026-11-06 10:00:00 · Start late", uri: "replay://t?profile=test",
        folder: Harness.recordingFixtures + "/start-late", source: "", profile: "test" })

    function vehicleBook(baseline) {
        const entry = (id, label, folder) => ({
            id: id, label: label, vinKey: "", uri: "", plotted: [], unplotted: [],
            picks: [], own: "", baseline: folder })
        return { salt: "", picked: "v1",
                 list: [entry("v1", "Daily driver", baseline), entry("v2", "Weekend car", "")] }
    }

    function openRow(page, row) {
        page.openPart.open(row)
        tryVerify(() => find(page, "recordingInfo").visible, 10000, "the recording opens")
        verify(waitForPolish(page.Window.window), "the viewer laid out")
    }
}
