
pragma Singleton
import QtQml

QtObject {
    function digitsFor(from, to, decimals) {
        if (!isFinite(from) || !isFinite(to))
            return 4
        const past = (to - from) * 0.1
        const length = v => Number(v).toFixed(decimals).replace(".", "").length
        return DashboardBook.clamp(Math.max(length(from - past), length(to + past)), 3, 8)
    }

    function defaultRange(unit, lo, hi) {
        const byUnit = DashboardBook.unitRanges[unit]
        if (byUnit !== undefined && Object.prototype.hasOwnProperty.call(DashboardBook.unitRanges, unit))
            return { from: byUnit[0], to: byUnit[1] }
        if (typeof lo === "number" && typeof hi === "number" && isFinite(lo) && isFinite(hi)
                && lo < hi)
            return { from: lo, to: hi }
        return { from: 0, to: 100 }
    }
    function roundStored(decoded) {
        return Math.round(decoded * 1e6) / 1e6
    }

    function copySets(gaugeSignals) {
        const out = {}
        for (const key in gaugeSignals)
            out[key] = Array.from(gaugeSignals[key])
        return out
    }
    function counterparts(ref, sets) {
        for (const key in sets) {
            const refs = sets[key]
            if (refs.indexOf(ref) >= 0)
                return [ref].concat(refs.filter(r => r !== ref))
        }
        return [ref]
    }
    function lookupRefs(refs, sets) {
        let all = refs ?? []
        for (const ref of refs ?? [])
            all = all.concat(counterparts(ref, sets).filter(r => all.indexOf(r) < 0))
        return all
    }
    function keyOfRef(ref, sets) {
        for (const key in sets) {
            if (sets[key].indexOf(ref) >= 0)
                return key
        }
        return ""
    }

    function reordered(list, from, to) {
        const out = list.slice()
        out.splice(to, 0, out.splice(from, 1)[0])
        return out
    }

    function movedIndex(i, from, to) {
        if (i === from)
            return to
        if (from < to && i > from && i <= to)
            return i - 1
        if (to < from && i >= to && i < from)
            return i + 1
        return i
    }

    function dropBoxes(cells, from, columns) {
        return cells.map((_, to) => DashboardBook.place(reordered(cells, from, to), columns)[to])
    }

    function nearest(points, x, y) {
        let best = -1, bestDistance = Infinity
        points.forEach((p, i) => {
            const d = (p.x - x) * (p.x - x) + (p.y - y) * (p.y - y)
            if (d < bestDistance) {
                best = i
                bestDistance = d
            }
        })
        return best
    }

    function canAddPage(doc) {
        return DashboardBook.documentProblem(doc) === "" && doc.pages.length < DashboardBook.maxPages
    }
    function canRemovePage(doc) {
        return DashboardBook.documentProblem(doc) === "" && doc.pages.length > 1
    }
    function canAddCell(doc, page) {
        return DashboardBook.documentProblem(doc) === "" && DashboardBook.hasPage(doc, page)
               && doc.pages[page].cells.length < DashboardBook.maxCells
    }

    function addCell(doc, page, cell) {
        return DashboardBook.write(doc, d => {
            if (!DashboardBook.hasPage(d, page) || !DashboardBook.plain(cell))
                return false
            d.pages[page].cells.push(cell)
            return true
        })
    }
    function addCells(doc, page, cells) {
        return DashboardBook.write(doc, d => {
            if (!DashboardBook.hasPage(d, page) || !Array.isArray(cells) || !cells.every(c => DashboardBook.plain(c)))
                return false
            d.pages[page].cells = d.pages[page].cells.concat(cells)
            return true
        })
    }

    function removeCell(doc, page, index) {
        return DashboardBook.write(doc, d => {
            if (!DashboardBook.hasCell(d, page, index))
                return false
            d.pages[page].cells.splice(index, 1)
            return true
        })
    }

    function moveCell(doc, page, from, to) {
        return DashboardBook.write(doc, d => {
            if (!DashboardBook.hasCell(d, page, from) || !DashboardBook.hasCell(d, page, to))
                return false
            const cells = d.pages[page].cells
            cells.splice(to, 0, cells.splice(from, 1)[0])
            return true
        })
    }

    function copyCell(doc, page, index) {
        return DashboardBook.documentProblem(doc) === "" && DashboardBook.hasCell(doc, page, index)
               ? DashboardBook.copy(doc.pages[page].cells[index]) : null
    }

    function pasteCell(doc, page, index, cell) {
        return DashboardBook.write(doc, d => {
            if (!DashboardBook.hasPage(d, page) || !DashboardBook.plain(cell) || !Number.isInteger(index) || index < -1
                    || index >= d.pages[page].cells.length)
                return false
            d.pages[page].cells.splice(index + 1, 0, cell)
            return true
        })
    }

    function resizeCell(doc, page, index, w, h) {
        return DashboardBook.write(doc, d => {
            if (!DashboardBook.hasCell(d, page, index) || typeof w !== "number" || typeof h !== "number"
                    || !isFinite(w) || !isFinite(h))
                return false
            const c = d.pages[page].cells[index]
            c.w = DashboardBook.clamp(Math.round(w), 1, DashboardBook.maxColumns)
            c.h = DashboardBook.clamp(Math.round(h), 1, DashboardBook.maxRows)
            return true
        })
    }

    function heightInColumns(h) {
        return String(Math.round(h * 25) / 100)
    }

    function stepRows(h, up) {
        if (up)
            return Math.min(DashboardBook.maxRows, (Math.floor(h / DashboardBook.phoneSpanScale) + 1) * DashboardBook.phoneSpanScale)
        const down = (Math.ceil(h / DashboardBook.phoneSpanScale) - 1) * DashboardBook.phoneSpanScale
        return down >= DashboardBook.phoneSpanScale ? down : h
    }

    function setCell(doc, page, index, fields) {
        return DashboardBook.write(doc, d => {
            if (!DashboardBook.hasCell(d, page, index) || !DashboardBook.isObject(fields) || !DashboardBook.plain(fields))
                return false
            const c = d.pages[page].cells[index]
            for (const k in fields) {
                if (k !== "label" && k !== "refs" && k !== "unit")
                    return false
                if (fields[k] === undefined)
                    continue
                if (fields[k] === null)
                    delete c[k]
                else
                    c[k] = fields[k]
            }
            return true
        })
    }

    function setKind(doc, page, index, kind) {
        return DashboardBook.write(doc, d => {
            if (!DashboardBook.hasCell(d, page, index) || !DashboardBook.knownKind(kind) || kind === "blank")
                return false
            const c = d.pages[page].cells[index]
            if (c.kind === "blank" || c.kind === kind)
                return false
            c.kind = kind
            return true
        })
    }

    function setOptions(doc, page, index, changes) {
        return DashboardBook.write(doc, d => {
            if (!DashboardBook.hasCell(d, page, index) || !DashboardBook.isObject(changes) || !DashboardBook.plain(changes))
                return false
            const c = d.pages[page].cells[index]
            const o = c.options === undefined ? {} : c.options
            if (!DashboardBook.isObject(o))
                return false
            for (const k in changes) {
                if (changes[k] === undefined)
                    continue
                if (changes[k] === null)
                    delete o[k]
                else
                    o[k] = changes[k]
            }
            c.options = o
            return true
        })
    }

    function addPage(doc, name) {
        return DashboardBook.write(doc, d => {
            if (DashboardBook.pageNameProblem(name) !== "")
                return false
            d.pages.push({ name: name.trim(), cells: [] })
            return true
        })
    }

    function renamePage(doc, page, name) {
        return DashboardBook.write(doc, d => {
            if (!DashboardBook.hasPage(d, page) || DashboardBook.pageNameProblem(name) !== "")
                return false
            d.pages[page].name = name.trim()
            return true
        })
    }

    function movePage(doc, from, to) {
        return DashboardBook.write(doc, d => {
            if (!DashboardBook.hasPage(d, from) || !DashboardBook.hasPage(d, to))
                return false
            d.pages.splice(to, 0, d.pages.splice(from, 1)[0])
            return true
        })
    }

    function removePage(doc, page) {
        return DashboardBook.write(doc, d => {
            if (!DashboardBook.hasPage(d, page))
                return false
            d.pages.splice(page, 1)
            return true
        })
    }
}
