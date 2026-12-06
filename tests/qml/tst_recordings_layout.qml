
import QtQuick
import QtTest
import App
import AppTest

RecordingsKit {
    id: testCase
    name: "Recordings"

    function test_theFramesViewShowsThePartInView() {
        const page = openFindings()
        const values = find(page, "detailView_values")
        const frames = find(page, "detailView_frames")
        verify(values.visible && frames.visible, "a recording with frames has the switch")
        compare(page.detailView, "values", "the values each time it opens")
        verify(find(page, "signalRows").visible)
        verify(!find(page, "viewerFrames").visible)

        mouseClick(frames)
        verify(page.framesShown)
        verify(find(page, "viewerFrames").visible)
        verify(!find(page, "signalRows").visible, "the values give way")
        verify(!find(page, "recordingFilter").visible)
        const words = find(page, "framesWords")
        tryVerify(() => /^\d+ frames? in view$/.test(words.text), 10000,
                  "the part in view is read: " + words.text)
        const total = parseInt(words.text)
        verify(total > 0, words.text)
        const list = find(find(page, "viewerFrameTable"), "frameList")
        compare(list.count, total)

        page.cursorsPart.setView(0, 1000)
        tryVerify(() => parseInt(words.text) < total, 10000,
                  "the rows follow the view: " + words.text)

        tryVerify(() => list.itemAtIndex(0) !== null)
        const first = list.itemAtIndex(0)
        compare(first.model.timestampUs, 100000)

        verify(!page.hasCursor)
        mouseClick(find(first, "frameRowArea"))
        verify(page.hasCursor)
        compare(page.cursorMs, 100)

        mouseClick(find(page, "framesFilterToggle"))
        const ids = find(page, "filterIds")
        ids.text = "7E8"
        find(page, "filterPanel").apply()
        compare(find(page, "framesFilterToggle").text, "Filter (1)")

        mouseClick(values)
        verify(!page.framesShown)
        verify(find(page, "signalRows").visible)
        compare(page.detailView, "values")

        page.openPart.backToList()
        page.openPart.open(findingsRow)
        tryVerify(() => find(page, "signalRows").visible, 10000, "it opens again")
        compare(find(page, "filterIds").text, "")
        compare(find(page, "framesFilterToggle").text, "Filter")
    }

    function test_theViewersByIdListTakesATapAsAFilter() {
        const page = openFindings()
        mouseClick(find(page, "detailView_frames"))
        const words = find(page, "framesWords")
        tryVerify(() => /^\d+ frames? in view$/.test(words.text), 10000, "the frames in view are counted")
        verify(!find(page, "viewerFrameIds").visible, "the table first")

        mouseClick(find(page, "framesTable_byId"))
        verify(page.framesById)
        const idsView = find(page, "viewerFrameIds")
        verify(idsView.visible)
        verify(!find(find(page, "viewerFrameTable"), "frameList").visible)
        const ids = find(idsView, "idList")
        tryVerify(() => ids.count >= 1 && ids.itemAtIndex(0) !== null && ids.height > 0
                  && ids.itemAtIndex(0).width > 0, 10000, "the IDs show, laid out")
        verify(idsView.refreshing, "read again while it shows")

        const row = ids.itemAtIndex(0)
        const id = row.model.arbId
        mouseClick(find(row, "idRowArea"))
        verify(!page.framesById, "back to the table")
        verify(page.framesFilterOpen, "the filter opens")
        compare(find(page, "filterIds").text, id.toString(16).toUpperCase())
        compare(find(page, "framesFilterToggle").text, "Filter (2)", "the ID and its width")
        verify(!idsView.refreshing, "not read while hidden")
    }

    function test_aRecordingWithNoFramesHasNoFramesSwitch() {
        const page = createPage()
        const folder = Harness.importCsvFixture("logger-a", "viewer-frames-import")
        verify(folder !== "", "the import is made")
        page.openPart.open({ title: "Imported", folder: folder })
        tryVerify(() => find(page, "signalRows").visible, 10000, "it opens")
        verify(!find(page, "detailView_frames").visible)
        verify(!find(page, "detailView_values").visible)
        compare(find(page, "viewerFrames").visible, false)
    }

    function test_theViewersOrderIsChartRowsThenAbout_data() {
        return [{ tag: "desktop", w: 1280, h: 720, phone: false },
                { tag: "phone", w: 384, h: 832, phone: true }]
    }

    function test_theViewersOrderIsChartRowsThenAbout(data) {
        const page = openFindings()
        Theme.compact = data.phone
        try {
            page.width = data.w
            page.height = data.h
            verify(waitForPolish(page.Window.window), "laid out")
            const yOf = name => {
                const item = find(page, name)
                verify(item.visible, name + " shows")
                return item.mapToItem(page, 0, 0).y
            }
            const middleOf = name => {
                const item = find(page, name)
                return item.mapToItem(page, 0, item.height / 2).y
            }
            const inOrder = order => {
                const ys = order.map(yOf)
                for (let i = 1; i < order.length; ++i)
                    verify(ys[i] > ys[i - 1],
                           order[i] + " (" + ys[i] + ") under " + order[i - 1] + " (" + ys[i - 1] + ")")
            }
            if (data.phone) {
                verify(page.pinnedViewer, "the phone's viewer is pinned")
                inOrder(["openedTitle", "chartFrame", "chartSplitter", "zoomAll", "detailView_values",
                         "recordingFilter"])
                const rows = find(page, "signalRows")
                verify(rows.itemAtIndex(0).mapToItem(page, 0, 0).y > yOf("recordingFilter"),
                       "the first row under the filter")
                verify(!find(page, "aboutHeading").visible, "the switch names About, no heading does")
                verify(!find(page, "recordingInfo").visible, "About waits for its view")
                find(page, "detailView_about").clicked()
                verify(waitForPolish(page.Window.window), "About laid out")
                verify(!rows.visible, "the rows give way to About")
                const findings = find(page, "findingList")
                const headAt = () => findings.headerItem.mapToItem(findings, 0, 0).y
                const until = Date.now() + 2000
                while (headAt() < -0.5 && Date.now() < until)
                    wait(20)
                verify(headAt() >= -0.5, "About's list at its start: head at " + headAt()
                       + ", contentY " + findings.contentY + ", originY " + findings.originY
                       + ", head height " + findings.headerItem.height)
                inOrder(["chartSplitter", "zoomAll", "detailView_about", "recordingInfo", "decodeChoice",
                         "checkSummary"])
                const save = yOf("saveReport")
                verify(save > yOf("recordingInfo") && save < yOf("decodeChoice"), "Save report in About")
                compare(yOf("replayView"), save, "Replay beside it")
                compare(yOf("compareButton"), save, "and Compare")
            } else {
                inOrder(["openedTitle", "chartFrame", "chartSplitter", "zoomAll", "recordingFilter",
                         "signalRows", "aboutHeading", "recordingInfo", "decodeChoice", "checkSummary"])
                const rows = find(page, "signalRows")
                compare(rows.itemAtIndex(0).mapToItem(rows, 0, 0).y, 0, "no head over the desktop's rows")
                verify(rows.contentHeight <= rows.height + 0.5, "the rows hold their list: "
                       + rows.contentHeight + " in " + rows.height)
                const save = yOf("saveReport")
                const replay = yOf("replayView")
                verify(save < yOf("chartFrame") && replay < yOf("chartFrame"), "both in the title row")
                verify(yOf("compareButton") < yOf("chartFrame"), "and Compare, beside Export")
                const sw = find(page, "detailView_values")
                verify(sw.visible && Math.abs(middleOf("detailView_values") - middleOf("recordingFilter")) < 3
                       && sw.mapToItem(page, 0, 0).x < find(page, "recordingFilter").mapToItem(page, 0, 0).x,
                       "the switch at the filter's left")
            }
        } finally {
            Theme.compact = false
            page.width = 900
            page.height = 900
        }
    }

    function test_theExportPanelOpensAtThePagesTop() {
        const page = openFindings()
        try {
            page.width = 384
            page.height = 600
            verify(waitForPolish(page.Window.window), "laid out")
            const scroll = find(page, "recordingsScroll")
            verify(!page.pinnedViewer, "a desktop's page scrolls as a whole")
            verify(scroll.contentHeight > scroll.height, "the page scrolls")
            scroll.contentY = scroll.contentHeight - scroll.height
            page.reportPart.openExport()
            compare(scroll.contentY, 0, "at the top")
            const panel = find(page, "exportPanel")
            verify(panel.visible, "the panel")
            verify(panel.mapToItem(scroll, 0, 0).y < scroll.height / 2, "on the first screen")
            page.reportPart.closeExport()

            Theme.compact = true
            verify(waitForPolish(page.Window.window), "a phone upright")
            verify(page.pinnedViewer, "upright the viewer is pinned")
            verify(!scroll.interactive, "the page itself stays put")
            page.reportPart.openExport()
            verify(!page.pinnedViewer, "the panel takes the page")
            compare(scroll.contentY, 0, "at the top")
            verify(panel.visible && panel.mapToItem(scroll, 0, 0).y < scroll.height / 2,
                   "the panel on the first screen")
            verify(waitForPolish(page.Window.window), "the panel laid out")
            verify(scroll.contentHeight > scroll.height, "the panel scrolls the page")
            scroll.contentY = scroll.contentHeight - scroll.height
            page.reportPart.closeExport()
            verify(page.pinnedViewer, "pinned again")
            compare(scroll.contentY, 0, "the pinned page from its top")
        } finally {
            Theme.compact = false
            page.width = 900
            page.height = 900
        }
    }

    readonly property var dataRows: ["frameRowArea", "idRowArea"]

}
