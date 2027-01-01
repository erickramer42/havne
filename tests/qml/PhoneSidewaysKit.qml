
import QtQuick
import QtTest
import App
import AppTest

PhoneKit {
    id: testCase
    name: "PhoneSideways"

    function sizes() {
        return [{ tag: "832x384", w: 832, h: 384 }, { tag: "915x412", w: 915, h: 412 }]
    }

    function sidewaysMain(w, h) {
        const main = mainAt(w, h)
        main.testMobile = true
        main.font.pixelSize = 16
        compare(Harness.connectNow("mock://demo"), "", "mock://demo connects")
        return main
    }

    function within(item, box, main, what) {
        const r = onGlass(item, main)
        verify(r.x >= box.x - 0.5 && r.x + r.width <= box.x + box.width + 0.5
               && r.y >= box.y - 0.5 && r.y + r.height <= box.y + box.height + 0.5,
               what + " at " + JSON.stringify(r) + " inside " + JSON.stringify(box))
    }

    function touchable(item, what) {
        verify(item.visible, what + " shows")
        verify(item.height * Theme.zoom >= 47.5, what + " is " + item.height + " dp tall")
        verify(item.width * Theme.zoom >= 47.5, what + " is " + item.width + " dp wide")
        const elides = item.objectName === "linkPill"
        if (item.implicitContentWidth !== undefined && !elides)
            verify(item.implicitContentWidth + item.leftPadding + item.rightPadding <= item.width + 0.5,
                   what + "'s words fit: " + item.implicitContentWidth + " in " + item.width)
    }

    function dashOnItsSide(w, h) {
        const main = sidewaysMain(w, h)
        const dash = find(main.contentItem, "dashboardPage")
        dash.form = "phone"
        main.gotoPage(main.dashboardPage)
        verify(waitForPolish(main), "laid out")
        return { main, dash }
    }

    function test_theDashboardsToolsStandInOneColumnAtTheRight_data() { return sizes() }
    function test_theDashboardsToolsStandInOneColumnAtTheRight(data) {
        const { main, dash } = dashOnItsSide(data.w, data.h)
        verify(Theme.phoneLandscape && dash.sideTools, "on its side")
        const side = find(dash, "dashSideTools")
        verify(side.visible, "the column shows")
        const column = onGlass(side, main)
        fuzzyCompare(column.x + column.width, main.contentItem.width, 0.5, "at the right edge")
        const scroll = find(side, "dashSideToolsScroll")
        verify(scroll.contentHeight <= scroll.height + 0.5,
               "all of it shows without a scroll: " + scroll.contentHeight + " in " + scroll.height)

        const header = find(main.contentItem, "headerBar")
        verify(header.stacked, "the app's header is stacked")
        compare(header.parent, dash.headerSlot, "the header is in the column")
        for (const n of ["menuButton", "linkPill", "startLogButton", "armedHost", "disconnectButton"]) {
            const b = find(header, n)
            touchable(b, n)
            within(b, column, main, n)
        }
        verify(!find(header, "headerMore").visible, "Disconnect itself shows, no overflow menu")
        for (const n of ["dashDrive", "resetPeaks", "dashEdit", "toolRowNight"]) {
            const b = find(dash, n)
            touchable(b, n)
            within(b, column, main, n)
        }
        const edit = onGlass(find(dash, "dashEdit"), main)
        const night = onGlass(find(dash, "toolRowNight"), main)
        compare(Math.round(edit.y), Math.round(night.y), "Edit and Night share a row")

        const page = find(dash, "dashPage_0")
        verify(page.fills, "the grid fits the height")
        verify(page.contentHeight <= page.height + 0.5,
               "no scroll: " + page.contentHeight + " in " + page.height)
        const pages = onGlass(find(dash, "dashPages"), main)
        verify(pages.x + pages.width <= column.x + 0.5, "the gauges end at the column")
        compare(pastTheEdge(main.contentItem, main.contentItem, []).length, 0, "nothing past the edge")

        dash.startEditing()
        verify(waitForPolish(main), "editing laid out")
        verify(!dash.sideTools && !side.visible, "editing keeps the rows at the top")
        verify(!header.stacked, "the header is back")
        fuzzyCompare(header.width, main.contentItem.width, 0.5, "the full width")
        dash.stopEditing()
        verify(waitForPolish(main), "laid out again")
        compare(header.parent, dash.headerSlot, "back in the column")
        main.gotoPage(main.livePage)
        verify(waitForPolish(main), "Live laid out")
        verify(!header.stacked, "other pages keep the header on top")
    }

    function test_theLogNoticeOnItsSideStaysLeftOfTheColumn_data() { return sizes() }
    function test_theLogNoticeOnItsSideStaysLeftOfTheColumn(data) {
        const { main, dash } = dashOnItsSide(data.w, data.h)
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting && !Bridge.connected, 5000, "disconnect ends")
        Bridge.clearLogNotice()
        try {
            compare(Bridge.startLog(), false, "no log without a link")
            const notice = find(dash, "dashLogNotice")
            tryVerify(() => notice.visible && notice.width > 0, 2000, "the notice shows")
            verify(waitForPolish(main), "laid out")
            verify(dash.sideTools, "still on its side")
            const column = onGlass(find(dash, "dashSideTools"), main)
            const page = onGlass(dash, main)
            const box = Qt.rect(page.x, page.y, column.x - page.x, page.height)
            within(notice, box, main, "the notice")
            const dismiss = find(dash, "dashLogNoticeDismiss")
            verify(dismiss.visible, "Dismiss shows")
            within(dismiss, box, main, "Dismiss")
        } finally {
            Bridge.clearLogNotice()
        }
    }

    function test_aTallPageOnItsSideScrollsAtTheSmallestPitch() {
        const { main, dash } = dashOnItsSide(832, 384)
        const cell = () => ({ kind: "digital", w: 6, h: 12, label: "A", refs: ["id:1001"], unit: "RPM",
                              options: { from: 0, to: 8000 } })
        dash.doc = { format: 2, pages: [{ name: "P", cells: Array.from({ length: 12 }, cell) }] }
        verify(waitForPolish(main), "laid out")
        const page = find(dash, "dashPage_0")
        verify(page.fills, "the grid fits what it can")
        fuzzyCompare(page.pitch, 0.6 * page.squarePitch, 1e-6, "no smaller than the smallest pitch")
        verify(page.contentHeight > page.height, "the rest scrolls: " + page.contentHeight + " in " + page.height)
    }

    function test_uprightTheDashboardKeepsItsRows() {
        const { main, dash } = dashOnItsSide(384, 832)
        verify(!Theme.phoneLandscape && !dash.sideTools, "upright")
        verify(!find(dash, "dashSideTools").visible, "no column")
        const header = find(main.contentItem, "headerBar")
        verify(!header.stacked, "the header on top")
        fuzzyCompare(header.width, main.contentItem.width, 0.5, "the full width")
        verify(!find(dash, "dashPage_0").fills, "the grid keeps its pitch")
    }

    function test_liveOnItsSideGivesTheChartThePage_data() { return sizes() }
    function test_liveOnItsSideGivesTheChartThePage(data) {
        const main = sidewaysMain(data.w, data.h)
        const page = find(main.contentItem, "livePage")
        main.gotoPage(stackIndex(page))
        verify(waitForPolish(main), "laid out")
        verify(page.sideways && page.chartMaximized, "the chart has the page")
        const frame = find(page, "chartFrame")
        verify(!find(page, "signalList").visible, "no list")
        verify(!find(page, "liveStatusRow").visible, "no status line")
        verify(!find(page, "liveFilter").visible, "no filter")
        fuzzyCompare(frame.height, page.height - 2 * Theme.pageMargin, 0.5, "the chart's full height")
        const chart = onGlass(frame, main)
        const glass = Qt.rect(0, 0, main.contentItem.width, main.contentItem.height)
        const names = page.chartWindows.map(s => "chartWindow_" + s).concat(["maximizeChart"])
        for (const n of names) {
            const b = find(page, n)
            touchable(b, n)
            within(b, glass, main, n)
            verify(onGlass(b, main).x >= chart.x + chart.width - 0.5, n + " right of the chart")
        }
        compare(pastTheEdge(main.contentItem, main.contentItem, []).length, 0, "nothing past the edge")
        compare(page.paneLimit, ChartLayout.paneMax, "the chart's panes are not capped")
        tryVerify(() => page.chart.drawn !== null && page.chart.drawn.panes.length > 0, 5000, "panes drawn")
        const panes = page.chart.drawn.panes.length

        find(page, "maximizeChart").clicked()
        verify(waitForPolish(main), "the list laid out")
        compare(page.paneLimit, ChartLayout.paneMax, "List keeps the pane limit")
        tryVerify(() => page.chart.drawn && page.chart.drawn.panes.length === panes, 2000,
                  "List keeps the " + panes + " panes")
        const list = find(page, "signalList")
        verify(list.visible, "the list shows")
        const pane = onGlass(list, main)
        verify(pane.x + pane.width <= onGlass(frame, main).x + 0.5, "the list folds in at the left")
        verify(pane.width <= 320.5, "a narrow pane: " + pane.width)
        fuzzyCompare(frame.height, page.height - 2 * Theme.pageMargin, 0.5, "the chart keeps the height")
        verify(onGlass(frame, main).width >= 300, "the chart keeps " + frame.width + " wide")
        tryVerify(() => list.itemAtIndex(0) !== null, 2000, "a row")
        verify(list.itemAtIndex(0).height >= Theme.touchTarget - 0.5, "rows a touch tall")
        verify(find(page, "liveFilter").visible, "the filter above the list")
        within(find(page, "liveFilter"), glass, main, "the filter")
        verify(!find(page, "listSplitter").visible, "no grip beside the chart")
        compare(pastTheEdge(main.contentItem, main.contentItem, []).length, 0, "nothing past the edge")

        const maximize = find(page, "maximizeChart")
        const pausing = find(page, "pauseButton")
        const rail = find(page, "chartWindowRow")
        verify(pausing.visible, "Pause shows in the rail")
        compare(pausing.y, maximize.y, "Pause shares Chart's row")
        fuzzyCompare(pausing.width, maximize.width, 0.5, "at half the rail each")
        const railHeight = rail.height

        tryVerify(() => { page.pause(); return page.paused }, 5000, "paused")
        verify(waitForPolish(main), "paused laid out")
        const live = find(page, "liveButton")
        compare(live.y, maximize.y, "Live shares Chart's row")
        fuzzyCompare(live.width, maximize.width, 0.5, "at half the rail each")
        compare(rail.height, railHeight, "the rail keeps its height across a pause")
        touchable(live, "Live")
        within(live, glass, main, "Live")
        verify(find(page, "liveStatusRow").visible, "the paused line shows")
        page.resume()
        find(page, "maximizeChart").clicked()
    }

    function test_liveUprightKeepsItsColumn() {
        const main = sidewaysMain(384, 832)
        const page = find(main.contentItem, "livePage")
        main.gotoPage(stackIndex(page))
        verify(waitForPolish(main), "laid out")
        verify(!page.sideways && !page.chartMaximized, "upright with the list")
        verify(!find(page, "liveSideways").visible, "no side panes")
        const list = onGlass(find(page, "signalList"), main)
        const frame = onGlass(find(page, "chartFrame"), main)
        verify(list.y + list.height <= frame.y, "the list above the chart")
        verify(find(page, "listSplitter").visible, "the grip between them")
        compare(page.rowHeight, Theme.rowHeight, "rows as they were")
    }
}
