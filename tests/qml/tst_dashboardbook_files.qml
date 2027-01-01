
import QtQuick
import QtTest
import App
import AppTest

DashboardBookKit {
    name: "DashboardBook"

    readonly property string sha: "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"

    function pagesAndCells(doc) {
        return [doc.pages.length, doc.pages.reduce((n, p) => n + p.cells.length, 0)]
    }

    function test_exportThenImportReturnsTheDocument_data() {
        return [{ tag: "phone", form: "phone" }]
    }

    function test_exportThenImportReturnsTheDocument(data) {
        const doc = book()
        doc.unknownKey = { kept: true }
        const files = [{ name: "Boost.json", sha256: sha }]
        const text = DashboardBook.exportText(doc, data.form, files)
        verify(text !== "", "the document exports")
        const raw = JSON.parse(text)
        compare(raw.form, data.form)
        compare(raw.files, files)
        compare(Object.keys(raw).slice(0, 3), ["format", "form", "files"])
        compare(Object.keys(raw)[Object.keys(raw).length - 1], "pages", "the pages come last")
        const r = DashboardBook.importProblem(text, data.form, [sha])
        compare(r.problem, "")
        compare(r.doc, doc, "the form and files keys never reach the document")
        compare(r.form, data.form)
        compare(r.files, files)
        compare(r.missing, [])
        compare(r.notes, [])
        compare(DashboardBook.importProblem(text, data.form, []).missing, files, "a file the vehicle lacks")
        compare(DashboardBook.importProblem(text, data.form, undefined).missing, files, "no vehicle: every file")
    }

    function test_theOtherFormIsRefusedInTheWordsOfItsProblem() {
        const text = DashboardBook.exportText(book(), "phone", [])
        const r = DashboardBook.importProblem(text, "desktop", [])
        compare(r.problem, "otherform")
        compare(r.form, "phone")
        compare(r.doc, DashboardBook.builtIn("desktop"), "the built-in layout stands in")
        const unreadable = book()
        unreadable.pages[0].cells[0].w = 0
        compare(DashboardBook.exportText(unreadable, "desktop", []), "")
        const many = []
        for (let i = 0; i < DashboardBook.maxFiles + 1; ++i)
            many.push({ name: "f" + i, sha256: sha })
        compare(DashboardBook.exportText(book(), "desktop", many), "")
    }

    function test_aFullDocumentWithItsFilesStillLoads() {
        const doc = { format: DashboardBook.format, pages: [] }
        for (let p = 0; p < DashboardBook.maxPages; ++p) {
            const cells = []
            for (let c = 0; c < DashboardBook.maxCells; ++c)
                cells.push(cell("C" + c, { label: "x".repeat(DashboardBook.maxLabel),
                                           refs: ["id:1", "id:2", "id:3", "id:4", "id:5", "id:6", "id:7", "id:8"] }))
            doc.pages.push({ name: "P" + p, cells: cells })
        }
        verify(DashboardBook.documentProblem(doc) === "", "the fullest document is within its bound")
        const files = []
        for (let i = 0; i < DashboardBook.maxFiles; ++i)
            files.push({ name: "n".repeat(DashboardBook.maxFileName), sha256: sha })
        const text = DashboardBook.exportText(doc, "desktop", files)
        verify(text !== "")
        const r = DashboardBook.importProblem(text, "desktop", [sha])
        compare(r.problem, "", "the keys' own bytes are allowed for")
        compare(r.files.length, DashboardBook.maxFiles)
    }

    function test_eachKeyOfACellIsNamedByTheFileItCameFrom() {
        const b = "b".repeat(64), c = "c".repeat(64), gone = "d".repeat(64)
        const doc = { format: DashboardBook.format, pages: [
            { name: "A", cells: [cell("two", { refs: ["key:boost", "id:1005", "key:oil"] }),
                                 cell("loose", { refs: ["key:loose"] })] },
            { name: "B", cells: [cell("oil", { refs: ["key:oil"] }), cell("id", { refs: ["id:1005"] })] }] }
        const store = [
            { name: "Boost.json", sha256: sha, also: [], refs: ["id:30000", "key:boost"] },
            { name: "Other.json", sha256: b, also: [], refs: ["key:other", "key:boost"] },
            { name: "Oil.json", sha256: c, also: [], refs: ["key:oil"] }]
        const r = DashboardBook.withSources(doc, store)
        compare(r.leftOut, 0)
        compare(r.doc.pages[0].cells[0].from, { "key:boost": sha, "key:oil": c },
                "one cell, two plugins: each key: reference its own, the first store file with it")
        compare(r.doc.pages[0].cells[1].from, undefined, "no store file has it")
        compare(r.doc.pages[1].cells[0].from, { "key:oil": c })
        compare(r.doc.pages[1].cells[1].from, undefined, "an id: reference takes none")
        compare(r.doc.files, [{ name: "Boost.json", sha256: sha }, { name: "Oil.json", sha256: c }],
                "the files the cells name, in the order they first name them")
        compare(DashboardBook.unnamedKeyCells(r.doc), 1)
        compare(doc.files, undefined, "the argument is untouched")
        compare(DashboardBook.withSources(doc, store.slice(1)).doc.pages[0].cells[0].from["key:boost"], b,
                "the picks come first: the store's order decides")
        compare(DashboardBook.withSources(r.doc, store.slice(1)).doc.pages[0].cells[0].from["key:boost"], sha,
                "a `from` the document names is kept")

        const carried = DashboardBook.copy(r.doc)
        carried.pages[0].cells[1].from = { "key:loose": gone }
        carried.files.push({ name: "Gone.json", sha256: gone })
        carried.pages[0].cells[0].from["key:stale"] = sha
        const kept = DashboardBook.withSources(carried, store).doc
        compare(kept.pages[0].cells[1].from, { "key:loose": gone }, "a plugin no longer in the store")
        compare(kept.files.map(f => f.name), ["Boost.json", "Oil.json", "Gone.json"], "its entry carried unchanged")
        compare(kept.pages[0].cells[0].from, { "key:boost": sha, "key:oil": c }, "a reference the cell lost goes")
        kept.pages[0].cells.splice(1, 1)
        compare(DashboardBook.withSources(kept, store).doc.files.map(f => f.name), ["Boost.json", "Oil.json"],
                "an entry no cell names any more is dropped")

        const wrapped = DashboardBook.withSources(doc, [{ name: "Boost.json", sha256: sha, also: [b], refs: [] }])
        compare(wrapped.doc.files, undefined, "no key, no entry")
        const earlier = DashboardBook.copy(doc)
        earlier.pages[0].cells[1].from = { "key:loose": b }
        compare(DashboardBook.withSources(earlier, [{ name: "Loose.json", sha256: sha, also: [b], refs: [] }]).doc.files,
                [{ name: "Loose.json", sha256: b }], "a hash a store file was made from is that file")
        earlier.pages[0].cells[1].from = { "key:loose": gone }
        compare(DashboardBook.withSources(earlier, []).doc.pages[0].cells[1].from, undefined,
                "a hash nothing names is no source")
    }

    function test_pastTheFilesBoundTheExtraEntriesAreLeftOut() {
        const doc = { format: DashboardBook.format, pages: [] }
        const store = []
        for (let p = 0; p < 2; ++p) {
            const cells = []
            for (let i = 0; i < 17; ++i) {
                const n = p * 17 + i
                cells.push(cell("C" + n, { refs: ["key:k" + n] }))
                store.push({ name: "F" + n, sha256: n.toString(16).padStart(64, "0"), also: [], refs: ["key:k" + n] })
            }
            doc.pages.push({ name: "P" + p, cells: cells })
        }
        const r = DashboardBook.withSources(doc, store)
        compare(r.doc.files.length, DashboardBook.maxFiles)
        compare(r.leftOut, 34 - DashboardBook.maxFiles)
        compare(r.doc.files[31].name, "F31", "kept in the order cells first name them")
        compare(r.doc.pages[1].cells[15].from, undefined, "the gauge of an entry left out falls back to the store")
        compare(r.doc.pages[1].cells[14].from, { "key:k31": store[31].sha256 })

        const wide = store.map(f => Object.assign({}, f, { name: "\u0001".repeat(DashboardBook.maxFileName) }))
        const w = DashboardBook.withSources(doc, wide)
        verify(w.doc.files.length < DashboardBook.maxFiles, "the bytes bound: " + w.doc.files.length)
        compare(w.leftOut, 34 - w.doc.files.length)
        verify(DashboardBook.utf8Bytes(DashboardBook.serialize(w.doc.files)) <= DashboardBook.fileKeysBytes)
    }

    function test_pastTheStoredTextsBoundBothKeysAreLeftOut() {
        const doc = { format: DashboardBook.format, pages: [] }
        for (let p = 0; p < DashboardBook.maxPages; ++p) {
            const cells = []
            for (let c = 0; c < DashboardBook.maxCells; ++c)
                cells.push(cell("C" + c, { label: "x".repeat(DashboardBook.maxLabel),
                                           refs: ["key:a", "key:b", "id:3", "id:4", "id:5", "id:6", "id:7", "id:8"] }))
            doc.pages.push({ name: "P" + p, cells: cells })
        }
        verify(DashboardBook.documentProblem(doc) === "")
        const r = DashboardBook.withSources(doc, [{ name: "A", sha256: sha, also: [], refs: ["key:a", "key:b"] }])
        compare(r.doc, doc, "left out: every gauge falls back to the store")
        const sourced = DashboardBook.copy(doc)
        sourced.pages[0].cells[0].from = { "key:a": sha }
        sourced.files = [{ name: "A", sha256: sha }]
        compare(DashboardBook.documentProblem(sourced), "", "the two keys don't count against an edit")
    }

    function test_anOlderReaderKeepsAndWritesBackBothKeys() {
        const doc = book()
        doc.files = [{ name: "Boost.json", sha256: sha }]
        doc.pages[0].cells[0].refs = ["key:boost"]
        doc.pages[0].cells[0].from = { "key:boost": sha }
        const read = DashboardBook.parse(DashboardBook.serialize(doc), "desktop")
        compare(read.problem, "", "v0.9.3's reading rules: parse and cellProblem judge neither key")
        const edited = DashboardEdit.setCell(read.doc, 0, 0, { label: "Renamed" })
        compare(edited.pages[0].cells[0].label, "Renamed")
        compare(edited.pages[0].cells[0].from, { "key:boost": sha }, "the cell's from, written back")
        compare(edited.files, doc.files, "and the document's files")
    }

    function test_aFileKeepsTheFromValuesItsFilesName() {
        const b = "b".repeat(64)
        const doc = book()
        doc.pages[0].cells[0].refs = ["key:boost", "key:oil"]
        doc.pages[0].cells[0].from = { "key:boost": sha, "key:oil": b }
        const text = DashboardBook.exportText(doc, "desktop", [{ name: "Boost.json", sha256: sha }])
        const r = DashboardBook.importProblem(text, "desktop", [])
        compare(r.doc.pages[0].cells[0].from, { "key:boost": sha }, "a value no entry names is left out")
        compare(r.notes, ["from-left-out"])
        compare(r.doc.files, [{ name: "Boost.json", sha256: sha }], "the document keeps what its cells name")
        compare(DashboardBook.unnamedKeyCells(r.doc), 0)
    }

    function test_aMissingFileNamedAsAPickIsAChangedPick() {
        const variant = ": " + "v".repeat(24)
        const long = "n".repeat(63) + variant
        const picks = [{ name: "Boosty" }, { name: "Shared: base" }, { name: long }]
        const missing = names => names.map(n => ({ name: n, sha256: sha }))
        const changed = names => DashboardBook.changedFiles(missing(names), picks).map(f => f.name)
        compare(changed(["Boosty"]), ["Boosty"], "the pick's own name")
        compare(changed(["Shared"]), ["Shared"], "the plugin's name, where the pick names its variant too")
        compare(changed([DashboardBook.fittedFileName(long)]), [DashboardBook.fittedFileName(long)],
                "a name the layout cut")
        compare(changed(["Boost", "Shared: other", "Share", "Else"]), [], "no other name")
        compare(changed(["Else", "Boosty"]), ["Boosty"])
        compare(DashboardBook.changedFiles(missing(["Boosty"]), []), [])
    }

    function test_theLayoutCorpus_data() {
        return Harness.layoutCases().map(n => ({ tag: n, name: n }))
    }

    function test_theLayoutCorpus(data) {
        const file = Bridge.layoutFileText(Harness.layoutUrl(data.name, "json"))
        verify(file.ok, "the case reads: " + file.words)
        const expected = Bridge.layoutFileText(Harness.layoutUrl(data.name, "expect.json"))
        verify(expected.ok, "its verdicts read: " + expected.words)
        const runs = JSON.parse(expected.text)
        verify(runs.length > 0)
        for (const run of runs) {
            const where = data.name + " as " + run.as
            const r = DashboardBook.importProblem(file.text, run.as, run.vehicle ?? [])
            compare(r.problem, run.problem, where + ": problem")
            compare(r.form, run.form, where + ": form")
            if (run.problem !== "" && run.problem !== "dropped")
                continue
            const counts = pagesAndCells(r.doc)
            compare(counts[0], run.pages, where + ": pages")
            compare(counts[1], run.cells, where + ": cells")
            compare(r.dropped, run.dropped, where + ": dropped")
            compare(r.files, run.files, where + ": files")
            compare(r.notes, run.notes, where + ": notes")
            if (run.first_cell !== undefined) {
                compare(r.doc.pages[0].cells[0].w, run.first_cell.w, where + ": first cell's width")
                compare(r.doc.pages[0].cells[0].h, run.first_cell.h, where + ": first cell's height")
            }
            if (run.missing !== undefined)
                compare(r.missing.map(f => f.name), run.missing, where + ": missing")
            if (run.unnamed !== undefined)
                compare(DashboardBook.unnamedKeyCells(r.doc), run.unnamed, where + ": unnamed")
        }
    }

    function test_eachPresetFileReadsAsOnePage_data() {
        const rows = []
        for (const form of ["phone", "desktop"]) {
            for (const p of DashboardBook.presets)
                rows.push({ tag: form + " " + p.key, form: form, key: p.key, label: p.label })
        }
        return rows
    }

    function test_eachPresetFileReadsAsOnePage(data) {
        const text = DashboardBook.presetText(data.key, data.form)
        verify(text !== "", "the file is in the resources")
        const r = DashboardBook.importProblem(text, data.form, [])
        compare(r.problem, "", "reads whole, nothing dropped")
        compare(r.form, data.form)
        compare(r.files, [], "needs no plugin's file")
        compare(r.doc.pages.length, 1)
        compare(r.doc.pages[0].name, data.label)
        compare(DashboardBook.documentProblem(r.doc), "")
        verify(DashboardBook.presetPage(data.key, data.form) !== null)
    }

    function test_thePresetsComeFromTheResourcesAndOnlyThose() {
        verify(Bridge.presetLayoutText("standard", "phone").length > 0)
        for (const [name, form] of [["../standard", "phone"], ["standard", "../phone"], ["nope", "phone"],
                                    ["standard.json", "desktop"]])
            compare(Bridge.presetLayoutText(name, form), "", name + " " + form)
        compare(DashboardBook.presetPage("../standard", "phone"), null)
    }

    function test_insertPagesPutsThemAfterThePlace() {
        const d = book()
        const page = { name: "New", cells: [cell("N")] }
        compare(DashboardBook.insertPages(d, 0, [page]).pages.map(p => p.name), ["Engine", "New", "Track"])
        compare(DashboardBook.insertPages(d, 1, [page]).pages.map(p => p.name), ["Engine", "Track", "New"])
        compare(DashboardBook.insertPages(d, -1, [page]).pages.map(p => p.name), ["New", "Engine", "Track"])
        compare(d.pages.length, 2, "the argument is untouched")
        const whole = book()
        const empty = { name: "New", cells: [] }
        compare(DashboardBook.insertPages(whole, 2, [empty]), whole, "no such place")
        compare(DashboardBook.insertPages(whole, 0, []), whole, "no pages")
        compare(DashboardBook.insertPages(whole, 0, [{ name: "", cells: [] }]), whole, "a page that doesn't read back")
        let full = whole
        while (full.pages.length < DashboardBook.maxPages)
            full = DashboardEdit.addPage(full, "P" + full.pages.length)
        compare(DashboardBook.insertPages(full, 0, [empty]), full, "past the form's pages")
        compare(DashboardBook.insertPages(whole, 0, [empty, empty]).pages.length, 4, "several at once")
    }

}
