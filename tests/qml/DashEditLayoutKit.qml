
import QtCore
import QtQuick
import QtQuick.Controls
import QtTest
import App
import AppTest

DashEditKit {
    id: testCase
    name: "DashboardEditLayout"

    function test_aLayoutRoundTripsAndLoadsAsOneUndoStep() {
        const first = docOf([cellOf("A", "analog"), cellOf("B")])
        const url = layoutUrl("layout-roundtrip.json")
        let page = storedPageOf({}, first)
        verify(page.layoutFilePart.exportLayoutTo(url), page.layoutFilePart.layoutNote)
        const raw = JSON.parse(Bridge.layoutFileText(url).text)
        compare(raw.form, "desktop")
        compare(raw.files, [])
        compare(page.layoutFilePart.layoutNote, "Saved this layout to a file. It's a desktop layout: it loads on a desktop, "
                + "not on a phone. A layout isn't scaled between forms.")
        page.destroy()

        const second = docOf([cellOf("X")])
        page = storedPageOf({}, second)
        page.startEditing()
        verify(page.layoutFilePart.loadLayoutFrom(url), page.layoutFilePart.layoutNote)
        compare(page.doc, first, "the file's layout, with no form or files key")
        compare(storedText(page), DashboardBook.serialize(first), "stored as an edit would store it")
        compare(page.historyPart.undoWords, "load a layout")
        page.historyPart.undo()
        compare(page.doc, second, "one Undo takes the whole load back")
        verify(!page.historyPart.canUndo, "and it was one step")
    }

    function test_thePickersSecondPickLoadsTheSecondFile() {
        const plainUrl = layoutUrl("layout-picked.json")
        const parenUrl = layoutUrl("layout-picked (1).json")
        let src = storedPageOf({}, docOf([cellOf("Plain")]))
        verify(src.layoutFilePart.exportLayoutTo(plainUrl), src.layoutFilePart.layoutNote)
        src.destroy()
        src = storedPageOf({}, docOf([cellOf("Paren")]))
        verify(src.layoutFilePart.exportLayoutTo(parenUrl), src.layoutFilePart.layoutNote)
        src.destroy()

        const page = storedPageOf({}, docOf([cellOf("X")]))
        const dialog = find(page, "layoutOpenDialog")
        dialog.usePicker = true
        DocumentPicker.setPickerForTesting(true)
        dialog.open()
        DocumentPicker.deliver(dialog.request, -1, plainUrl.toString(), "layout-picked.json")
        compare(labels(page), ["Plain"])
        dialog.open()
        DocumentPicker.deliver(dialog.request, -1, parenUrl.toString(), "layout-picked (1).json")
        compare(labels(page), ["Paren"], "the second pick's file")
        dialog.open()
        DocumentPicker.deliver(dialog.request, -1, "", "")
        compare(page.layoutFilePart.layoutNote, "The picker returned no document")
        verify(page.layoutFilePart.layoutNoteBad)
        compare(labels(page), ["Paren"], "nothing read")
    }

    function test_theSavePickerWritesTheLayoutAndOffersItsNameEachTime() {
        const page = storedPageOf({}, docOf([cellOf("Saved")]))
        const dialog = find(page, "layoutSaveDialog")
        dialog.usePicker = true
        DocumentPicker.setPickerForTesting(true)
        const url = layoutUrl("layout-save-picked.json")
        dialog.open()
        compare(DocumentPicker.titleForTesting(), page.layoutFilePart.layoutFileName())
        compare(DocumentPicker.mimeTypeForTesting(), "application/json")
        DocumentPicker.deliver(dialog.request, -1, url.toString(), "89", -1)
        verify(!page.layoutFilePart.layoutNoteBad, page.layoutFilePart.layoutNote)
        const reader = storedPageOf({}, docOf([cellOf("X")]))
        reader.layoutFilePart.loadLayoutFrom(url)
        compare(labels(reader), ["Saved"], "the picked document holds the layout")

        dialog.open()
        compare(DocumentPicker.titleForTesting(), page.layoutFilePart.layoutFileName(),
                "the page's name again, never the last answer's")
        DocumentPicker.deliver(dialog.request, -1, "", "")
        compare(page.layoutFilePart.layoutNote, "Not saved: The picker returned no document")
        verify(page.layoutFilePart.layoutNoteBad)
    }

    function test_aLayoutThatCantBeWrittenDropsThePicksDocument() {
        const page = storedPageOf({}, docOf([cellOf("Saved")]))
        const bad = JSON.parse(JSON.stringify(page.doc))
        bad.format = 99
        page.doc = bad
        const uri = "content://com.android.externalstorage.documents/document/"
                    + "primary%3ADownload%2Fbad-layout.json"
        const dialog = find(page, "layoutSaveDialog")
        dialog.usePicker = true
        DocumentPicker.setPickerForTesting(true)
        dialog.open()
        DocumentPicker.deliver(dialog.request, -1, uri, "bad-layout.json",
                               DocumentPicker.launchedMsForTesting() + 50)
        compare(page.layoutFilePart.layoutNote, "Not saved: this layout can't be written as a file")
        compare(DocumentPicker.verdictOfForTesting(uri), 0, "the refusal took the verdict")
    }

    function test_aPhoneLayoutIsNotLoadedOnTheDesktopForm() {
        const url = layoutUrl("layout-phone.json")
        const phone = storedPageOf({ form: "phone" }, docOf([cellOf("P")]))
        verify(phone.layoutFilePart.exportLayoutTo(url), phone.layoutFilePart.layoutNote)
        compare(JSON.parse(Bridge.layoutFileText(url).text).form, "phone")
        phone.destroy()
        const desktop = docOf([cellOf("D")])
        const page = editing(storedPageOf({}, desktop))
        verify(!page.layoutFilePart.loadLayoutFrom(url))
        verify(page.layoutFilePart.layoutNoteBad)
        verify(page.layoutFilePart.layoutNote.indexOf("phone layout") >= 0 && page.layoutFilePart.layoutNote.indexOf("desktop form") >= 0,
               page.layoutFilePart.layoutNote)
        compare(page.doc, desktop, "nothing changed")
        verify(!page.historyPart.canUndo)
        compare(find(page, "dashStore").desktopUnread, "", "the unread text is never touched")
    }

    function test_theExportsNoteNamesTheFormItLoadsOn_data() {
        return [
            { tag: "phone", form: "phone", other: "desktop", props: { width: 320, height: 832 } }
        ]
    }
    function test_theExportsNoteNamesTheFormItLoadsOn(data) {
        const url = layoutUrl("layout-form-" + data.tag + ".json")
        const props = Object.assign({ form: data.form }, data.props)
        const src = storedPageOf(props, docOf([cellOf("A")]))
        src.startEditing()
        click(src, "dashMore")
        verify(src.layoutFilePart.exportLayoutTo(url), src.layoutFilePart.layoutNote)
        verify(!src.layoutFilePart.layoutNoteBad)
        compare(src.layoutFilePart.layoutNote, "Saved this layout to a file. It's a " + data.form + " layout: it loads on a "
                + data.form + ", not on a " + data.other + ". A layout isn't scaled between forms.")
        const note = find(src, "dashLayoutNote")
        verify(note.visible, "the note shows in the More row")
        verify(waitForPolish(note), "the note laid out")
        verify(note.mapToItem(src, note.width, 0).x <= src.width + 0.5 && note.contentWidth <= note.width + 0.5,
               "inside the page: " + note.contentWidth + " of " + note.width + " in " + src.width)
        src.destroy()
        const page = editing(storedPageOf({ form: data.other }, docOf([cellOf("B")])))
        verify(!page.layoutFilePart.loadLayoutFrom(url))
        verify(page.layoutFilePart.layoutNote.indexOf("is a " + data.form + " layout") >= 0
               && page.layoutFilePart.layoutNote.indexOf("A layout isn't scaled between forms") >= 0, page.layoutFilePart.layoutNote)
    }

    function test_aDamagedOrNewerOrEmptyFileIsRefusedInWords_data() {
        return [
            { tag: "damaged", text: "{ nope", words: "isn't a dashboard layout" },
            { tag: "newer", text: JSON.stringify({ format: 9, pages: [] }), words: "newer version" }
        ]
    }
    function test_aDamagedOrNewerOrEmptyFileIsRefusedInWords(data) {
        const url = Harness.writeScratchFile("layout-bad-" + data.tag.replace(" ", "-") + ".json", data.text)
        const own = docOf([cellOf("A")])
        const page = editing(storedPageOf({}, own))
        verify(!page.layoutFilePart.loadLayoutFrom(url))
        verify(page.layoutFilePart.layoutNoteBad)
        verify(page.layoutFilePart.layoutNote.indexOf(data.words) >= 0, page.layoutFilePart.layoutNote)
        compare(page.doc, own)
        compare(storedText(page), DashboardBook.serialize(own))
        verify(!page.historyPart.canUndo)
    }

    function test_aMissingFileIsRefusedInWords() {
        const page = editing(storedPageOf({}, docOf([cellOf("A")])))
        verify(!page.layoutFilePart.loadLayoutFrom(Qt.resolvedUrl("no-such-layout.json")))
        verify(page.layoutFilePart.layoutNote.indexOf("Couldn't read the file") >= 0, page.layoutFilePart.layoutNote)
    }

    function test_aFileWithDroppedGaugesSaysSoAndLoadsTheRest() {
        const text = JSON.stringify({ format: 2, form: "desktop", pages: [
            { name: "T", cells: [cellOf("Good"), { kind: "digital", w: 0, h: 4, refs: [] }] }] })
        const url = Harness.writeScratchFile("layout-dropped.json", text)
        const page = editing(storedPageOf({}, docOf([cellOf("A")])))
        verify(page.layoutFilePart.loadLayoutFrom(url), page.layoutFilePart.layoutNote)
        compare(labels(page), ["Good"])
        verify(page.layoutFilePart.layoutNote.indexOf("1 gauge left out") >= 0, page.layoutFilePart.layoutNote)
        verify(!page.layoutFilePart.layoutNoteBad)
    }

    function test_noLoadPastAnOpenQuestion() {
        const url = layoutUrl("layout-question.json")
        const own = docOf([cellOf("A")])
        const page = editing(storedPageOf({}, own))
        verify(page.layoutFilePart.exportLayoutTo(url))
        page.doc = docOf([cellOf("Other")])
        page.confirmReset = true
        verify(!page.layoutFilePart.loadLayoutFrom(url))
        verify(page.layoutFilePart.layoutNoteBad)
        compare(labels(page), ["Other"], "the question stands and nothing loaded")
        page.confirmReset = false
        page.confirmRemovePage = true
        verify(!page.layoutFilePart.loadLayoutFrom(url))
        compare(labels(page), ["Other"])
    }

    function keptPlugin(name, key, did, into, variant) {
        const file = { havne_signals: 1, name: name, source: { name: "t" },
                       ecus: [{ id: "pcm", rx: "7E8" }],
                       signals: [{ key: key, name: name.substring(0, 24),
                                   read: { service: "22", number: did },
                                   field: { byte: 0, bits: 8 }, unit: "kPa" }] }
        const r = Bridge.keepSignalText(JSON.stringify(file), into || "", variant || "", "")
        verify(r.ok, r.words)
        return r
    }

    function test_thePluginsALayoutNeedsAreNamedAndTheLoadSaysWhichAreMissing() {
        const profile = keptPlugin("Boosty", "boosty", "D100").profiles[0]
        const vehicles = VehicleBook.setPicks(VehicleBook.add(VehicleBook.empty(), "Test car"), [profile])
        const picked = Bridge.pickFiles([profile])
        compare(picked.length, 1)
        compare(picked[0].name, "Boosty")

        const own = docOf([cellOf("A"), Object.assign(cellOf("Boosty"), { refs: ["key:boosty"] })])
        const url = layoutUrl("layout-needs.json")
        let page = storedPageOf({ vehicles: vehicles }, own)
        verify(page.layoutFilePart.exportLayoutTo(url), page.layoutFilePart.layoutNote)
        const raw = JSON.parse(Bridge.layoutFileText(url).text)
        compare(raw.files, [{ name: "Boosty", sha256: picked[0].sha256 }],
                "the pick the layout needs, by name and its written file's hash")
        compare(page.layoutFilePart.layoutNote, "Saved this layout to a file. It's a desktop layout: it loads on a desktop, "
                + "not on a phone. A layout isn't scaled between forms. It needs the plugin Boosty.")
        compare(page.layoutFilePart.layoutFileName(), "dashboard-test-car-desktop.json")
        page.destroy()

        page = storedPageOf({ vehicles: vehicles }, docOf([cellOf("A")]))
        const noneUrl = layoutUrl("layout-needs-none.json")
        verify(page.layoutFilePart.exportLayoutTo(noneUrl))
        compare(JSON.parse(Bridge.layoutFileText(noneUrl).text).files, [])
        page.destroy()

        page = storedPageOf({}, docOf([cellOf("X")]))
        page.startEditing()
        verify(page.layoutFilePart.loadLayoutFrom(url), page.layoutFilePart.layoutNote)
        verify(page.layoutFilePart.layoutNote.indexOf("plugins this vehicle doesn't pick: Boosty") >= 0, page.layoutFilePart.layoutNote)
        compare(page.doc.pages[0].cells.length, 2, "the layout loads whole")
        page.destroy()

        page = storedPageOf({ vehicles: vehicles }, docOf([cellOf("X")]))
        page.startEditing()
        verify(page.layoutFilePart.loadLayoutFrom(url), page.layoutFilePart.layoutNote)
        verify(page.layoutFilePart.layoutNote.indexOf("doesn't pick") < 0, page.layoutFilePart.layoutNote)
        page.destroy()

        compare(picked[0].from.length, 1, "the plugin was made from one file")
        verify(picked[0].from[0] !== picked[0].sha256, "whose hash isn't the written file's")
        const text = DashboardBook.exportText(own, "desktop", [{ name: "Boosty", sha256: picked[0].from[0] }])
        verify(text !== "")
        const oldUrl = Harness.writeScratchFile("layout-earlier.json", text)
        page = storedPageOf({ vehicles: vehicles }, docOf([cellOf("X")]))
        page.startEditing()
        verify(page.layoutFilePart.loadLayoutFrom(oldUrl), page.layoutFilePart.layoutNote)
        verify(page.layoutFilePart.layoutNote.indexOf("doesn't pick") < 0, page.layoutFilePart.layoutNote)
        page.destroy()

        const first = Bridge.plugins().find(p => p.profiles.indexOf(profile) >= 0)
        keptPlugin("Boosty", "boosty", "D101", first.sha256, profile.split(".").pop())
        verify(Bridge.pickFiles([profile])[0].sha256 !== picked[0].sha256, "another written file")
        page = storedPageOf({ vehicles: vehicles }, docOf([cellOf("X")]))
        page.startEditing()
        verify(page.layoutFilePart.loadLayoutFrom(url), page.layoutFilePart.layoutNote)
        compare(page.layoutFilePart.layoutNote, "Loaded the layout. it was saved with another version of Boosty: a gauge "
                + "reading a signal the picked version lacks reads not in profile")
    }

    function test_aLongPluginNameWithAVariantStillExports() {
        const name = "N".repeat(56)
        const variant = "v".repeat(24)
        const first = keptPlugin(name, "longy", "D100")
        const second = keptPlugin(name, "longer", "D101", first.sha256, variant)
        const profile = second.profiles.find(p => p.endsWith("." + variant))
        verify(profile !== undefined, JSON.stringify(second.profiles))
        const vehicles = VehicleBook.setPicks(VehicleBook.add(VehicleBook.empty(), "Test car"), [profile])
        const picked = Bridge.pickFiles([profile])
        compare(picked[0].name, name + ": " + variant, "past the bound as the store names it")

        const url = layoutUrl("layout-long-name.json")
        let page = storedPageOf({ vehicles: vehicles },
                                docOf([Object.assign(cellOf("Longer"), { refs: ["key:longer"] })]))
        verify(page.layoutFilePart.exportLayoutTo(url), page.layoutFilePart.layoutNote)
        compare(JSON.parse(Bridge.layoutFileText(url).text).files,
                [{ name: "N".repeat(51) + "...: " + variant, sha256: picked[0].sha256 }])
        page.destroy()

        page = storedPageOf({ vehicles: vehicles }, docOf([cellOf("X")]))
        page.startEditing()
        verify(page.layoutFilePart.loadLayoutFrom(url), page.layoutFilePart.layoutNote)
        compare(page.layoutFilePart.layoutNote, "Loaded the layout", "the pick is found by its hash")
    }

    function test_aGaugeNoPickGivesAKeyForIsCountedInTheExportsNote() {
        const own = docOf([cellOf("A"), Object.assign(cellOf("Loose"), { refs: ["key:loose"] }),
                           Object.assign(cellOf("Loose 2"), { refs: ["key:loose2"] })])
        const none = storedPageOf({}, own)
        verify(none.layoutFilePart.exportLayoutTo(layoutUrl("layout-unbound.json")), none.layoutFilePart.layoutNote)
        verify(none.layoutFilePart.layoutNote.indexOf("2 gauges read signals no plugin in the store or the layout names") >= 0,
               none.layoutFilePart.layoutNote)
        verify(!none.layoutFilePart.layoutNoteBad, "a note, not a refusal")
        const one = storedPageOf({}, docOf([cellOf("A"), Object.assign(cellOf("Loose"), { refs: ["key:loose"] })]))
        verify(one.layoutFilePart.exportLayoutTo(layoutUrl("layout-unbound-one.json")), one.layoutFilePart.layoutNote)
        verify(one.layoutFilePart.layoutNote.indexOf("1 gauge reads a signal no plugin") >= 0, one.layoutFilePart.layoutNote)
        const good = VehicleBook.setPicks(VehicleBook.add(VehicleBook.empty(), "Good car"),
                                          [keptPlugin("Loads", "loads", "D101").profiles[0]])
        const bound = storedPageOf({ vehicles: good },
                                   docOf([cellOf("A"), Object.assign(cellOf("Loads"), { refs: ["key:loads"] })]))
        verify(bound.layoutFilePart.exportLayoutTo(layoutUrl("layout-bound.json")), bound.layoutFilePart.layoutNote)
        verify(bound.layoutFilePart.layoutNote.indexOf("no plugin in the store") < 0, bound.layoutFilePart.layoutNote)
    }

    function test_exportAsksBeforeItWritesWhenAGaugeHasNoPlugin() {
        const page = editing(storedPageOf({}, docOf([cellOf("A"), Object.assign(cellOf("Loose"), { refs: ["key:loose"] })])))
        page.moreShown = true
        verify(find(page, "dashMoreRow").visible)
        verify(!find(page, "dashExportConfirm").visible)
        verify(page.layoutFilePart.askBeforeExport(), "a gauge no pick names a plugin for")
        compare(page.confirmExport, 1)
        verify(find(page, "dashExportConfirm").visible, "the question shows")
        verify(!find(page, "dashMoreRow").visible, "in the buttons' place")
        compare(find(page, "exportQuestion").text,
                "1 gauge reads a signal no plugin in the store or the layout names, so the file can't name a plugin for it. Save anyway?")
        verify(find(page, "exportConfirm").visible, "beside Don't save")
        click(page, "exportKeep")
        compare(page.confirmExport, 0)
        verify(find(page, "dashMoreRow").visible)
        verify(page.layoutFilePart.askBeforeExport())
        click(page, "dashMore")
        verify(!page.moreShown)
        compare(page.confirmExport, 0, "closing the Page menu drops the question")
        verify(!find(page, "dashExportConfirm").visible)
        click(page, "dashMore")
        verify(find(page, "dashMoreRow").visible, "the buttons are back on reopening")

        const clear = editing(storedPageOf({}, docOf([cellOf("A")])))
        verify(!clear.layoutFilePart.askBeforeExport(), "nothing to ask")
        compare(clear.confirmExport, 0)
    }

    function test_aLoadCountsTheGaugesThePicksDontAnswerWhateverTheFileLists() {
        const profile = keptPlugin("Counted", "counted", "D100").profiles[0]
        const own = docOf([cellOf("A"), Object.assign(cellOf("Counted"), { refs: ["key:counted"] }),
                           Object.assign(cellOf("Loose"), { refs: ["key:loose"] })])
        const url = Harness.writeScratchFile("layout-empty-files.json", DashboardBook.exportText(own, "desktop", []))
        verify(url !== "")
        compare(JSON.parse(Bridge.layoutFileText(url).text).files, [], "the file lists no plugin")

        let page = editing(storedPageOf({}, docOf([cellOf("X")])))
        verify(page.layoutFilePart.loadLayoutFrom(url), page.layoutFilePart.layoutNote)
        compare(page.layoutFilePart.layoutNote,
                "Loaded the layout. 2 gauges read signals none of this vehicle's picked plugins has")
        page.destroy()

        const vehicles = VehicleBook.setPicks(VehicleBook.add(VehicleBook.empty(), "Test car"), [profile])
        page = editing(storedPageOf({ vehicles: vehicles }, docOf([cellOf("X")])))
        verify(page.layoutFilePart.loadLayoutFrom(url), page.layoutFilePart.layoutNote)
        compare(page.layoutFilePart.layoutNote,
                "Loaded the layout. 1 gauge reads a signal none of this vehicle's picked plugins has",
                "the pick answers one of the two")
    }

    function test_aStoredLayoutKeepsThePluginsItsGaugesNeedWhateverIsPicked() {
        keptPlugin("Boosty", "boosty", "D100")
        const sha = Bridge.pickFiles([Bridge.plugins()[0].profiles[0]])[0].sha256
        const page = editing(storedPageOf({}, docOf([cellOf("A")])))
        verify(page.edit(DashboardEdit.addCell(page.doc, 0, Object.assign(cellOf("Boosty"), { refs: ["key:boosty"] }))))
        const stored = JSON.parse(storedText(page))
        compare(stored.files, [{ name: "Boosty", sha256: sha }], "no vehicle is picked: the store names it")
        compare(stored.pages[0].cells[1].from, { "key:boosty": sha }, "set at the add")
        const url = layoutUrl("layout-from-the-store.json")
        verify(page.layoutFilePart.exportLayoutTo(url), page.layoutFilePart.layoutNote)
        const raw = JSON.parse(Bridge.layoutFileText(url).text)
        compare(raw.files, [{ name: "Boosty", sha256: sha }])
        compare(raw.pages[0].cells[1].from, { "key:boosty": sha })

        for (const p of Bridge.plugins())
            Bridge.removePlugin(p.sha256)
        verify(page.edit(DashboardEdit.setCell(page.doc, 0, 0, { label: "Renamed" })))
        compare(JSON.parse(storedText(page)).files, [{ name: "Boosty", sha256: sha }],
                "carried while a cell names it, with the plugin gone")
        verify(page.edit(DashboardEdit.removeCell(page.doc, 0, 1)))
        compare(JSON.parse(storedText(page)).files, undefined, "dropped once no cell names it")
    }

    function test_aCarriedGaugeIsSourcedAtThatSave() {
        keptPlugin("Boosty", "boosty", "D100")
        const sha = Bridge.pickFiles([Bridge.plugins()[0].profiles[0]])[0].sha256
        const doc = docOf([cellOf("A"), Object.assign(cellOf("Old"), { refs: ["id:65000"] })])
        doc.files = [{ name: "Stale", sha256: "c".repeat(64) }]
        const page = storedPageOf({}, doc)
        compare(page.carryOver([{ baseRef: "id:65000", standingKey: "boosty" }], r => r === "id:65000"), 1)
        const stored = JSON.parse(storedText(page))
        compare(stored.files, [{ name: "Boosty", sha256: sha }], "named from the store, the stale entry dropped")
        compare(stored.pages[0].cells[1].from, { "key:boosty": sha })
        compare(page.doc.files, stored.files, "the shown form too")
    }

    function test_addedPagesPastTheFilesBoundAreRefused() {
        const doc = docOf([cellOf("A")])
        doc.pages.push({ name: "More", cells: [] })
        doc.files = []
        for (let n = 0; n < DashboardBook.maxFiles; ++n) {
            const s = n.toString(16).padStart(64, "0")
            doc.pages[n % 2].cells.push(Object.assign(cellOf("K" + n), { refs: ["key:k" + n], from: { ["key:k" + n]: s } }))
            doc.files.push({ name: "F" + n, sha256: s })
        }
        const page = editing(storedPageOf({}, doc))
        const before = storedText(page)
        const more = "e".repeat(64)
        const url = Harness.writeScratchFile("layout-one-more.json", DashboardBook.exportText(
            docOf([Object.assign(cellOf("More"), { refs: ["key:more"], from: { "key:more": more } })]),
            "desktop", [{ name: "More", sha256: more }]))
        verify(!page.layoutFilePart.loadLayoutFrom(url, true), page.layoutFilePart.layoutNote)
        compare(page.layoutFilePart.layoutNote, "Not added: the layout's gauges would name more plugins than a file lists, "
                + "which is 32 plugins in 16384 bytes at most")
        verify(page.layoutFilePart.layoutNoteBad)
        compare(storedText(page), before, "nothing is dropped")
    }

    function test_anExportPastTheFilesBoundIsRefusedInWordsThatNameIt() {
        const doc = docOf([])
        doc.pages.push({ name: "More", cells: [] })
        doc.files = []
        for (let n = 0; n <= DashboardBook.maxFiles; ++n) {
            const s = n.toString(16).padStart(64, "0")
            doc.pages[n % 2].cells.push(Object.assign(cellOf("K" + n), { refs: ["key:k" + n], from: { ["key:k" + n]: s } }))
            doc.files.push({ name: "F" + n, sha256: s })
        }
        const page = storedPageOf({}, doc)
        compare(page.sourced(page.doc).leftOut, 1)
        verify(!page.layoutFilePart.exportLayoutTo(layoutUrl("layout-past-the-bound.json")))
        compare(page.layoutFilePart.layoutNote, "Not saved: the layout's gauges name more plugins than a file lists, "
                + "which is 32 plugins in 16384 bytes at most")
        verify(page.layoutFilePart.layoutNoteBad)
    }

    function test_aLoadOpensThePanelOnThePluginsTheLayoutNames() {
        const sha = "a".repeat(64)
        const own = docOf([cellOf("A"), Object.assign(cellOf("Boost"), { refs: ["key:boost"], from: { "key:boost": sha } }),
                           Object.assign(cellOf("Loose"), { refs: ["key:loose"] })])
        const url = Harness.writeScratchFile("layout-names-absent.json",
                                             DashboardBook.exportText(own, "desktop", [{ name: "Boost", sha256: sha }]))
        const page = editing(storedPageOf({}, docOf([cellOf("X")])))
        verify(page.layoutFilePart.loadLayoutFrom(url), page.layoutFilePart.layoutNote)
        compare(page.panel, "needs", "the gauges the picks don't answer open the panel")
        compare(page.doc.files, [{ name: "Boost", sha256: sha }], "the stored layout keeps the file's entry")
        const panel = find(page, "dashNeedsPanel")
        compare(find(panel, "needsRow_" + sha).text, "Boost: not in the store, import it (1 gauge)")
        compare(find(panel, "needsAbsent").text, "1 gauge reads a signal no plugin in the store has: import its plugin")
        verify(!find(panel, "needsPick").visible, "nothing to pick")
    }

    function openPresetList(page) {
        if (page.form === "phone") {
            click(page, "dashMore")
            click(page, "moreAddPage")
        } else {
            click(page, "dashPageAdd")
        }
        verify(find(page, "dashPresetList").visible, "the list opens")
    }

    function test_aPresetIsAddedAfterTheShownPageAsOneUndoStep_data() {
        return [{ tag: "desktop", props: {} }]
    }
    function test_aPresetIsAddedAfterTheShownPageAsOneUndoStep(data) {
        const first = docOf([cellOf("A")])
        first.pages.push({ name: "Last", cells: [cellOf("B")] })
        const page = editing(storedPageOf(data.props, first))
        openPresetList(page)
        verify(find(page, "preset_blank").visible)
        verify(find(page, "preset_file").visible)
        click(page, "preset_temperatures")
        verify(!find(page, "dashPresetList").visible, "the list shuts")
        compare(page.doc.pages.map(p => p.name), ["Test", "Temperatures", "Last"], "after the shown page")
        compare(page.pageIndex, 1, "the new page shows")
        compare(DashboardBook.canonical(page.doc.pages[1].cells),
                DashboardBook.canonical(DashboardBook.presetPage("temperatures", page.form).cells))
        compare(storedText(page), DashboardBook.serialize(page.doc))
        compare(page.historyPart.undoWords, "added the page Temperatures")
        page.historyPart.undo()
        compare(page.doc.pages.map(p => p.name), ["Test", "Last"], "one Undo takes the page back")
        verify(!page.historyPart.canUndo, "and it was one step")
    }
    function test_theListCancelsAndGoesWithThePageChange() {
        const first = docOf([cellOf("A")])
        first.pages.push({ name: "Two", cells: [] })
        const page = editing(pageOf({}, first))
        openPresetList(page)
        click(page, "preset_cancel")
        verify(!find(page, "dashPresetList").visible)
        compare(page.doc.pages.length, 2, "nothing added")
        openPresetList(page)
        page.goTo(1)
        verify(!find(page, "dashPresetList").visible, "a page change shuts it")
    }
    function test_thePresetButtonsSayWhatTheyDo() {
        const page = editing(pageOf({}, docOf([cellOf("A")])))
        openPresetList(page)
        compare(find(page, "preset_standard").Accessible.name, "Add the Standard preset as a new page")
        compare(find(page, "preset_blank").Accessible.name, "Add a blank page")
        click(page, "preset_cancel")
        click(page, "dashMore")
        click(page, "moreReplace")
        compare(find(page, "preset_showcase").Accessible.name, "Replace this page with the Showcase preset")
        verify(!find(page, "preset_blank").visible, "Replace has no blank")
        verify(!find(page, "preset_file").visible, "and no file")
        click(page, "preset_cancel")
        openPresetList(page)
        click(page, "preset_blank")
        compare(page.doc.pages.length, 2)
        compare(page.doc.pages[1].cells.length, 0)
    }

    function test_replacingAPageThatMatchesNoPresetAsksFirst() {
        const page = editing(storedPageOf({}, docOf([cellOf("A")])))
        click(page, "dashMore")
        click(page, "moreReplace")
        click(page, "preset_standard")
        verify(find(page, "dashReplaceConfirm").visible, "asks")
        verify(find(page, "replaceQuestion").text.indexOf("Test") >= 0, "names the page")
        verify(find(page, "replaceQuestion").text.indexOf("Standard") >= 0, "and the preset")
        compare(labels(page), ["A"], "nothing yet")
        click(page, "replaceKeep")
        verify(!find(page, "dashReplaceConfirm").visible)
        compare(labels(page), ["A"], "kept")
        click(page, "moreReplace")
        click(page, "preset_standard")
        click(page, "replaceConfirm")
        compare(page.doc.pages.length, 1)
        compare(page.doc.pages[0].name, "Test", "the page keeps its name")
        compare(DashboardBook.canonical(page.doc.pages[0].cells),
                DashboardBook.canonical(DashboardBook.presetPage("standard", "desktop").cells))
        compare(storedText(page), DashboardBook.serialize(page.doc))
        compare(page.historyPart.undoWords, "replaced the page with Standard")
        page.historyPart.undo()
        compare(labels(page), ["A"], "one Undo takes it back")
        verify(!page.historyPart.canUndo)
    }
    function test_replacingAPresetPageAsksNothing() {
        const page = editing(storedPageOf({}, docOf([cellOf("A")])))
        page.editsPart.replaceWithPreset("standard")
        click(page, "dashMore")
        click(page, "moreReplace")
        click(page, "preset_showcase")
        verify(!find(page, "dashReplaceConfirm").visible, "no question over a preset")
        compare(DashboardBook.canonical(page.doc.pages[0].cells),
                DashboardBook.canonical(DashboardBook.presetPage("showcase", "desktop").cells))
    }
    function test_theUndoLineShowsAReplaceOutsideEditMode() {
        const page = storedPageOf({ undoLineMs: 60000 }, docOf([cellOf("A")]))
        page.editsPart.replaceWithPreset("standard")
        compare(page.historyPart.undoLine, "Replaced the page with Standard")
        verify(find(page, "dashUndoLine").visible, "the line shows with edit mode off")
    }
    function test_replaceOnlyChangesTheShownPage() {
        const d = docOf([cellOf("A")])
        d.pages.push({ name: "Two", cells: [cellOf("B")] })
        const page = pageOf({}, d)
        page.goTo(1)
        page.editsPart.replaceWithPreset("temperatures")
        compare(page.doc.pages[0].cells.map(c => c.label), ["A"])
        compare(page.doc.pages[1].cells[0].label, "Coolant")
        compare(page.pageIndex, 1)
    }

    function test_replaceIsNotOfferedOverAnOpenQuestion() {
        const page = editing(pageOf({}, docOf([cellOf("A")])))
        click(page, "dashMore")
        click(page, "moreReplace")
        click(page, "preset_standard")
        verify(!find(page, "dashMoreRow").visible, "the row waits for the answer")
        verify(!page.layoutFilePart.loadLayoutFrom(layoutUrl("never.json")), "a load waits too")
        compare(page.layoutFilePart.layoutNote, "Answer the question first")
    }

    function test_aFilesPagesAreAddedAfterTheShownPage() {
        const src = storedPageOf({}, docOf([cellOf("X")]))
        const url = layoutUrl("layout-add-pages.json")
        verify(src.layoutFilePart.exportLayoutTo(url), src.layoutFilePart.layoutNote)
        src.destroy()
        const page = editing(storedPageOf({}, docOf([cellOf("A")])))
        verify(page.layoutFilePart.loadLayoutFrom(url, true), page.layoutFilePart.layoutNote)
        compare(page.doc.pages.length, 2)
        compare(page.doc.pages[0].cells.map(c => c.label), ["A"], "the page stays")
        compare(page.doc.pages[1].cells.map(c => c.label), ["X"])
        compare(page.pageIndex, 1)
        compare(page.historyPart.undoWords, "added pages from a file")
        page.historyPart.undo()
        compare(page.doc.pages.length, 1)
        verify(!page.historyPart.canUndo)
    }
    function test_aFileIsNotAddedPastTheFormsPages() {
        const src = storedPageOf({}, docOf([cellOf("X")]))
        const url = layoutUrl("layout-add-full.json")
        verify(src.layoutFilePart.exportLayoutTo(url), src.layoutFilePart.layoutNote)
        src.destroy()
        let d = docOf([cellOf("A")])
        while (d.pages.length < DashboardBook.maxPages)
            d = DashboardEdit.addPage(d, "P" + d.pages.length)
        const page = editing(storedPageOf({}, d))
        page.selected = 0
        verify(!page.layoutFilePart.loadLayoutFrom(url, true))
        compare(page.layoutFilePart.layoutNote, "Not added: a form holds 10 pages at most")
        verify(page.layoutFilePart.layoutNoteBad)
        compare(page.selected, 0, "a refused add keeps the user's place")
        compare(page.doc.pages.length, DashboardBook.maxPages)
    }

    function test_thePresetListFitsTheNarrowestPhone_data() {
        return [{ tag: "240", width: 240 }]
    }
    function test_thePresetListFitsTheNarrowestPhone(data) {
        const page = editing(pageOf({ form: "phone", width: data.width, height: 640 }, docOf([cellOf("A")])))
        openPresetList(page)
        const flow = find(page, "dashPresetList")
        verify(waitForPolish(page.Window.window), "laid out")
        verify(flow.width <= flow.parent.width + 0.5, "the list is no wider than its bar: " + flow.width + " in " + flow.parent.width)
        for (const n of ["preset_blank", "preset_standard", "preset_temperatures", "preset_showcase",
                         "preset_file", "preset_cancel"]) {
            const b = find(page, n)
            const at = b.mapToItem(flow, 0, 0)
            verify(at.x >= 0 && at.x + b.width <= flow.width + 0.5, n + " is inside its flow: " + at.x + " + " + b.width + " of " + flow.width)
            verify(b.height >= Theme.touchTarget - 0.5, n + " is a touch's size")
        }
    }

    function test_aPresetThatCantBeReadIsSaidAndChangesNothing() {
        const page = editing(storedPageOf({}, docOf([cellOf("A")])))
        openPresetList(page)
        verify(!page.editsPart.addPresetPage("nope"))
        verify(!find(page, "dashPresetList").visible, "the list shuts")
        compare(page.layoutFilePart.layoutNote, "The preset couldn't be read")
        verify(page.layoutFilePart.layoutNoteBad)
        verify(find(page, "dashLayoutNote").visible, "said in the page, with the More row shut")
        compare(page.doc.pages.length, 1)
        page.layoutFilePart.noteLayout("")
        verify(!page.editsPart.replaceWithPreset("nope"))
        compare(page.layoutFilePart.layoutNote, "The preset couldn't be read")
        page.layoutFilePart.noteLayout("")
        page.editsPart.replaceChosen("nope")
        compare(page.layoutFilePart.layoutNote, "The preset couldn't be read")
        verify(page.confirmReplaceKey === "", "no question over a preset that isn't there")
        compare(labels(page), ["A"])
    }

    function test_theFilePickIsForgottenWhenItIsCancelled() {
        const page = editing(pageOf({}, docOf([cellOf("A")])))
        openPresetList(page)
        const dialog = find(page, "layoutOpenDialog")
        dialog.usePicker = true
        DocumentPicker.setPickerForTesting(true)
        click(page, "preset_file")
        verify(page.fileAdds, "the file's pages are what the pick adds")
        DocumentPicker.deliver(dialog.request, 0, "", "")
        verify(!page.fileAdds, "a cancel forgets it")
    }

    function test_theListClosesTheOtherQuestions() {
        const first = docOf([cellOf("A")])
        first.pages.push({ name: "Two", cells: [] })
        const page = editing(pageOf({}, first))
        click(page, "dashMore")
        compare(find(page, "moreReset").text, "Reset all pages")
        click(page, "moreReset")
        verify(find(page, "dashResetConfirm").visible)
        compare(find(page, "resetConfirm").text, "Reset all")
        page.editsPart.openPresets("add")
        verify(!find(page, "dashResetConfirm").visible, "Reset's question goes")
        verify(find(page, "dashPresetList").visible)
        page.confirmRemovePage = true
        page.editsPart.openPresets("replace")
        verify(!page.confirmRemovePage, "so does Remove's")
    }

    function test_thePresetButtonsAreOffAtThePageLimit() {
        let d = docOf([cellOf("A")])
        while (d.pages.length < DashboardBook.maxPages)
            d = DashboardEdit.addPage(d, "P" + d.pages.length)
        const page = editing(pageOf({}, d))
        page.editsPart.openPresets("add")
        for (const n of ["preset_blank", "preset_standard", "preset_temperatures", "preset_showcase", "preset_file"])
            verify(!find(page, n).enabled, n + " is off with " + DashboardBook.maxPages + " pages")
        page.editsPart.openPresets("replace")
        verify(find(page, "preset_standard").enabled, "a replace adds no page")
    }

    function test_aShowcaseRingIsAtLeastASquare() {
        for (const c of DashboardBook.presetPage("showcase", "phone").cells.filter(x => x.kind === "ring"))
            verify(Number(DashboardEdit.heightInColumns(c.h)) >= c.w, c.label + " is " + c.w + " by " + c.h)
        const std = DashboardBook.presetPage("standard", "desktop").cells.filter(x => x.kind === "ring")[0]
        for (const c of DashboardBook.presetPage("showcase", "desktop").cells.filter(x => x.kind === "ring"))
            verify(c.w === std.w && c.h === std.h, c.label + " is " + c.w + " by " + c.h)
    }

    function test_theTemperaturesUnavailableNotesFitTheirCells_data() {
        return [{ tag: "320", width: 320 }]
    }
    function test_theTemperaturesUnavailableNotesFitTheirCells(data) {
        compare(Harness.connectNow("mock://demo"), "", "mock://demo connects")
        const d = DashboardBook.builtIn("phone")
        d.pages = [DashboardBook.presetPage("temperatures", "phone")]
        const page = pageOf({ form: "phone", width: data.width, height: 832 }, d)
        const cells = d.pages[0].cells
        let seen = 0
        for (let i = 0; i < cells.length; ++i) {
            if (cells[i].label !== "Outside air" && cells[i].label !== "Catalyst")
                continue
            const cell = find(page, "dashCell_0_" + i)
            const note = find(cell, "gaugeNote")
            tryVerify(() => cell.width > 0 && note.visible, 5000, cells[i].label + " says why")
            verify(!note.truncated, cells[i].label + " is whole: " + note.text + " in " + note.width)
            const right = note.mapToItem(cell, note.width, 0).x
            verify(right <= cell.width + 0.5, "inside its cell: " + right + " of " + cell.width)
            ++seen
        }
        compare(seen, 2)
    }

    function test_theListTakesThePageRowsPlaceOnAPhone() {
        const first = docOf([cellOf("A")])
        first.pages.push({ name: "Two", cells: [cellOf("B")] }, { name: "Three", cells: [] })
        const page = editing(pageOf({ form: "phone", width: 384, height: 832 }, first))
        click(page, "dashMore")
        verify(find(page, "dashMoreRow").visible)
        click(page, "moreAddPage")
        verify(find(page, "dashPresetList").visible)
        verify(!find(page, "dashMoreRow").visible, "the row gives way to the list")
        click(page, "preset_cancel")
        verify(find(page, "dashMoreRow").visible, "and comes back")
    }
}
