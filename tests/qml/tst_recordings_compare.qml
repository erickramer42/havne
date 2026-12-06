
import QtQuick
import QtTest
import App
import AppTest

RecordingsKit {
    id: testCase
    name: "Recordings"

    function test_aRecordingAgainstItselfHalfASecondLaterShowsNoDifference() {
        const here = swingRecording("swing", 0, 0, "rpm")
        const later = swingRecording("swing-later", 500, 0, "rpm")
        const higher = swingRecording("swing-higher", 0, 100, "rpm")
        const other = swingRecording("swing-other-unit", 500, 0, "1/min")
        const page = createPage()
        page.recordings = [other, higher, later, here]
        openRow(page, here)
        const rpm = page.shownSignals.find(s => s.name === "RPM").index
        const picks = {}
        picks[rpm] = true
        page.plotted = picks
        const box = find(page, "compareDifference")
        const differenceTrace = () => {
            let trace
            tryVerify(() => {
                trace = page.seriesPart.series(400).find(s => s.pane !== undefined)
                return trace !== undefined && page.difference !== null
                       && page.difference.key === page.differenceWanted.key
            }, 10000, "the view's difference is read")
            return trace
        }
        const columnMs = trace => (trace.columns.t1 - trace.columns.t0) / trace.columns.lows.length
        const judged = (trace, from) => {
            let count = 0, most = 0
            for (let c = 0; c < trace.columns.lows.length; ++c) {
                const d = trace.columns.lows[c]
                if (!isFinite(d))
                    continue
                ++count
                most = Math.max(most, Math.abs(d - from))
            }
            return { count: count, most: most }
        }

        page.comparePart.compareWith(later)
        verify(!box.enabled, "nothing to subtract until the two are lined up")
        tryVerify(() => page.compareAligned, 10000, "the compared recording opens")
        page.comparePart.setAlignOn("rise")
        page.alignHysteresis = 200
        page.alignLevel = 3500
        verify(page.compareAligned, page.compareStatus)
        compare(page.compareOffsetMs, -500, "the copy lies over the recording")
        verify(box.enabled && !box.checked && !page.differenceShown, "off until asked for")
        compare(page.seriesPart.series(400).filter(s => s.pane !== undefined).length, 0)
        box.toggled()
        verify(page.differenceShown && box.checked)

        page.cursorsPart.showAll()
        let trace = differenceTrace()
        verify(columnMs(trace) >= 1000, columnMs(trace) + " ms a column")
        compare(trace.paneLabel, "\u0394 rpm")
        compare(trace.row, rpm)
        let found = judged(trace, 0)
        verify(found.count > 100, "columns holding both: " + found.count)
        verify(found.most < 1e-6, "a difference of " + found.most + " between the same samples")
        const all = page.seriesPart.series(400)
        const mine = all.find(s => s.dash === undefined && s.pane === undefined).columns
        const dashed = all.find(s => s.dash !== undefined).columns
        let apart = 0
        for (let c = 0; c < mine.lows.length; ++c) {
            const d = (dashed.lows[c] + dashed.highs[c]) / 2 - (mine.lows[c] + mine.highs[c]) / 2
            if (isFinite(d))
                apart = Math.max(apart, Math.abs(d))
        }
        verify(apart > 1, "the drawn columns differ by " + apart)

        page.cursorsPart.setView(100000, 120000)
        trace = differenceTrace()
        verify(columnMs(trace) < 1000, columnMs(trace) + " ms a column")
        found = judged(trace, 0)
        verify(found.count > 20, "columns holding both: " + found.count)
        verify(found.most < 1e-6, "a difference of " + found.most + " between the same samples")

        const panes = () => page.seriesPart.series(400).filter(s => s.pane !== undefined).length
        box.toggled()
        verify(!page.differenceShown && !box.checked)
        compare(panes(), 0, "switched off")
        box.toggled()
        verify(page.differenceShown && box.checked)
        compare(panes(), 1, "switched on again")
        page.comparePart.setAlignOn("start")
        compare(page.compareOffsetMs, 0)
        compare(panes(), 0, "an answer for another offset")

        page.comparePart.compareWith(higher)
        compare(page.difference, null, "the recording before's difference goes with it")
        tryVerify(() => page.compareAligned, 10000, "the compared recording opens")
        page.comparePart.setAlignOn("start")
        compare(page.compareOffsetMs, 0)
        verify(page.differenceShown, "another recording keeps the choice")
        page.cursorsPart.showAll()
        trace = differenceTrace()
        found = judged(trace, 100)
        verify(found.count > 100, "columns holding both: " + found.count)
        verify(found.most < 1e-6, found.most + " from 100")

        verify(page.difference !== null)
        page.openPart.open(here)
        compare(page.difference, null, "this recording's answer goes with it")
        tryVerify(() => find(page, "recordingInfo").visible, 10000, "it opens again")
        page.plotted = picks

        page.comparePart.compareWith(other)
        tryVerify(() => page.compareAligned, 10000, "the compared recording opens")
        compare(page.seriesPart.differencePairs().length, 0)
        compare(page.seriesPart.series(400).filter(s => s.pane !== undefined).length, 0)
        compare(page.seriesPart.series(400).filter(s => s.dash !== undefined).length, 1, "still drawn dashed")

        find(page, "stopCompare").clicked()
        verify(!page.differenceShown && !box.checked, "Stop ends it")
        compare(page.difference, null)
    }

    function differencePanes(page) {
        return page.seriesPart.series(400).filter(s => s.pane !== undefined).length
    }

    function test_aRefusedDifferenceAskIsAskedOnceMoreThenLeft_data() {
        return [ { tag: "this recording", view: "recordingView" },
                 { tag: "the compared one", view: "compareView" } ]
    }

    function test_aRefusedDifferenceAskIsAskedOnceMoreThenLeft(data) {
        const page = swingCompared("refused-" + data.view)
        const view = find(page, data.view)
        verify(Harness.refuseViewAsks(view, true), "a RecordingView")
        find(page, "compareDifference").toggled()
        tryVerify(() => {
            page.seriesPart.series(400)
            return page.differenceRefused !== null && page.differenceRefused.count === 2
        }, 10000, "asked, and once more")
        const key = page.differenceRefused.key
        for (let k = 0; k < 10; ++k) {
            page.seriesPart.series(400)
            wait(0)
        }
        compare(page.differenceRefused.count, 2, "left after the second")
        compare(page.differenceRefused.key, key)
        compare(page.differenceAsk, null, "no answer is waited for")
        compare(page.difference, null)
        compare(differencePanes(page), 0)

        verify(Harness.refuseViewAsks(view, false))
        page.cursorsPart.setView(100000, 160000)
        differenceRead(page)
        compare(page.differenceRefused, null)
        compare(differencePanes(page), 1)
    }

    function test_aComparisonAlignsOnAPullChosenInEach() {
        const page = createPage()
        page.recordings = [twiceRow, earlyRow]
        openRow(page, twiceRow)
        page.comparePart.compareWith(earlyRow)
        tryVerify(() => page.compareAligned, 10000, "the compared recording opens")
        const status = find(page, "compareStatus")
        const here = find(page, "alignPullHere")
        const there = find(page, "alignPullThere")
        verify(!here.visible && !there.visible, "no pull to choose until asked for")

        const choice = find(page, "alignChoice")
        choice.currentIndex = choice.indexOfValue("pull")
        verify(choice.currentIndex >= 0, "Align a pull is offered")
        choice.activated(choice.currentIndex)
        compare(page.alignOn, "pull")
        tryVerify(() => page.pullsHere !== null && page.pullsThere !== null, 10000, "the pulls arrive")
        compare(page.pullsHere.length, 2, "the stab and the part throttle are no pulls")
        verify(page.stretchList !== null, "the Jump row's list arrived with it")
        compare(page.pullsThere.length, 1)
        verify(here.visible && there.visible)
        compare(here.count, 2)
        compare(here.textAt(1), "Pull 2 here · 31.0 s · 4.0 s")
        compare(there.textAt(0), "Pull 1 there · 12.3 s · 5.6 s")

        verify(page.compareAligned)
        compare(page.compareOffsetMs, 18002 - 12301)
        verify(status.text.indexOf("aligned on pull 1 here and pull 1 there, at 18.0 s here and 12.3 s there") > 0,
               status.text)

        page.alignPullHere = 1
        compare(here.currentIndex, 1)
        compare(page.compareOffsetMs, 31002 - 12301)
        page.alignPullHere = 0
        compare(here.currentIndex, 0)
        compare(page.compareOffsetMs, 18002 - 12301)

        here.currentIndex = 1
        here.activated(1)
        compare(page.alignPullHere, 1)
        verify(page.compareAligned)
        compare(page.compareOffsetMs, 31002 - 12301)
        verify(status.text.indexOf("pull 2 here and pull 1 there, at 31.0 s here") > 0, status.text)
        page.alignPullHere = 0
        compare(here.currentIndex, 0)
        compare(page.compareOffsetMs, 18002 - 12301)
        page.alignPullHere = 1
        compare(here.currentIndex, 1)
        compare(here.currentText, "Pull 2 here · 31.0 s · 4.0 s")
        compare(page.compareOffsetMs, 31002 - 12301)
        page.pullsThereFailed = true
        page.comparePart.align()
        verify(!page.compareAligned)
        compare(status.text, earlyRow.title + " isn't drawn: its pulls couldn't be read")
        page.pullsHereFailed = true
        page.comparePart.align()
        compare(status.text, earlyRow.title + " isn't drawn: neither recording's pulls could be read")
        page.pullsThereFailed = false
        page.comparePart.align()
        compare(status.text, earlyRow.title + " isn't drawn: this recording's pulls couldn't be read")
        page.pullsHereFailed = false
        page.comparePart.align()
        verify(page.compareAligned)
        const rpm = find(page, "signalRows").model.find(s => s.name === "RPM").index
        page.cursorsPart.setCursor(31002)
        compare(page.compareReadout[rpm].atMs, 12300, "pull-early's sample in force at its pull's start")

        page.comparePart.stopComparing()
        page.comparePart.compareWith({ title: "Cruise", uri: "", folder: Harness.recordingFixtures + "/cruise",
                           source: "", profile: "test" })
        tryVerify(() => page.pullsThere !== null && page.pullsHere !== null, 10000, "its pulls are looked for")
        verify(!page.compareAligned)
        compare(status.text, "Cruise isn't drawn: it has no pull (full throttle for a second while it accelerates)")
        verify(!there.enabled, "nothing to choose there")
        compare(page.alignPullHere, 1, "this recording's choice is kept")

        page.comparePart.setAlignOn("start")
        verify(page.compareAligned)
        verify(!here.visible)
        find(page, "backToList").clicked()
        compare(page.pullsHere, null)
        compare(page.pullsThere, null)
        compare(page.alignPullHere, 0)
    }

}
