
import QtQuick
import QtTest
import App

ChartLayoutKit {
    id: kit
    name: "ChartLayout"

    function paned(seriesList, height, panes, over) {
        const o = { panes: panes || {}, gapMs: 60000 }
        for (const k in over)
            o[k] = over[k]
        return ChartLayout.layout(seriesList, chartW, height, opts(o))
    }

    function inPane(l, row) {
        return l.traces.filter(t => t.row === row)[0].pane
    }

    function test_aSeriesOwnPaneWinsAndNamesItsLabel() {
        const own = (row, lo, hi) => Object.assign(ramp(row, "rpm", lo, hi),
                                                   { pane: "difference rpm", paneLabel: "D rpm" })
        const l = paned([ramp(0, "rpm", 800, 6000), own(1, -40, 25), ramp(2, "%", 0, 100), own(3, -5, 60)],
                        600, { assign: { 1: "drive" } })
        compare(l.panes.map(p => p.key).join("|"), "unit rpm|difference rpm|unit %")
        compare(l.panes.map(p => p.label).join("|"), "rpm|D rpm|%")
        compare([0, 1, 2, 3].map(r => inPane(l, r)).join(","), "0,1,2,1")
        verify(l.panes[1].vMin <= -40 && l.panes[1].vMax >= 60 && l.panes[1].vMax < 800,
               "the difference's own range: " + l.panes[1].vMin + " to " + l.panes[1].vMax)
        const folded = paned([ramp(0, "rpm", 800, 6000), ramp(2, "%", 0, 100), own(1, -40, 25)],
                             600, { max: 2 })
        compare(folded.panes.length, 2)
        compare(folded.panes[1].label, "% \u00b7 D rpm")
        const l2 = paned([ramp(0, "rpm", 800, 6000), ramp(1, "km/h", 0, 120), ramp(2, "%", 0, 100)], 600,
                        { assign: { 0: "drive", 1: "drive" } })
        compare(l2.panes.map(p => p.key).join("|"), "drive|unit %")
        compare(inPane(l2, 1), 0)
        const l3 = layout([ramp(0, "rpm", 800, 6000), ramp(1, "%", 0, 100)])
        compare(l3.left, 0)
        compare(l3.panes.length, 1)
        compare(l3.panes[0].axis, false)
        compare(l3.panes[0].label, "")
        compare(l3.panes[0].ticks.length, 0)
        compare(l3.seams.length, 0)
        compare(l3.top, ChartLayout.top)
        compare(l3.plotH, chartH - ChartLayout.axisH - ChartLayout.top - ChartLayout.bottomPad)
        const l4 = paned([ramp(0, "rpm", 800, 6000), ramp(1, "%", 0, 100), ramp(2, "km/h", 0, 120),
                         ramp(3, "%", 10, 40), ramp(4, "mph", 0, 70)], 600)
        compare(l4.panes.map(p => p.key).join("|"), "unit rpm|unit %|speed")
        compare(l4.panes.map(p => p.label).join("|"), "rpm|%|km/h, mph")
        compare([0, 1, 2, 3, 4].map(r => inPane(l4, r)).join(","), "0,1,2,1,2")
        for (let i = 1; i < l4.panes.length; ++i) {
            near(l4.panes[i].top, l4.panes[i - 1].top + l4.panes[i - 1].h + ChartLayout.paneGap, 1e-9,
                 "pane " + i + " under the one before")
            near(l4.seams[i - 1], l4.panes[i].top - ChartLayout.paneGap / 2, 1e-9, "seam " + i)
        }
        const last = l4.panes[l4.panes.length - 1]
        near(l4.top + l4.plotH, last.top + last.h, 1e-9, "the plot's height spans the panes")
        for (const tr of l4.traces) {
            const p = l4.panes[tr.pane]
            for (const piece of tr.pieces)
                for (const pt of piece.points)
                    verify(pt.y >= p.top - 1e-9 && pt.y <= p.top + p.h + 1e-9, "row " + tr.row + " in its pane")
        }
    }

    function test_theViewsTextIsReadWithWhatIsDamagedLeftOut() {
        compare(JSON.stringify(ChartViews.viewsParse("")), "{}")
        compare(JSON.stringify(ChartViews.viewsParse("{ not json")), "{}")
        const many = {}
        for (let i = 0; i < 65; ++i)
            many["s" + i] = "own:1"
        const good = { used: 5, assign: { "Engine speed": "own:1" }, shares: { "3": [1, 2, 1] } }
        const text = JSON.stringify({
            a: good,
            badAssign: { used: 1, assign: { x: 5 } },
            badShares: { used: 1, shares: { "3": [1, 2] } },
            zeroShare: { used: 1, shares: { "2": [1, 0] } },
            notAnObject: 7,
            tooMany: { used: 1, assign: many },
            fine: { used: 9 }
        })
        const got = ChartViews.viewsParse(text)
        compare(Object.keys(got).sort().join(","), "a,fine")
        compare(JSON.stringify(got.a), JSON.stringify(good))
        compare(JSON.stringify(got.fine.assign), "{}")
        compare(JSON.stringify(ChartViews.viewsParse(" ".repeat(ChartViews.viewsMaxText + 1))), "{}")

        const whole = { used: 3, assign: { RPM: "own:1" }, shares: {}, count: 3,
                        heights: { "unit rpm": 2, "own:1": 0.5 }, order: ["own:1", "unit rpm"], closed: ["Boost"] }
        compare(JSON.stringify(ChartViews.viewEntry(whole)), JSON.stringify(whole), "the new keys are read and kept")
        const long = n => Array.from({ length: n }, (_, i) => "k" + i)
        const wide = {}
        for (const k of long(ChartViews.viewsMaxSignals + 1))
            wide[k] = 1
        const damage = {
            heights: ["text", [1], {}, { "unit rpm": "2" }, { "unit rpm": 0 }, { "unit rpm": -1 }, { "unit rpm": null },
                      { "unit rpm": Infinity }, { ["k".repeat(41)]: 1 },
                      wide],
            order: ["own:1", [5], [[]], [""], ["x".repeat(41)], [], long(ChartViews.viewsMaxSignals + 1)],
            closed: ["Boost", [5], [""], ["x".repeat(201)], [], long(ChartViews.viewsMaxSignals + 1)]
        }
        for (const key of Object.keys(damage)) {
            for (const bad of damage[key]) {
                const e = ChartViews.viewEntry(Object.assign({}, whole, { [key]: bad }))
                verify(e !== null, key + " " + JSON.stringify(bad).slice(0, 40) + " keeps the entry")
                compare(e[key], undefined, key + " " + JSON.stringify(bad).slice(0, 40) + " costs only itself")
                for (const other of Object.keys(whole).filter(k => k !== key))
                    compare(JSON.stringify(e[other]), JSON.stringify(whole[other]), other + " stays")
            }
        }
        const clamped = ChartViews.viewEntry({ used: 1, heights: { a: 100, b: 0.001 } }).heights
        compare(clamped.a, ChartViews.viewsMaxWeight)
        compare(clamped.b, ChartViews.viewsMinWeight)
        const fat = {}
        for (let i = 0; i < 100; ++i) {
            const assign = {}
            for (let j = 0; j < ChartViews.viewsMaxSignals; ++j)
                assign[String(j).padStart(3, "0") + "x".repeat(190)] = "own:1"
            fat["r" + i] = { used: i, assign: assign }
        }
        const fit = ChartViews.viewsTrim(fat)
        verify(JSON.stringify(fit).length <= ChartViews.viewsMaxText, "the text fits what is read back")
        verify(fit.r99 !== undefined && fit.r0 === undefined, "the oldest went first")
        verify(Object.keys(ChartViews.viewsParse(JSON.stringify(fit))).length > 0, "and it reads")

        let v = ChartViews.viewsWith({}, "r1", { assign: { RPM: "own:1" } }, 100)
        compare(v.r1.used, 100)
        compare(v.r1.assign.RPM, "own:1")
        compare(v.r1.shares, undefined, "no shares are written")
        v = ChartViews.viewsWith({ r1: { used: 1, assign: {}, shares: { "3": [1, 2, 1] } } }, "r1",
                                 { heights: { "unit rpm": 2 }, order: ["own:1"], closed: ["Boost"] }, 100)
        compare(v.r1.shares, undefined, "the sizes by pane take over from the old ones")
        v = ChartViews.viewsWith(v, "r1", { assign: { RPM: "own:1" } }, 150)
        compare(JSON.stringify([v.r1.heights, v.r1.order, v.r1.closed]),
                JSON.stringify([{ "unit rpm": 2 }, ["own:1"], ["Boost"]]), "a field left out stays")
        v = ChartViews.viewsWith(v, "r1", { heights: {}, order: null, closed: [], assign: {} }, 160)
        compare(v.r1, undefined, "cleared, no entry")
        v = ChartViews.viewsWith({}, "r1", { assign: { RPM: "own:1" } }, 100)
        v = ChartViews.viewsWith(v, "r1", { shares: { "3": [1, 1, 1] } }, 200)
        compare(v.r1.used, 200)
        compare(v.r1.assign.RPM, "own:1", "a field left out stays")
        v = ChartViews.viewsTouched(v, "r1", 300)
        compare(v.r1.used, 300)
        compare(JSON.stringify(ChartViews.viewsTouched(v, "other", 400)), JSON.stringify(v), "no entry, no stamp")
        v = ChartViews.viewsWith(v, "r1", { assign: {} }, 500)
        verify(v.r1 !== undefined, "the heights still hold it")
        v = ChartViews.viewsWith(v, "r1", { shares: {} }, 600)
        compare(v.r1, undefined, "nothing left, no entry")
        let v2 = {}
        for (let i2 = 0; i2 < ChartViews.viewsMax; ++i2)
            v2 = ChartViews.viewsWith(v2, "r" + i2, { assign: { RPM: "own:1" } }, 1000 + i2)
        compare(Object.keys(v2).length, ChartViews.viewsMax)
        v2 = ChartViews.viewsTouched(v2, "r0", 5000)
        v2 = ChartViews.viewsWith(v2, "new", { assign: { RPM: "own:1" } }, 6000)
        compare(Object.keys(v2).length, ChartViews.viewsMax)
        verify(v2.r0 !== undefined && v2.new !== undefined, "the used and the new stay")
        compare(v2.r1, undefined, "the least recently used went")
    }

    Component {
        id: panesComponent
        ChartPanes { }
    }

    function test_aPairSharesAPaneOnceTwoArePlotted() {
        compare(["RPM", "Engine Speed", "Engine Load", "Absolute Load", "Vehicle Speed", "Fuel Level",
                 "Short Term Fuel Trim B1", "Long Term Fuel Trim B2", "Commanded Lambda", "Wideband AFR",
                 "Coolant Temp"].map(n => ChartViews.pairOf(n)).join("|"),
                "pair:engine|pair:engine|pair:engine|pair:engine|||pair:trim 1|pair:trim 2|pair:mixture|pair:mixture|")
        const names = ["RPM", "Engine Load", "Short Term Fuel Trim B1", "Long Term Fuel Trim B1",
                       "Short Term Fuel Trim B2", "O2 S1 Lambda (V)", "Wideband AFR", "Coolant Temp"]
        const host = (plotted, assign) => ({
            recording: { signalList: names.map((n, i) => ({ index: i, key: "", name: n, isText: false })) },
            plotted: plotted, viewAssign: assign, panesByKey: false })
        const some = { 0: true, 1: true, 2: true, 3: true, 4: true, 5: true, 7: true }
        const part = createTemporaryObject(panesComponent, kit, { host: host(some, {}) })
        compare(JSON.stringify(part.assignRows()),
                JSON.stringify({ 0: "pair:engine", 1: "pair:engine", 2: "pair:trim 1", 3: "pair:trim 1" }),
                "a lone member and an unpaired signal go by unit")
        const all = Object.assign({ 6: true }, some)
        part.host = host(all, {})
        compare(part.assignRows()[5], "pair:mixture", "a newly plotted AFR brings lambda to its pane")
        compare(part.assignRows()[6], "pair:mixture")
        part.host = host(all, { "RPM": "own:1" })
        compare(part.assignRows()[1], "own:1", "the load joins the pane the person gave RPM")
        part.host = host(all, { "Engine Load": "unit" })
        compare(part.assignRows()[0], undefined, "the load kept by unit leaves RPM alone")
        compare(part.assignRows()[1], undefined)
        part.host = host(all, { "Engine Load": "unit %" })
        compare(part.assignRows()[0], undefined, "a partner on a unit's pane draws nobody after it")
        const row = i => part.host.recording.signalList[i]
        verify(part.hasPartner(row(0)), "a keyless RPM has its load to stay out of")
        verify(!part.hasPartner(row(4)), "a lone bank's trim has none")

        const l = paned([ramp(0, "rpm", 800, 6000), ramp(1, "%", 0, 100), ramp(2, "%", -10, 10),
                         ramp(3, "%", -5, 5)], 600,
                        { assign: { 0: "pair:engine", 1: "pair:engine", 2: "pair:trim 1", 3: "pair:trim 1" } })
        compare(l.panes.map(p => p.key + " " + p.axis + " " + p.label).join("|"),
                "pair:engine false rpm \u00b7 %|pair:trim 1 true %")
        verify(l.traces.find(t => t.row === 1).vMax <= 100 + 1e-9, "the load keeps its own scale beside RPM")
        const afr = paned([ramp(0, "", 0, 2), ramp(1, "AFR", 10, 20)], 600,
                          { assign: { 0: "pair:mixture", 1: "pair:mixture" } })
        compare(afr.panes.map(p => p.key + " " + p.axis + " [" + p.label + "]").join("|"),
                "pair:mixture false [AFR]", "a unitless lambda adds no empty word to the label")
    }

    function test_aViewKeepsThePaneCountItWasGiven() {
        const got = ChartViews.viewsParse(JSON.stringify({
            three: { used: 1, count: 3 }, none: { used: 1, count: 0 }, nine: { used: 1, count: 9 },
            half: { used: 1, count: 2.5 }, word: { used: 1, count: "3" } }))
        compare(Object.keys(got).join(","), "three")
        compare(got.three.count, 3)
        let v = ChartViews.viewsWith({}, "r", { count: 6 }, 10)
        compare(v.r.count, 6, "a count alone keeps the entry")
        v = ChartViews.viewsWith(v, "r", { assign: { RPM: "own:1" } }, 20)
        compare(v.r.count, 6, "a field left out stays")
        v = ChartViews.viewsWith(v, "r", { assign: {}, count: null }, 30)
        compare(v.r, undefined, "nothing left, no entry")
        const many = [0, 1, 2, 3, 4, 5].map(i => ramp(i, "u" + i, 0, 10 + i))
        compare(paned(many, 900, { max: 6 }).panes.length, 6, "six asked, six drawn")
        compare(paned(many, 900, { max: 5 }).panes.map(p => p.key).pop(), "mixed")
        const folded = paned(many, 900, { max: 5 })
        compare(folded.traces.map(t => t.paneKey).sort().join("|"), many.map(s => "unit " + s.unit).join("|"),
                "a trace names the pane it came from, folded or not")
        compare(ChartLayout.foldedPanes(folded), 2, "two folded panes say 2")
        compare(ChartLayout.foldedPanes(paned(many, 900, { max: 3 })), 4)
        compare(ChartLayout.foldedPanes(paned(many, 900, { max: 6 })), 0)
    }

    function test_aPanesRangeIsItsTracesPadded() {
        const l = paned([ramp(0, "%", 10, 40), ramp(1, "%", 20, 90)], 400)
        const p = l.panes[0]
        near(p.vMin, 10 - 4, 1e-9, "low")
        near(p.vMax, 90 + 4, 1e-9, "high")
        compare(p.manual, false)
        const yOf = v => p.top + (p.vMax - v) / (p.vMax - p.vMin) * p.h
        const byRow = row => l.traces.filter(t => t.row === row)[0]
        near(byRow(0).endY, yOf(40), 1e-6, "40 % on the shared scale")
        near(byRow(1).endY, yOf(90), 1e-6, "90 % on the shared scale")
        const l2 = paned([ramp(0, "rpm", 800, 6000), ramp(1, "%", 0, 100)], 400)
        let widest = 0
        for (const p2 of l2.panes) {
            verify(p2.ticks.length >= 2 && p2.ticks.length <= 4, p2.key + ": " + p2.ticks.length + " ticks")
            widest = Math.max(widest, 7 * p2.label.length)
            for (const tick of p2.ticks) {
                near(tick.y, p2.top + (p2.vMax - tick.value) / (p2.vMax - p2.vMin) * p2.h, 1e-9, "tick " + tick.value)
                compare(tick.caption, String(tick.value))
                compare(tick.captioned, tick.y - ChartLayout.labelPx / 2 >= p2.top + ChartLayout.labelPx + 1)
                if (tick.captioned)
                    widest = Math.max(widest, 7 * tick.caption.length)
                verify(l2.hGrid.indexOf(tick.y) >= 0, "a grid line at each tick")
            }
        }
        compare(l2.left, widest + ChartLayout.axisGap)
        compare(l2.labelX, l2.left + l2.plotW + 6)
        for (const tr of l2.traces)
            verify(tr.pieces[0].points[0].x >= l2.left, "the traces start at the plot")
        const l3 = paned([ramp(0, "rpm", 800, 6000), ramp(1, "%", 0, 100)], 400,
                        { ranges: { "unit %": { vMin: 20, vMax: 60 } } })
        const p3 = l3.panes[1]
        compare(p3.manual, true)
        compare(p3.vMin, 20)
        compare(p3.vMax, 60)
        compare(l3.panes[0].manual, false)
        const tr3 = l3.traces.filter(t => t.row === 1)[0]
        compare(tr3.pieces.length, 1, "one run inside the pane")
        const pts = tr3.pieces[0].points
        near(pts[0].y, p3.top + p3.h, 1e-6, "enters at the foot")
        near(pts[pts.length - 1].y, p3.top, 1e-6, "leaves at the top")
        verify(tr3.endY >= p3.top && tr3.endY <= p3.top + p3.h, "its label inside")
        const pts2 = [{ x: 0, y: 0 }, { x: 10, y: 100 }, { x: 20, y: 0 }, { x: 30, y: 50 }]
        const runs = ChartLayout.clipLine(pts2, 25, 75)
        compare(runs.length, 3)
        compare(JSON.stringify(runs[0]), JSON.stringify([{ x: 2.5, y: 25 }, { x: 7.5, y: 75 }]))
        compare(JSON.stringify(runs[1]), JSON.stringify([{ x: 12.5, y: 75 }, { x: 17.5, y: 25 }]))
        compare(JSON.stringify(runs[2]), JSON.stringify([{ x: 25, y: 25 }, { x: 30, y: 50 }]))
        const two = paned([ramp(0, "rpm", 800, 6000), ramp(1, "%", 0, 100)], 400,
                          { shares: { 2: [3, 1] } })
        near(two.panes[0].h / two.panes[1].h, 3, 1e-9, "three to one")
        const keyed = { "unit rpm": 1.5, "unit %": 0.5 }
        const third = ramp(2, "km/h", 0, 120)
        const byKey = paned([ramp(0, "rpm", 800, 6000), ramp(1, "%", 0, 100)], 900, { heights: keyed })
        const added = paned([ramp(0, "rpm", 800, 6000), ramp(1, "%", 0, 100), third], 900, { heights: keyed })
        near(byKey.panes[0].h / byKey.panes[1].h, 3, 1e-9, "a size by pane key")
        near(added.panes[0].h / added.panes[1].h, 3, 1e-9, "kept when a pane is added")
        near(added.panes[2].h, (added.panes[0].h + added.panes[1].h + added.panes[2].h) / 3, 1e-9,
             "the new pane takes an average share")
        const uneven = { "unit rpm": 2.4, "unit %": 0.3, speed: 0.3 }
        const joined = paned([ramp(1, "%", 0, 100), ramp(2, "km/h", 0, 120), ramp(3, "bar", 0, 10)], 900, { heights: uneven })
        near(joined.panes[2].h, joined.panes[0].h, 1e-9, "a new pane is as tall as the others when they were set alike")
        const set = paned([ramp(0, "rpm", 800, 6000), ramp(1, "%", 0, 100), third], 900,
                          { heights: { "unit rpm": 3, "unit %": 1 } })
        near(set.panes[2].h / set.panes[0].h, 2 / 3, 1e-9, "and the mean of those present when they were not")
        const moved = paned([ramp(1, "%", 0, 100), ramp(0, "rpm", 800, 6000)], 900, { heights: keyed })
        near(moved.panes[0].h / moved.panes[1].h, 1 / 3, 1e-9, "a size goes with its pane, not its place")
        const both = paned([ramp(0, "rpm", 800, 6000), ramp(1, "%", 0, 100)], 900,
                           { shares: { 2: [1, 3] }, heights: { "unit rpm": 3, "unit %": 1 } })
        near(both.panes[0].h / both.panes[1].h, 3, 1e-9, "weights win over old shares")
        const odd = paned([ramp(0, "rpm", 800, 6000), ramp(1, "%", 0, 100)], 900,
                          { heights: { "unit rpm": "x", "unit %": -2, other: 5 } })
        near(odd.panes[0].h, odd.panes[1].h, 1e-9, "a weight that is no number is an average one")
        const kept = ChartLayout.heightsKept({ a: 2, b: 0.5, "unit rpm": 9 }, { "unit rpm": 1.23456789, "unit %": 0.7,
                                                                           ["x".repeat(41)]: 1 })
        compare(JSON.stringify(kept), JSON.stringify({ a: 2, b: 0.5, "unit rpm": 1.2346, "unit %": 0.7 }),
                "the others stay, the long key is left out")
        const crowd = {}
        for (let i = 0; i < 70; ++i)
            crowd["p" + i] = 1
        const trimmed = ChartLayout.heightsKept(crowd, { "unit rpm": 1, "unit %": 1 })
        compare(Object.keys(trimmed).length, ChartViews.viewsMaxSignals)
        verify(trimmed["unit rpm"] === 1 && trimmed.p69 === 1 && trimmed.p0 === undefined, "the oldest others went")
        const fair = ChartLayout.paneHeights([1, 3], 2, 200, 72)
        compare(fair.join(","), "72,128")
        compare(ChartLayout.paneHeights(null, 3, 300, 72).join(","), "100,100,100")
        compare(ChartLayout.paneHeights([1, 1], 3, 300, 72).join(","), "100,100,100",
                "shares for another count are ignored")
        const s4 = ChartLayout.seamShares([100, 100, 100], 0, 20, 72)
        compare(s4.map(v => Math.round(v * 300)).join(","), "120,80,100")
        const l4 = paned([ramp(0, "%", 0, 100), ramp(1, "rpm", 800, 6000)], 400)
        const p4 = l4.panes[0]
        compare(ChartLayout.paneAt(l4, p4.top + 1), 0)
        compare(ChartLayout.paneAt(l4, l4.seams[0]), -1, "a seam is no pane")
        compare(ChartLayout.paneAt(l4, l4.panes[1].top + 1), 1)
        const y = p4.top + p4.h / 4
        const v = ChartLayout.valueAt(p4, y)
        near(v, p4.vMax - (p4.vMax - p4.vMin) / 4, 1e-9, "a quarter down")
        const zoomed = ChartLayout.scaledRange(p4, y, 0.5)
        near(zoomed.vMax - zoomed.vMin, (p4.vMax - p4.vMin) / 2, 1e-9, "half the range")
        near(ChartLayout.valueAt({ top: p4.top, h: p4.h, vMin: zoomed.vMin, vMax: zoomed.vMax }, y), v, 1e-9,
             "the value under the pointer stays")
        const panned = ChartLayout.pannedRange({ vMin: 0, vMax: 100 }, 200, 50)
        compare(panned.vMin, 25)
        compare(panned.vMax, 125)
    }

}
