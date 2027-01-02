
import QtQuick
import QtTest
import App

ChartLayoutKit {
    name: "ChartLayout"

    function columns(row, lows, highs, decimals) {
        return { row: row, columns: { lows: lows, highs: highs }, decimals: decimals || 0, unit: "" }
    }

    function zigzag(n) {
        const pairs = []
        for (let i = 0; i < n; ++i)
            pairs.push([i * 100, i % 2 === 0 ? 0.8 : 1.3])
        return pairs
    }

    function bandsOf(tr) { return tr.pieces.filter(p => p.band) }

    function linesOf(tr) { return tr.pieces.filter(p => !p.band) }

    function bandSpan(tr) {
        let span = 0
        for (const b of bandsOf(tr))
            span += b.top[b.top.length - 1].x - b.top[0].x
        return span
    }

    function test_aSwingingCrowdedTraceDrawsAsABand() {
        const l = layout([series(0, zigzag(360), 2), series(1, [[0, 1], [35900, 2]])])
        verify(l)
        const byRow = row => l.traces.filter(t => t.row === row)[0]
        const dense = byRow(0)
        const seg = dense.segments[0]
        compare(bandsOf(dense).length, 1, "one band, 360 points over " + l.plotW + " px")
        verify(bandSpan(dense) >= 0.9 * (seg[seg.length - 1].x - seg[0].x),
               "the band spans " + bandSpan(dense) + " px")
        const ys = seg.map(p => p.y)
        const top = Math.min.apply(null, ys), bottom = Math.max.apply(null, ys)
        const b = bandsOf(dense)[0]
        for (let i = 1; i < b.top.length - 1; ++i) {
            near(b.top[i].y, top, 0.001, "column " + i + "'s top")
            near(b.bottom[i].y, bottom, 0.001, "column " + i + "'s bottom")
            verify(b.top[i].x > b.top[i - 1].x, "left to right")
        }
        const sparse = byRow(1)   // two points across the plot
        compare(sparse.pieces.length, sparse.segments.length, "a piece a segment")
        for (let i = 0; i < sparse.pieces.length; ++i) {
            compare(sparse.pieces[i].band, false)
            compare(sparse.pieces[i].points, sparse.segments[i])
        }
        const wide = ChartLayout.layout([series(0, zigzag(40), 2)], 1200, chartH, opts({}))
        compare(bandsOf(wide.traces[0]).length, 0, "40 points over 1200 px")
    }

    function test_aCrowdedTraceBandsOnlyWhereItSwings() {
        const l = ChartLayout.layout([series(0, zigzag(151), 2)], 355, chartH, opts({}))
        const tr = l.traces[0]
        const seg = tr.segments[0]
        const spacing = (seg[seg.length - 1].x - seg[0].x) / (seg.length - 1)
        near(spacing, ChartLayout.bandColumnW, 0.0001, "a point on every column edge")
        verify(bandSpan(tr) >= 0.9 * (seg[seg.length - 1].x - seg[0].x),
               "the band spans " + bandSpan(tr) + " px")
        const pairs2 = []
        for (let i2 = 0; i2 < 360; ++i2)
            pairs2.push([i2 * 100, i2 / 3.6 + (i2 % 2 ? 5 : 0)])
        const l2 = layout([series(0, pairs2, 0)])
        const tr3 = l2.traces[0]
        const seg3 = tr3.segments[0]
        const wiggle = Math.abs(seg3[1].y - seg3[0].y)
        verify(wiggle > ChartLayout.bandSwingMin && wiggle < ChartLayout.bandSwingShare * l2.plotH,
               "a " + wiggle + " px wiggle on a " + l2.plotH + " px plot")
        compare(bandsOf(tr3).length, 0, "no band")
        const pairs3 = []
        for (let i3 = 0; i3 < 360; ++i3)
            pairs3.push([i3 * 100, i3 === 180 ? 2 : 1])
        const tr4 = layout([series(0, pairs3, 2)]).traces[0]
        const bands = bandsOf(tr4)
        compare(bands.length, 1, "one band, at the spike")
        verify(bandSpan(tr4) <= 4 * ChartLayout.bandColumnW, "the band spans " + bandSpan(tr4) + " px")
        const peak = tr4.segments[0][180].y
        near(Math.min.apply(null, bands[0].top.map(p => p.y)), peak, 0.001, "the top edge's peak")
        compare(linesOf(tr4).length, 2, "the line on either side")
    }

    function test_eachTraceScalesToItsOwnRange() {
        const l = layout([series(0, [[0, 0], [1000, 100], [2000, 50]]),
                          series(1, [[0, 1000], [1000, 3000], [2000, 2000]])],
                         { minSpanUnits: 0 })
        for (const tr of l.traces) {
            compare(tr.segments.length, 1, "row " + tr.row + " is one segment")
            const ys = tr.segments[0].map(p => p.y)
            near(ys[0], l.top + l.plotH, 0.01, "row " + tr.row + " minimum at the bottom")
            near(ys[1], l.top, 0.01, "row " + tr.row + " maximum at the top")
            near(ys[2], l.top + l.plotH / 2, 0.01, "row " + tr.row + " midpoint halfway")
            near(tr.endY, ys[2], 0.01, "the trace ends at its last sample")
        }
        const xs = l.traces[0].segments[0].map(p => p.x)
        compare(xs[0], 0)
        compare(xs[2], l.plotW - 1)
        near(xs[1], (l.plotW - 1) / 2, 0.01, "time runs left to right")
        const a = series(0, [[0, 0], [1000, 100]])
        const b = series(0, [[0, 0], [1000, 200]])
        a.scaleKey = 0
        b.scaleKey = 0
        const shared = layout([a, b], { minSpanUnits: 0 })
        near(shared.traces.find(t => t.endY > shared.top + 1).segments[0][1].y,
             shared.top + shared.plotH / 2, 0.01, "100 of 200: halfway")
        near(shared.traces.find(t => t.endY <= shared.top + 1).segments[0][1].y, shared.top, 0.01,
             "200 at the top")

        const flats = layout([series(0, [[0, 7], [1000, 7]]), series(1, [[0, 3], [1000, 3]]),
                              series(2, [[0, 7], [1000, 7]])].map((s, i) => {
                                  if (i !== 1) s.scaleKey = 5
                                  return s
                              }), { minSpanUnits: 0 })
        const y = row => flats.traces.find(t => t.row === row).segments[0][0].y
        near(y(0), y(2), 0.01, "one key, one lane")
        near(y(0), flats.top + flats.plotH / 3, 0.01, "the first lane")
        near(y(1), flats.top + flats.plotH * 2 / 3, 0.01, "the unkeyed one the second")
        const fuel = [series(0, [[0, 71], [1000, 73], [2000, 71], [3000, 73]])]
        const wide = layout(fuel, { minSpanUnits: 20 })
        const ys4 = wide.traces[0].segments[0].map(p => p.y)
        near(Math.max(...ys4) - Math.min(...ys4), wide.plotH * 2 / 20, 0.01,
             "two units of a twenty-unit span")
        near((Math.max(...ys4) + Math.min(...ys4)) / 2, wide.top + wide.plotH / 2, 0.01,
             "widened around the midpoint")
        const pairs = [[0, 1], [1000, 2], [2000, 3], [6000, 4], [7000, 5]]
        const broken = layout([series(0, pairs)], { gapMs: 3000 })
        compare(broken.traces[0].segments.length, 2, "one gap of 4 s")
        compare(broken.traces[0].segments[0].length, 3)
        compare(broken.traces[0].segments[1].length, 2)
        near(broken.traces[0].endY, broken.traces[0].segments[1][1].y, 0.01,
             "the trace still ends at its last sample")

        const joined = layout([series(0, pairs)], { gapMs: 5000 })
        compare(joined.traces[0].segments.length, 1, "4 s is under a 5 s gap")
        compare(joined.traces[0].segments[0].length, 5)
    }

    function test_aWindowSpansTheAxis() {
        const l = layout([series(0, [[100000, 0], [102000, 1]])], { windowMs: 30000 })
        compare(l.ticks[l.ticks.length - 1].seconds, 30, "the axis runs back 30 s")
        const xs = l.traces[0].segments[0].map(p => p.x)
        verify(xs[0] > l.plotW * 0.9, "the first sample is at x " + xs[0] + " of " + l.plotW)
        compare(xs[xs.length - 1], l.plotW - 1, "the newest at the right edge")
        const moved = layout([series(0, [[100000, 0], [102000, 1]])],
                             { windowMs: 30000, windowEndMs: 105000 })
        const mx = moved.traces[0].segments[0].map(p => p.x)
        near(mx[mx.length - 1], (moved.plotW - 1) * 27 / 30, 0.01,
             "the window ends 3 s on: the trace stops where its sample is")
        compare(moved.ticks[0].x, moved.plotW - 1, "now stays at the right edge")
        compare(moved.traces[0].segments[0].length, 2, "nothing drawn past the last sample")
        const behind = layout([series(0, [[100000, 0], [102000, 1]])],
                              { windowMs: 30000, windowEndMs: 101000 })
        compare(behind.traces[0].segments[0].map(p => p.x)[1], behind.plotW - 1,
                "an end before the newest sample changes nothing")
        compare(ChartLayout.tickStep(6.5), 2)
        compare(ChartLayout.tickStep(12.5), 5)
        compare(ChartLayout.tickStep(60), 5)
        compare(ChartLayout.tickStep(60, 20, 40), 5, "room enough at 5 s")
        compare(ChartLayout.tickStep(60, 6, 40), 10, "raised until 40 px fit")
        compare(ChartLayout.tickStep(5000, 0.01, 40), 600, "the longest step at most")
        const l2 = layout([series(0, [[0, 0], [10000, 1]])])
        compare(l2.ticks.map(t => t.seconds).join(","), "0,2,4,6,8,10")
        compare(l2.ticks[0].x, l2.plotW - 1, "now is at the right edge")
        compare(l2.ticks[5].x, 0, "the oldest sample is at the left edge")
        verify(l2.ticks[0].captioned)
        verify(!l2.ticks[5].captioned, "no room left of x = 0 for a centered caption")
        verify(l2.ticks[4].captioned, "the second tick's x is " + l2.ticks[4].x)
        compare(l2.ticks[0].align, "right", "now sits against the edge")
        compare(l2.ticks[1].align, "center")
        compare(l2.hGrid.length, 3)
        near(l2.hGrid[1], l2.top + l2.plotH / 2, 0.01, "quarter lines")
    }

    function test_labelsAreNudgedApartInsideThePlot() {
        const l = layout([series(0, [[0, 0], [1000, 1], [2000, 0.5]]),
                          series(1, [[0, 10], [1000, 20], [2000, 15]]),
                          series(2, [[0, 100], [1000, 300], [2000, 200]])],
                         { minSpanUnits: 0 })
        const ys = l.traces.map(t => t.labelY)
        const mid = l.top + l.plotH / 2
        near(ys[0], mid, 0.01, "the first label sits on its trace")
        near(ys[1], mid + ChartLayout.lineH, 0.01, "one line below")
        near(ys[2], mid + 2 * ChartLayout.lineH, 0.01, "two lines below")
        verify(ys[0] < ys[1] && ys[1] < ys[2], "returned top down")

        const edges = layout([series(0, [[0, 0], [1000, 1]]),
                              series(1, [[0, 1], [1000, 0]])], { minSpanUnits: 0 })
        const half = ChartLayout.lineH / 2
        near(edges.traces[0].labelY, edges.top + half, 0.01, "the top label stays inside")
        near(edges.traces[1].labelY, edges.top + edges.plotH - half, 0.01,
             "the bottom label stays inside")

        const closer = Math.floor(stacked(1).plotH / ChartLayout.lineH) + 2
        const tight = stacked(closer)
        verify(closer * ChartLayout.labelPx <= tight.plotH, "the case needs tightening only")
        compare(checkLabelRows(tight, closer + " traces"), closer, "every label shows")

        const many = 2 * Math.floor(stacked(1).plotH / ChartLayout.labelPx)
        const thin = stacked(many)
        compare(thin.traces.length, many, "every trace is still drawn")
        compare(checkLabelRows(thin, many + " traces"),
                Math.floor(thin.plotH / ChartLayout.labelPx), "as many as fit at labelPx")
        verify(thin.traces[0].labeled && thin.traces[many - 1].labeled,
               "the stack's ends keep their labels")

        const order = l => l.traces.map(t => t.row).join(",")
        const cross = (held, aEnd, bEnd, unit) => {
            const a = series(0, [[0, 0], [1000, aEnd]], 0, unit)
            const b = series(1, [[0, 100], [1000, bEnd]], 0, unit)
            a.scaleKey = 0
            b.scaleKey = 0
            return layout([a, b], { minSpanUnits: 0, held: held })
        }
        const first = cross(null, 50, 51)
        compare(order(first), "1,0", "a fresh pair goes by where the ends are")
        const jitter = cross(first.held, 51, 50)
        compare(order(jitter), "1,0", "ends about equal: no swap")
        verify(jitter.traces[0].labelY < jitter.traces[1].labelY, "still one line apart")
        compare(order(cross(null, 51, 50)), "0,1", "a fresh set ignores the last order")
        const clear = cross(jitter.held, 60, 50)
        compare(order(clear), "0,1", "clearly past each other: one swap")
        compare(order(cross(clear.held, 50, 51)), "0,1", "and the new order holds through the next jitter")
        compare(order(cross(first.held, 51, 50, "x")), "0,1", "a new set of traces starts fresh")
        const three = (held, ends) => {
            const list = [0, 100, 50].map((from, row) => {
                const s = series(row, [[0, from], [1000, ends[row]]])
                s.scaleKey = 0
                return s
            })
            return layout(list, { minSpanUnits: 0, held: held })
        }
        const endOf = (l, row) => l.traces.find(t => t.row === row).endY
        const cal = three(null, [60, 50, 40])
        const valuesPerLine = 20 * ChartLayout.lineH / (endOf(cal, 2) - endOf(cal, 0))
        const ends = (a, b, c) => [a, b, c].map(lines => 50 + lines * valuesPerLine)
        const start = three(null, ends(2, 1, 0))
        compare(order(start), "0,1,2", "fresh: the highest end on top")
        const ahead = three(start.held, ends(0, 0.4, 0.8))
        compare(order(ahead), "1,2,0", "no neighbor pair is a half line apart, yet rows 0 and 2 are 0.8")
        for (let i = 0; i < 3; ++i)
            for (let j = i + 1; j < 3; ++j)
                verify(ahead.traces[i].endY - ahead.traces[j].endY <= ChartLayout.lineH / 2 + 0.01,
                       "no label sits above one whose end is over half a line higher")
        const near3 = three(start.held, ends(0, 0.4, 0.2))
        compare(order(near3), "0,1,2", "every pair within half a line: nothing moves")
        for (const l of [first, jitter, clear]) {
            verify(l.traces[1].labelY - l.traces[0].labelY >= ChartLayout.labelPx - 0.01, "labels never overlap")
            verify(l.traces[0].labelY - ChartLayout.lineH / 2 >= l.top - 0.01, "and stay inside the plot")
        }
    }

    function stacked(n) {
        const list = []
        for (let i = 0; i < n; ++i)
            list.push(series(i, [[0, 0], [1000, 10], [2000, 5]]))
        return layout(list, { minSpanUnits: 0 })
    }

    function checkLabelRows(l, what) {
        const ys = l.traces.filter(t => t.labeled).map(t => t.labelY)
        const step = ys.length > 1 ? ys[1] - ys[0] : ChartLayout.lineH
        for (let i = 1; i < ys.length; ++i) {
            verify(ys[i] - ys[i - 1] >= ChartLayout.labelPx - 0.01,
                   what + ": rows " + (i - 1) + " and " + i + " overlap")
            verify(ys[i] - ys[i - 1] <= ChartLayout.lineH + 0.01,
                   what + ": rows " + (i - 1) + " and " + i + " spread past lineH")
        }
        verify(ys[0] - step / 2 >= l.top - 0.01, what + ": the top row leaves the plot")
        verify(ys[ys.length - 1] + step / 2 <= l.top + l.plotH + 0.01,
               what + ": the bottom row leaves the plot")
        return ys.length
    }

    function test_absoluteTicksFallOnWholeStepsAndRunThroughZero() {
        const l = layout([columns(0, [1, 2, 3], [1, 2, 3])],
                         { span: { t0: 12000, t1: 42000 }, absolute: true })
        compare(l.ticks.map(t => t.seconds).join(","), "15,20,25,30,35,40")
        near(l.ticks[0].x, (15000 - 12000) / 30000 * (l.plotW - 1), 0.01, "15 s")
        for (const tick of l.ticks) {
            compare(tick.align, "center")
            compare(tick.caption, String(tick.seconds))
        }
        verify(l.ticks[0].captioned)
        const over = { span: { t0: 12000, t1: 42000 }, absolute: true }
        const plain = layout([columns(0, [1, 2, 3], [1, 2, 3])], over)
        over.tags = [{ ms: 20000, width: 40 }]
        const l2 = layout([columns(0, [1, 2, 3], [1, 2, 3])], over)
        const hidden = l2.ticks.filter(t => !t.captioned).map(t => t.seconds)
        compare(plain.ticks.filter(t => !t.captioned).length, 0, "all captioned without a tag")
        compare(hidden.join(","), "20", "only the tick under the tag, and no other")
    }
}
