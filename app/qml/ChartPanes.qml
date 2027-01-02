
import QtQuick
import App

pragma ComponentBehavior: Bound

Item {
    id: part
    required property var host
    signal maximizeRequested()
    visible: false

    function viewNameOf(folder) {
        const parts = String(folder).replace(/[\\/]+$/, "").split(/[\\/]/)
        return parts[parts.length - 1]
    }
    function writeView(patch) {
        if (part.host.viewName === "")
            return
        part.host.viewerSettings.views = JSON.stringify(ChartViews.viewsWith(part.host.viewsBook, part.host.viewName, patch, Date.now()))
        part.host.chart.requestPaint()
    }
    function idOf(s) {
        return ComparePairs.idOf(s)
    }
    function paneIdOf(s) {
        return part.host.panesByKey ? part.idOf(s) : s.name
    }
    function paneOf(s) {
        const kept = part.host.viewAssign[part.paneIdOf(s)]
        return kept !== undefined ? kept : part.host.viewAssign[s.name]
    }
    function assignRows() {
        const out = {}
        const pairs = {}
        for (const s of part.host.recording.signalList) {
            const key = part.paneOf(s)
            if (key !== undefined && key !== "unit")
                out[s.index] = key
            const pair = s.isText || part.host.plotted[s.index] !== true ? "" : ChartViews.pairOf(s.name)
            if (pair === "")
                continue
            const p = pairs[pair] || (pairs[pair] = { rows: [], joined: undefined })
            if (key === undefined)
                p.rows.push(s.index)
            else if (p.joined === undefined && (key.startsWith("own:") || key === pair))
                p.joined = key
        }
        for (const k of Object.keys(pairs)) {
            const p = pairs[k]
            const to = p.joined !== undefined ? p.joined : p.rows.length >= 2 ? k : undefined
            if (to !== undefined)
                for (const r of p.rows)
                    out[r] = to
        }
        return out
    }
    function setPaneOf(s, key) {
        const id = part.paneIdOf(s)
        const next = Object.assign({}, part.host.viewAssign)
        if (part.host.recording.signalList.filter(x => x.name === s.name).length <= 1)
            delete next[s.name]
        if (key === "")
            delete next[id]
        else if (!ChartViews.canKeep(next, id))
            return false
        else
            next[id] = key
        part.writeView({ assign: next })
        return true
    }
    function paneChoices() {
        const l = part.host.chart.drawn
        const out = []
        if (!l)
            return out
        const byKey = {}
        for (const tr of l.traces) {
            if (tr.pinned || tr.pane === undefined)
                continue
            const key = l.panes[tr.pane].key
            if (key === "mixed" || key === "difference")
                continue
            const s = part.host.recording.signalList.find(x => x.index === tr.row)
            if (s === undefined)
                continue
            if (byKey[key] === undefined) {
                byKey[key] = []
                out.push({ key: key, names: byKey[key] })
            }
            if (byKey[key].indexOf(s.name) < 0)
                byKey[key].push(s.name)
        }
        return out.map(c => ({ key: c.key, label: c.names.join(", ") }))
    }
    function newPaneKey() {
        const used = Object.keys(part.host.viewAssign).map(n => part.host.viewAssign[n])
        for (const c of part.paneChoices())
            used.push(c.key)
        let n = 1
        while (used.indexOf("own:" + n) >= 0)
            ++n
        return "own:" + n
    }
    function paneLabelOf(index) {
        const l = part.host.chart.drawn
        if (!l)
            return ""
        for (const tr of l.traces) {
            if (tr.row === index && !tr.pinned && tr.pane !== undefined)
                return l.panes[tr.pane].label
        }
        return ""
    }
    function openPaneMenu(index, anchor) {
        const s = part.host.recording.signalList.find(x => x.index === index)
        if (s === undefined || s.isText || part.host.plotted[index] !== true)
            return
        part.host.paneMenuSignal = { index: s.index, key: s.key, name: s.name }
        const here = part.assignRows()[index]
        const items = [{ text: qsTr("By unit"), key: "", checked: here === undefined }]
        for (const c of part.paneChoices())
            items.push({ text: qsTr("With %1").arg(c.label), key: c.key, checked: here === c.key })
        items.push({ text: qsTr("New pane"), key: "new", checked: false })
        const count = part.host.paneCount
        if (count < part.host.paneCap)
            items.push({ text: qsTr("More panes (%1)").arg(count + 1), key: "more", checked: false })
        if (count > 1)
            items.push({ text: qsTr("Fewer panes (%1)").arg(count - 1), key: "fewer", checked: false })
        part.host.paneMenuItems = items
        part.host.paneMenu.popup(anchor)
    }
    function choosePane(key) {
        if (key === "more" || key === "fewer") {
            part.setPaneCount(part.host.paneCount + (key === "more" ? 1 : -1))
            return
        }
        const s = part.host.paneMenuSignal
        const want = key === "new" ? part.newPaneKey()
                   : key === "" && part.hasPartner(s) ? "unit" : key
        part.noteKept(part.setPaneOf(s, want))
    }
    function hasPartner(s) {
        // trap: a recording without keys gives every row the key "", so the row is told by its index
        const pair = ChartViews.pairOf(s.name)
        return pair !== "" && part.host.recording.signalList.some(x => x.index !== s.index && !x.isText
                                                                       && part.host.plotted[x.index] === true
                                                                       && ChartViews.pairOf(x.name) === pair)
    }
    function noteKept(kept) {
        part.host.paneNote = kept ? "" : qsTr("That signal can't join a pane: a view keeps at most %1 signals").arg(ChartViews.viewsMaxSignals)
    }
    function setPaneCount(n) {
        part.writeView({ count: Math.max(1, Math.min(ChartViews.viewsMaxPanes, n)) })
    }

    property int dragRow: -1
    property int dropPane: -1
    property string dropKey: ""
    property point dragAt: Qt.point(0, 0)
    function dropPaneAt(x, y) {
        const l = part.host.chart.drawn
        if (!l || x < 0 || x > part.host.chart.width)
            return -1
        const i = ChartLayout.paneAt(l, y)
        return i < 0 || l.panes[i].key === "mixed" || l.panes[i].key === "difference" ? -1 : i
    }
    function dragOver(row, scenePos) {
        const at = part.host.chart.mapFromItem(null, scenePos.x, scenePos.y)
        part.dragAt = at
        part.dropPane = part.dropPaneAt(at.x, at.y)
        part.dropKey = part.dropPane >= 0 ? part.host.chart.drawn.panes[part.dropPane].key : ""
        part.dragRow = row
    }
    function dragCancel() {
        part.dragRow = -1
        part.dropPane = -1
        part.dropKey = ""
    }
    function dragEnd(row) {
        // trap: the live chart repaints during a drag, so the pane is found again by its key
        const key = part.dropKey
        part.dragCancel()
        const l = part.host.chart.drawn
        return key !== "" && !!l && l.panes.some(p => p.key === key) && part.moveToPane(row, key)
    }
    function moveToPane(index, key) {
        const s = part.host.recording.signalList.find(x => x.index === index)
        const l = part.host.chart.drawn
        if (s === undefined || s.isText || part.host.plotted[index] !== true || !l)
            return false
        const tr = l.traces.find(t => t.row === index && !t.pinned && t.pane !== undefined)
        if (tr !== undefined && l.panes[tr.pane].key === key)
            return false
        const kept = part.setPaneOf(s, key)
        part.noteKept(kept)
        return kept
    }
    function labelRowAt(x, y) {
        const l = part.host.chart.drawn
        if (!l)
            return -1
        for (const tr of l.traces) {
            if (tr.pinned || tr.labelY === undefined || !tr.labeled)
                continue
            if (x >= l.labelX - 8 && Math.abs(y - tr.labelY) <= ChartLayout.lineH)
                return tr.row
        }
        return -1
    }
    function setPaneRange(key, range) {
        const next = Object.assign({}, part.host.paneRanges)
        if (range)
            next[key] = { vMin: range.vMin, vMax: range.vMax }
        else
            delete next[key]
        part.host.paneRanges = next
        part.host.chart.requestPaint()
    }
    property var heightsNow: null
    readonly property var heights: part.heightsNow !== null ? part.heightsNow
                                   : part.host.viewEntry !== undefined && part.host.viewEntry.heights !== undefined
                                     ? part.host.viewEntry.heights : ({})
    function resizeTo(keys, shares) {
        part.heightsNow = ChartLayout.weightsOfShares(keys, shares)
        part.host.chart.requestPaint()
    }
    function resizeEnd(keep) {
        const now = part.heightsNow
        part.heightsNow = null
        if (keep && now !== null) {
            const stored = part.host.viewEntry !== undefined ? part.host.viewEntry.heights : undefined
            part.writeView({ heights: ChartLayout.heightsKept(stored, now) })
        } else {
            part.host.chart.requestPaint()
        }
    }
    function resetHeights() {
        part.heightsNow = null
        part.writeView({ heights: {}, shares: {} })
    }
    function notePanes(l) {
        const boxes = !l ? [] : l.panes.map((p, i) => ({ index: i, key: p.key, axis: p.axis,
                                                          top: p.top, h: p.h, left: l.left,
                                                          plotW: l.plotW }))
        if (JSON.stringify(boxes) !== JSON.stringify(part.host.paneBoxes))
            part.host.paneBoxes = boxes
        const labels = !l ? [] : l.traces.filter(tr => !tr.pinned && tr.labeled && tr.labelY !== undefined
                                                       && tr.pane !== undefined)
                                         .map(tr => ({ row: tr.row, y: tr.labelY, x: l.labelX }))
        if (JSON.stringify(labels) !== JSON.stringify(part.labelBoxes))
            part.labelBoxes = labels
    }
    property var labelBoxes: []
    function axisStripWidth(l) {
        return part.host.phoneShape ? Math.max(l.left, Theme.touchTarget) : l.left
    }
    function doubleTapAt(x, y) {
        const l = part.host.chart.drawn
        if (l && l.panes.length > 1) {
            for (const sy of l.seams) {
                if (Math.abs(y - sy) <= ChartLayout.paneGap / 2 + 8 && x >= l.left) {
                    part.resetHeights()
                    return "seam"
                }
            }
        }
        if (l && l.left > 0 && x < part.axisStripWidth(l)) {
            const i = ChartLayout.paneAt(l, y)
            if (i >= 0 && l.panes[i].axis) {
                part.setPaneRange(l.panes[i].key, null)
                return "axis"
            }
        }
        part.maximizeRequested()
        return "maximize"
    }

    function scalePaneAt(y, factor) {
        const l = part.host.chart.drawn
        const i = l ? ChartLayout.paneAt(l, y) : -1
        if (i >= 0 && l.panes[i].axis)
            part.setPaneRange(l.panes[i].key, ChartLayout.scaledRange(l.panes[i], y, factor))
    }

    function reconcileSlots() {
        const next = {}
        const taken = {}
        for (const k of Object.keys(part.host.slots)) {
            if (part.host.plotted[k] === true) {
                next[k] = part.host.slots[k]
                taken[part.host.slots[k]] = true
            }
        }
        for (const k of Object.keys(part.host.plotted).map(Number).sort((a, b) => a - b)) {
            if (part.host.plotted[k] !== true || next[k] !== undefined)
                continue
            let slot = 0
            while (taken[slot])
                ++slot
            next[k] = slot
            taken[slot] = true
        }
        part.host.slots = next
    }
    function slotOf(index) {
        const slot = part.host.slots[index]
        return slot === undefined ? index : slot
    }
}
