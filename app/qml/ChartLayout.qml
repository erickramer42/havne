
pragma Singleton
import QtQml

QtObject {
    readonly property int labelPx: 11    // the value labels' font size
    readonly property int lineH: 14      // a value label's row, room permitting
    readonly property int swatchW: 12    // the stroke sample before a label
    readonly property int axisH: 16      // the time axis under the plot
    readonly property int axisHCursor: 24 // a phone's, with a cursor's handle in it
    readonly property int top: 6         // above the plot
    readonly property int bottomPad: 4
    readonly property int labelGap: 14   // between the plot and the labels' column
    readonly property int minTickX: 24   // no caption left of this
    readonly property int lineW: 2
    readonly property real bandEdgeW: 1.5
    readonly property int denseSpacing: 3   // px a point, below which it's dense
    readonly property int denseLeave: 4     // px per point, past which a dense trace is sparse again
    readonly property int heldRangeSteps: 8
    readonly property real narrowShare: 0.7
    readonly property real flatLeave: 1.5
    readonly property int bandColumnW: 2    // px of the plot a band column covers
    readonly property real bandSwingShare: 0.1   // of the plot's height, the least swing banded
    readonly property int bandSwingMin: 6        // px, the least on a short plot

    readonly property var tickSteps: [1, 2, 5, 10, 15, 30, 60, 120, 300, 600]
    function tickStep(spanS, pxPerS, roomPx) {
        const floor = spanS > 12 ? 5 : spanS > 6 ? 2 : 1
        for (const step of tickSteps) {
            if (step >= floor && (!(pxPerS > 0) || step * pxPerS >= roomPx))
                return step
        }
        return tickSteps[tickSteps.length - 1]
    }
    readonly property int captionGap: 8   // px between two time captions

    readonly property int paneMinH: 72
    readonly property int paneMax: 4
    readonly property int paneGap: 8        // between two panes: the seam's room
    readonly property int axisGap: 4        // between the y-axis captions and the plot
    readonly property real panePad: 0.05    // of the range, above and below it
    readonly property int tickPitch: 24     // px a y-axis tick wants at least
    readonly property var tickMantissas: [1, 2, 2.5, 5]
    readonly property var quantities: ({
        "°C": "temperature", "°F": "temperature",
        "km/h": "speed", "mph": "speed",
        "kPa": "pressure", "bar": "pressure", "psi": "pressure",
        "g/s": "air flow", "lb/min": "air flow",
        "km": "distance", "mi": "distance",
        "Pa": "small pressure", "inH2O": "small pressure",
        "L/h": "fuel flow", "gal/h": "fuel flow",
        "N·m": "torque", "lb·ft": "torque" })

    function paneKey(unit) {
        const q = quantities[unit]
        return q !== undefined ? q : "unit " + unit
    }

    function panesThatFit(room, minH) {
        return Math.max(1, Math.floor((room + paneGap) / (minH + paneGap)))
    }

    function paneGroups(traces, room, p) {
        const groups = []
        const byKey = {}
        for (const tr of traces) {
            const given = tr.ownPane !== undefined ? tr.ownPane
                        : p.assign ? p.assign[tr.row] : undefined
            const key = given !== undefined ? String(given) : paneKey(tr.unit)
            let g = byKey[key]
            if (!g) {
                g = byKey[key] = { key: key, units: [], axis: true, traces: [], pinned: false }
                groups.push(g)
            }
            if (tr.pinned === true)
                g.pinned = true
            const word = tr.paneLabel !== undefined ? tr.paneLabel : tr.unit
            if (g.units.indexOf(word) < 0)
                g.units.push(word)
            g.traces.push(tr)
            tr.paneKey = key
        }
        for (const g of groups) {
            if (g.key.startsWith("pair:") && g.units.length > 1)
                g.axis = false
        }
        const limit = Math.min(p.max > 0 ? p.max : paneMax,
                               panesThatFit(room, p.minH > 0 ? p.minH : paneMinH))
        if (groups.length <= limit)
            return groups
        const pinned = groups.filter(g => g.pinned)
        const ordinary = groups.filter(g => !g.pinned)
        if (pinned.length === 0 || ordinary.length === 0 || limit < 3)
            return foldInto(groups, traces, limit, "mixed")
        const slots = limit - 1
        const pinnedKept = pinned.length <= slots ? pinned : pinned.slice(0, slots - 1)
        const pinnedFolded = pinned.slice(pinnedKept.length)
        const ordinarySlots = limit - pinnedKept.length - (pinnedFolded.length > 0 ? 1 : 0)
        const ordinaryKept = ordinary.length <= ordinarySlots ? ordinary : ordinary.slice(0, ordinarySlots - 1)
        const ordinaryFolded = ordinary.slice(ordinaryKept.length)
        const out = groups.filter(g => pinnedKept.indexOf(g) >= 0 || ordinaryKept.indexOf(g) >= 0)
        if (pinnedFolded.length > 0)
            out.push(mergedGroup(pinnedFolded, "difference"))
        if (ordinaryFolded.length > 0)
            out.push(mergedGroup(ordinaryFolded, "mixed"))
        return out
    }

    function foldInto(groups, traces, limit, key) {
        const kept = groups.slice(0, limit - 1)
        const keys = kept.map(g => g.key)
        const folded = traces.filter(tr => keys.indexOf(tr.paneKey) < 0)
        const units = []
        for (const tr of folded) {
            const word = tr.paneLabel !== undefined ? tr.paneLabel : tr.unit
            if (word !== "" && units.indexOf(word) < 0)
                units.push(word)
        }
        kept.push({ key: key, units: units, axis: false, traces: folded,
                    pinned: folded.some(tr => tr.pinned === true) })
        return kept
    }

    function mergedGroup(list, key) {
        const traces = []
        const units = []
        for (const g of list) {
            for (const tr of g.traces) {
                traces.push(tr)
                const word = tr.paneLabel !== undefined ? tr.paneLabel : tr.unit
                if (word !== "" && units.indexOf(word) < 0)
                    units.push(word)
            }
        }
        return { key: key, units: units, axis: false, traces: traces, pinned: key === "difference" }
    }

    function heightWeights(po, groups) {
        if (!po)
            return null
        const h = po.heights
        if (!h || Object.keys(h).length === 0)
            return po.shares ? po.shares[groups.length] : null
        const own = groups.map(g => Object.prototype.hasOwnProperty.call(h, g.key) && isFinite(h[g.key]) && h[g.key] > 0
                                    ? clampWeight(h[g.key]) : 0)
        const kept = own.filter(w => w > 0)
        const mean = kept.length > 0 ? kept.reduce((a, b) => a + b, 0) / kept.length : 1
        return own.map(w => w > 0 ? w : mean)
    }
    function clampWeight(w) {
        return isFinite(w) && w > 0 ? Math.min(ChartViews.viewsMaxWeight, Math.max(ChartViews.viewsMinWeight, w)) : 1
    }
    function weightsOfShares(keys, shares) {
        const out = {}
        keys.forEach((k, i) => { out[k] = clampWeight(shares[i] * keys.length) })
        return out
    }
    function heightsKept(stored, now) {
        const out = {}
        const keys = Object.keys(now).filter(k => k.length > 0 && k.length <= ChartViews.viewsMaxPaneKey)
        const rest = Object.keys(stored || {}).filter(k => now[k] === undefined)
        for (const k of rest.slice(Math.max(0, rest.length - (ChartViews.viewsMaxSignals - keys.length))))
            out[k] = stored[k]
        for (const k of keys)
            out[k] = Math.round(now[k] * 10000) / 10000
        return out
    }
    function foldedPanes(l) {
        const folded = {}
        for (const tr of l.traces) {
            const k = tr.pane !== undefined ? l.panes[tr.pane].key : ""
            if (k === "mixed" || k === "difference")
                folded[String(tr.paneKey)] = true
        }
        return Object.keys(folded).length
    }

    function paneHeights(shares, n, room, minH) {
        if (room < n * minH)
            return Array(n).fill(room / n)
        const ok = shares && shares.length === n && shares.every(v => isFinite(v) && v > 0)
        const w = ok ? shares : Array(n).fill(1)
        const sum = w.reduce((a, b) => a + b, 0)
        const h = w.map(v => v / sum * room)
        let deficit = 0, spare = 0
        for (const v of h) {
            if (v < minH) deficit += minH - v
            else spare += v - minH
        }
        if (deficit === 0)
            return h
        return h.map(v => v < minH ? minH : v - deficit * (v - minH) / spare)
    }

    function valueTicks(vMin, vMax, most) {
        const span = vMax - vMin
        if (!(span > 0) || !isFinite(span))
            return { step: 0, decimals: 0, values: [] }
        const e = Math.floor(Math.log10(span / most))
        let chosen = null
        for (let k = e - 1; k <= e + 1 && !(chosen && chosen.n >= 2); ++k) {
            for (const m of tickMantissas) {
                const step = m * Math.pow(10, k)
                const first = Math.ceil(vMin / step - 1e-9)
                const n = Math.floor(vMax / step + 1e-9) - first + 1
                if (n <= most) {
                    chosen = { step: step, first: first, n: n }
                    if (n >= 2)
                        break
                }
            }
        }
        let decimals = 0
        const scaled = d => chosen.step * Math.pow(10, d)
        while (decimals < 6 && Math.abs(Math.round(scaled(decimals)) - scaled(decimals)) > 1e-6)
            ++decimals
        const values = []
        for (let i = 0; i < chosen.n; ++i)
            values.push(Number(((chosen.first + i) * chosen.step).toFixed(decimals)))
        return { step: chosen.step, decimals: decimals, values: values }
    }

    function paneRange(traces, minSpanUnits) {
        let lo = Infinity, hi = -Infinity, decimals = 0
        for (const tr of traces) {
            for (let i = 1; i < tr.sp.length; i += 2) {
                if (tr.sp[i] < lo) lo = tr.sp[i]
                if (tr.sp[i] > hi) hi = tr.sp[i]
            }
            decimals = Math.max(decimals, tr.decimals)
        }
        const minSpan = Math.max(1, minSpanUnits) * Math.pow(10, -decimals)
        if (hi - lo < minSpan) {
            const mid = (lo + hi) / 2
            lo = mid - minSpan / 2
            hi = mid + minSpan / 2
        }
        const pad = (hi - lo) * panePad
        return { vMin: lo - pad, vMax: hi + pad }
    }

    function clipLine(points, y0, y1) {
        if (points.length === 1)
            return points[0].y >= y0 && points[0].y <= y1 ? [points] : []
        const out = []
        let run = []
        for (let i = 1; i < points.length; ++i) {
            const a = points[i - 1], b = points[i]
            const dy = b.y - a.y
            let t0 = 0, t1 = 1
            if (dy === 0) {
                if (a.y < y0 || a.y > y1)
                    t0 = 2
            } else {
                const ta = (y0 - a.y) / dy, tb = (y1 - a.y) / dy
                t0 = Math.max(0, Math.min(ta, tb))
                t1 = Math.min(1, Math.max(ta, tb))
            }
            if (t0 > t1) {
                if (run.length > 1)
                    out.push(run)
                run = []
                continue
            }
            const at = t => ({ x: a.x + (b.x - a.x) * t, y: a.y + dy * t })
            if (run.length === 0 || t0 > 0) {
                if (run.length > 1)
                    out.push(run)
                run = [at(t0)]
            }
            run.push(at(t1))
            if (t1 < 1) {
                out.push(run)
                run = []
            }
        }
        if (run.length > 1)
            out.push(run)
        return out
    }

    function clipPieces(pieces, y0, y1) {
        const hold = list => list.map(p => ({ x: p.x, y: Math.min(y1, Math.max(y0, p.y)) }))
        let out = []
        for (const piece of pieces) {
            if (piece.band)
                out.push({ band: true, top: hold(piece.top), bottom: hold(piece.bottom) })
            else
                out = out.concat(clipLine(piece.points, y0, y1).map(l => ({ band: false, points: l })))
        }
        return out
    }

    function paneAt(l, y) {
        for (let i = 0; i < l.panes.length; ++i) {
            const p = l.panes[i]
            if (y >= p.top && y <= p.top + p.h)
                return i
        }
        return -1
    }
    function traceYAt(l, tr, v) {
        const pane = l.panes[tr.pane]
        const norm = tr.flat ? tr.lane : (v - tr.vMin) / (tr.vMax - tr.vMin)
        return norm >= 0 && norm <= 1 ? pane.top + (1 - norm) * pane.h : null
    }
    function extremeDots(l, stats, t0, t1) {
        const dots = []
        const xOf = t => l.left + (t - t0) / (t1 - t0) * (l.plotW - 1)
        for (const tr of l.traces) {
            const s = tr.dash === undefined ? stats[tr.row] : undefined
            if (!s)
                continue
            for (const e of [{ at: s.lowestMs, v: s.lowest, filled: false },
                             { at: s.highestMs, v: s.highest, filled: true }]) {
                const y = traceYAt(l, tr, e.v)
                if (e.at >= 0 && e.at >= t0 && e.at <= t1 && y !== null)
                    dots.push({ row: tr.row, slot: tr.slot, x: xOf(e.at), y: y, filled: e.filled })
            }
        }
        return dots
    }
    function valueAt(pane, y) {
        return pane.vMax - (y - pane.top) / pane.h * (pane.vMax - pane.vMin)
    }
    function scaledRange(pane, y, factor) {
        const v = valueAt(pane, y)
        return { vMin: v - (v - pane.vMin) * factor, vMax: v + (pane.vMax - v) * factor }
    }
    function pannedRange(range, h, dy) {
        const d = dy / h * (range.vMax - range.vMin)
        return { vMin: range.vMin + d, vMax: range.vMax + d }
    }
    function seamShares(heights, i, dy, minH) {
        const pair = heights[i] + heights[i + 1]
        const upper = Math.min(pair - minH, Math.max(minH, heights[i] + dy))
        const out = heights.slice()
        out[i] = upper
        out[i + 1] = pair - upper
        const sum = out.reduce((a, b) => a + b, 0)
        return out.map(v => v / sum)
    }

    function valueRange(samples, decimals, minSpanUnits, flatUnits) {
        let vMin = samples[1], vMax = samples[1]
        for (let i = 1; i < samples.length; i += 2) {
            if (samples[i] < vMin) vMin = samples[i]
            if (samples[i] > vMax) vMax = samples[i]
        }
        const unit = Math.pow(10, -decimals)
        const flat = vMax - vMin < (flatUnits || 0.5) * unit
        const minSpan = minSpanUnits * unit
        if (!flat && vMax - vMin < minSpan) {
            const mid = (vMin + vMax) / 2
            vMin = mid - minSpan / 2
            vMax = mid + minSpan / 2
        }
        return { vMin: vMin, vMax: vMax, flat: flat }
    }

    function roundedRange(r) {
        const want = (r.vMax - r.vMin) / heldRangeSteps
        const e = Math.pow(10, Math.floor(Math.log10(want)))
        let step = 10 * e
        for (const m of tickMantissas) {
            if (m * e >= want) {
                step = m * e
                break
            }
        }
        return { vMin: Math.floor(r.vMin / step + 1e-9) * step,
                 vMax: Math.ceil(r.vMax / step - 1e-9) * step, flat: false }
    }

    function fitText(text, room, measure) {
        if (measure(text) <= room)
            return text
        let s = text
        while (s.length > 0 && measure(s + "…") > room)
            s = s.slice(0, -1)
        return s.length > 0 ? s + "…" : (measure("…") <= room ? "…" : "")
    }

    function placeLabels(traces, plotTop, plotH, prior) {
        const byY = traces.slice().sort((a, b) => a.endY - b.endY)
        const rank = {}
        if (prior)
            prior.forEach((slot, i) => { rank[slot] = i })
        if (prior && byY.every(tr => rank[tr.slot] !== undefined)) {
            const remaining = byY.slice().sort((a, b) => rank[a.slot] - rank[b.slot])
            const mustPrecede = (r, c) => r.endY < c.endY - lineH / 2
            byY.length = 0
            while (remaining.length > 0) {
                const next = remaining.findIndex(c => !remaining.some(r => mustPrecede(r, c)))
                byY.push(remaining.splice(next, 1)[0])
            }
        }
        const n = byY.length
        const keep = Math.min(n, Math.max(1, Math.floor(plotH / labelPx)))
        const kept = []
        for (const tr of byY)
            tr.labeled = false
        for (let j = 0; j < keep; ++j) {
            const tr = byY[keep === 1 ? 0 : Math.round(j * (n - 1) / (keep - 1))]
            tr.labeled = true
            kept.push(tr)
        }
        const step = Math.min(lineH, plotH / keep)   // at least labelPx, by keep
        for (let i = 0; i < kept.length; ++i) {
            kept[i].labelY = Math.max(kept[i].endY,
                                      i > 0 ? kept[i - 1].labelY + step : plotTop + step / 2)
        }
        for (let i = kept.length - 1; i >= 0; --i) {
            kept[i].labelY = Math.min(kept[i].labelY, i < kept.length - 1
                                                       ? kept[i + 1].labelY - step
                                                       : plotTop + plotH - step / 2)
        }
        return byY
    }

    function layout(series, width, height, opts) {
        if (!series || series.length === 0)
            return null

        let tMin = Infinity, tMax = -Infinity
        for (const s of series) {
            const sp = s.samples
            if (sp && sp.length >= 2) {
                if (sp[0] < tMin) tMin = sp[0]
                if (sp[sp.length - 2] > tMax) tMax = sp[sp.length - 2]
            }
        }
        if (opts.windowMs > 0 && isFinite(tMax))
            tMin = tMax - opts.windowMs
        if (opts.span) {
            tMin = opts.span.t0
            tMax = opts.span.t1
        }
        if (!isFinite(tMin) || tMax <= tMin)
            return null

        const traces = []
        let labelW = 0
        for (const s of series) {
            let sp = s.samples
            let cols = null
            let last = NaN
            if (s.columns) {
                if (!opts.span)
                    continue
                cols = s.columns
                sp = []
                for (let c = 0; c < cols.lows.length; ++c) {
                    if (!isFinite(cols.lows[c]))
                        continue
                    sp.push(0, cols.lows[c], 0, cols.highs[c])
                    last = cols.highs[c]
                }
            } else if (sp && sp.length >= 2) {
                last = sp[sp.length - 1]
            }
            if (!sp || sp.length < 2)
                continue
            const holding = opts.held !== undefined
            const range = holding ? { vMin: NaN, vMax: NaN, flat: false }
                                  : valueRange(sp, s.decimals, opts.minSpanUnits)
            const value = isFinite(s.labelValue) ? s.labelValue : last
            const label = opts.format(value, s.decimals, s.unit)
            labelW = Math.max(labelW, opts.measure(label))
            if (holding) {
                let lo = sp[1], hi = sp[1]
                for (let i = 3; i < sp.length; i += 2) {
                    if (sp[i] < lo) lo = sp[i]
                    if (sp[i] > hi) hi = sp[i]
                }
                labelW = Math.max(labelW, opts.measure(opts.format(lo, s.decimals, s.unit)),
                                  opts.measure(opts.format(hi, s.decimals, s.unit)))
            }
            traces.push({ sp: sp, cols: cols, row: s.row, slot: s.slot !== undefined ? s.slot : s.row, vMin: range.vMin, vMax: range.vMax,
                          flat: range.flat, label: label, value: value, decimals: s.decimals,
                          unit: s.unit, scaleKey: s.scaleKey, dash: s.dash, labelMs: s.labelMs,
                          ownPane: s.pane, paneLabel: s.paneLabel, pinned: s.pinned === true })
        }
        if (traces.length === 0)
            return null
        const key = traces.map(tr => tr.slot + " " + tr.unit + " " + tr.decimals).join("|")
        const held = opts.held && opts.held.key === key ? opts.held : null
        if (held)
            labelW = Math.max(labelW, held.labelW)
        const rangesNow = {}
        if (opts.held !== undefined) {
            for (const tr of traces) {
                const before = held ? held.ranges[tr.slot] : undefined
                const r = valueRange(tr.sp, tr.decimals, opts.minSpanUnits,
                                     before && before.flat ? flatLeave : 0.5)
                let kept = r
                if (!r.flat) {
                    const fresh = roundedRange(r)
                    const inside = before && !before.flat && r.vMin >= before.vMin && r.vMax <= before.vMax
                    kept = inside && fresh.vMax - fresh.vMin >= narrowShare * (before.vMax - before.vMin)
                           ? before : fresh
                }
                tr.vMin = kept.vMin
                tr.vMax = kept.vMax
                tr.flat = r.flat
                rangesNow[tr.slot] = { vMin: kept.vMin, vMax: kept.vMax, flat: r.flat }
            }
        }

        const axisRoom = opts.axisH > 0 ? opts.axisH : axisH
        const room = Math.max(1, height - axisRoom - top - bottomPad)
        const po = opts.panes
        const groups = po ? paneGroups(traces, room, po)
                          : [{ key: "", units: [], axis: false, traces: traces }]
        const n = groups.length
        const heights = paneHeights(heightWeights(po, groups), n,
                                    room - (n - 1) * paneGap, po && po.minH > 0 ? po.minH : paneMinH)
        const panes = []
        let paneTop = top
        for (let i = 0; i < n; ++i) {
            const g = groups[i]
            const pane = { key: g.key, axis: g.axis, manual: false, top: paneTop, h: heights[i],
                           vMin: NaN, vMax: NaN, ticks: [],
                           label: !po ? "" : g.axis ? g.units.filter(u => u !== "").join(", ")
                                                    : g.units.length > 0 ? g.units.filter(u => u !== "").join(" · ")
                                                                         : (po.mixedLabel || "mixed") }
            paneTop += heights[i] + paneGap
            for (const tr of g.traces)
                tr.pane = i
            if (g.axis) {
                const set = po.ranges ? po.ranges[g.key] : undefined
                const manual = set !== undefined && isFinite(set.vMin) && isFinite(set.vMax)
                               && set.vMax > set.vMin
                const range = manual ? set : paneRange(g.traces, opts.minSpanUnits)
                pane.manual = manual
                pane.vMin = range.vMin
                pane.vMax = range.vMax
                for (const tr of g.traces) {
                    tr.vMin = range.vMin
                    tr.vMax = range.vMax
                    tr.flat = false
                }
            } else {
                const byKey = {}
                for (const tr of g.traces) {
                    if (tr.scaleKey !== undefined)
                        (byKey[tr.scaleKey] = byKey[tr.scaleKey] || []).push(tr)
                }
                for (const key in byKey) {
                    const group = byKey[key]
                    if (group.length < 2)
                        continue
                    const range = valueRange([].concat(...group.map(tr => tr.sp)),
                                             group[0].decimals, opts.minSpanUnits)
                    for (const tr of group) {
                        tr.vMin = range.vMin
                        tr.vMax = range.vMax
                        tr.flat = range.flat
                    }
                }
                const laneOf = tr => tr.scaleKey !== undefined ? "key " + tr.scaleKey : tr
                const flats = []
                for (const tr of g.traces) {
                    if (tr.flat && flats.indexOf(laneOf(tr)) < 0)
                        flats.push(laneOf(tr))
                }
                for (const tr of g.traces) {
                    if (tr.flat)
                        tr.lane = 1 - (flats.indexOf(laneOf(tr)) + 1) / (flats.length + 1)
                }
            }
            panes.push(pane)
        }

        let axisW = 0
        for (const pane of panes) {
            if (pane.label !== "")
                axisW = Math.max(axisW, opts.measure(pane.label))
            if (!pane.axis)
                continue
            const most = Math.max(2, Math.min(4, Math.floor(pane.h / tickPitch)))
            const vt = valueTicks(pane.vMin, pane.vMax, most)
            for (const v of vt.values) {
                const y = pane.top + (pane.vMax - v) / (pane.vMax - pane.vMin) * pane.h
                const caption = opts.format(v, vt.decimals, "")
                const captioned = pane.label === "" || y - labelPx / 2 >= pane.top + labelPx + 1
                if (captioned)
                    axisW = Math.max(axisW, opts.measure(caption))
                pane.ticks.push({ y: y, value: v, caption: caption, captioned: captioned })
            }
        }
        const left = po ? Math.min(Math.ceil(axisW) + axisGap, Math.floor(width * 0.25)) : 0
        const plotH = paneTop - paneGap - top
        const plotW = Math.max(1, width - left - Math.min(Math.ceil(labelW) + swatchW + labelGap,
                                                          width * 0.4))
        const xOf = t => left + (t - tMin) / (tMax - tMin) * (plotW - 1)
        const labelRoom = Math.max(0, width - (left + plotW + 6) - swatchW - 4)
        for (const tr of traces) {
            let k = tr.unit !== undefined ? String(tr.unit).length : 0
            while (opts.measure(tr.label) > labelRoom && k > 0) {
                --k
                tr.label = opts.format(tr.value, tr.decimals, tr.unit.slice(0, k) + (k > 0 ? "…" : ""))
            }
        }
        for (const pane of panes) {
            if (pane.label !== "")
                pane.label = fitText(pane.label, left - axisGap, opts.measure)
        }

        const hGrid = []
        for (const pane of panes) {
            if (pane.axis) {
                for (const tick of pane.ticks)
                    hGrid.push(tick.y)
            } else {
                for (let g = 1; g < 4; ++g)
                    hGrid.push(pane.top + pane.h * g / 4)
            }
        }
        const seams = []
        for (let i = 1; i < n; ++i)
            seams.push(panes[i].top - paneGap / 2)

        const spanS = (tMax - tMin) / 1000
        const caption = opts.caption || (s => String(s))
        const ticks = []
        if (opts.absolute) {
            const widest = Math.max(opts.measure(caption(Math.ceil(tMax / 1000))),
                                    opts.measure(caption(Math.floor(tMin / 1000))))
            const stepS = tickStep(spanS, (plotW - 1) / spanS, widest + captionGap)
            for (let k = Math.ceil(tMin / 1000 / stepS); k * stepS * 1000 <= tMax; ++k) {
                const x = xOf(k * stepS * 1000)
                const text = caption(k * stepS)
                let covered = false
                for (const tag of opts.tags || []) {
                    const room = (tag.width + opts.measure(text)) / 2 + 2
                    if (Math.abs(xOf(tag.ms) - x) < room)
                        covered = true
                }
                ticks.push({ x: x, seconds: k * stepS, caption: text, align: "center",
                             captioned: !covered && x - left >= widest / 2 && x - left <= plotW - widest / 2 })
            }
        } else {
            const widest = opts.measure(caption(Math.ceil(spanS)))
            const nowW = opts.measure(caption(0))
            const roomPx = widest / 2 + Math.max(widest / 2, nowW) + captionGap
            const stepS = tickStep(spanS, (plotW - 1) / spanS, roomPx)
            for (let k = 0; k * stepS <= spanS; ++k) {
                const x = xOf(tMax - k * stepS * 1000)
                ticks.push({ x: x, seconds: k * stepS, captioned: k === 0 || x - left >= minTickX,
                             caption: caption(k * stepS), align: k === 0 ? "right" : "center" })
            }
        }

        const phase = ((xOf(0) % bandColumnW) + bandColumnW) % bandColumnW
        const denseNow = {}
        const out = []
        for (const tr of traces) {
            const pane = panes[tr.pane]
            const yOf = norm => pane.top + (1 - norm) * pane.h
            const swing = Math.max(bandSwingMin, bandSwingShare * pane.h)
            const traceY = tr.flat ? () => yOf(tr.lane)
                                   : v => yOf((v - tr.vMin) / (tr.vMax - tr.vMin))
            if (tr.cols) {
                const count = tr.cols.lows.length
                const c0 = tr.cols.t0 !== undefined ? tr.cols.t0 : tMin
                const c1 = tr.cols.t1 !== undefined ? tr.cols.t1 : tMax
                const colMs = (c1 - c0) / count
                const start = xOf(tMin), end = xOf(tMax)
                const sampled = []
                for (let c = 0; c < count; ++c) {
                    if (!isFinite(tr.cols.lows[c]))
                        continue
                    const x0 = Math.max(start, xOf(c0 + c * colMs))
                    const x1 = Math.min(end, xOf(c0 + (c + 1) * colMs))
                    if (x1 <= x0)
                        continue
                    sampled.push({ c: c, x0: x0, x1: x1,
                                   top: traceY(tr.cols.highs[c]),
                                   bottom: traceY(tr.cols.lows[c]) })
                }
                out.push({ row: tr.row, slot: tr.slot,
                           dash: tr.dash,
                           pane: tr.pane, paneKey: tr.paneKey,
                           segments: [],
                           pieces: ChartBands.columnPieces(sampled, Math.floor(opts.gapMs / colMs), swing),
                           endY: traceY(tr.value),
                           label: tr.label,
                           labelMs: tr.labelMs,
                           vMin: tr.vMin, vMax: tr.vMax, flat: tr.flat, lane: tr.lane })
                continue
            }
            const points = tr.sp.length / 2
            const spread = xOf(tr.sp[tr.sp.length - 2]) - xOf(tr.sp[0])
            const spacing = points > 1 ? spread / (points - 1) : Infinity
            const dense = spacing < (held && held.dense[tr.slot] ? denseLeave : denseSpacing)
            denseNow[tr.slot] = dense
            const segs = ChartBands.segments(tr.sp, opts.gapMs, xOf, traceY)
            let pieces = []
            for (const seg of segs) {
                pieces = pieces.concat(dense ? ChartBands.bandPieces(seg, bandColumnW, swing, phase)
                                             : [{ band: false, points: seg }])
            }
            out.push({ row: tr.row, slot: tr.slot,
                       dash: tr.dash,
                       pane: tr.pane, paneKey: tr.paneKey,
                       segments: segs,
                       pieces: pieces,
                       endY: traceY(tr.sp[tr.sp.length - 1]),
                       label: tr.label,
                       labelMs: tr.labelMs,
                       vMin: tr.vMin, vMax: tr.vMax, flat: tr.flat, lane: tr.lane })
        }

        let placed = []
        for (let i = 0; i < n; ++i) {
            const pane = panes[i]
            const mine = out.filter(tr => tr.pane === i)
            if (pane.manual) {
                for (const tr of mine) {
                    tr.pieces = clipPieces(tr.pieces, pane.top, pane.top + pane.h)
                    tr.endY = Math.min(pane.top + pane.h, Math.max(pane.top, tr.endY))
                }
            }
            placed = placed.concat(placeLabels(mine, pane.top, pane.h, held ? held.order : null))
        }

        return { left: left, plotW: plotW, plotH: plotH, top: top, hGrid: hGrid, ticks: ticks,
                 traces: placed, labelX: left + plotW + 6, panes: panes, seams: seams,
                 axisH: axisRoom,
                 held: { key: key, labelW: labelW, dense: denseNow, ranges: rangesNow,
                         order: placed.map(tr => tr.slot) } }
    }
}
