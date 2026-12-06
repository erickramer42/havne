
import QtQuick
import QtTest
import App
import AppTest

RecordingsKit {
    id: testCase
    name: "Recordings"

    function test_openShowsTheViewer() {
        const page = openFindings()
        compare(find(page, "openedTitle").text, findingsRow.title)
        compare(find(page, "signalRows").count, 1)
        verify(page.plotted[0], "RPM, ranked, is plotted")
        compare(page.viewT0, 0)
        compare(page.viewT1, 20000)
        const series = page.seriesPart.series(400)
        compare(series.length, 1)
        compare(series[0].row, 0)
        verify(series[0].columns.lows.length > 0)
        compare(find(page, "checkSummary").text, "Frames check: 8 findings")
        compare(find(page, "findingList").count, 8)
        verify(find(page, "recordingInfo").text.indexOf("20 s long") === 0,
               find(page, "recordingInfo").text)

        page.cursorsPart.togglePlotted(0)
        compare(page.seriesPart.series(400).length, 0)
    }

    function test_theValuesCanComeFromTheFramesThroughAProfile() {
        const page = openFindings()
        const choice = find(page, "decodeChoice")
        verify(choice.visible)
        compare(choice.currentIndex, 0, "as recorded")
        const obd2 = choice.indexOfValue("obd2")
        verify(obd2 > 0, "obd2 is offered")
        verify(choice.indexOfValue("mock") > 0, "so is the mock")
        compare(choice.indexOfValue("signals.json"), -1, "it has no file of its own")
        choice.activated(obd2)
        const info = find(page, "recordingInfo")
        tryVerify(() => info.visible
                  && info.text.indexOf("values decoded from its frames through obd2") > 0,
                  10000, "the frames open")
        compare(choice.currentIndex, obd2)
        compare(find(page, "signalRows").count, 1)
        verify(page.seriesPart.series(400).length === 1, "RPM is plotted")
        choice.activated(0)
        tryVerify(() => info.visible && info.text.indexOf("values decoded") < 0,
                  10000, "signals.csv again")
        compare(choice.currentIndex, 0)
    }

    function test_theCursorReadsTheValuesAtItsTime() {
        const page = openFindings()
        compare(find(page, "cursorTime").text, "Click for values · drag to pan · wheel to zoom · double-click a pane to enlarge it")
        const row = find(page, "signalRows").itemAtIndex(0)
        compare(find(row, "cursorValue").text, "—")
        page.cursorsPart.setCursor(5000)
        compare(find(page, "cursorTime").text, "At 5.0 s")
        const at = page.readout[0]
        verify(at.atMs >= 0 && at.atMs <= 5000, "the sample in force: " + at.atMs)
        compare(find(row, "cursorValue").text, page.formatPart.valueText(Number(at.text), 0, "rpm"))
        compare(page.seriesPart.series(400)[0].labelValue, Number(at.text), "the label shows it too")
    }

    function test_aTapSnapsToTheNearestSample() {
        const page = openEarly()
        const sigs = find(page, "signalRows").model
        const rpm = sigs.find(s => s.name === "RPM").index
        const throttle = sigs.find(s => s.name === "Throttle").index
        page.plotted = ({ [rpm]: true, [throttle]: true })
        compare(page.cursorsPart.snapped(1140), 1100)
        compare(page.cursorsPart.snapped(1160), 1200)
        page.cursorsPart.setView(0, 4000)
        page.cursorsPart.setCursor(page.cursorsPart.snapped(1160))
        compare(page.readout[rpm].atMs, 1200)
        const labelMs = row => page.seriesPart.series(400).find(s => s.row === row).labelMs
        compare(labelMs(rpm), 1200, "RPM's dot on its sample, at the cursor")
        compare(labelMs(throttle), 1101, "Throttle's on its own, 99 ms behind")
        page.cursorsPart.setView(2000, 4000)
        verify(isNaN(labelMs(rpm)), "no dot for a cursor out of view")
        page.plotted = ({})
        compare(page.cursorsPart.snapped(1160), 1160)
    }

    function test_theCursorsStripFoldsAwayAndBack() {
        const page = openFindings()
        page.height = 600
        page.stripFolded = false
        page.refreshPart.toggleMaximized()
        verify(page.chartMaximized, "maximized")
        page.cursorsPart.setCursor(5000)
        const strip = find(page, "cursorStrip")
        const fold = find(page, "stripFold")
        const chart = find(page, "chart")
        tryVerify(() => strip.visible && fold.visible, 2000, "a cursor: its values beside the chart")
        verify(waitForPolish(page.Window.window), "laid out")
        const open = chart.shownW
        compare(fold.Accessible.name, "Hide the values at the cursor")

        mouseClick(fold)
        verify(page.stripFolded, "folded, and kept")
        verify(!strip.visible, "the strip gives way")
        verify(fold.visible, "its tab stays to open it again")
        tryVerify(() => chart.shownW > open + 60, 2000,
                  "the plot has the width: " + chart.shownW + " against " + open)
        compare(fold.Accessible.name, "Show the values at the cursor")

        mouseClick(fold)
        verify(!page.stripFolded)
        tryVerify(() => strip.visible && chart.shownW === open, 2000, "the strip is back")
        page.refreshPart.toggleMaximized()
        page.height = 900
    }

    function test_theViewersChartIsInPanesByUnit() {
        const page = openEarly()
        const chart = panedChart(page)
        const l = chart.drawn
        compare(l.panes.map(p => p.label).join("|"), "rpm|%|°C")
        verify(l.panes.every(p => p.axis && p.ticks.length >= 2), "an axis each")
        verify(l.left > 0, "the axes' column")
        compare(l.seams.length, 2)
        verify(find(page, "paneSeam_1").visible)
        verify(find(page, "paneAxis_2").visible)
        const rows = {}
        for (const s of find(page, "signalRows").model)
            rows[s.index] = s
        for (const tr of l.traces)
            compare(l.panes[tr.pane].label, rows[tr.row].unit, rows[tr.row].name + " in its unit's pane")
        page.comparePart.compareWith(lateRow)
        tryVerify(() => page.compareAligned && chart.drawn
                        && chart.drawn.traces.some(t => t.dash !== undefined), 10000, "the compare drawn")
        for (const tr of chart.drawn.traces.filter(t => t.dash !== undefined))
            compare(chart.drawn.panes[tr.pane].label, rows[tr.row].unit, "a compared trace in its namesake's pane")
    }

    function atTime(page, chart, t) {
        return Math.round(chart.x + chart.drawn.left
                          + (t - page.viewT0) / (page.viewT1 - page.viewT0) * (chart.drawn.plotW - 1))
    }

    function test_aShiftClickPlacesTheSecondCursorAndAClickKeepsIt() {
        const page = openEarly()
        const restore = growWindow(page)
        try {
            const frame = find(page, "chartFrame")
            const chart = panedChart(page)
            const y = inPlot(chart, 0).y
            mouseClick(frame, atTime(page, chart, 5000), y, Qt.LeftButton, Qt.ShiftModifier)
            verify(page.hasCursor, "with no first cursor it places that")
            verify(!page.hasCursorB)
            compare(page.cursorMs % 100, 0, "on a sample")

            mouseClick(frame, atTime(page, chart, 20000), y, Qt.LeftButton, Qt.ShiftModifier)
            verify(page.hasCursorB, "the second")
            const b = page.cursorBMs
            compare(b % 100, 0, "on a sample")
            verify(Math.abs(b - 20000) < 300, "where it was clicked: " + b)

            wait(Application.styleHints.mouseDoubleClickInterval + 50)
            mouseClick(frame, atTime(page, chart, 10000), y)
            verify(Math.abs(page.cursorMs - 10000) < 300, "the first moved: " + page.cursorMs)
            compare(page.cursorBMs, b, "the second stays")
        } finally {
            restore()
        }
    }

    function test_theSpanReadsItsStatistics() {
        const page = openEarly()
        spanned(page, 1000, 3000)
        compare(find(page, "spanText").text, "A 1.0 s to B 3.0 s · 2.0 s")
        verify(find(page, "spanLine").visible)
        const rpm = rowOf(page, "RPM")
        compare(find(rpm.item, "cursorValue").text, grouped(2001) + " rpm")
        tryCompare(find(rpm.item, "cursorBValue"), "text", grouped(1982) + " rpm")
        tryCompare(find(rpm.item, "cursorDelta"), "text", "-19 rpm")

        const table = find(page, "spanStats")
        tryVerify(() => table.visible, 2000, "the table shows with a span")
        const row = find(table, "statRow_" + rpm.index)
        compare(find(row, "statChange").text, "-19 rpm")
        compare(find(row, "statLow").text, grouped(1982) + " rpm")
        compare(find(row, "statHigh").text, grouped(2012) + " rpm")
        compare(find(row, "statMean").text, grouped(2003) + " rpm")
        compare(find(row, "statRate").text, decimal(-9.5, 1) + " rpm/s")
        const up = page.textsPart.changeText(12.5, 1, "kPa")
        compare(up, "+" + decimal(12.5, 1) + " kPa")

        const vin = rowOf(page, "VIN")
        compare(find(vin.item, "cursorDelta").text, "")
        compare(findChild(table, "statRow_" + vin.index), null, "text isn't in the table")
        page.cursorsPart.togglePlotted(rpm.index)
        tryVerify(() => findChild(table, "statRow_" + rpm.index) === null, 2000,
                  "the table is the plotted signals")
        compare(find(rpm.item, "cursorDelta").text, "-19 rpm", "the row keeps its change")
    }

    function test_clearRemovesTheSecondCursorAndZoomGoesToTheSpan() {
        const page = openEarly()
        spanned(page, 10000, 20000)
        const zoom = find(page, "zoomToSpan")
        tryVerify(() => zoom.visible, 2000, "the buttons show")
        mouseClick(zoom)
        fuzzyCompare(page.viewT0, 9500, 0.5, "the span with a margin")
        fuzzyCompare(page.viewT1, 20500, 0.5)
        page.cursorsPart.askSpanStats()
        mouseClick(find(page, "clearSpan"))
        verify(!page.hasCursorB, "the second has gone")
        compare(page.cursorMs, 10000, "the first stays")
        verify(!find(page, "spanLine").visible)
        verify(!find(page, "spanStats").visible)
        wait(200)
        compare(Object.keys(page.spanStats).length, 0, "an answer on its way is dropped")
    }

    function dragAcross(frame, x, y, dx, modifiers) {
        mousePress(frame, x, y, Qt.LeftButton, modifiers)
        const parts = 8
        for (let k = 1; k <= parts; ++k)
            mouseMove(frame, x + dx * k / parts, y, 10, Qt.LeftButton, modifiers)
        mouseRelease(frame, x + dx, y, Qt.LeftButton, modifiers)
    }

    function test_aHandleMovesItsCursor() {
        const page = openEarly()
        const restore = growWindow(page)
        try {
            const frame = find(page, "chartFrame")
            const chart = panedChart(page)
            const a = find(page, "cursorHandleA")
            const b = find(page, "cursorHandleB")
            verify(!a.visible && !b.visible, "none before a cursor")
            spanned(page, 10000, 20000)
            tryVerify(() => a.visible && b.visible, 2000, "both handles")
            compare(find(a, "handleTime").text, "10.0 s")
            compare(find(b, "handleTime").text, "20.0 s")
            verify(b.width >= 24 && b.height >= 24, "a desktop handle: " + b.width + " x " + b.height)
            fuzzyCompare(b.x + b.width / 2, atTime(page, chart, 20000), 1.5, "under its cursor")
            fuzzyCompare(b.y + b.height, chart.y + chart.drawn.top + chart.drawn.plotH + chart.drawn.axisH,
                         0.5, "at the axis's foot")

            const y = b.y + b.height - 6
            mouseClick(frame, b.x + b.width / 2, y)
            compare(page.cursorMs, 10000, "a press on a handle places no cursor")

            const samplesBefore = page.spanStats[0].samples
            const x = b.x + b.width / 2
            dragAcross(frame, x, y, atTime(page, chart, 25000) - x, Qt.NoModifier)
            verify(Math.abs(page.cursorBMs - 25000) < 300, "moved: " + page.cursorBMs)
            compare(page.cursorBMs % 100, 0, "snapped at the drop")
            compare(page.cursorMs, 10000, "the other stays")
            tryVerify(() => page.spanStats[0] !== undefined && page.spanStats[0].samples > samplesBefore,
                      5000, "the statistics follow")

            const from = b.x + b.width / 2
            dragAcross(frame, from, y, atTime(page, chart, 10000) - from, Qt.NoModifier)
            verify(!page.hasCursorB, "dropped on the first, the second goes")
            verify(!b.visible)
        } finally {
            restore()
        }
    }

    function test_theKeysStepTheCursors() {
        const page = openEarly()
        page.forceActiveFocus()
        page.cursorsPart.setCursor(1000)
        keyClick(Qt.Key_Right)
        tryCompare(page, "cursorMs", 1100, 2000, "a sample on")
        keyClick(Qt.Key_Left)
        tryCompare(page, "cursorMs", 1000, 2000, "a sample back")

        keyClick("b")
        verify(!page.arrowsMoveB, "with no second cursor B does nothing")
        page.cursorsPart.setCursorB(3000)
        keyClick("b")
        verify(page.arrowsMoveB)
        keyClick(Qt.Key_Right)
        tryCompare(page, "cursorBMs", 3100, 2000, "B moves")
        compare(page.cursorMs, 1000, "A stays")
        keyClick("b")
        verify(!page.arrowsMoveB, "back to A")

        keyClick(Qt.Key_End)
        tryCompare(page, "cursorMs", 29900, 2000, "the last sample")
        keyClick(Qt.Key_Right)
        wait(100)
        compare(page.cursorMs, 29900, "nothing past the last")
        keyClick(Qt.Key_Home)
        tryCompare(page, "cursorMs", 100, 2000, "the first sample")

        page.cursorsPart.setView(10000, 12000)
        page.cursorsPart.setCursor(11900)
        keyClick(Qt.Key_Right)
        tryCompare(page, "cursorMs", 12000, 2000, "the last sample in view")
        keyClick(Qt.Key_Right)
        tryVerify(() => page.cursorMs > 12000 && page.cursorMs <= page.viewT1 && page.viewT0 > 10000,
                  2000, "a step off the view brings it back")
        page.cursorsPart.clearCursorB()
    }

}
