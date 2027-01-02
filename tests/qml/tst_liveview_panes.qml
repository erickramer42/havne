import QtCore
import QtQuick
import QtTest
import App
import AppTest

LiveViewKit {
    id: testCase
    name: "LiveViewPanes"

    Settings {
        id: liveStore
        category: "live"
    }

    Component {
        id: spyComponent
        SignalSpy { signalName: "viewsChanged" }
    }

    function init() {
        liveStore.setValue("views", "{}")
        Bridge.vehicleLabel = ""
    }

    function cleanup() {
        liveStore.setValue("views", "{}")
        Bridge.vehicleLabel = ""
    }

    function plottedPage(grown) {
        const page = createTemporaryObject(pageComponent, grown ? testCase.parent : testCase)
        if (grown) {
            const win = page.Window.window
            grownFrom = [win.width, win.height]
            win.width = page.width
            win.height = page.height
            tryVerify(() => win.width >= page.width && win.height >= page.height, 5000, "the window grown")
            verify(waitForPolish(win), "the grown window laid out")
        }
        connectMock(page)
        const chart = findChild(page, "chart")
        tryVerify(() => chart.drawn !== null && chart.drawn.panes.length > 0
                        && Object.keys(page.plotted).length > 0, 10000, "the mock plots a signal")
        return page
    }

    function plottedRow(page) {
        const s = page.recording.signalList.find(r => page.plotted[r.index] === true)
        verify(s !== undefined, "a plotted row")
        return s
    }

    function paneKeys(page) {
        return page.chart.drawn.panes.map(p => p.key)
    }

    function test_aSignalMovesToANewPaneAndStaysForTheVehicle() {
        Bridge.vehicleLabel = "Bench car"
        const page = plottedPage()
        const s = plottedRow(page)
        page.panesPart.openPaneMenu(s.index, page.chart)
        verify(page.paneMenu.count >= 2, "the menu lists By unit and New pane")
        page.panesPart.choosePane("new")
        compare(page.paneNote, "")
        tryVerify(() => paneKeys(page).indexOf("own:1") >= 0, 5000, "its own pane is drawn")
        compare(page.viewAssign[String(s.key)], "own:1")
        verify(page.viewsBook["Bench car"] !== undefined, "saved under the vehicle")

        tryVerify(() => String(liveStore.value("views", "")).indexOf("own:1") >= 0, 5000, "stored")
        const again = createTemporaryObject(pageComponent, testCase)
        connectMock(again)
        compare(again.viewAssign[String(s.key)], "own:1", "a new page reads it back")
        tryVerify(() => again.chart.drawn !== null && paneKeys(again).indexOf("own:1") >= 0, 5000, "and draws it")

        Bridge.vehicleLabel = "Other car"
        compare(again.viewName, "Other car")
        compare(Object.keys(again.viewAssign).length, 0, "another vehicle starts by unit")
        Bridge.vehicleLabel = "Bench car"
        compare(again.viewAssign[String(s.key)], "own:1", "the first keeps its pane")
    }

    function test_theSeamResizesAndADoubleTapResetsIt() {
        Bridge.vehicleLabel = "Bench car"
        const page = plottedPage()
        const s = plottedRow(page)
        page.panesPart.openPaneMenu(s.index, page.chart)
        page.panesPart.choosePane("new")
        tryVerify(() => page.paneBoxes.length > 1 && page.paneBoxes.some(b => b.key === "own:1"), 5000,
                  "two panes, so a seam")
        const count = page.paneBoxes.length
        const seam = findChild(page, "paneSeam_0")
        verify(seam, "the seam is there")
        const keys = page.paneBoxes.map(b => b.key)
        const split = Array(count).fill(1)
        const writes = createTemporaryObject(spyComponent, testCase, { target: page.viewerSettings })
        for (const w of [1.5, 2, 2.5, 3]) {
            split[0] = w
            page.panesPart.resizeTo(keys, split.map(v => v / (split.reduce((a, b) => a + b, 0))))
        }
        compare(writes.count, 0, "nothing is written while the seam is held")
        tryVerify(() => page.chart.drawn.panes[0].h > page.chart.drawn.panes[1].h, 5000, "the first pane is taller")
        page.panesPart.resizeEnd(true)
        compare(writes.count, 1, "one write for the drag")
        compare(Object.keys(page.viewEntry.heights).join("|"), keys.join("|"), "the sizes are kept by pane")
        verify(page.viewEntry.heights[keys[0]] > page.viewEntry.heights[keys[1]])
        tryVerify(() => String(liveStore.value("views", "")).indexOf("\"heights\"") >= 0, 5000, "stored")
        verify(String(liveStore.value("views", "")).indexOf("\"shares\"") < 0, "no shares are written")
        page.panesPart.resizeTo(keys, Array(count).fill(1 / count))
        page.panesPart.resizeEnd(false)
        compare(writes.count, 1, "a drag put back writes nothing")
        compare(page.viewEntry.heights[keys[0]] > page.viewEntry.heights[keys[1]], true, "the old sizes are back")
        const l = page.chart.drawn
        const sy = l.seams[0]
        compare(page.panesPart.doubleTapAt(l.left + 10, sy), "seam")
        compare(page.viewEntry.heights, undefined, "a double tap on a seam resets the sizes")
    }

    function test_aPaneRangeIsPerPaneAndResetsFromItsAxis() {
        const page = plottedPage()
        const l = page.chart.drawn
        const pane = l.panes.find(p => p.axis)
        verify(pane, "a pane with an axis")
        page.panesPart.setPaneRange(pane.key, { vMin: 0, vMax: 1000 })
        compare(page.paneRanges[pane.key].vMax, 1000)
        tryVerify(() => page.chart.drawn.panes.find(p => p.key === pane.key).manual, 5000, "drawn on that range")
        const i = page.chart.drawn.panes.findIndex(p => p.key === pane.key)
        const at = page.chart.drawn.panes[i]
        compare(page.panesPart.doubleTapAt(1, at.top + at.h / 2), "axis")
        compare(page.paneRanges[pane.key], undefined, "a double tap on the axis is automatic again")
    }

    function test_aDoubleTapOnTheBareChartMaximizesIt() {
        const page = plottedPage()
        const before = page.chartMaximized
        const l = page.chart.drawn
        compare(page.panesPart.doubleTapAt(l.left + l.plotW / 2, l.top + 2), "maximize")
        verify(page.chartMaximized !== before, "the chart changed size")
    }

    function liveRow(page, row) {
        const list = findChild(page, "signalList")
        for (let i = 0; i < list.count; ++i) {
            list.positionViewAtIndex(i, ListView.Contain)
            const item = list.itemAtIndex(i)
            if (item && item.row === row)
                return item
        }
        fail("no row " + row)
    }

    function twoPanes(page) {
        const chart = page.chart
        tryVerify(() => chart.drawn && chart.drawn.panes.length >= 2
                        && chart.drawn.traces.some(t => t.pane > 0), 10000, "two panes drawn")
        const tr = chart.drawn.traces.find(t => t.pane > 0)
        return { row: tr.row, target: chart.drawn.panes[0].key }
    }

    function paneOfRow(page, row) {
        const l = page.chart.drawn
        const tr = l.traces.find(t => t.row === row)
        return tr ? l.panes[tr.pane].key : ""
    }

    function test_aSwatchDraggedOntoAPaneMovesTheSignal_data() {
        return [{ tag: "mouse", touch: false }, { tag: "touch", touch: true }]
    }

    function test_aSwatchDraggedOntoAPaneMovesTheSignal(data) {
        Bridge.vehicleLabel = "Bench car"
        const page = plottedPage(true)
        const moved = twoPanes(page)
        const swatch = findChild(liveRow(page, moved.row), "swatch")
        const from = swatch.mapToItem(page, swatch.width / 2, swatch.height / 2)
        const p = page.chart.drawn.panes[0]
        const to = page.chart.mapToItem(page, page.chart.drawn.left + page.chart.drawn.plotW / 2, p.top + p.h / 2)
        const steps = 12
        const at = k => ({ x: from.x + (to.x - from.x) * k / steps, y: from.y + (to.y - from.y) * k / steps })
        if (data.touch) {
            findChild(liveRow(page, moved.row), "swatchDrag").pressAndHoldInterval = 100
            const seq = touchEvent(page)
            seq.press(0, page, from.x, from.y).commit()
            wait(250)
            for (let k = 1; k <= steps; ++k)
                seq.move(0, page, at(k).x, at(k).y).commit()
            seq.release(0, page, to.x, to.y).commit()
        } else {
            mousePress(page, from.x, from.y)
            for (let k = 1; k <= steps; ++k)
                mouseMove(page, at(k).x, at(k).y, 10)
            mouseRelease(page, to.x, to.y)
        }
        tryVerify(() => paneOfRow(page, moved.row) === moved.target, 5000,
                  "the signal is drawn in the pane it was dropped on: " + paneOfRow(page, moved.row))
        verify(Object.keys(page.viewAssign).length === 1, "kept for the vehicle")
        verify(!page.paneMenu.opened, "a drag opens no menu")
    }

    function test_aLiveLabelTouchDraggedOntoAPaneMovesIt() {
        const page = plottedPage(true)
        const chart = page.chart
        const moved = twoPanes(page)
        tryVerify(() => page.panesPart.labelBoxes.some(b => b.row === moved.row), 5000, "its label is drawn")
        const grip = findChild(page, "paneLabelGrip_" + page.panesPart.labelBoxes.findIndex(b => b.row === moved.row))
        const from = grip.mapToItem(page, 14, grip.height / 2)
        const p = chart.drawn.panes[0]
        const to = chart.mapToItem(page, chart.drawn.left + chart.drawn.plotW / 2, p.top + p.h / 2)
        const seq = touchEvent(page)
        seq.press(0, page, from.x, from.y).commit()
        for (let k = 1; k <= 12; ++k)
            seq.move(0, page, from.x + (to.x - from.x) * k / 12, from.y + (to.y - from.y) * k / 12).commit()
        seq.release(0, page, to.x, to.y).commit()
        tryVerify(() => paneOfRow(page, moved.row) === moved.target, 5000,
                  "a repainting chart keeps the drag to its drop: " + paneOfRow(page, moved.row))
    }

    function test_theMenuKeyOpensThePaneMenuAndTheCountStaysForTheVehicle() {
        Bridge.vehicleLabel = "Bench car"
        const page = plottedPage()
        const s = plottedRow(page)
        const box = findChild(liveRow(page, s.index), "plotCheck")
        box.forceActiveFocus()
        keyClick(Qt.Key_Menu)
        tryVerify(() => page.paneMenu.opened, 2000, "the Menu key opens the pane menu")
        page.paneMenu.close()
        tryVerify(() => !page.paneMenu.opened, 2000)
        box.forceActiveFocus()
        keyClick(Qt.Key_F10, Qt.ShiftModifier)
        tryVerify(() => page.paneMenu.opened, 2000, "so does Shift+F10")
        const more = page.paneMenuItems.findIndex(i => i.key === "more")
        verify(more >= 0, "the menu offers more panes")
        page.paneMenu.close()
        page.panesPart.choosePane("more")
        compare(page.paneCount, ChartLayout.paneMax + 1)
        compare(page.viewsBook["Bench car"].count, ChartLayout.paneMax + 1, "kept with the vehicle's layout")
        tryVerify(() => String(liveStore.value("views", "")).indexOf("\"count\":" + (ChartLayout.paneMax + 1)) >= 0,
                  5000, "stored")
        const again = createTemporaryObject(pageComponent, testCase)
        connectMock(again)
        compare(again.paneCount, ChartLayout.paneMax + 1, "a new page reads it back")
        Bridge.vehicleLabel = "Other car"
        compare(again.paneCount, ChartLayout.paneMax, "another vehicle has the default")
    }

    function test_theMenuOffersOnlyACountThePageDraws() {
        Bridge.vehicleLabel = "Bench car"
        const page = plottedPage()
        const s = plottedRow(page)
        const more = () => {
            page.panesPart.openPaneMenu(s.index, page.chart)
            const item = page.paneMenuItems.find(i => i.key === "more")
            page.paneMenu.close()
            return item ? item.text : ""
        }
        compare(more(), "More panes (5)", "a desktop draws any count")
        try {
            Theme.compact = true
            compare(page.paneLimit, 3, "an upright phone draws 3 of the 4")
            compare(more(), "", "so no More panes upright")
            page.panesPart.setPaneCount(3)
            compare(more(), "", "not at 3 either")
            page.panesPart.setPaneCount(2)
            compare(more(), "More panes (3)", "but 3 is drawn from 2")
            page.panesPart.setPaneCount(3)
            page.maximizedTall = true
            compare(page.paneLimit, 3)
            compare(more(), "More panes (4)", "the maximized chart draws 4")
            page.maximizedTall = false
            Theme.phoneLandscape = true
            compare(more(), "More panes (4)", "on its side too")
        } finally {
            Theme.phoneLandscape = false
            Theme.compact = false
        }
    }

    function test_ThePausedChartKeepsItsPanes() {
        const page = plottedPage()
        const s = plottedRow(page)
        page.panesPart.openPaneMenu(s.index, page.chart)
        page.panesPart.choosePane("new")
        tryVerify(() => paneKeys(page).indexOf("own:1") >= 0, 5000, "its own pane is drawn")
        tryVerify(() => Bridge.signalModel.chartData(0, 0)[0].samples.length >= 6, 20000, "a history to pause on")
        page.pause()
        verify(page.paused, "paused")
        page.chart.requestPaint()
        tryVerify(() => paneKeys(page).indexOf("own:1") >= 0, 5000, "the pane survives the pause")
        page.resume()
    }
}
