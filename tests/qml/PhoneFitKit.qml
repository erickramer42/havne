
import QtCore
import QtQuick
import QtTest
import App
import AppTest

PhoneKit {
    id: testCase
    name: "PhoneFit"

    function test_everyPageFitsAPhonesWidth_data() {
        return [{ tag: "homePage" },
                { tag: "dashboardPhone" }, { tag: "dashboardPhoneCell" },
                { tag: "dashboardPhoneAdd" },
                { tag: "livePage" },
                { tag: "diagnosticsPage" }, { tag: "logPage" }, { tag: "logFrames" },
                { tag: "recordingsPage" }, { tag: "recordingsViewer" },
                { tag: "recordingsCompare" }, { tag: "recordingsComparePull" },
                { tag: "recordingsImportCsv" }, { tag: "recordingsImportGuess" },
                { tag: "settingsPage" }]
    }

    function test_everyPageFitsAPhonesWidth(data) {
        const main = loadMain()
        Theme.developerMode = true
        main.width = 384
        main.height = 800
        main.font.pixelSize = 16
        compare(Harness.connectNow("mock://demo"), "", "mock://demo connects")
        const viewer = ["recordingsViewer", "recordingsCompare",
                        "recordingsComparePull"].includes(data.tag)
        const importing = data.tag.startsWith("recordingsImport")
        const dashPhone = data.tag.startsWith("dashboardPhone")
        const name = data.tag === "logFrames" ? "logPage"
                   : viewer || importing ? "recordingsPage"
                   : dashPhone ? "dashboardPage" : data.tag
        const page = find(main.contentItem, name)
        main.gotoPage(stackIndex(page))
        verify(page.visible, name + " is on screen")
        if (dashPhone) {
            page.form = "phone"
            if (data.tag !== "dashboardPhone")
                page.startEditing()
            if (data.tag === "dashboardPhoneCell") {
                page.select(1)
                page.moreShown = true
            } else if (data.tag === "dashboardPhoneAdd") {
                page.addFlowPart.startAdd()
            }
        }
        if (data.tag === "logFrames")
            find(page, "view_frames").clicked()
        const row = { title: "2026-10-28 14:30:12 · A vehicle label forty characters long",
                      uri: "replay://C:/rec/x?profile=raw",
                      folder: Harness.recordingFixtures + "/findings",
                      source: "elm327://192.168.4.1:23?profile=raw&poll=0x0C", profile: "raw" }
        if (name === "recordingsPage")
            page.recordings = [row]
        if (data.tag === "recordingsImportGuess") {
            page.openPart.chooseImportFile(Harness.writeScratchFile(
                "a-logger-export-with-a-long-file-name-2026-11-07.csv", guessFile))
            tryVerify(() => !page.importGuessing && !Bridge.recordingImport.busy, 10000,
                      "the guess ends")
            const preview = find(page, "guessPreview")
            verify(preview.visible, "the preview shows")
            preview.notesOpen = true
        } else if (importing) {
            page.openPart.chooseImportFile(Harness.writeScratchFile(
                "a-logger-export-with-a-long-file-name-2026-11-07.csv",
                "time,rpm
"))
            page.importMap = Harness.writeScratchFile(
                "a-column-map-with-a-long-name-for-the-phone.json", "{}")
            page.importAsksInterface = true
            page.importFailed = true
            page.importNote = "the column map: line 1, column 2: the key 'signal' isn't one a column map takes"
        }
        if (viewer) {
            page.openPart.open(row)
            tryVerify(() => find(page, "signalRows").visible, 10000, "the recording opens")
            page.cursorsPart.setCursor(5000)
        }
        if (data.tag === "recordingsCompare") {
            page.comparePart.compareWith(row)
            tryVerify(() => page.compareAligned, 10000, "the compared one opens")
            page.comparePart.setAlignOn("rise")
            page.cursorsPart.setCursor(5000)
        }
        if (data.tag === "recordingsComparePull") {
            page.comparePart.compareWith(row)
            tryVerify(() => page.compareAligned, 10000, "the compared one opens")
            page.comparePart.setAlignOn("pull")
            tryVerify(() => page.pullsHere !== null && page.pullsThere !== null, 10000, "the pulls arrive")
            if (page.pinnedViewer)
                page.detailView = "about"
            tryVerify(() => find(page, "alignPullHere").visible && find(page, "alignPullThere").visible,
                      2000, "both pull choices show")
        }
        if (data.tag === "diagnosticsPage") {
            tryVerify(() => find(page, "clearCodes").enabled, 2000, "the report is read")
            find(page, "clearCodes").clicked()
        }
        waitForRendering(main.contentItem)
        verify(waitForPolish(main), "laid out")
        const out = pastTheEdge(page, main.contentItem, [])
        compare(out.length, 0, "past " + main.contentItem.width + " px: " + out.join(", "))
        if (data.tag === "livePage") {
            for (const s of page.chartWindows) {
                const label = find(page, "chartWindow_" + s).contentItem
                compare(label.lineCount, 1, s + " s on " + label.lineCount + " lines")
            }
        }
        if (data.tag === "diagnosticsPage")
            find(page, "clearCancel").clicked()
    }

    function test_theDashboardBarsFitAPhonesWidth_data() {
        return [{ tag: "360", w: 360, h: 800 }, { tag: "412", w: 412, h: 915 }]
    }

    function test_theDashboardBarsFitAPhonesWidth(data) {
        const main = mainAt(data.w, data.h)
        main.testMobile = true
        driveMobileMain = main
        main.driveMobile = true
        main.font.pixelSize = 16
        compare(Harness.connectNow("mock://demo"), "", "mock://demo connects")
        const page = find(main.contentItem, "dashboardPage")
        main.gotoPage(stackIndex(page))
        compare(page.form, "phone", "the walk's phone form puts the dashboard in its own")
        verify(waitForPolish(main), "laid out")
        const edge = main.contentItem.width + 0.5
        const inside = (name, state) => {
            const b = find(page, name)
            verify(b.visible, name + " shows " + state)
            const at = b.mapToItem(main.contentItem, 0, 0)
            verify(at.x >= 0 && at.x + b.width <= edge,
                   name + " " + state + " spans " + at.x + " to " + (at.x + b.width) + " of " + edge)
        }
        for (const n of ["dashDrive", "dashEdit"])
            inside(n, "in the bar")
        if (find(page, "resetPeaks").visible)
            inside("resetPeaks", "in the bar")
        page.startEditing()
        verify(waitForPolish(main), "editing laid out")
        for (const n of ["dashUndo", "dashRedo", "dashAdd", "dashMore", "dashDone"])
            inside(n, "in the edit bar")
        page.moreShown = true
        verify(waitForPolish(main), "the page menu laid out")
        const out = pastTheEdge(page, main.contentItem, [])
        compare(out.length, 0, "past " + edge + " px: " + out.join(", "))
        inside(find(page, "resetPeaks").visible ? "resetPeaks" : "moreResetPeaks", "in the page menu")
    }

    function test_theLiveWindowRowFitsWhileTheChartFollows_data() {
        return [{ tag: "360", w: 360, h: 800 }, { tag: "412", w: 412, h: 915 },
                { tag: "360 DejaVu Sans", w: 360, h: 800, family: "DejaVu Sans" },
                { tag: "412 DejaVu Sans", w: 412, h: 915, family: "DejaVu Sans" }]
    }

    function test_theLiveWindowRowFitsWhileTheChartFollows(data) {
        const main = mainAt(data.w, data.h)
        main.testMobile = true
        main.font.pixelSize = 16
        const page = openLive(main)
        if (data.family) {
            for (const s of page.chartWindows)
                find(page, "chartWindow_" + s).contentItem.font.family = data.family
        }
        verify(waitForPolish(main), "laid out")
        const row = find(page, "chartWindowRow")
        const pause = find(page, "pauseButton")
        tryVerify(() => pause.enabled, 20000, "Pause is on once the chart has data")
        verify(pause.visible, "Pause shows while the chart follows")
        verify(!row.tight, "the buttons keep their full form while the chart follows")
        const edge = main.contentItem.width + 0.5
        const names = page.chartWindows.map(s => "chartWindow_" + s).concat(["maximizeChart", "pauseButton"])
        for (const n of names) {
            const b = find(page, n)
            const at = b.mapToItem(main.contentItem, 0, 0)
            verify(at.x >= 0 && at.x + b.width <= edge,
                   n + " spans " + at.x + " to " + (at.x + b.width) + " of " + edge)
            verify(b.width >= Theme.touchTarget - 0.5 || n.startsWith("chartWindow_"), n + " is a touch target wide")
        }
        for (const s of page.chartWindows) {
            const b = find(page, "chartWindow_" + s)
            compare(b.contentItem.lineCount, 1, s + " on one line")
            verify(!b.contentItem.truncated, s + " is whole: " + b.text)
            compare(b.text.endsWith(" s"), !row.squeezed, s + " reads " + b.text)
        }
        compare(find(page, "chartWindowLabel").visible, row.labelRoom, "Window shows where it fits")
        if (data.w >= 412)
            verify(!row.squeezed, "412 px keeps the seconds' \"s\"")
        compare(pastTheEdge(page, main.contentItem, []).length, 0, "nothing past the edge")
    }

    function test_theCodesActionsAreOneRowOfTouchTargets_data() {
        return [{ tag: "360", w: 360, h: 800 }, { tag: "412", w: 412, h: 915 },
                { tag: "800", w: 800, h: 360 }, { tag: "915", w: 915, h: 412 }]
    }

    function test_theCodesActionsAreOneRowOfTouchTargets(data) {
        const main = mainAt(data.w, data.h)
        main.testMobile = true
        main.font.pixelSize = 16
        compare(Harness.connectNow("mock://demo"), "", "mock://demo connects")
        const page = find(main.contentItem, "diagnosticsPage")
        main.gotoPage(stackIndex(page))
        tryVerify(() => find(page, "clearCodes").enabled, 5000, "the report is read")
        verify(waitForPolish(main), "laid out")
        const names = ["readAgain", "saveReport", "copyTriage", "clearCodes"]
        const rows = {}
        for (const n of names) {
            const b = find(page, n)
            verify(b.visible, n + " shows")
            verify(b.height * Theme.zoom >= 47.5, n + " is " + b.height + " dp tall")
            const at = b.mapToItem(main.contentItem, 0, 0)
            verify(at.x >= 0 && at.x + b.width <= main.contentItem.width + 0.5, n + " is on screen: " + at.x)
            rows[n] = Math.round(at.y)
        }
        const narrow = data.w < 560
        compare(rows.readAgain, rows.saveReport, "Read and Report share a row")
        compare(rows.readAgain, rows.copyTriage, "so does Copy triage")
        if (narrow) {
            verify(rows.clearCodes > rows.readAgain, "Clear codes is on the status row, apart from Read")
            verify(!find(page, "diagnosticsHeader").visible, "the tab already says Codes")
        } else {
            compare(rows.clearCodes, rows.readAgain, "one row on a wide page")
        }
    }

    function test_theTwoCursorsFitAPhone_data() {
        return [{ tag: "320", w: 320 }]
    }
    function test_theTwoCursorsFitAPhone(data) {
        const v = uprightViewer({ title: "Early", uri: "replay://x?profile=obd2", source: "",
                                  folder: Harness.recordingFixtures + "/pull-early", profile: "obd2" })
        const main = v.main
        const page = v.page
        main.width = data.w
        verify(waitForPolish(main), "laid out")
        page.cursorsPart.setCursor(1000)
        page.cursorsPart.setCursorB(3000)
        tryVerify(() => Object.keys(page.spanStats).length > 0, 5000, "the statistics arrive")
        verify(waitForPolish(main), "laid out with the span")
        verify(page.pinnedViewer, "pinned")

        for (const name of ["cursorHandleA", "cursorHandleB"]) {
            const h = find(page, name)
            tryVerify(() => h.visible, 2000, name + " shows")
            verify(h.width >= Theme.touchTarget - 0.5, name + " is " + h.width + " wide")
            verify(h.height >= Theme.touchTarget - 0.5, name + " is " + h.height + " tall")
            verify(h.mapToItem(main.contentItem, h.width, 0).x <= data.w + 0.5, name + " inside the window")
        }

        const line = find(page, "spanLine")
        tryVerify(() => line.visible, 2000, "the span line shows")
        compare(find(page, "spanText").text, "A 1.0 s to B 3.0 s · 2.0 s")
        for (const name of ["zoomToSpan", "clearSpan"]) {
            const b = find(page, name)
            verify(b.height >= Theme.touchTarget - 0.5, name + " is " + b.height + " tall")
            verify(b.mapToItem(main.contentItem, b.width, 0).x <= data.w + 0.5, name + " inside the window")
        }
        const text = find(page, "spanText")
        verify(text.contentWidth <= text.width + 0.5, "the span's words fit their box")

        const grid = find(page, "spanStats")
        tryVerify(() => grid.visible, 2000, "the grid shows")
        const zoomRow = find(page, "zoomAll")
        const lineY = line.mapToItem(main.contentItem, 0, 0).y
        verify(lineY > zoomRow.mapToItem(main.contentItem, 0, 0).y, "the span line under the zoom row")
        verify(grid.mapToItem(main.contentItem, 0, 0).y >= lineY + line.height - 0.5, "the grid under the line")
        const rows = find(page, "signalRows")
        const first = rows.itemAtIndex(0)
        verify(first !== null, "a row")
        verify(grid.mapToItem(main.contentItem, 0, grid.height).y
               <= first.mapToItem(main.contentItem, 0, 0).y + 0.5, "the grid above the rows")

        const plotted = page.spanRows
        verify(plotted.length >= 2, "plotted: " + plotted.length)
        const cards = plotted.map(s => find(grid, "statCard_" + s.index))
        for (const c of cards) {
            verify(c.height >= Theme.touchTarget - 0.5, "a card is " + c.height + " tall")
            verify(c.mapToItem(main.contentItem, c.width, 0).x <= data.w + 0.5, "a card inside the window")
        }
        fuzzyCompare(cards[0].width, cards[1].width, 1, "two even columns")
        verify(cards[1].x > cards[0].x, "side by side")
        compare(cards[0].y, cards[1].y)
        const rpm = plotted.find(s => s.name === "RPM")
        const card = find(grid, "statCard_" + rpm.index)

        const at = rows.model.findIndex(s => s.name === "RPM")
        tryVerify(() => rows.itemAtIndex(at) !== null, 2000, "the RPM row")
        const row = rows.itemAtIndex(at)
        verify(row.height >= Theme.touchTarget - 0.5 && row.height <= Theme.touchTarget + 0.5,
               "a row stays a touch tall: " + row.height)
        const second = find(row, "cursorSpanLine")
        verify(second.visible, "the row's second line")
        compare(second.text, "B " + grouped(1982) + " rpm · Δ -19 rpm")
        verify(second.mapToItem(row, 0, second.height).y <= row.height + 0.5, "inside the row")
        const wide = Object.assign({}, page.spanStats)
        wide[rpm.index] = Object.assign({}, wide[rpm.index], { lowest: 1234567.5, highest: 6789012,
                                                               mean: 4000123.1, decimals: 1 })
        page.spanStats = wide
        const statLine = find(card, "statLine")
        tryVerify(() => statLine.text.indexOf(grouped(1234567) + Qt.locale().decimalPoint + "5") === 0, 2000,
                  statLine.text)
        verify(waitForPolish(main), "laid out")
        verify(!statLine.truncated, "the values are whole: " + statLine.text + " in " + statLine.width)
        verify(statLine.mapToItem(card, 0, statLine.height).y <= card.height + 0.5, "inside its card")
        compare(cards[0].y, cards[1].y)
        compare(cards[0].height, cards[1].height, "one height for the row")
    }

    function test_theViewerReachesAllOfItselfOnAPhone_data() {
        return [{ tag: "upright", w: 384, h: 800 }, { tag: "on its side", w: 800, h: 384 }]
    }

    function test_theViewerReachesAllOfItselfOnAPhone(data) {
        const { main, page } = openFindings(data.w, "raw", data.h)
        compare(page.chartMaximized, data.h < 480, "maximized on its side only")
        if (page.chartMaximized) {
            verify(!find(page, "signalRows").visible, "the rows give way")
            const strip = find(page, "cursorStrip")
            verify(!strip.visible, "no cursor yet: the chart has the width")
            page.cursorsPart.setCursor(5000)
            tryVerify(() => strip.visible, 2000, "a cursor: its values beside the chart")
            page.cursorsPart.setCursor(NaN)
            find(page, "maximizeChart").clicked()
        }
        tryVerify(() => find(page, "signalRows").visible, 2000, "the rows are back")
        verify(waitForPolish(main), "laid out")
        const chart = find(page, "chartFrame")
        verify(chart.height >= 200, "the chart is " + chart.height + " px")

        const scroll = find(page, "recordingsScroll")
        const check = find(page, "checkSummary")
        compare(page.pinnedViewer, !page.chartMaximized && data.h >= 480, "pinned upright")
        if (page.pinnedViewer) {
            find(page, "detailView_about").clicked()
            verify(waitForPolish(main), "About laid out")
            const findings = find(page, "findingList")
            verify(findings.visible && findings.count > 0, "About's list holds the findings")
            verify(findings.interactive, "About's list scrolls")
            const listBottom = findings.mapToItem(scroll, 0, findings.height).y
            verify(listBottom <= scroll.height + 0.5, "the list ends at " + listBottom + " of " + scroll.height)
            findings.contentY = Math.max(findings.originY, check.mapToItem(findings.contentItem, 0, check.height).y
                                                           - findings.height)
            verify(waitForPolish(main), "scrolled to the check")
            const checkBottom = check.mapToItem(scroll, 0, check.height).y
            verify(check.visible && checkBottom <= listBottom + 0.5,
                   "the frames check's line ends at " + checkBottom + " of " + listBottom)
            findings.positionViewAtBeginning()
            find(page, "detailView_values").clicked()
            verify(waitForPolish(main), "Values laid out")
        } else {
            scroll.contentY = Math.max(0, scroll.contentHeight - scroll.height)
            verify(waitForPolish(main), "scrolled")
            const bottom = check.mapToItem(scroll, 0, check.height).y
            verify(check.visible && bottom <= scroll.height + 0.5,
                   "the frames check's line ends at " + bottom + " of " + scroll.height)
        }

        const bar = find(page, "recordingFilter")
        find(bar, "filterButton").clicked()
        tryVerify(() => bar.options.opened, 2000, "the filter's options open")
        verify(waitForPolish(main), "the options laid out")
        const box = bar.options.contentItem
        const right = box.mapToItem(main.contentItem, box.width, 0).x
        verify(right <= main.contentItem.width + 0.5,
               "the filter's options end at " + right + " of " + main.contentItem.width)
        bar.options.close()
    }

}
