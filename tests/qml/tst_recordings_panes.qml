
import QtQuick
import QtTest
import App
import AppTest

RecordingsKit {
    id: testCase
    name: "Recordings"

    function onAxis(chart, i) {
        const p = chart.drawn.panes[i]
        return { x: Math.round(chart.x + chart.drawn.left / 2), y: Math.round(chart.y + p.top + p.h / 2) }
    }

    property int clickStamp: 100000000

    function doubleClick(item, x, y) {
        clickStamp += 10000
        Harness.clickStamped(item, x, y, clickStamp)
        Harness.clickStamped(item, x, y, clickStamp + 100)
    }

    function test_theBoxesAndTheMenuFedByFilesDrawPlainText() {
        const page = openEarly()
        for (const name of ["decodeChoice", "compareChoice", "alignMarker", "alignSignal", "savedMaps"]) {
            const box = find(page, name)
            compare(box.contentItem.textFormat, Text.PlainText, name)
        }
        page.paneMenuItems = [{ text: "<b>x</b>", key: "", checked: false }]
        tryVerify(() => page.paneMenu.count === 1, 2000, "the menu has its item")
        compare(page.paneMenu.itemAt(0).contentItem.textFormat, Text.PlainText)
    }

    function test_aDecodeWhileComparingOnPullsAsksAgain() {
        const page = openFindings()
        page.recordings = [findingsRow, earlyRow]
        page.comparePart.compareWith(earlyRow)
        tryVerify(() => page.compareAligned, 10000, "the compared recording opens")
        const choice = find(page, "alignChoice")
        choice.currentIndex = choice.indexOfValue("pull")
        choice.activated(choice.currentIndex)
        tryVerify(() => page.pullsHere !== null && page.pullsThere !== null, 10000, "the pulls arrive")
        page.compareStatus = "stale"   // what the alignment says, until it is made again
        const decode = find(page, "decodeChoice")
        const obd2 = decode.indexOfValue("obd2")
        decode.activated(obd2)
        tryVerify(() => page.pullsHere === null, 10000, "the reopen clears the pulls")
        tryVerify(() => page.pullsHere !== null, 10000, "and they are asked for again")
        tryVerify(() => page.compareStatus !== "stale", 10000, "and the alignment is made again")
        verify(page.comparing, "still comparing")
    }

    function test_aFocusedBoxKeepsItsKeys() {
        const page = openEarly()
        page.forceActiveFocus()
        page.cursorsPart.setCursor(1000)
        find(page, "compareButton").clicked()
        const choice = find(page, "compareChoice")
        verify(waitForPolish(page.Window.window), "the controls are laid out")
        verify(choice.visible, "the box is shown")
        choice.forceActiveFocus()
        verify(choice.activeFocus, "the box has the focus")
        keyClick(Qt.Key_Right)
        tryVerify(() => page.cursorMs > 1000, 2000, "Right steps the cursor beside a focused box")
        page.cursorsPart.setCursor(1000)
        keyClick(Qt.Key_End)
        verify(page.comparing, "End went to the box: it picked the last recording")
        keyClick(Qt.Key_Home)
        keyClick("b")
        compare(page.cursorMs, 1000, "the cursor stayed")
        verify(!page.arrowsMoveB, "B did nothing to the cursors")
        const before = page.maximizedTall
        keyClick("f")
        compare(page.maximizedTall, before, "F didn't maximize the chart")
        page.comparePart.stopComparing()
        compare(page.comparing, false, "the comparison is stopped")
    }

    function test_aPressInThePlotTakesTheKeysBackFromABox() {
        const page = openFindings()
        const restore = growWindow(page)
        try {
            const chart = find(page, "chart")
            tryVerify(() => chart.drawn !== null, 5000, "the chart is drawn")
            const choice = find(page, "decodeChoice")
            tryVerify(() => choice.visible && choice.width > 0, 2000, "the box shows")
            mouseClick(choice)
            tryVerify(() => choice.popup.opened, 2000, "the box opens")
            verify(choice.activeFocus, "a mouse press gives the box the focus")
            choice.popup.close()
            tryVerify(() => !choice.popup.opened, 2000, "and closes")
            const frame = find(page, "chartFrame")
            const at = inPlot(chart, 0)
            mouseClick(frame, at.x, at.y)
            verify(!choice.activeFocus, "the press took the focus back")
            const placed = page.cursorMs
            verify(!isNaN(placed), "the press placed the cursor")
            keyClick(Qt.Key_Right)
            tryVerify(() => page.cursorMs > placed, 2000, "Right steps the cursor")
            const stepped = page.cursorMs
            keyClick(Qt.Key_Home)
            tryVerify(() => page.cursorMs < stepped, 2000, "so does Home")
        } finally {
            restore()
        }
    }

    function test_theSpanGoesAtAnOpenAndFollowsTheUnits() {
        const page = openEarly()
        spanned(page, 1500, 3000)
        const coolant = rowOf(page, "Coolant")
        tryCompare(find(coolant.item, "cursorDelta"), "text", "0 °C")
        const before = page.statsAsk
        Bridge.unitSystem = 1
        tryVerify(() => page.statsAsk !== before && page.spanStats[coolant.index] !== undefined
                        && page.spanStats[coolant.index].unit === "°F", 5000, "asked again in °F")
        tryCompare(find(rowOf(page, "Coolant").item, "cursorBValue"), "text", "190 °F", 2000,
                   "the second cursor's too")
        page.openPart.open(lateRow)
        tryVerify(() => find(page, "signalRows").visible && !page.hasCursor, 10000, "the new open")
        verify(!page.hasCursorB)
        compare(Object.keys(page.spanStats).length, 0)
    }

    function test_aPanesRangeZoomsPansAndComesBack() {
        const page = openEarly()
        const restore = growWindow(page)
        try {
            const frame = find(page, "chartFrame")
            const chart = panedChart(page)
            const auto = chart.drawn.panes[1]
            const at = inPlot(chart, 1, 0.25)
            const span = page.viewT1 - page.viewT0
            fuzzyCompare(page.cursorsPart.timeAt(chart.x + chart.drawn.left), page.viewT0, 1e-6, "the plot's left edge")
            fuzzyCompare(page.cursorsPart.timeAt(chart.x + chart.drawn.left + chart.drawn.plotW - 1), page.viewT1, 1e-6,
                         "its right edge")
            mouseWheel(frame, at.x, at.y, 0, 120, Qt.NoButton, Qt.ControlModifier)
            const zoomed = page.paneRanges["unit %"]
            verify(zoomed, "the % pane's range is the user's")
            fuzzyCompare(zoomed.vMax - zoomed.vMin, 0.8 * (auto.vMax - auto.vMin), 1e-6, "one notch in")
            const v = ChartLayout.valueAt(auto, at.y - chart.y)
            fuzzyCompare(ChartLayout.valueAt({ top: auto.top, h: auto.h, vMin: zoomed.vMin, vMax: zoomed.vMax },
                                             at.y - chart.y), v, 1e-6, "about the pointer")
            compare(page.viewT1 - page.viewT0, span, "the time stays")
            compare(page.paneRanges["unit rpm"], undefined, "the other panes stay automatic")
            tryVerify(() => chart.drawn.panes[1].manual, 2000, "drawn with it")

            const axis = onAxis(chart, 1)
            mousePress(frame, axis.x, axis.y)
            for (let dy = 5; dy <= 40; dy += 5)
                mouseMove(frame, axis.x, axis.y + dy, 10)
            mouseRelease(frame, axis.x, axis.y + 40)
            const panned = page.paneRanges["unit %"]
            fuzzyCompare(panned.vMin - zoomed.vMin, 40 / auto.h * (zoomed.vMax - zoomed.vMin), 1e-6,
                         "panned by the drag's share of the pane")
            compare(page.viewT1 - page.viewT0, span, "an axis drag moves no time")

            doubleClick(frame, axis.x, axis.y)
            compare(page.paneRanges["unit %"], undefined, "automatic again")
            verify(!page.chartMaximized, "an axis's double click maximizes nothing")
            verify(!page.hasCursor, "a tap on the axes places no cursor")

            mouseWheel(frame, at.x, at.y, 0, 120)
            verify(page.viewT1 - page.viewT0 < span, "a plain wheel zooms the time")
            compare(Object.keys(page.paneRanges).length, 0, "and no range")

            mouseWheel(frame, at.x, at.y, 0, 120, Qt.NoButton, Qt.ControlModifier)
            verify(page.paneRanges["unit %"], "set again")
            Bridge.unitSystem = 1
            compare(Object.keys(page.paneRanges).length, 0, "new units drop it")
            Bridge.unitSystem = 0
            mouseWheel(frame, at.x, at.y, 0, 120, Qt.NoButton, Qt.ControlModifier)
            verify(page.paneRanges["unit %"], "and again")
            page.openPart.backToList()
            page.openPart.open(earlyRow)
            tryVerify(() => find(page, "signalRows").visible, 10000, "open again")
            compare(Object.keys(page.paneRanges).length, 0, "a range lasts while the recording is open")
        } finally {
            restore()
        }
    }

    function test_aSeamsDragIsKeptAndADoubleClickEvensIt() {
        const page = openEarly()
        const restore = growWindow(page)
        try {
            const frame = find(page, "chartFrame")
            const chart = panedChart(page)
            const before = chart.drawn.panes.map(p => p.h)
            const keys = chart.drawn.panes.map(p => p.key)
            const seam = find(page, "paneSeam_0")
            const at = seam.mapToItem(frame, seam.width / 2, seam.height / 2)
            const writes = createTemporaryObject(spyComponent, testCase, { target: page.viewerSettings })
            mousePress(frame, at.x, at.y)
            for (let dy = 5; dy <= 30; dy += 5)
                mouseMove(frame, at.x, at.y + dy, 10)
            compare(writes.count, 0, "nothing is written while the seam is held")
            mouseRelease(frame, at.x, at.y + 30)
            tryVerify(() => page.panesPart.heightsNow === null && writes.count > 0, 2000, "written at the release")
            compare(writes.count, 1, "one write for the whole drag")
            compare(Object.keys(page.viewEntry.heights).join("|"), keys.join("|"), "the sizes kept by pane key")
            tryVerify(() => Math.abs(chart.drawn.panes[0].h - before[0] - 30) < 0.5, 2000,
                      "the upper pane 30 px taller: " + JSON.stringify(chart.drawn.panes.map(p => p.h)))
            fuzzyCompare(chart.drawn.panes[1].h, before[1] - 30, 0.5, "the lower one shorter")
            fuzzyCompare(chart.drawn.panes[2].h, before[2], 0.5, "the third untouched")
            const store = Qt.createQmlObject("import QtCore; Settings { category: \"recordings\" }", testCase)
            tryVerify(() => { store.sync(); return String(store.value("views", "")).indexOf("\"heights\"") >= 0 },
                      3000, "written to the store, with the recording")
            verify(String(store.value("views", "")).indexOf("\"shares\"") < 0, "no shares are written")
            store.destroy()

            mousePress(frame, at.x, at.y + 30)
            for (let dy = 5; dy <= 25; dy += 5)
                mouseMove(frame, at.x, at.y + 30 - dy, 10)
            tryVerify(() => Math.abs(chart.drawn.panes[0].h - before[0] - 5) < 0.5, 2000, "the seam follows the pointer")
            keyClick(Qt.Key_Escape)
            mouseRelease(frame, at.x, at.y + 5)
            tryVerify(() => Math.abs(chart.drawn.panes[0].h - before[0] - 30) < 0.5, 2000, "Esc puts the old sizes back")
            compare(writes.count, 1, "and writes nothing")

            const evenAt = seam.mapToItem(frame, seam.width / 2, seam.height / 2)
            doubleClick(frame, evenAt.x, evenAt.y)
            compare(Object.keys(page.panesPart.heights).length, 0, "evened")
            verify(!page.chartMaximized, "a seam's double click maximizes nothing")
            tryVerify(() => Math.abs(chart.drawn.panes[0].h - chart.drawn.panes[1].h) < 0.5, 2000, "even")
        } finally {
            page.panesPart.resetHeights()
            restore()
        }
    }

    function test_anOldLayoutIsReadAndItsFirstDragWritesTheNewOne() {
        const shares = [3, 1, 1]
        setStoredViews(JSON.stringify({ "pull-early": { used: 1, shares: { "3": shares } } }))
        const page = openEarly()
        const restore = growWindow(page)
        try {
            const chart = panedChart(page)
            const sum = chart.drawn.panes.reduce((a, p) => a + p.h, 0)
            const want = ChartLayout.paneHeights(shares, 3, sum, ChartLayout.paneMinH)
            verify(want[0] > want[1], "the room is big enough to tell 3 to 1 from even")
            chart.drawn.panes.forEach((p, i) => fuzzyCompare(p.h, want[i], 0.5, "pane " + i + " as the old shares say"))
            const seam = find(page, "paneSeam_0")
            const frame = find(page, "chartFrame")
            const at = seam.mapToItem(frame, seam.width / 2, seam.height / 2)
            mousePress(frame, at.x, at.y)
            for (let dy = 5; dy <= 30; dy += 5)
                mouseMove(frame, at.x, at.y - dy, 10)
            mouseRelease(frame, at.x, at.y - 30)
            tryVerify(() => page.viewEntry.heights !== undefined, 2000, "the first drag writes the sizes by pane")
            compare(page.viewEntry.shares && Object.keys(page.viewEntry.shares).length, 0, "and drops the old shares")
            tryVerify(() => Math.abs(chart.drawn.panes[0].h - want[0] + 30) < 0.5, 2000, "the upper pane 30 px shorter")
            fuzzyCompare(chart.drawn.panes[1].h, want[1] + 30, 0.5, "the lower one taller")
            fuzzyCompare(chart.drawn.panes[2].h, want[2], 0.5, "the third as the old shares had it")
        } finally {
            page.panesPart.resetHeights()
            restore()
        }
    }

    function test_aBadNewKeyCostsOnlyItself() {
        setStoredViews(JSON.stringify({ "pull-early": { used: 1, assign: { RPM: "own:1" },
                                                        heights: { "unit rpm": "wide" }, order: 7, closed: { a: 1 } } }))
        const page = openEarly()
        const restore = growWindow(page)
        try {
            const chart = panedChart(page)
            compare(page.viewAssign.RPM, "own:1", "the pane the person gave stays")
            compare(chart.drawn.panes[0].key, "own:1", "and is drawn")
            fuzzyCompare(chart.drawn.panes[0].h, chart.drawn.panes[1].h, 0.5, "the bad sizes are left out")
        } finally {
            restore()
        }
    }

    Component {
        id: spyComponent
        SignalSpy { signalName: "viewsChanged" }
    }

    function test_theViewStaysInsideTheRecording() {
        const page = openFindings()
        page.cursorsPart.setView(-5000, 1000)
        compare(page.viewT0, 0)
        const frame = find(page, "chartFrame")
        page.cursorsPart.setView(0, 4000)
        const win = frame.Window.window
        const size = [win.width, win.height]
        win.width = page.width
        win.height = page.height
        tryVerify(() => win.width >= page.width && win.height >= page.height, 5000,
                  "the window grown: " + win.width + "x" + win.height)
        verify(waitForPolish(win), "the grown window laid out")
        const x = frame.width / 2, y = frame.height / 2
        const at = frame.mapToItem(null, x, y)
        verify(x > 200 && at.x < win.width && at.y < win.height,
               "the press lands on the chart: " + frame.width + "x" + frame.height
               + " at " + at.x + "," + at.y + " in " + win.width + "x" + win.height)
        const pan = find(frame, "chartPan")
        let panned = false
        const seen = () => { if (pan.active) panned = true }
        pan.activeChanged.connect(seen)
        mousePress(frame, x, y)
        for (let dx = 10; dx <= 200; dx += 10)
            mouseMove(frame, x - dx, y, 10)
        mouseRelease(frame, x - 200, y)
        pan.activeChanged.disconnect(seen)
        verify(page.viewT0 > 0, "dragged later: " + page.viewT0
               + (panned ? ", the drag went active" : ", the drag never went active"))
        verify(!page.hasCursor, "a drag places no cursor")
        mouseClick(frame, x, y)
        verify(page.cursorMs > page.viewT0 && page.cursorMs < page.viewT1,
               "a tap places the cursor in view: " + page.cursorMs)
        const first = find(page, "signalRows").model.find(s => !s.isText && page.plotted[s.index] === true)
        compare(page.readout[first.index].atMs, page.cursorMs,
                "the tap lands on a sample of the first signal plotted")
        compare(page.viewT1 - page.viewT0, 4000)
        mouseWheel(frame, x, y, 0, 120)
        verify(page.viewT1 - page.viewT0 < 4000, "zoomed in: " + (page.viewT1 - page.viewT0))
        mouseClick(find(page, "zoomAll"))
        compare(page.viewT1 - page.viewT0, 20000)
        page.cursorsPart.setView(4000, 8000)
        mouseWheel(frame, x, y, 120, 0)
        compare(page.viewT0, 4000, "a sideways scroll leaves the view")
        compare(page.viewT1, 8000)
        for (let i = 0; i < 4; ++i)
            mouseWheel(frame, x, y, 0, 30)
        fuzzyCompare(page.viewT1 - page.viewT0, 4000 * 0.8, 1, "four quarters of a notch: one notch's zoom")
        win.width = size[0]
        win.height = size[1]
    }

    function test_theTracesAreTheShapesUnderThePagesMarks() {
        const page = openFindings()
        const chart = find(page, "chart")
        tryVerify(() => chart.drawn && chart.drawn.traces.some(t => t.pieces.length > 0),
                  5000, "drawn with the samples")
        const l = chart.drawn
        const shape = find(chart, "chartTraces")
        const marks = find(chart, "chartMarks")
        verify(marks.visible, "the page has marks")
        const kids = chart.children
        verify(kids.indexOf(marks) > kids.indexOf(shape), "the marks over the traces")
        let points = 0
        for (let i = 0; i < l.traces.length; ++i) {
            const tr = l.traces[i]
            const set = chart.tracePaths[i]
            const lines = tr.pieces.filter(p => !p.band)
            const bands = tr.pieces.length - lines.length
            compare(set.line.pathElements[0].paths.length, lines.length, "trace " + i + "'s lines")
            compare(set.edge.pathElements[0].paths.length, 2 * bands, "trace " + i + "'s band edges")
            compare(set.fill.pathElements[0].paths.length, bands, "trace " + i + "'s band fills")
            if (lines.length > 0) {
                verify(Qt.colorEqual(set.line.strokeColor, Theme.seriesColor(tr.slot)),
                       "trace " + i + " in its row's color")
                const drawn = set.line.pathElements[0].paths[0]
                compare(drawn.length, lines[0].points.length)
                compare(drawn[0].x, lines[0].points[0].x)
                compare(drawn[0].y, lines[0].points[0].y)
                points += drawn.length
            }
            if (bands > 0) {
                const band = tr.pieces.filter(p => p.band)[0]
                verify(Qt.colorEqual(set.edge.strokeColor, Theme.seriesColor(tr.slot)),
                       "trace " + i + "'s band edges in its row's color")
                const edge = set.edge.pathElements[0].paths[0]
                compare(edge.length, band.top.length)
                compare(edge[0].x, band.top[0].x)
                compare(edge[0].y, band.top[0].y)
                points += edge.length
            }
        }
        verify(points > 0, "some trace drawn")
    }

    function labelAt(page, frame, row) {
        tryVerify(() => page.panesPart.labelBoxes.some(b => b.row === row), 5000, "row " + row + "'s label is drawn")
        const grip = find(page, "paneLabelGrip_" + page.panesPart.labelBoxes.findIndex(b => b.row === row))
        return grip.mapToItem(frame, 14, grip.height / 2)
    }

    function paneKeyOf(chart, row) {
        const tr = chart.drawn.traces.find(t => t.row === row)
        return chart.drawn.panes[tr.pane].key
    }

    function dragPath(item, from, to, touch, holdMs) {
        const steps = 12
        const at = k => ({ x: from.x + (to.x - from.x) * k / steps, y: from.y + (to.y - from.y) * k / steps })
        if (touch) {
            const seq = touchEvent(item)
            seq.press(0, item, from.x, from.y).commit()
            if (holdMs)
                wait(holdMs)
            for (let k = 1; k <= steps; ++k)
                seq.move(0, item, at(k).x, at(k).y).commit()
            seq.release(0, item, to.x, to.y).commit()
            return
        }
        mousePress(item, from.x, from.y)
        for (let k = 1; k <= steps; ++k)
            mouseMove(item, at(k).x, at(k).y, 10)
        mouseRelease(item, to.x, to.y)
    }

    function test_aLabelDraggedOntoAPaneJoinsIt_data() {
        return [{ tag: "mouse", touch: false }, { tag: "touch", touch: true }]
    }

    function test_aLabelDraggedOntoAPaneJoinsIt(data) {
        const page = openEarly()
        const restore = growWindow(page)
        try {
            const frame = find(page, "chartFrame")
            const chart = panedChart(page)
            const coolant = rowOf(page, "Coolant").index
            const rpmKey = chart.drawn.panes[0].key
            const span = page.viewT1 - page.viewT0
            const mark = find(page, "paneDropMark")
            let marked = false
            const seen = () => { if (mark.visible) marked = true }
            mark.visibleChanged.connect(seen)
            dragPath(frame, labelAt(page, frame, coolant), inPlot(chart, 0), data.touch)
            mark.visibleChanged.disconnect(seen)
            verify(marked, "the pane under the drag was marked")
            verify(!mark.visible, "and the mark goes with the drop")
            tryVerify(() => chart.drawn.panes.length === 2, 5000, "two panes left")
            compare(paneKeyOf(chart, coolant), rpmKey, "the coolant joined the rpm pane")
            compare(page.panesPart.assignRows()[coolant], rpmKey, "kept for the recording")
            compare(page.viewT1 - page.viewT0, span, "a label's drag moves no time")

            dragPath(frame, labelAt(page, frame, coolant), { x: inPlot(chart, 0).x, y: chart.y - 2 }, data.touch)
            compare(page.panesPart.assignRows()[coolant], rpmKey, "a drop off the panes changes nothing")
        } finally {
            restore()
        }
    }

    function test_aRowsGripDroppedOnAPaneMovesIt_data() {
        return [{ tag: "mouse", touch: false }, { tag: "touch", touch: true }]
    }

    function test_aRowsGripDroppedOnAPaneMovesIt(data) {
        const page = openEarly()
        const restore = growWindow(page)
        try {
            const chart = panedChart(page)
            const throttle = rowOf(page, "Throttle")
            const button = find(throttle.item, "paneButton")
            const from = button.mapToItem(page, button.width / 2, button.height / 2)
            const target = chart.drawn.panes[2].key
            const to = chart.mapToItem(page, chart.drawn.left + chart.drawn.plotW / 2,
                                       chart.drawn.panes[2].top + chart.drawn.panes[2].h / 2)
            find(button, "paneDragArea").pressAndHoldInterval = 100
            dragPath(page, from, to, data.touch, data.touch ? 250 : 0)
            tryVerify(() => chart.drawn.panes.length === 2, 5000, "two panes left")
            compare(paneKeyOf(chart, throttle.index), target, "the throttle joined the temperature pane")
            verify(!page.paneMenu.opened, "a drag opens no menu")
            mousePress(button)
            verify(button.down, "the grip's press shows on its button")
            mouseRelease(button)
            tryVerify(() => page.paneMenu.opened, 2000, "a click on the grip still opens the menu")
            page.paneMenu.close()
        } finally {
            restore()
        }
    }

    function test_aTouchFlickUpFromARowsGripLeavesItsPane() {
        const page = openEarly()
        const restore = growWindow(page)
        try {
            const chart = panedChart(page)
            const throttle = rowOf(page, "Throttle")
            const before = paneKeyOf(chart, throttle.index)
            const button = find(throttle.item, "paneButton")
            const from = button.mapToItem(page, button.width / 2, button.height / 2)
            const p = chart.drawn.panes[2]
            const onChart = chart.mapFromItem(page, from.x, 0)
            const to = { x: from.x, y: chart.mapToItem(page, 0, p.top + p.h / 2).y }
            verify(page.panesPart.dropPaneAt(onChart.x, p.top + p.h / 2) === 2, "the flick ends over a pane")
            dragPath(page, from, to, true, 0)
            verify(!page.paneMenu.opened, "a flick opens no menu")
            compare(page.panesPart.dragRow, -1, "nothing held")
            compare(paneKeyOf(chart, throttle.index), before, "a flick up or down is the list's")
        } finally {
            restore()
        }
    }

    function test_aDropFindsItsPaneByKeyAfterARepaint() {
        const page = openEarly()
        const restore = growWindow(page)
        try {
            const chart = panedChart(page)
            const throttle = rowOf(page, "Throttle").index
            const kept = JSON.stringify(page.viewAssign)
            const p = chart.drawn.panes[2]
            page.panesPart.dragOver(throttle, chart.mapToItem(null, chart.drawn.left + chart.drawn.plotW / 2,
                                                              p.top + p.h / 2))
            compare(page.panesPart.dropKey, p.key)
            page.panesPart.setPaneCount(1)
            tryVerify(() => chart.drawn.panes.length === 1, 5000, "the panes change under the drag")
            verify(!page.panesPart.dragEnd(throttle), "a pane no longer drawn takes nothing")
            compare(JSON.stringify(page.viewAssign), kept)
            compare(page.panesPart.dropKey, "")
        } finally {
            restore()
        }
    }

    function chooseByKeys(page, key) {
        const at = page.paneMenuItems.findIndex(i => i.key === key)
        verify(at >= 0, "the menu offers " + key + ": " + JSON.stringify(page.paneMenuItems.map(i => i.key)))
        for (let k = 0; k <= at; ++k)
            keyClick(Qt.Key_Down)
        keyClick(Qt.Key_Return)
        tryVerify(() => !page.paneMenu.opened, 2000, "the menu closes")
    }

    function test_theKeysMoveASignalAndSetThePaneCount() {
        const page = openEarly()
        const restore = growWindow(page)
        try {
            const chart = panedChart(page)
            const coolant = rowOf(page, "Coolant")
            const button = find(coolant.item, "paneButton")
            const rpmKey = chart.drawn.panes[0].key
            button.forceActiveFocus()
            keyClick(Qt.Key_Space)
            tryVerify(() => page.paneMenu.opened, 2000, "Space opens the pane menu")
            chooseByKeys(page, rpmKey)
            tryVerify(() => chart.drawn.panes.length === 2, 5000, "the keys did the drag's move")
            compare(paneKeyOf(chart, coolant.index), rpmKey)

            compare(page.paneCount, ChartLayout.paneMax, "four until the person says")
            for (const want of [3, 2, 1]) {
                button.forceActiveFocus()
                keyClick(Qt.Key_Space)
                tryVerify(() => page.paneMenu.opened, 2000, "the menu again")
                chooseByKeys(page, "fewer")
                compare(page.paneCount, want)
            }
            tryVerify(() => chart.drawn.panes.length === 1 && chart.drawn.panes[0].key === "mixed", 5000,
                      "one pane: everything folded")
            page.panesPart.openPaneMenu(coolant.index, button)
            verify(page.paneMenuItems.every(i => i.key !== "fewer"), "no fewer than one")
            page.paneMenu.close()
            for (let n = 1; n < ChartViews.viewsMaxPanes; ++n)
                page.panesPart.setPaneCount(page.paneCount + 1)
            page.panesPart.openPaneMenu(coolant.index, button)
            verify(page.paneMenuItems.every(i => i.key !== "more"), "no more than " + ChartViews.viewsMaxPanes)
            page.paneMenu.close()
            page.panesPart.setPaneCount(2)
            const store = Qt.createQmlObject("import QtCore; Settings { category: \"recordings\" }", testCase)
            tryVerify(() => { store.sync(); return String(store.value("views", "")).indexOf("\"count\":2") >= 0 },
                      3000, "the count is written with the recording's layout")
            store.destroy()
            page.openPart.backToList()
            page.openPart.open(earlyRow)
            tryVerify(() => find(page, "signalRows").visible, 10000, "open again")
            compare(page.paneCount, 2, "the count comes back with the recording")
        } finally {
            restore()
        }
    }

}
