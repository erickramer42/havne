
import QtQuick
import QtTest
import App
import AppTest

DashboardBookKit {
    name: "DashboardBook"

    function test_placementOfTheBuiltInLayouts() {
        const phone = DashboardBook.builtIn("phone").pages[0].cells
        const desktop = DashboardBook.builtIn("desktop").pages[0].cells
        compare(spots(DashboardBook.place(phone, 6)), [
            [0, 0, 6, 3], [0, 3, 4, 18], [4, 3, 2, 6], [4, 9, 2, 6], [4, 15, 2, 6],
            [0, 21, 3, 9], [3, 21, 3, 9], [0, 30, 2, 6], [2, 30, 2, 6], [4, 30, 2, 6]])
        compare(spots(DashboardBook.place(phone, 12)), [
            [0, 0, 12, 3], [0, 3, 4, 18], [4, 3, 2, 6], [6, 3, 2, 6], [8, 3, 2, 6],
            [4, 9, 3, 9], [7, 9, 3, 9], [10, 3, 2, 6], [10, 9, 2, 6], [10, 15, 2, 6]])
        compare(spots(DashboardBook.place(desktop, 12)), [
            [0, 0, 12, 1], [0, 1, 2, 8], [2, 1, 2, 8], [4, 1, 1, 4], [5, 1, 1, 4],
            [6, 1, 1, 4], [7, 1, 1, 4], [8, 1, 1, 4], [9, 1, 1, 4], [10, 1, 1, 4]])
        compare(spots(DashboardBook.place(desktop, 4)), [
            [0, 0, 4, 1], [0, 1, 2, 8], [2, 1, 2, 8], [0, 9, 1, 4], [1, 9, 1, 4],
            [2, 9, 1, 4], [3, 9, 1, 4], [0, 13, 1, 4], [1, 13, 1, 4], [2, 13, 1, 4]])
        compare(spots(DashboardBook.place(desktop, 6)).slice(3, 7), [
            [4, 1, 1, 4], [5, 1, 1, 4], [4, 5, 1, 4], [5, 5, 1, 4]])
        compare(spots(DashboardBook.place(desktop, 5)).slice(3), [
            [4, 1, 1, 4], [4, 5, 1, 4], [0, 9, 1, 4], [1, 9, 1, 4], [2, 9, 1, 4],
            [3, 9, 1, 4], [4, 9, 1, 4]])
    }

    function test_aReflowKeepsTheOrder() {
        const same = []
        for (let i = 0; i < 7; ++i)
            same.push({ kind: "ring", w: 1, h: 4, refs: [] })
        for (let cols = 1; cols <= 12; ++cols) {
            const s = DashboardBook.place(same, cols)
            for (let i = 1; i < s.length; ++i) {
                const before = s[i - 1], now = s[i]
                verify(now.y > before.y || (now.y === before.y && now.x > before.x),
                       cols + " columns, cell " + i)
            }
        }
        for (const form of ["phone", "desktop"]) {
            const cells = DashboardBook.builtIn(form).pages[0].cells
            for (let cols = 1; cols <= 12; ++cols) {
                const s = DashboardBook.place(cells, cols)
                compare(s.length, cells.length)
                for (let i = 0; i < s.length; ++i) {
                    verify(s[i].x + s[i].w <= cols, form + " " + cols + " columns, cell " + i)
                    for (let j = 0; j < i; ++j) {
                        const a = s[i], b = s[j]
                        const apart = a.x + a.w <= b.x || b.x + b.w <= a.x
                                   || a.y + a.h <= b.y || b.y + b.h <= a.y
                        verify(apart, form + " " + cols + " columns, cells " + j + " and " + i)
                    }
                }
            }
        }
    }

    function test_aCellMovesWithinItsPage() {
        const d = pageOf(4)
        compare(labels(DashboardEdit.moveCell(d, 0, 0, 3), 0), ["c1", "c2", "c3", "c0"])
        compare(labels(DashboardEdit.moveCell(d, 0, 3, 0), 0), ["c3", "c0", "c1", "c2"])
        compare(labels(DashboardEdit.moveCell(d, 0, 1, 2), 0), ["c0", "c2", "c1", "c3"])
        compare(labels(DashboardEdit.moveCell(d, 0, 2, 1), 0), ["c0", "c2", "c1", "c3"])
        compare(labels(DashboardEdit.moveCell(d, 0, 2, 2), 0), ["c0", "c1", "c2", "c3"])

        const size = (w, h) => {
            const c = DashboardEdit.resizeCell(book(), 0, 0, w, h).pages[0].cells[0]
            return [c.w, c.h]
        }
        compare(size(0, 0), [1, 1])
        compare(size(-5, -5), [1, 1])
        compare(size(99, 99), [12, 48])
        compare(size(12, 48), [12, 48])
        compare(size(2.4, 3.6), [2, 4])

        const added = DashboardEdit.addCell(book(), 1, cell("Boost"))
        compare(labels(added, 1), ["Boost"])
        const more = DashboardEdit.addCell(added, 1, cell("MAP"))
        compare(labels(more, 1), ["Boost", "MAP"])
        compare(labels(DashboardEdit.removeCell(more, 1, 0), 1), ["MAP"])
        compare(labels(DashboardEdit.removeCell(book(), 0, 1), 0), ["IAT"])
    }

    function test_cellsAreAddedSeveralAtOnceOrNotAtAll() {
        const d = book()
        const before = DashboardBook.serialize(d)
        const added = DashboardEdit.addCells(d, 0, [cell("Boost"), cell("MAP")])
        compare(labels(added, 0), ["IAT", "Oil", "Boost", "MAP"])
        compare(DashboardBook.serialize(DashboardBook.parse(DashboardBook.serialize(added), "desktop").doc),
                DashboardBook.serialize(added), "reads back as written")
        compare(DashboardBook.serialize(d), before, "the input is unchanged")
        for (const refused of [[], null, [cell("A"), { kind: "digital", w: 1, h: 1, refs: [],
                                                       options: { from: Date } }]])
            compare(DashboardBook.serialize(DashboardEdit.addCells(d, 0, refused)), before)
        compare(DashboardBook.serialize(DashboardEdit.addCells(d, 5, [cell("A")])), before, "no such page")

        const full = pageOf(DashboardBook.maxCells - 1)
        const fullBefore = DashboardBook.serialize(full)
        compare(labels(DashboardEdit.addCells(full, 0, [cell("last")]), 0).length, DashboardBook.maxCells,
                "up to the page's room")
        compare(DashboardBook.serialize(DashboardEdit.addCells(full, 0, [cell("A"), cell("B")])),
                fullBefore, "one past it refuses both")
        compare(DashboardBook.serialize(full), fullBefore)
    }

    function test_thePageFunctions() {
        const added = DashboardEdit.addPage(book(), "  Laps  ")
        compare(added.pages.map(p => p.name), ["Engine", "Track", "Laps"])
        compare(added.pages[2].cells, [])
        compare(DashboardEdit.renamePage(added, 1, " Street ").pages[1].name, "Street")
        compare(DashboardEdit.movePage(added, 2, 0).pages.map(p => p.name),
                ["Laps", "Engine", "Track"])
        compare(DashboardEdit.movePage(added, 0, 1).pages.map(p => p.name),
                ["Track", "Engine", "Laps"])
        compare(DashboardEdit.removePage(added, 0).pages.map(p => p.name), ["Track", "Laps"])
        compare(DashboardEdit.removePage(added, 0).pages[0].cells, [])

        const nine = book()
        while (nine.pages.length < 9)
            nine.pages.push({ name: "P", cells: [] })
        verify(DashboardEdit.canAddPage(nine))
        verify(!DashboardEdit.canAddPage(DashboardEdit.addPage(nine, "Last")))
        verify(DashboardEdit.canRemovePage(book()))
        verify(!DashboardEdit.canRemovePage(DashboardEdit.removePage(book(), 1)))
        verify(DashboardEdit.canAddCell(pageOf(23), 0))
        verify(!DashboardEdit.canAddCell(pageOf(24), 0))
        verify(!DashboardEdit.canAddCell(book(), 2))
        verify(!DashboardEdit.canAddCell(book(), -1))
        verify(!DashboardEdit.canAddPage({ format: 1, pages: "x" }))
        compare(DashboardBook.cellProblem(cell("IAT")), "")
        verify(DashboardBook.cellProblem(cell("IAT", { w: 0 })) !== "")
        compare(DashboardBook.pageNameProblem("Track"), "")
        verify(DashboardBook.pageNameProblem(" ") !== "")
    }

    function test_aRefusedWriteReturnsAnEqualCopy() {
        const near = docOfBytes(DashboardBook.maxBytes - 136)
        const tenPages = book()
        while (tenPages.pages.length < 10)
            tenPages.pages.push({ name: "P", cells: [] })
        const refused = [
            ["a 25th cell", pageOf(24), d => DashboardEdit.addCell(d, 0, cell("x"))],
            ["a bad cell", book(), d => DashboardEdit.addCell(d, 0, cell("x", { w: 0 }))],
            ["a cell not an object", book(), d => DashboardEdit.addCell(d, 0, "x")],
            ["a cell on no page", book(), d => DashboardEdit.addCell(d, 2, cell("x"))],
            ["a cell past the size bound", near, d => DashboardEdit.addCell(d, 0,
                                                 cell("x", { more: "y".repeat(200) }))],
            ["removing no cell", book(), d => DashboardEdit.removeCell(d, 0, 2)],
            ["removing a cell of no page", book(), d => DashboardEdit.removeCell(d, 5, 0)],
            ["moving from no cell", book(), d => DashboardEdit.moveCell(d, 0, 2, 0)],
            ["moving to no cell", book(), d => DashboardEdit.moveCell(d, 0, 0, -1)],
            ["moving past the end", book(), d => DashboardEdit.moveCell(d, 0, 0, 2)],
            ["moving a fraction", book(), d => DashboardEdit.moveCell(d, 0, 0.5, 1)],
            ["a resize to NaN", book(), d => DashboardEdit.resizeCell(d, 0, 0, NaN, 2)],
            ["a resize by text", book(), d => DashboardEdit.resizeCell(d, 0, 0, "2", 2)],
            ["a resize of no cell", book(), d => DashboardEdit.resizeCell(d, 1, 0, 2, 2)],
            ["setCell's kind", book(), d => DashboardEdit.setCell(d, 0, 0, { kind: "ring" })],
            ["setCell's span", book(), d => DashboardEdit.setCell(d, 0, 0, { w: 2 })],
            ["setCell's options", book(), d => DashboardEdit.setCell(d, 0, 0, { options: {} })],
            ["9 refs", book(), d => DashboardEdit.setCell(d, 0, 0,
                                     { refs: ["a", "b", "c", "d", "e", "f", "g", "h", "i"] })],
            ["refs removed", book(), d => DashboardEdit.setCell(d, 0, 0, { refs: null })],
            ["a label of 41", book(), d => DashboardEdit.setCell(d, 0, 0,
                                                                 { label: "x".repeat(41) })],
            ["setCell with no fields", book(), d => DashboardEdit.setCell(d, 0, 0, null)],
            ["from at to", book(), d => DashboardEdit.setOptions(d, 0, 0, { from: 120 })],
            ["decimals 7", book(), d => DashboardEdit.setOptions(d, 0, 0, { decimals: 7 })],
            ["accent not text", book(), d => DashboardEdit.setOptions(d, 0, 0, { accent: 1 })],
            ["options not an object", book(), d => DashboardEdit.setOptions(d, 0, 0, [1])],
            ["options of no cell", book(), d => DashboardEdit.setOptions(d, 1, 0, { peak: true })],
            ["an 11th page", tenPages, d => DashboardEdit.addPage(d, "More")],
            ["a page with no name", book(), d => DashboardEdit.addPage(d, "  ")],
            ["a page named by a number", book(), d => DashboardEdit.addPage(d, 7)],
            ["a page's name of 41", book(), d => DashboardEdit.renamePage(d, 0, "x".repeat(41))],
            ["renaming no page", book(), d => DashboardEdit.renamePage(d, 2, "x")],
            ["moving no page", book(), d => DashboardEdit.movePage(d, 0, 2)],
            ["removing the last page", DashboardEdit.removePage(book(), 1),
             d => DashboardEdit.removePage(d, 0)],
            ["removing no page", book(), d => DashboardEdit.removePage(d, 2)],
            ["writing to a document that doesn't read", { format: 1, pages: [] },
             d => DashboardEdit.addPage(d, "P")],
            ["a cell holding a function", book(),
             d => DashboardEdit.addCell(d, 0, cell("x", { onTap: () => 1 }))],
            ["a cell's option a date", book(),
             d => DashboardEdit.addCell(d, 0, cell("x", { options: { caption: new Date(0) } }))],
            ["a label a date", book(), d => DashboardEdit.setCell(d, 0, 0, { label: new Date(0) })],
            ["refs holding a date", book(),
             d => DashboardEdit.setCell(d, 0, 0, { refs: ["key:a", new Date(0)] })],
            ["refs holding undefined", book(),
             d => DashboardEdit.setCell(d, 0, 0, { refs: ["key:a", undefined] })],
            ["an option a date", book(),
             d => DashboardEdit.setOptions(d, 0, 0, { caption: new Date(0) })],
            ["an option a function", book(),
             d => DashboardEdit.setOptions(d, 0, 0, { flash: () => 1 })],
            ["an unknown option NaN", book(), d => DashboardEdit.setOptions(d, 0, 0, { glow: NaN })],
            ["an unknown option holding Infinity", book(),
             d => DashboardEdit.setOptions(d, 0, 0, { extra: { a: Infinity } })]
        ]
        for (const [name, input, write] of refused) {
            const before = JSON.stringify(input)
            const out = write(input)
            compare(out, JSON.parse(before), name)
            verify(out !== input, name + ": a copy")
            compare(JSON.stringify(input), before, name + ": the input unchanged")
        }
    }

    function test_eachWriteReadsBack() {
        const writes = [
            ["addCell", d => DashboardEdit.addCell(d, 1, cell("Boost"))],
            ["removeCell", d => DashboardEdit.removeCell(d, 0, 0)],
            ["moveCell", d => DashboardEdit.moveCell(d, 0, 0, 1)],
            ["resizeCell", d => DashboardEdit.resizeCell(d, 0, 1, 3, 9)],
            ["setCell", d => DashboardEdit.setCell(d, 0, 1, { label: emoji + " Oil",
                                                              refs: ["key:oil"] })],
            ["setOptions", d => DashboardEdit.setOptions(d, 0, 1, { peak: true, to: null,
                                                                    accent: "amber" })],
            ["addPage", d => DashboardEdit.addPage(d, "Laps")],
            ["renamePage", d => DashboardEdit.renamePage(d, 1, "Laps")],
            ["movePage", d => DashboardEdit.movePage(d, 1, 0)],
            ["removePage", d => DashboardEdit.removePage(d, 0)]
        ]
        for (const form of ["", "phone", "desktop"]) {
            for (const [name, write] of writes) {
                const input = form === "" ? book() : DashboardEdit.addPage(
                                                         DashboardBook.builtIn(form), "Track")
                const before = JSON.stringify(input)
                const out = write(input)
                verify(JSON.stringify(out) !== before, name + " " + form + ": a change")
                compare(DashboardBook.documentProblem(out), "", name + " " + form)
                const r = DashboardBook.parse(DashboardBook.serialize(out), "desktop")
                compare(r.problem, "", name + " " + form)
                compare(r.doc, out, name + " " + form)
                compare(JSON.stringify(input), before, name + " " + form + ": the input unchanged")
            }
        }
    }

    function test_pasteCellPutsACopyAfterTheIndex() {
        const d = pageOf(3)
        const paste = DashboardEdit.copyCell(d, 0, 0)
        paste.label = "new"
        compare(labels(DashboardEdit.pasteCell(d, 0, -1, paste), 0), ["new", "c0", "c1", "c2"])
        compare(labels(DashboardEdit.pasteCell(d, 0, 0, paste), 0), ["c0", "new", "c1", "c2"])
        compare(labels(DashboardEdit.pasteCell(d, 0, 2, paste), 0), ["c0", "c1", "c2", "new"])
        compare(labels(d, 0), ["c0", "c1", "c2"], "its input unchanged")

        const out = DashboardEdit.pasteCell(d, 0, 0, paste)
        out.pages[0].cells[1].options.from = 42
        compare(paste.options.from, 0, "the pasted cell is its own")
    }

    function test_stretched_data() {
        const c = (w, h) => ({ w: w, h: h })
        const blank = (w, h) => ({ kind: "blank", w: w, h: h, refs: [] })
        return [
            { tag: "a shorter cell beside a taller one", cells: [c(2, 2), c(2, 3)],
              heights: [3, 3], widths: [2, 2] },
            { tag: "equal heights stay", cells: [c(2, 2), c(2, 2)], heights: [2, 2], widths: [2, 2] },
            { tag: "one cell stays", cells: [c(4, 2)], heights: [2], widths: [4] },
            { tag: "stops at the next cell", cells: [c(2, 1), c(2, 4), c(2, 1)],
              heights: [1, 4, 3], widths: [2, 2, 2] },
            { tag: "beside a blank that runs longer", cells: [c(2, 1), blank(2, 3)],
              heights: [3, 3], widths: [2, 2] },
            { tag: "a blank doesn't stretch", cells: [blank(2, 1), c(2, 3)],
              heights: [1, 3], widths: [2, 2] },
            { tag: "never over a blank",
              cells: [c(2, 1), c(2, 4), blank(2, 1), c(2, 1)], heights: [1, 4, 1, 2],
              widths: [2, 2, 2, 2] },
            { tag: "only as far as every column is empty; beside another it keeps its width",
              cells: [c(4, 1), c(1, 3), c(3, 1), c(1, 1)], heights: [1, 3, 1, 2], widths: [4, 1, 3, 1] },
            { tag: "a cell with no kind is a gauge", cells: [{ w: 2, h: 1 }, c(2, 2)],
              heights: [2, 2], widths: [2, 2] },
            { tag: "a later column taken stops it", cells: [c(2, 1), c(1, 1)], heights: [1, 1],
              widths: [4, 3],
              boxes: [{ x: 0, y: 0, w: 2, h: 1 }, { x: 1, y: 1, w: 1, h: 1 }] },
            { tag: "the last cell alone in its row takes the row", cells: [c(4, 1), c(2, 1)],
              heights: [1, 1], widths: [4, 4] },
            { tag: "a blank beside it stops the row", cells: [c(4, 1), c(2, 1), blank(1, 1)],
              heights: [1, 1, 1], widths: [4, 2, 1] },
            { tag: "a cell running down beside it stops the row",
              cells: [c(4, 1), c(1, 1), c(3, 1), c(1, 1)], heights: [1, 1, 2, 1], widths: [4, 1, 3, 1] },
            { tag: "alone in its row between two full rows, it takes the row",
              cells: [c(4, 1), c(1, 1), c(4, 1)], heights: [1, 1, 1], widths: [4, 4, 4] }
        ]
    }

    function test_stretched(data) {
        const boxes = data.boxes || DashboardBook.place(data.cells, 4)
        const before = JSON.stringify(boxes)
        const out = DashboardBook.stretched(data.cells, boxes, 4)
        compare(JSON.stringify(boxes), before, "the input is left alone")
        compare(out.map(b => b.h), data.heights)
        compare(out.map(b => b.w), data.widths)
        boxes.forEach((b, i) => {
            compare(out[i].x, b.x, "x stays")
            compare(out[i].y, b.y, "y stays")
        })
    }

    function test_stretchedKeepingTheSquares() {
        const cell = (kind, w, h) => ({ kind: kind, w: w, h: h })
        const cells = [cell("ring", 1, 4), cell("digital", 1, 4), cell("digital", 1, 4)]
        const boxes = [{ x: 0, y: 0, w: 1, h: 4 }, { x: 1, y: 0, w: 1, h: 4 },
                       { x: 0, y: 4, w: 1, h: 4 }]
        compare(DashboardBook.stretched(cells, boxes, 4).map(b => [b.w, b.h]),
                [[1, 4], [1, 8], [1, 4]], "as before")
        compare(DashboardBook.stretched(cells, boxes, 4, true).map(b => [b.w, b.h]),
                [[1, 4], [3, 8], [1, 4]], "the second runs down, then right to the edge")
        compare(DashboardBook.stretched(cells, boxes, 4, false).map(b => [b.w, b.h]),
                [[1, 4], [1, 8], [1, 4]], "false is the same as left out")
        const dial = [cell("analog", 1, 4)]
        const room = [{ x: 0, y: 0, w: 1, h: 4 }, { x: 1, y: 0, w: 1, h: 8 }]
        compare(DashboardBook.stretched(dial.concat([cell("digital", 1, 8)]), room, 4, true)
                    .map(b => [b.w, b.h]), [[1, 4], [3, 8]], "a dial is never stretched")
        const withBlank = [cell("digital", 1, 4), cell("blank", 1, 4)]
        compare(DashboardBook.stretched(withBlank, [{ x: 0, y: 0, w: 1, h: 4 },
                                                     { x: 1, y: 0, w: 1, h: 4 }], 4, true)
                    .map(b => [b.w, b.h]), [[1, 4], [1, 4]], "never over a blank")
    }

}
