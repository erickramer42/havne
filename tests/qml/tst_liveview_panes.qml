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

    function init() {
        liveStore.setValue("views", "{}")
        Bridge.vehicleLabel = ""
    }

    function cleanup() {
        liveStore.setValue("views", "{}")
        Bridge.vehicleLabel = ""
    }

    function plottedPage() {
        const page = createTemporaryObject(pageComponent, testCase)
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
        tryVerify(() => page.paneBoxes.length > 1, 5000, "two panes, so a seam")
        const count = page.paneBoxes.length
        const seam = findChild(page, "paneSeam_0")
        verify(seam, "the seam is there")
        const split = Array(count).fill(1)
        split[0] = 3
        page.panesPart.setPaneShares(count, split)
        compare(page.paneShares[count].length, count,"the shares are kept for this pane count")
        tryVerify(() => page.chart.drawn.panes[0].h > page.chart.drawn.panes[1].h, 5000, "the first pane is taller")
        const l = page.chart.drawn
        const sy = l.seams[0]
        compare(page.panesPart.doubleTapAt(l.left + 10, sy), "seam")
        compare(page.paneShares[count], undefined, "a double tap on a seam resets the split")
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
