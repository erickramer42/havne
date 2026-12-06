
import QtQuick
import QtTest
import App
import AppTest

RecordingsKit {
    id: testCase
    name: "Recordings"

    function openTwice(jump, early) {
        const page = createPage()
        page.recordings = early ? [twiceRow, earlyRow] : [twiceRow]
        openRow(page, twiceRow)
        tryVerify(() => page.stretchList !== null, 10000, "the stretches arrive")
        if (jump) {
            find(page, "jumpStretches").clicked()
            verify(waitForPolish(page.Window.window), "laid out")
        }
        return page
    }

    function test_theJumpRowStepsBetweenPulls() {
        const page = openTwice()
        compare(page.comparePart.stretchesOf("pull").length, 2)
        const status = find(page, "jumpStatus")
        compare(status.text, "2 pulls · No cruise found")
        verify(!find(page, "jumpPrevious_pull").enabled, "nothing before the view's start")
        verify(find(page, "jumpNext_pull").enabled)

        find(page, "jumpNext_pull").clicked()
        compare(page.cursorMs, 18002, "the cursor at the pull's start")
        verify(page.viewT0 <= 18002 && page.viewT1 >= 22002, "the pull is in view: " + page.viewT0 + " to " + page.viewT1)
        verify(page.viewT1 - page.viewT0 < 20000, "zoomed to it")
        compare(status.text, "Pull 1 of 2 · 18.0 s")
        verify(!find(page, "jumpPrevious_pull").enabled, "no pull before the first")

        find(page, "jumpNext_pull").clicked()
        compare(page.cursorMs, 31002)
        compare(status.text, "Pull 2 of 2 · 31.0 s")
        verify(!find(page, "jumpNext_pull").enabled, "no pull after the last")

        find(page, "jumpPrevious_pull").clicked()
        compare(page.cursorMs, 18002)
        compare(status.text, "Pull 1 of 2 · 18.0 s")

        page.cursorsPart.setCursor(25000)
        compare(status.text, "2 pulls · No cruise found")
    }

    function test_theJumpRowSaysWhyARecordingWithNoThrottleOrLoadHasNoPull() {
        const page = openOnly(findingsRow)
        tryVerify(() => page.stretchList !== null, 10000, "the stretches arrive")
        verify(page.recording.pullsLackSignals, "core finds no throttle or load")
        compare(page.comparePart.stretchesOf("pull").length, 0)
        compare(find(page, "jumpStatus").text,
                "No pull found (no throttle or load signal) · No cruise found")
    }

    function test_thePhonesJumpRowKeepsItsPlainWordsAndSpeaksTheReason() {
        const page = openOnly(findingsRow)
        tryVerify(() => page.stretchList !== null, 10000, "the stretches arrive")
        Theme.compact = true
        try {
            const status = find(page, "jumpStatus")
            compare(status.text, "No pull found · No cruise found")
            compare(status.Accessible.name,
                    "No pull found (no throttle or load signal) · No cruise found")
        } finally {
            Theme.compact = false
        }
    }

    function test_theStretchesPanelReasksWithItsLevels() {
        const page = openTwice()
        compare(page.comparePart.stretchesOf("pull").length, 2)
        find(page, "jumpStretches").clicked()
        verify(page.stretchesOpen)
        verify(waitForPolish(page.Window.window), "laid out")
        verify(find(page, "stretchesPanel").visible, "the panel is up")
        verify(find(page, "chartFrame").visible, "the desktop keeps its chart")
        const rise = find(page, "rule_pullRise")
        compare(rise.placeholderText, "750", "core's default shows in the field")
        rise.text = "5000"
        find(page, "stretchesApply").clicked()
        verify(page.stretchList === null, "looking again after Apply")
        compare(find(page, "jumpStatus").text, "Looking for stretches…")
        tryVerify(() => page.stretchList !== null, 10000, "the new answer")
        compare(page.comparePart.stretchesOf("pull").length, 0, "no pull climbs 5000 rpm")
        compare(find(page, "jumpStatus").text, "No pull found · No cruise found")
        compare(page.stretchRules.pullRise, 5000)
        verify(page.stretchesOpen, "the desktop's panel stays up")
        find(page, "stretchesReset").clicked()
        compare(rise.text, "", "the field is empty again")
        tryVerify(() => page.stretchList !== null && page.comparePart.stretchesOf("pull").length === 2, 10000,
                  "the defaults find the two again")
    }

    function test_thePanelChoosesWhereAPullEnds() {
        const page = openTwice()
        compare(page.comparePart.stretchesOf("pull").map(s => s.toMs), [25002, 35002], "the lift")
        find(page, "jumpStretches").clicked()
        verify(waitForPolish(page.Window.window), "laid out")
        const lift = find(page, "pullEnd_lift")
        const top = find(page, "pullEnd_topSpeed")
        verify(lift.selected && !top.selected, "the lift is the default")
        top.clicked()
        verify(top.selected && !lift.selected)
        tryVerify(() => page.stretchList !== null, 10000, "asked again at the tap")
        compare(page.comparePart.stretchesOf("pull").map(s => s.toMs), [25000, 35000], "top speed")
        compare(page.stretchRules.pullEnd, "top-speed", "kept with the levels")
        find(page, "stretchesReset").clicked()
        verify(lift.selected, "Defaults puts the lift back")
        tryVerify(() => page.stretchList !== null
                  && page.comparePart.stretchesOf("pull").map(s => s.toMs).join() === "25002,35002", 10000,
                  "the lift's ends again")
        compare(page.stretchRules.pullEnd, undefined)
    }

    function test_aStoredPullEndIsReadAsTheLiftUnlessItIsTopSpeed() {
        setStoredRules("{\"pullEnd\": \"sideways\"}")
        let page = openTwice()
        compare(page.rulesProblem, "", "no refusal")
        compare(page.comparePart.stretchesOf("pull").map(s => s.toMs), [25002, 35002])
        page.destroy()
        setStoredRules("{\"pullEnd\": \"top-speed\"}")
        page = openTwice()
        compare(page.comparePart.stretchesOf("pull").map(s => s.toMs), [25000, 35000])
        find(page, "jumpStretches").clicked()
        verify(waitForPolish(page.Window.window), "laid out")
        verify(find(page, "pullEnd_topSpeed").selected, "the panel shows the stored end")
    }

    function fieldName(page, key) {
        return find(page, "stretchesPanel").fields.find(f => f.key === key).name
    }

    function test_aRefusedLevelSaysWhyAndLeavesTheListAlone() {
        const page = openTwice(true)
        const problem = find(page, "stretchesProblem")
        verify(!problem.visible, "no words before a refusal")
        find(page, "rule_pullLevel").text = "150"
        find(page, "stretchesApply").clicked()
        compare(problem.text, fieldName(page, "pullLevel") + " must be a number from 0 to 100")
        verify(problem.visible)
        compare(page.comparePart.stretchesOf("pull").length, 2, "the earlier answer stands")
        compare(page.stretchRules.pullLevel, undefined, "and nothing was kept")
        find(page, "rule_pullLevel").text = ""
        find(page, "rule_pullRise").text = "abc"
        find(page, "stretchesApply").clicked()
        compare(problem.text, "Engine speed rises must be a number")
        verify(page.stretchList !== null, "no ask was made")
    }

    function storedViews() {
        const store = Qt.createQmlObject("import QtCore; Settings { category: \"recordings\" }", testCase)
        store.sync()
        const text = String(store.value("views", "{}"))
        store.destroy()
        return text
    }

    function nameOfRow(page, row) {
        return page.recording.signalList.find(s => s.index === row).name
    }

    function test_aSignalMovedToANewPaneIsKeptWithItsRecording() {
        const page = openEarly()
        const restore = growWindow(page)
        try {
            const chart = panedChart(page)
            const row = chart.drawn.traces[0].row
            const name = nameOfRow(page, row)
            page.panesPart.openPaneMenu(row, chart)
            compare(page.paneMenuItems.length, 5, "by unit, three panes, a new one")
            compare(page.paneMenuItems[0].key, "")
            compare(page.paneMenuItems[0].text, "By unit")
            verify(page.paneMenuItems[0].checked, "by unit is in force")
            compare(page.paneMenuItems[4].key, "new")
            compare(page.paneMenuItems[4].text, "New pane")
            const mine = chart.drawn.panes[chart.drawn.traces[0].pane].key
            page.panesPart.choosePane("new")
            tryVerify(() => chart.drawn.panes.some(p => p.key === "own:1"), 5000, "a pane of its own")
            compare(chart.drawn.panes.length, 3)
            verify(!chart.drawn.panes.some(p => p.key === mine), "its old pane is gone")
            compare(page.viewAssign[name], "own:1")
            tryVerify(() => storedViews().indexOf("own:1") >= 0, 3000, "kept in the settings")

            page.openPart.backToList()
            page.openPart.open(earlyRow)
            tryVerify(() => find(page, "signalRows").visible, 10000, "the recording opens")
            tryVerify(() => chart.drawn && chart.drawn.panes.some(p => p.key === "own:1"), 5000, "the pane again")
            compare(page.viewAssign[name], "own:1")

            page.openPart.backToList()
            page.openPart.open(lateRow)
            tryVerify(() => find(page, "signalRows").visible, 10000, "the other recording opens")
            tryVerify(() => chart.drawn && chart.drawn.panes.length === 3
                      && !chart.drawn.panes.some(p => p.key === "own:1"), 5000, "the units' three panes")
            compare(Object.keys(page.viewAssign).length, 0)

            page.openPart.backToList()
            page.openPart.open(earlyRow)
            tryVerify(() => find(page, "signalRows").visible, 10000, "the first opens again")
            tryVerify(() => chart.drawn && chart.drawn.panes.some(p => p.key === "own:1"), 5000)
            page.panesPart.openPaneMenu(row, chart)
            page.panesPart.choosePane("")
            tryVerify(() => chart.drawn.panes.some(p => p.key === mine), 5000, "its unit's pane is back")
            verify(!chart.drawn.panes.some(p => p.key === "own:1"))
            compare(page.viewAssign[name], undefined)
        } finally {
            restore()
        }
    }

    function test_aSignalCanJoinAnotherPane() {
        const page = openEarly()
        const restore = growWindow(page)
        try {
            const chart = panedChart(page)
            const first = chart.drawn.traces[0]
            page.panesPart.openPaneMenu(first.row, chart)
            const mine = chart.drawn.panes[first.pane].key
            const target = page.paneMenuItems.find(i => i.key !== "" && i.key !== "new" && i.key !== mine)
            verify(target !== undefined, "another pane is offered")
            verify(target.text.indexOf("With ") === 0)
            page.panesPart.choosePane(target.key)
            tryVerify(() => chart.drawn.panes.length === 2, 5000, "two panes")
        } finally {
            restore()
        }
    }

    function test_aDamagedViewsTextOrAMissingNameLeavesTheDefaultPanes_data() {
        return [ { tag: "not json", text: "not json" },
                 { tag: "a bad share", text: JSON.stringify({ "pull-early": { used: 1, shares: { "3": [1, 2] } } }) },
                 { tag: "a name the recording lacks",
                   text: JSON.stringify({ "pull-early": { used: 1, assign: { "No such signal": "own:1" } } }) } ]
    }

    function test_aDamagedViewsTextOrAMissingNameLeavesTheDefaultPanes(data) {
        setStoredViews(data.text)
        const page = openEarly()
        const restore = growWindow(page)
        try {
            panedChart(page)
        } finally {
            restore()
        }
    }

    function test_openingARecordingStampsItsKeptViewOnly() {
        setStoredViews(JSON.stringify({ "pull-early": { used: 1, assign: { RPM: "own:1" } } }))
        const page = openEarly()
        verify(page.viewEntry !== undefined)
        tryVerify(() => page.viewEntry.used > 1000000000000, 3000, "stamped now: " + page.viewEntry.used)
        page.openPart.backToList()
        const before = storedViews()
        page.openPart.open(lateRow)
        tryVerify(() => find(page, "signalRows").visible, 10000, "the other opens")
        compare(storedViews(), before, "no entry, no write")
    }

    function test_aPullEndWithABadRuleKeepsTheEndInForce_data() {
        return [{ tag: "a bad number", rule: "rule_pullRise", text: "abc" },
                { tag: "a level core refuses", rule: "rule_pullLevel", text: "150" }]
    }
    function test_aPullEndWithABadRuleKeepsTheEndInForce(data) {
        const page = openTwice(true)
        const lift = find(page, "pullEnd_lift")
        const top = find(page, "pullEnd_topSpeed")
        find(page, data.rule).text = data.text
        top.clicked()
        verify(lift.selected && !top.selected, "the end in force stays selected")
        if (data.tag === "a bad number") {
            verify(find(page, "stretchesPanel").typedProblem.indexOf("must be a number") >= 0)
            verify(page.stretchList !== null, "nothing was asked")
        } else {
            verify(page.rulesProblem !== "", "core's refusal is said")
        }
        compare(page.stretchRules.pullEnd, undefined)
    }

    function test_foldedPanesAreSaidAndALabelIsFoundByItsPoint() {
        const page = openEarly()
        const note = find(page, "paneFoldNote")
        const chart = find(page, "chart")
        tryVerify(() => chart.drawn !== null, 5000, "drawn")
        if (chart.drawn.panes.length < 3) {
            verify(note.visible, "folded panes are said")
            verify(page.paneFoldNote.indexOf("folded") >= 0)
            verify(/^(1 pane is|[2-9] panes are) folded/.test(page.paneFoldNote), "one or many: " + page.paneFoldNote)
        }
        const restore = growWindow(page)
        try {
            panedChart(page)
            tryVerify(() => page.paneFoldNote === "", 5000, "nothing folded, nothing said")
            verify(!note.visible)
            const l = chart.drawn
            const tr = l.traces.find(t => t.labeled)
            verify(tr !== undefined, "a labeled trace")
            compare(page.panesPart.labelRowAt(l.labelX + 2, tr.labelY), tr.row)
            compare(page.panesPart.labelRowAt(l.left + 5, tr.labelY), -1, "the plot is no label")
        } finally {
            restore()
        }
    }

    function test_aDifferenceTraceIsPinned() {
        const page = swingCompared("pinned-differences")
        page.seriesPart.series(400)
        find(page, "compareDifference").toggled()
        differenceRead(page)
        const all = page.seriesPart.series(400)
        const diffs = all.filter(s => s.pane !== undefined)
        verify(diffs.length > 0, "a difference trace")
        verify(diffs.every(s => s.pinned === true))
        verify(all.filter(s => s.pane === undefined).every(s => s.pinned !== true))
    }

    function test_eachRulesRefusalNamesItsField() {
        const page = openTwice(true)
        const panel = find(page, "stretchesPanel")
        const problem = find(page, "stretchesProblem")
        compare(panel.fields.length, 10)
        for (const f of panel.fields) {
            for (const other of panel.fields)
                find(page, "rule_" + other.key).text = ""
            const field = find(page, "rule_" + f.key)
            compare(field.Accessible.name, f.name, f.key + "'s field")
            verify(f.name !== undefined && f.name !== "", f.key + " has a name")
            field.text = "-1"
            find(page, "stretchesApply").clicked()
            verify(problem.visible, f.key + " refused")
            verify(problem.text.indexOf(f.name + " must be a number") === 0,
                   f.key + ": " + problem.text)
        }
    }

    function test_aStoredLevelThatIsNoneTodayReadsAsTheDefaults() {
        setStoredRules("{\"pullLevel\": 500}")
        const page = openTwice()
        compare(page.comparePart.stretchesOf("pull").length, 2, "the defaults found them")
        verify(!page.stretchFailed, "not a failed read")
        compare(page.rulesProblem, fieldName(page, "pullLevel") + " must be a number from 0 to 100")
        find(page, "jumpStretches").clicked()
        verify(waitForPolish(page.Window.window), "laid out")
        compare(find(page, "stretchesProblem").text,
                fieldName(page, "pullLevel") + " must be a number from 0 to 100")
        setStoredRules("not json")
        compare(page.refreshPart.readRules("not json").pullLevel, undefined, "damaged text is no levels")
    }

    function test_theComparedRecordingTakesTheSameLevels() {
        const page = openTwice(false, true)
        find(page, "jumpStretches").clicked()
        find(page, "rule_pullRise").text = "5000"
        find(page, "stretchesApply").clicked()
        tryVerify(() => page.stretchList !== null, 10000, "the new answer")
        page.comparePart.compareWith(earlyRow)
        page.comparePart.setAlignOn("pull")
        tryVerify(() => page.pullsHere !== null && page.pullsThere !== null, 10000, "the pulls arrive")
        compare(page.pullsHere.length, 0, "none here under that rise")
        compare(page.pullsThere.length, 0, "and none there: one rule for both")
    }

    function test_aBadStoredLevelDoesNotRefuseTheComparedRecordingsAsk() {
        setStoredRules("{\"pullLevel\": 500}")
        const page = openTwice(false, true)
        page.comparePart.compareWith(earlyRow)
        page.comparePart.setAlignOn("pull")
        tryVerify(() => page.pullsHere !== null && page.pullsThere !== null, 10000, "the pulls arrive")
        compare(page.pullsHere.length, 2)
        compare(page.pullsThere.length, 1, "asked under the defaults")
    }

    function test_aRecordingsColorsStartOverAtEachOpen() {
        const page = createPage()
        page.recordings = [twiceRow, earlyRow]
        openRow(page, twiceRow)
        for (const i of [0, 1, 2]) {
            if (page.plotted[i] === true)
                page.cursorsPart.togglePlotted(i)
        }
        page.cursorsPart.togglePlotted(2)
        page.cursorsPart.togglePlotted(0)
        page.cursorsPart.togglePlotted(1)
        compare(page.panesPart.slotOf(2), 0, "the first recording's order")
        page.openPart.backToList()
        page.recordings = [twiceRow, earlyRow]
        openRow(page, earlyRow)
        const plotted = [0, 1, 2].filter(i => page.plotted[i] === true)
        verify(plotted.length >= 2, "the second recording plots some numbers")
        for (let k = 0; k < plotted.length; ++k)
            compare(page.panesPart.slotOf(plotted[k]), k, "the lowest slots, in order")
    }

    function test_aRefusedApplyLeavesTheComparedRecordingsLevelsAlone() {
        const page = openTwice(false, true)
        page.comparePart.applyStretchRules({ pullRise: 5000 })
        tryVerify(() => page.stretchList !== null, 10000, "the new answer")
        page.comparePart.applyStretchRules({ pullLevel: 150 })
        verify(page.rulesProblem !== "", "the refusal is said")
        page.comparePart.compareWith(earlyRow)
        page.comparePart.setAlignOn("pull")
        tryVerify(() => page.pullsHere !== null && page.pullsThere !== null, 10000, "the pulls arrive")
        compare(page.pullsHere.length, 0, "here by the levels in force")
        compare(page.pullsThere.length, 0, "and there by the same")
    }

    function test_aChangeOfUnitsAsksTheStretchesAgain() {
        const page = openTwice()
        page.comparePart.applyStretchRules({ cruiseFloor: 700 })
        tryVerify(() => page.stretchList !== null, 10000, "the new answer")
        compare(page.rulesProblem, "")
        compare(page.stretchUnits, 0)
        Bridge.unitSystem = 1
        tryVerify(() => page.stretchUnits === 1, 5000, "asked again in the other unit")
        tryVerify(() => page.stretchList !== null, 10000, "and answered")
        verify(page.rulesProblem.indexOf("621 mph") >= 0, "700 is no floor in mph: " + page.rulesProblem)
        compare(page.comparePart.stretchesOf("pull").length, 2, "the defaults found them")
        Bridge.unitSystem = 0
        tryVerify(() => page.stretchUnits === 0, 5000, "and back")
    }

    function test_aChangeOfUnitsKeepsTheStretchesFieldsFilled() {
        const page = openTwice(true)
        find(page, "rule_pullRise").text = "5000"
        find(page, "rule_cruiseFloor").text = "40"
        find(page, "stretchesApply").clicked()
        tryVerify(() => page.stretchList !== null, 10000, "the answer")
        try {
            Bridge.unitSystem = 1
            tryVerify(() => page.stretchUnits === 1, 5000, "asked again in the other unit")
            compare(find(page, "rule_pullRise").text, "5000", "the field keeps its level")
            compare(find(page, "rule_cruiseFloor").text, "40", "a speed field too")
            find(page, "rule_pullLevel").text = "50"
            find(page, "stretchesApply").clicked()
            compare(page.stretchRules.pullRise, 5000, "Apply sends the kept level with the typed one")
            compare(page.stretchRules.pullLevel, 50)
        } finally {
            Bridge.unitSystem = 0
        }
    }

    function test_theStretchesFieldsRoundTripInACommaLocale() {
        const page = openTwice(true)
        const panel = find(page, "stretchesPanel")
        panel.numberLocale = Qt.locale("de_DE")
        compare(panel.shown(1.125), "1,125")
        compare(panel.shown(750), "750")
        panel.rules = ({ pullHoldS: 1.125, pullRise: 5000 })
        compare(find(page, "rule_pullHoldS").text, "1,125", "written in the locale")
        compare(panel.typedRules().pullHoldS, 1.125, "and read back whole")
        compare(panel.typedRules().pullRise, 5000)
        panel.numberLocale = Qt.locale("C")
    }

    function test_aPhonesStretchesPanelTakesTheChartsPlaceUntilApplied() {
        const page = openTwice()
        Theme.compact = true
        try {
            page.width = 384
            page.height = 832
            find(page, "jumpStretches").clicked()
            verify(waitForPolish(page.Window.window), "laid out")
            verify(find(page, "stretchesPanel").visible, "the panel is up")
            verify(!find(page, "chartFrame").visible, "in the chart's place")
            find(page, "rule_pullRise").text = "5000"
            find(page, "stretchesApply").clicked()
            verify(!page.stretchesOpen, "Apply goes back")
            verify(waitForPolish(page.Window.window), "laid out")
            verify(find(page, "chartFrame").visible, "to the chart")
        } finally {
            Theme.compact = false
            page.width = 900
            page.height = 900
        }
    }

    function test_aKindWithNoStretchIsSaidSoAndAFailedPassIsNot() {
        const page = openTwice()
        verify(!find(page, "jumpPrevious_cruise").enabled)
        verify(!find(page, "jumpNext_cruise").enabled)
        verify(find(page, "jumpStatus").text.indexOf("No cruise found") >= 0)
        page.stretchFailed = true
        compare(find(page, "jumpStatus").text, "Its stretches couldn't be read")
        page.stretchFailed = false
        page.stretchList = null
        compare(find(page, "jumpStatus").text, "Looking for stretches…")
    }

    function test_theBandsFollowTheSwitchAndAReopenAsksAgain() {
        const page = openTwice(false, true)
        verify(page.bandsShown)
        find(page, "jumpBands").toggled()
        verify(!page.bandsShown, "switched off")
        find(page, "jumpBands").toggled()
        verify(page.bandsShown, "and on")
        page.openPart.backToList()
        verify(page.stretchList === null, "the list is the open's")
        page.recordings = [twiceRow, earlyRow]
        openRow(page, earlyRow)
        tryVerify(() => page.stretchList !== null, 10000, "the next recording's arrive")
        compare(page.comparePart.stretchesOf("pull").length, 1)
    }
}
