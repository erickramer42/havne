
import QtCore
import QtQuick
import QtQuick.Controls
import QtTest
import App
import AppTest

DashEditKit {
    id: testCase
    name: "DashboardEditColor"

    function test_theCustomFieldsMakeAHexAndRefuseWhatIsNotAColor() {
        const page = selected(storedPageOf({}, docOf([cellOf("A", "analog")])))
        click(page, "panelColor_custom")
        verify(find(page, "panelColorCustom").visible)
        const r = find(page, "panelColorR"), g = find(page, "panelColorG"), b = find(page, "panelColorB")
        type(r, "18"); type(g, "171"); type(b, "159")
        compare(page.doc.pages[0].cells[0].options.color, "#12ab9f")
        verify(find(page, "panelColor_custom").checked)
        verify(!find(page, "panelColor_default").checked)
        compare(find(page, "panelColorPreview").color.toString(), "#12ab9f")
        const why = find(page, "panelColorWhy")
        verify(!why.visible)
        for (const bad of ["256", "", "-1", "1.5", "ab", "1e2"]) {
            type(g, bad)
            compare(page.doc.pages[0].cells[0].options.color, "#12ab9f", "[" + bad + "] is refused")
            compare(g.text, bad, "[" + bad + "] stays typed")
            verify(why.visible, "[" + bad + "] says why")
            verify(why.text.indexOf("0 to 255") >= 0, why.text)
        }
        type(g, "171")
        verify(!why.visible, "a value in range takes the words away")
        compare(g.text, "171")
        type(r, "0"); type(g, "5"); type(b, "255")
        compare(page.doc.pages[0].cells[0].options.color, "#0005ff", "a channel under 16 keeps its zero")
        click(page, "panelColor_pink")
        compare(page.doc.pages[0].cells[0].options.color, "pink", "a named pick takes the place")
        verify(!find(page, "panelColorCustom").visible)
    }

    function test_aCustomColorHardToReadSaysSoAndIsStillStored() {
        const page = selected(storedPageOf({}, docOf([cellOf("A", "analog")])))
        click(page, "panelColor_custom")
        const note = find(page, "panelColorHard")
        const rgb = (r, g, b) => { type(find(page, "panelColorR"), r); type(find(page, "panelColorG"), g); type(find(page, "panelColorB"), b) }
        rgb("128", "128", "128")
        verify(!note.visible, "a mid gray reads on both looks")
        rgb("255", "255", "255")
        compare(page.doc.pages[0].cells[0].options.color, "#ffffff", "stored, not refused")
        verify(note.visible, "white shown on Dark is hard to read on Light")
        compare(note.text, "Hard to read in Light")
        rgb("20", "20", "20")
        compare(page.doc.pages[0].cells[0].options.color, "#141414")
        verify(note.visible, "near-black is hard to read on Dark")
        compare(note.text, "Hard to read in Dark")
        Theme.look = "daylight"
        verify(note.visible, "and says so under Daylight too")
        compare(note.text, "Hard to read in Dark")
        Theme.look = "dark"
    }

    function test_aNamedColorsOwnNumbersTypedAreStoredAsACustomColor() {
        const cell = cellOf("A", "analog")
        cell.options.color = "teal"
        const page = selected(storedPageOf({}, docOf([cell])))
        click(page, "panelColor_custom")
        const r = find(page, "panelColorR"), g = find(page, "panelColorG"), b = find(page, "panelColorB")
        compare([r.text, g.text, b.text], ["63", "209", "192"], "the fields start at Dark's teal")
        r.forceActiveFocus(); g.forceActiveFocus(); b.forceActiveFocus()
        find(page, "panelColor_custom").forceActiveFocus()
        r.editingFinished(); g.editingFinished(); b.editingFinished()
        compare(page.doc.pages[0].cells[0].options.color, "teal", "a pass-through stores nothing")
        type(r, "63"); type(g, "209"); type(b, "192")
        compare(page.doc.pages[0].cells[0].options.color, "#3fd1c0", "the same numbers, typed, are stored")
        Theme.look = "daylight"
        compare(Theme.gaugeColor(page.doc.pages[0].cells[0].options.color), "#3fd1c0", "and stay as they are in Daylight")
        Theme.look = "dark"
    }

    function test_aValueLeftTypedIsGoneWhenAnotherGaugeIsShown() {
        const page = selected(storedPageOf({}, docOf([cellOf("A", "analog"), cellOf("B", "analog")])))
        click(page, "panelColor_custom")
        verify(find(page, "panelColorCustom").visible)
        type(find(page, "panelColorG"), "256")
        compare(find(page, "panelColorG").text, "256")
        press(find(page, "dashCell_0_1"))
        verify(!find(page, "panelColorCustom").visible, "B has no custom color and shows none")
        verify(!find(page, "panelColor_custom").checked)
        click(page, "panelColor_custom")
        verify(find(page, "panelColorG").text !== "256", "B's fields show B's color, not A's leftover")
        verify(!find(page, "panelColorWhy").visible)
        press(find(page, "dashCell_0_0"))
        verify(!find(page, "panelColorCustom").visible, "A is closed again too")
    }

    function colored(kind, look, color, extra) {
        Theme.night = "off"
        Theme.look = look
        const cell = cellOf("A", kind)
        cell.options.color = color
        Object.assign(cell.options, extra || {})
        const page = pageOf({}, docOf([cell]))
        const gauge = find(find(page, "dashCell_0_0"), "gauge")
        tryVerify(() => gauge.item !== null, 5000, kind + " loads")
        const g = gauge.item
        g.hasValue = true
        g.value = 10
        return g
    }

    function drawnColors(kind, g) {
        const found = {}
        if (kind === "analog") {
            found.hubPin = find(g, "hubPin").color
            found.readout = find(g, "readout").color
        } else if (kind === "sparkline") {
            const paths = find(g, "trace").data.filter(d => d.strokeWidth === 1.5)
            verify(paths.length === 1, "the trace's path")
            found.trace = paths[0].strokeColor
            found.readout = find(g, "readout").color
        } else if (kind === "seven-segment") {
            found.digits = g.digitColor
        } else {
            found.readout = find(g, "readout").color
        }
        return found
    }

    function test_aPickedColorPaintsTheValueMarks_data() {
        return [{ tag: "dark", look: "dark" }]
    }
    function test_aPickedColorPaintsTheValueMarks(data) {
        Theme.night = "off"
        Theme.look = data.look
        const kinds = ["analog", "ring", "bar", "digital", "segments", "seven-segment", "sparkline"]
        const cells = []
        for (const kind of kinds) {
            const teal = cellOf("A", kind)
            teal.options.color = "teal"
            cells.push(teal, cellOf("B", kind))
        }
        const page = pageOf({}, docOf(cells))
        const teal = Theme.gaugePalettes[data.look].teal
        kinds.forEach((kind, i) => {
            const drawnOf = at => {
                const gauge = find(find(page, "dashCell_0_" + at), "gauge")
                tryVerify(() => gauge.item !== null, 5000, kind + " loads")
                gauge.item.hasValue = true
                gauge.item.value = 10
                return drawnColors(kind, gauge.item)
            }
            const drawn = drawnOf(2 * i)
            const wasPlain = drawnOf(2 * i + 1)
            for (const part in drawn) {
                verify(Qt.colorEqual(drawn[part], teal), kind + "'s " + part + " is " + drawn[part])
                verify(!Qt.colorEqual(wasPlain[part], teal), "and the default " + kind + "'s " + part + " is not")
            }
        })
        Theme.look = "dark"
    }

    function test_aZoneBeatsThePickedColor_data() {
        const high = { tag: "analog, high", kind: "analog", zones: { warnFrom: 6000, dangerFrom: 7000 },
                       warn: 6500, danger: 7500, none: 10 }
        return [high].concat(["analog", "digital"].map(k => ({
            tag: k + ", low", kind: k, zones: { warnBelow: 600, dangerBelow: 300 },
            warn: 500, danger: 200, none: 1000 })))
    }
    function test_aZoneBeatsThePickedColor(data) {
        const g = colored(data.kind, "dark", "teal", data.zones)
        g.value = data.warn
        tryVerify(() => Qt.colorEqual(find(g, "readout").color, Theme.gaugeWarn), 3000, "warn")
        g.value = data.danger
        tryVerify(() => Qt.colorEqual(find(g, "readout").color, Theme.gaugeDanger), 3000, "danger")
        g.value = data.none
        tryVerify(() => Qt.colorEqual(find(g, "readout").color, Theme.gaugePalettes.dark.teal), 3000,
                  "and back to the pick")
    }

    function test_nightIgnoresThePickedColor() {
        const g = colored("analog", "dark", "teal")
        Theme.night = "on"
        tryVerify(() => Qt.colorEqual(find(g, "readout").color, Theme.gaugeReadout), 3000, "Night's own tint")
        verify(Qt.colorEqual(find(g, "hubPin").color, Theme.gaugeNeedle))
        const unknown = colored("digital", "dark", "chartreuse9")
        verify(Qt.colorEqual(find(unknown, "readout").color, Theme.gaugeReadout))
        const odd = colored("digital", "dark", "constructor")
        verify(Qt.colorEqual(find(odd, "readout").color, Theme.gaugeReadout), "an inherited name too")
    }

    function test_thePanelPicksAColorOneUndoStepAndChangeKindKeepsIt() {
        const page = selected(storedPageOf({}, docOf([cellOf("A", "analog")])))
        verify(find(page, "panelColor_default").checked)
        click(page, "panelColor_teal")
        compare(page.doc.pages[0].cells[0].options.color, "teal")
        verify(find(page, "panelColor_teal").checked)
        verify(!find(page, "panelColor_default").checked)
        compare(find(page, "dashUndo").Accessible.name, "Undo: changed A's color")
        click(page, "panelKind")
        click(page, "addKind_bar")
        compare(page.doc.pages[0].cells[0].options.color, "teal", "kept across Change kind")
        click(page, "dashUndo")
        click(page, "dashUndo")
        compare(page.doc.pages[0].cells[0].options.color, undefined, "undo restores")
        click(page, "panelColor_pink")
        click(page, "panelColor_default")
        compare(page.doc.pages[0].cells[0].options.color, undefined, "Default removes it")
        verify(find(page, "panelColor_default").checked)
        click(page, "panelColor_default")
        verify(find(page, "panelColor_default").checked, "a second tap on Default leaves it chosen")
        compare(page.doc.pages[0].cells[0].options.color, undefined)
        click(page, "panelColor_pink")
        click(page, "panelColor_pink")
        verify(find(page, "panelColor_pink").checked, "a second tap on a color leaves it chosen")
    }

    function test_theColorRowReadsTheStoredNameAtNightAndForAnUnknownOne() {
        const own = cellOf("A", "analog")
        own.options.color = "teal"
        const page = editing(pageOf({}, docOf([own, cellOf("B")])))
        Theme.night = "on"
        press(find(page, "dashCell_0_0"))
        verify(find(page, "panelColor_teal").checked, "the stored color is marked at Night")
        verify(!find(page, "panelColor_default").checked)
        Theme.night = "off"
        const later = pageOf({}, docOf([Object.assign(cellOf("C"), { options: { from: 0, to: 100, color: "chartreuse9" } })]))
        later.startEditing()
        press(find(later, "dashCell_0_0"))
        verify(find(later, "panelColor_default").checked, "an unknown name reads as Default")
    }

    function test_atNightTheColorRowDimsAndSaysWhy() {
        const own = cellOf("A", "analog")
        own.options.color = "teal"
        const page = selected(pageOf({}, docOf([own])))
        const row = find(page, "panelColors")
        const note = find(page, "panelColorNight")
        compare(row.opacity, 1, "not dimmed by day")
        verify(!note.visible, "and no note")
        Theme.night = "on"
        tryCompare(row, "opacity", 0.45, 3000, "dimmed at Night")
        verify(note.visible, "the note shows")
        compare(note.text, "Night draws every gauge in its own tint")
        verify(find(page, "panelColor_teal").checked, "the stored name stays marked")
        click(page, "panelColor_pink")
        compare(page.doc.pages[0].cells[0].options.color, "pink", "and the row stays choosable")
        Theme.night = "off"
        tryCompare(row, "opacity", 1, 3000)
        verify(!note.visible)
    }

    function test_aZonedCellWithAPickedColorSaysTheZoneWins() {
        const own = cellOf("A", "analog")
        own.options.color = "teal"
        const page = selected(pageOf({}, docOf([own])))
        const note = find(page, "panelColorZones")
        verify(!note.visible, "a color and no zone: no note")
        page.editsPart.setOptions({ warnFrom: 90 })
        verify(note.visible, "a color and a zone level")
        compare(note.text, "A zone's color replaces this one while its level is reached")
        click(page, "panelColor_default")
        verify(!note.visible, "no picked color: no note")
        click(page, "panelColor_teal")
        verify(note.visible)
        Theme.night = "on"
        verify(!note.visible, "Night draws no pick, and has its own note")
        Theme.night = "off"
    }

    function test_aNewPageAsksForItsNameAndTheAddTabSaysPage() {
        const page = editing(pageOf({}, docOf([cellOf("A", "analog")])))
        compare(find(page, "dashPageAdd").text, "+ Page")
        page.moreShown = true
        compare(find(page, "moreLoad").text, "Load layout (all pages)")
        compare(find(page, "moreLoad").Accessible.name, "Load a layout from a file: it replaces every page")
        page.moreShown = false
        click(page, "dashPageAdd")
        click(page, "preset_blank")
        const field = find(page, "moreRename")
        tryVerify(() => field.activeFocus, 3000, "the name field has the focus")
        compare(field.selectedText, "Page 2", "and its text is selected")
        keyClick("T")
        keyClick("o")
        keyClick(Qt.Key_Return)
        compare(page.doc.pages[1].name, "To", "typing replaced the default name")
        page.moreShown = false
        click(page, "dashPageAdd")
        click(page, "preset_standard")
        tryVerify(() => field.activeFocus, 3000, "a preset's page, its name field focused")
        verify(field.selectedText !== "" && field.selectedText === page.doc.pages[2].name, "and its name selected")
    }

    function test_aDoubleClickRenamesATabInPlace() {
        const page = editing(pageOf({}, docOf([cellOf("A", "analog")])))
        click(page, "dashPageAdd")
        click(page, "preset_blank")
        keyClick(Qt.Key_Escape)
        const tab0 = find(page, "dashPageTab_0")
        const field = find(page, "dashPageRename_0")
        verify(!field.visible, "no field before the double click")
        tryVerify(() => waitForPolish(tab0.Window.window), 3000)
        mouseDoubleClickSequence(tab0)
        tryVerify(() => field.visible && field.activeFocus, 3000, "the tab's own field")
        compare(field.selectedText, "Test")
        compare(page.pageIndex, 0, "the page is the tab's")
        keyClick("Z")
        keyClick(Qt.Key_Return)
        compare(page.doc.pages[0].name, "Z")
        verify(!field.visible, "the field is gone")
        mouseDoubleClickSequence(tab0)
        tryVerify(() => field.visible && field.activeFocus, 3000)
        keyClick("Q")
        keyClick(Qt.Key_Escape)
        compare(page.doc.pages[0].name, "Z")
        verify(!field.visible)
        mouseDoubleClickSequence(tab0)
        tryVerify(() => field.visible && field.activeFocus, 3000)
        keyClick(Qt.Key_Backspace)
        keyClick(Qt.Key_Return)
        compare(page.doc.pages[0].name, "Z")
        page.stopEditing()
        tryVerify(() => waitForPolish(tab0.Window.window), 3000)
        mouseDoubleClickSequence(tab0)
        wait(0)
        verify(!field.visible, "no rename field outside edit mode")
    }

    function test_aRenameThatChangesNothingIsNoUndoStep() {
        const page = editing(storedPageOf({}, docOf([cellOf("A")])))
        const depth = page.historyPart.undoStack.length
        click(page, "dashMore")
        const name = find(page, "moreRename")
        name.forceActiveFocus()
        name.editingFinished()
        compare(page.historyPart.undoStack.length, depth, "the Page row's field")
        const tab0 = find(page, "dashPageTab_0")
        const field = find(page, "dashPageRename_0")
        tryVerify(() => waitForPolish(tab0.Window.window), 3000)
        mouseDoubleClickSequence(tab0)
        tryVerify(() => field.visible && field.activeFocus, 3000)
        verify(tab0.width >= 120, "a short name has room: " + tab0.width)
        keyClick(Qt.Key_Return)
        compare(page.historyPart.undoStack.length, depth, "the tab's field")
    }

    function test_leavingEditModeDropsAnOpenRename() {
        const page = editing(pageOf({}, docOf([cellOf("A")])))
        const tab0 = find(page, "dashPageTab_0")
        tryVerify(() => waitForPolish(tab0.Window.window), 3000)
        mouseDoubleClickSequence(tab0)
        const field = find(page, "dashPageRename_0")
        tryVerify(() => field.visible, 3000)
        page.stopEditing()
        compare(find(page, "dashPageStrip").renaming, -1)
        page.startEditing()
        verify(!field.visible, "editing again shows no field")
    }

    function test_aBlankCellHasNoColorRow() {
        const page = selected(pageOf({}, docOf([{ kind: "blank", w: 2, h: 4, refs: [] }, cellOf("A", "shift-light"), cellOf("B")])))
        verify(!find(page, "panelColors").visible)
        press(find(page, "dashCell_0_1"))
        verify(!find(page, "panelColors").visible, "their own green, amber and red")
        press(find(page, "dashCell_0_2"))
        verify(find(page, "panelColors").visible)
    }
}
