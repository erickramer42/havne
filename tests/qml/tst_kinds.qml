
import QtQuick
import QtTest
import App

TestCase {
    id: testCase
    name: "Kinds"

    function usePalette(name) {
        const night = Theme.nightPalettes.indexOf(name) >= 0
        Theme.night = night ? "on" : "off"
        if (night)
            Theme.nightStyle = name === "nightRed" ? "red" : "amber"
        else
            Theme.look = name
    }
    when: windowShown

    Component { id: segmentsC; SegmentGauge { width: 300; height: 110; from: 0; to: 8000; warnFrom: 5500; dangerFrom: 6800 } }
    Component { id: readoutC;  SegmentReadout { width: 260; height: 90; from: 0; to: 100; warnFrom: 60; dangerFrom: 80 } }
    Component { id: sparkC;    SparkGauge { width: 300; height: 110; from: 0; to: 100; warnFrom: 60; dangerFrom: 80 } }
    Component { id: digitalC;  DigitalGauge { width: 180; height: 122; from: 0; to: 100; warnFrom: 60; dangerFrom: 80 } }
    Component { id: barC;      BarGauge { width: 300; height: 72; from: 0; to: 100; warnFrom: 60; dangerFrom: 80 } }
    Component { id: ringC;     RingGauge { width: 240; height: 220; from: 0; to: 100; warnFrom: 60; dangerFrom: 80 } }
    Component { id: analogC;   AnalogGauge { width: 260; height: 260; from: 0; to: 100; warnFrom: 60; dangerFrom: 80 } }
    Component { id: shiftC;    ShiftLightBar { width: 600; height: 30; from: 0; to: 100 } }
    Component { id: lineC;     Text { visible: false; text: "Ag" } }

    function init() {
        failOnWarning(/^qrc:\/qt\/qml\/App\//)
        usePalette("dark")
    }
    function cleanup() { usePalette("dark") }

    function find(item, name) {
        const found = findChild(item, name)
        verify(found, name + " is there")
        return found
    }
    function all(item, name) {
        const out = []
        const walk = (i) => {
            for (let k = 0; k < i.children.length; ++k) {
                if (i.children[k].objectName === name)
                    out.push(i.children[k])
                walk(i.children[k])
            }
        }
        walk(item)
        return out
    }
    function same(actual, expected, what) {
        verify(Qt.colorEqual(actual, expected), what + ": " + actual + ", expected " + expected)
    }
    function make(comp, props) {
        const g = createTemporaryObject(comp, testCase.parent, props || {})
        verify(g, "loads")
        return g
    }

    function test_aNoteStaysInItsCard_data() {
        return [{ tag: "digits", c: readoutC, narrow: 125, titled: true },
                { tag: "bar", c: barC, narrow: 190, titled: true },
                { tag: "number", c: digitalC, narrow: 70, titled: false },
                { tag: "number, short", c: digitalC, narrow: 70, titled: false, height: 60 }]
    }
    function test_aNoteStaysInItsCard(data) {
        const words = { label: "Battery Voltage", note: "waiting for data" }
        if (data.height !== undefined)
            words.height = data.height
        const wide = find(make(data.c, Object.assign({ width: 400 }, words)), "gaugeNote")
        verify(wide.visible, "shown when there's room")
        verify(!wide.truncated, "whole when there's room")

        const g = make(data.c, Object.assign({ width: data.narrow }, words))
        const n = find(g, "gaugeNote")
        const left = n.mapToItem(g, 0, 0).x
        verify(n.visible, "there's room for part of it: " + n.width)
        if (data.titled) {
            verify(g.noteAlone, "it doesn't fit beside the title")
            verify(n.text.indexOf(words.label) === 0, "led by the title: " + n.text)
        } else {
            verify(n.truncated, "cut to fit")
        }
        verify(left + n.width <= g.width + 0.5, "ends at " + (left + n.width) + " in " + g.width)
        verify(n.contentWidth <= n.width + 0.5, n.contentWidth + " drawn in " + n.width)
        if (data.titled)
            verify(find(make(data.c, Object.assign({ width: 60 }, words)), "gaugeNote").visible,
                   "the note takes the title's line")
        if (data.height !== undefined) {
            const value = find(g, "readout")
            verify(g.brief, "a short tile")
            verify(left >= value.mapToItem(g, 0, 0).x + value.width, "beside the value")
        }
    }

    function test_aTwoLineNoteLeavesTheDigitsBelowIt_data() {
        return [{ tag: "360 wide", w: 110 }, { tag: "412 wide", w: 128 }, { tag: "one column", w: 150 }]
    }
    function test_aTwoLineNoteLeavesTheDigitsBelowIt(data) {
        const words = { label: "Transmission fluid temp", note: "not in obd2" }
        for (const c of [readoutC, segmentsC]) {
            const g = make(c, Object.assign({ width: data.w, height: 130 }, words))
            const n = find(g, "gaugeNote")
            verify(g.noteAlone, "the note takes the title's line")
            compare(n.lineCount, 2, "two lines")
            const noteBottom = n.mapToItem(g, 0, n.height).y
            const below = c === readoutC ? find(g, "digits") : find(g, "cellField")
            verify(below.mapToItem(g, 0, 0).y >= noteBottom - 0.5,
                   "starts at " + below.mapToItem(g, 0, 0).y + ", the note ends at " + noteBottom)
        }
    }

    function test_aRingsTitleAndNoteStayInTheirCell_data() {
        return [{ tag: "360 wide", w: 56 }, { tag: "412 wide", w: 65 }]
    }
    function test_aRingsTitleAndNoteStayInTheirCell(data) {
        const g = make(ringC, { width: data.w, height: 110, label: "Engine Oil Temperature Sensor B",
                                note: "not sent by this ECU" })
        for (const item of [find(g, "gaugeTitle"), find(g, "gaugeNote")]) {
            const at = item.mapToItem(g, 0, 0).x
            verify(at >= -0.5 && at + item.width <= g.width + 0.5,
                   item.objectName + " " + at + " + " + item.width + " in " + g.width)
        }
    }

    function test_aRingsWordsKeepToTheOpeningAndGrowDown_data() {
        return [{ tag: "56x110", w: 56, h: 110 }, { tag: "65x110", w: 65, h: 110 },
                { tag: "240x220", w: 240, h: 220 },
                { tag: "56x110, wide numbers", w: 56, h: 110, to: 8000, drops: true,
                  label: "RPM", note: "no data" },
                { tag: "56x110, wide numbers, long words", w: 56, h: 110, to: 8000, drops: true },
                { tag: "56 wide, wide numbers, long words, a title line and no note line", w: 56, h: 100,
                  to: 8000, drops: true, tight: true }]
    }
    function lineHeight(item) {
        const t = createTemporaryObject(lineC, testCase)
        verify(t, "a line loads")
        t.font.family = item.font.family
        t.font.pixelSize = item.font.pixelSize
        return t.implicitHeight
    }
    function test_aRingsWordsKeepToTheOpeningAndGrowDown(data) {
        const words = { label: data.label ?? "Transmission fluid temperature", note: data.note ?? "not sent by this ECU" }
        const props = { width: data.w, height: data.h }
        if (data.to !== undefined)
            props.to = data.to
        const g = make(ringC, Object.assign({}, props, words))
        const title = find(g, "gaugeTitle")
        const note = find(g, "gaugeNote")
        const titleLine = lineHeight(title)
        const noteLine = lineHeight(note)
        function roomUnderTitle() { return g.height - g.titleTop - titleLine + 0.01 }
        function noteFits() { return roomUnderTitle() >= noteLine }
        if (data.tight) {
            let h = 50
            for (g.height = h; roomUnderTitle() < 0 && h < 300; g.height = ++h) {
            }
            verify(roomUnderTitle() >= 0 && roomUnderTitle() < noteLine,
                   "at " + g.height + ": " + roomUnderTitle() + " under a title line of " + titleLine
                   + ", a note line is " + noteLine)
            props.height = g.height
        }
        const plain = make(ringC, props)
        const value = find(g, "readout")
        const valueAt = value.mapToItem(g, 0, 0).y
        compare(valueAt, find(plain, "readout").mapToItem(plain, 0, 0).y, "the words don't move the value")
        tryVerify(() => title.visible && note.visible === noteFits(), 1000,
                  "title " + title.visible + ", note " + note.visible + ", room " + roomUnderTitle()
                  + " for a note line of " + noteLine)
        verify(title.visible, "the title is shown")
        verify(note.visible === noteFits(), "the note is shown exactly when a line fits: " + roomUnderTitle())
        if (data.tight)
            verify(!note.visible, "a title line fits and a note line doesn't")
        const hides = note.visible ? "" : "gaugeNote"
        const opening = 2 * (g.rr - g.ringWidth / 2)
        for (const item of [title, note]) {
            const at = item.mapToItem(g, 0, 0).x
            verify(at >= g.cx - opening / 2 - 0.5 && at + item.width <= g.cx + opening / 2 + 0.5,
                   item.objectName + " " + at + " + " + item.width + " in the opening " + opening)
        }
        const numbers = [find(g, "scaleFrom"), find(g, "scaleTo")]
        function crossed() {
            for (const n of numbers) {
                const r = n.mapToItem(g, 0, 0)
                for (const item of [title, note]) {
                    if (item.objectName === hides)
                        continue
                    const p = item.mapToItem(g, 0, 0)
                    const apart = p.y + item.height <= r.y + 0.5 || p.y >= r.y + n.height - 0.5
                        || p.x + item.contentWidth <= r.x + 0.5 || p.x >= r.x + n.width - 0.5
                    if (!apart)
                        return item.objectName + " crosses " + n.text + " at " + p.y + ", dropped " + g.wordsDrop
                }
            }
            return ""
        }
        if (data.drops) {
            verify(g.numbersRoom < g.titlePx * 2, "no room between the numbers: " + g.numbersRoom)
            verify(g.wordsDrop > 0, "the title is to drop: " + g.wordsDrop)
            tryVerify(() => title.mapToItem(g, 0, 0).y >= g.numbersBottom - 0.5, 1000)
            verify(title.mapToItem(g, 0, 0).y >= g.numbersBottom - 0.5,
                   "under the numbers at " + g.numbersBottom + ": " + title.mapToItem(g, 0, 0).y)
        }
        tryVerify(() => crossed() === "", 1000)
        compare(crossed(), "", "after the column's polish")
        verify(title.mapToItem(g, 0, 0).y >= valueAt + value.height - 0.5, "the title is under the value")
        const noteTop = note.mapToItem(g, 0, 0).y
        verify(hides === "gaugeNote" || noteTop >= title.mapToItem(g, 0, 0).y + title.height - 0.5,
               "the note is under the title")
        for (const item of g.height <= 110 ? [value, title, note].filter(i => i.objectName !== hides) : [])
            verify(item.mapToItem(g, 0, item.height).y <= g.height + 0.5,
                   item.objectName + " ends at " + item.mapToItem(g, 0, item.height).y + " in " + g.height)
    }

    function test_aRingsLongWordIsBrokenNotPaintedPastTheCell() {
        const g = make(ringC, { width: 56, height: 110, label: "Temperaturesensorreading",
                                note: "Unavailableeverywhere" })
        for (const item of [find(g, "gaugeTitle"), find(g, "gaugeNote")])
            verify(item.contentWidth <= g.width + 0.5,
                   item.objectName + " paints " + item.contentWidth + " in " + g.width)
    }

    function test_aRingWithNoRoomBetweenItsNumbersPutsItsTitleUnderThem() {
        const g = make(ringC, { width: 48, height: 140, to: 8000, label: "RPM" })
        const title = find(g, "gaugeTitle")
        const left = find(g, "scaleFrom"), right = find(g, "scaleTo")
        verify(g.numbersRoom < g.titlePx * 2, "no room between " + left.text + " and " + right.text)
        const under = Math.max(left.y + left.height, right.y + right.height)
        tryVerify(() => title.mapToItem(g, 0, 0).y >= under - 0.5, 1000,
                  "under the numbers at " + under + ": " + title.mapToItem(g, 0, 0).y + ", dropped " + g.wordsDrop)
        const top = title.mapToItem(g, 0, 0).y
        verify(!title.truncated, "whole in " + title.width)
        verify(top + title.height <= g.height + 0.5, "in the cell: " + (top + title.height))
    }

    function test_aRingsTitleCutToItsLinesSettles() {
        const g = make(ringC, { width: 146, height: 104, label: "Fuel rail pressure, gauge side" })
        const title = find(g, "gaugeTitle")
        verify(title.truncated, "cut in " + title.width)
        compare(title.width, g.widthAt(g.titleTop, g.titlePx), "the room, not what is left after the cut")
    }

    function test_aStaleValueSaysSo_data() {
        return [{ tag: "digits", c: readoutC, narrow: 125 },
                { tag: "number", c: digitalC, narrow: 120 },
                { tag: "number, short", c: digitalC, narrow: 120, height: 60 },
                { tag: "dial", c: analogC, narrow: 120 }]
    }
    function test_aStaleValueSaysSo(data) {
        const wide = 400
        for (const width of [wide, data.narrow]) {
            const props = { label: "Coolant", unit: "mph", hasValue: true, value: 50, width: width }
            if (data.height !== undefined)
                props.height = data.height
            const g = make(data.c, props)
            const n = find(g, "gaugeNote")
            verify(!n.visible || n.text === "", "fresh, no word: " + n.text)
            g.stale = true
            compare(n.text, "no new data")
            verify(g.Accessible.name.endsWith(", no new data"), g.Accessible.name)
            if (width === wide) {
                verify(n.visible, "shown when there's room")
                verify(!n.truncated, "whole when there's room")
            }
            if (n.visible) {
                const at = n.mapToItem(g, 0, 0)
                verify(at.x >= -0.5 && at.x + Math.min(n.width, n.contentWidth) <= g.width + 0.5,
                       "inside the card across: " + at.x + " + " + n.width + " in " + g.width)
                verify(at.y >= -0.5 && at.y + n.height <= g.height + 0.5,
                       "inside the card down: " + at.y + " + " + n.height + " in " + g.height)
            }
            if (data.c === digitalC && !g.brief) {
                const holds = find(g, "footer")
                verify(n.mapToItem(g, 0, 0).x >= holds.mapToItem(g, holds.width, 0).x,
                       "after the holds, off the trace")
            }
            g.stale = false
            verify(!n.visible || n.text === "", "fresh again, no word")
        }
    }

    function test_staleShiftLightsDimAndSaySoWhereThereIsRoom() {
        const wide = make(shiftC, { hasValue: true, value: 50 })
        wide.stale = true
        const note = find(wide, "gaugeNote")
        verify(note.visible, "room at the end of a wide strip")
        compare(note.text, "no new data")
        compare(find(wide, "lights").opacity, 0.45)
        verify(note.mapToItem(wide, 0, 0).x >= find(wide, "lights").mapToItem(wide, find(wide, "lights").width, 0).x,
               "past the last light")
        const narrow = make(shiftC, { width: 300, height: 40, hasValue: true, value: 50 })
        narrow.stale = true
        verify(!find(narrow, "gaugeNote").visible, "no room on a narrow strip")
        compare(find(narrow, "lights").opacity, 0.45, "it still dims")
        narrow.stale = false
        compare(find(narrow, "lights").opacity, 1)
        const cell = make(shiftC, { width: 148, height: 60, hasValue: true, value: 50, ledSpacing: 10 })
        const lights = find(cell, "lights")
        verify(lights.width <= cell.width + 0.5, "the strip is " + lights.width + " in " + cell.width)
        verify(lights.mapToItem(cell, 0, 0).x >= -0.5, "and starts inside")
    }

    function test_segmentsCountTheirCells_data() {
        return [{ tag: "default", cells: undefined, count: 24 },
                { tag: "64", cells: 64, count: 64 },
                { tag: "1 reads as 2", cells: 1, count: 2 },
                { tag: "200 reads as 64", cells: 200, count: 64 }]
    }
    function test_segmentsCountTheirCells(data) {
        const g = make(segmentsC, data.cells === undefined ? { width: 600 } : { cells: data.cells, width: 600 })
        compare(all(g, "cell").length, data.count)
    }

    function test_aNarrowCardDrawsTheCellsThatFit() {
        const g = make(segmentsC, { cells: 64, width: 120, height: 64 })
        waitForRendering(g)
        const cells = all(g, "cell")
        compare(cells.length, g.drawn)
        verify(g.drawn < 64 && g.drawn >= 2, "fewer than asked: " + g.drawn)
        for (const c of cells)
            verify(c.width >= 2, "a cell is " + c.width + " wide")
        const last = cells[cells.length - 1]
        verify(last.x + last.width <= g.width + 0.5, "the row ends inside the card")
        compare(make(segmentsC, { cells: 24, width: 300 }).drawn, 24, "room enough: all of them")
    }

    function test_segmentsRiseWithTheirCurve() {
        const g = make(segmentsC, { cells: 10, rise: 1.6 })
        waitForRendering(g)
        const cells = all(g, "cell")
        for (let i = 1; i < cells.length; ++i)
            verify(cells[i].height > cells[i - 1].height, "cell " + i + " is taller")
        verify(cells[0].height < cells[9].height * 0.3, "the first is low")
    }

    function test_segmentsLightUpToTheValue() {
        const g = make(segmentsC, { cells: 8 })
        g.hasValue = true
        g.value = 4500   // 0.5625 of 0 to 8000: four cells and half of the fifth
        tryVerify(() => Math.abs(g.fraction - 0.5625) < 0.001, 2000, "the value settles")
        const fills = all(g, "cell").map(c => c.fill)
        compare(fills.slice(0, 4).join(","), "1,1,1,1")
        fuzzyCompare(fills[4], 0.5, 0.01, "the leading cell fades in")
        compare(fills.slice(5).join(","), "0,0,0")
        g.value = 9000
        tryVerify(() => all(g, "cell").every(c => c.fill === 1), 2000, "past the top")
        g.value = -50
        tryVerify(() => all(g, "cell").every(c => c.fill === 0), 2000, "below the bottom")
    }

    function test_segmentsOutlineTheirDangerCells() {
        const g = make(segmentsC, { cells: 16, dangerFrom: 6700 })
        const cells = all(g, "cell")
        const dangerous = cells.map((c, i) => c.inDangerZone ? i : -1).filter(i => i >= 0)
        compare(dangerous.join(","), "13,14,15")
        for (let i = 0; i < cells.length; ++i) {
            compare(cells[i].border.width, i >= 13 ? 2 : 0)
            same(cells[i].lit, i >= 13 ? Theme.gaugeDanger : (i * 500 + 250 >= 5500 ? Theme.gaugeWarn : Theme.gaugeValue),
                 "cell " + i)
        }
    }

    function shownText(g) { return g.shown.map(e => e.ch + (e.dp ? "." : "")).join("") }

    function test_digitsShowTheValueRightAligned_data() {
        return [{ tag: "an integer", v: 5, d: 0, n: 4, text: "   5" },
                { tag: "a decimal", v: 123.4, d: 1, n: 4, text: "123.4" },
                { tag: "a negative", v: -5, d: 0, n: 4, text: "  -5" },
                { tag: "too long: dashes", v: 99999, d: 0, n: 4, text: "----" },
                { tag: "-0.4 at no decimals", v: -0.4, d: 0, n: 3, text: "  0" },
                { tag: "NaN", v: NaN, d: 0, n: 4, text: "    " }]
    }
    function test_digitsShowTheValueRightAligned(data) {
        const g = make(readoutC, { digits: data.n, decimals: data.d })
        g.hasValue = true
        g.value = data.v
        compare(shownText(g), data.text)
        compare(all(g, "digit").length, data.n)
    }

    function test_digitsAreBlankWithoutAValueAndClampTheirCount() {
        const g = make(readoutC, { digits: 3 })
        compare(shownText(g), "   ")
        g.hasValue = true
        g.value = 42
        compare(shownText(g), " 42")
        g.hasValue = false
        compare(shownText(g), "   ")
        compare(make(readoutC, { digits: 0 }).count, 1)
        compare(make(readoutC, { digits: 12 }).count, 8)
    }

    function test_everyCharacterLightsItsSegments_data() {
        return [{ ch: "1", segs: "bc" }, { ch: "2", segs: "abdeg" },
                { ch: "4", segs: "bcfg" },
                { ch: "7", segs: "abc" }, { ch: "8", segs: "abcdefg" },
                ].map(r => ({ tag: r.ch, v: Number(r.ch), n: 1, segs: r.segs }))
            .concat([{ tag: "a minus", v: -3, n: 2, segs: "g" }])
    }
    function test_everyCharacterLightsItsSegments(data) {
        const g = make(readoutC, { digits: data.n })
        g.hasValue = true
        g.value = data.v
        const lit = all(g, "digit")[0].children.filter(c => c.name !== undefined && c.opacity === 1.0)
                                      .map(c => c.name).sort().join("")
        compare(lit, data.segs)
    }

    function test_theDigitsTakeTheZonesColors_data() {
        return ["dark"].map(n => ({ tag: n, name: n }))
    }
    function test_theDigitsTakeTheZonesColors(data) {
        usePalette(data.name)
        const g = make(readoutC, { digits: 3 })
        g.hasValue = true
        g.value = 30
        same(g.digitColor, Theme.gaugeValue, "normal")
        g.value = 70
        same(g.digitColor, Theme.gaugeWarn, "warm")
        g.value = 90
        same(g.digitColor, Theme.gaugeDanger, "danger")
        g.hasValue = false
        same(g.digitColor, Theme.textDim, "no value")
        const accent = make(readoutC, { digits: 3, accent: "#00ff00" })
        accent.hasValue = true
        accent.value = 30
        same(accent.digitColor, "#00ff00", "the accent")
        accent.value = 70
        same(accent.digitColor, Theme.gaugeWarn, "the zones still win")
    }

    Component {
        id: sourceC
        QtObject {
            property var samples: []
            property int calls: 0
            property int askedId: -1
            property int askedWindowMs: 0
            property int askedColumns: 0
            function trace(id, windowMs, columns) {
                ++calls
                askedId = id
                askedWindowMs = windowMs
                askedColumns = columns
                return samples
            }
        }
    }
    function source(samples) {
        const s = createTemporaryObject(sourceC, testCase)
        s.samples = samples
        return s
    }
    function every100(n, v) {
        const out = []
        for (let i = 0; i < n; ++i)
            out.push(i * 100, v(i))
        return out
    }

    function test_theTraceReadsTheModelsHistory() {
        const s = source(every100(50, i => i))
        const g = make(sparkC, { windowS: 10, traceSource: s })
        wait(250)
        compare(s.calls, 0, "no def, no read")
        g.signalId = 7
        tryVerify(() => g.samples.length === 100, 2000, "read at once")
        compare(s.askedId, 7)
        compare(s.askedWindowMs, 10000)
        compare(s.askedColumns, Math.floor(find(g, "trace").width / 3))
        const before = s.calls
        tryVerify(() => s.calls > before + 2, 2000, "and every 100 ms")
        g.signalId = 8
        compare(g.samples.length, 0, "another def's trace starts empty")
        tryVerify(() => g.samples.length === 100, 2000, "and reads its own")
    }

    function test_theScaleIsTheWindowsLowAndHigh() {
        const g = make(sparkC, { windowS: 10, decimals: 0 })
        g.hasValue = true
        g.samples = [0, 20, 100, 35, 200, 50, 300, 30]
        compare(g.extent.lo, 20)
        compare(g.extent.hi, 50)
        compare(find(g, "scaleHigh").text, "50")
        compare(find(g, "scaleLow").text, "20")
        const flat = make(sparkC, { windowS: 10, decimals: 1 })
        flat.samples = [0, 40, 100, 40]
        fuzzyCompare(flat.extent.hi - flat.extent.lo, 4, 0.001, "padded to 4 % of 0 to 100")
        const odd = make(sparkC, { windowS: 10 })
        odd.samples = [0, NaN, 100, Infinity, 200, 30]
        compare(odd.extent.lo, 28, "a value that isn't a number is no extreme")
        verify(isFinite(odd.extent.lo) && isFinite(odd.extent.hi), "the scale stays finite")
    }

    function test_theTraceIsTime() {
        const g = make(sparkC, { windowS: 10 })
        g.samples = every100(101, i => i === 40 ? 90 : 20)
        let pieces = g.tracePoints(300, 80)
        compare(pieces.length, 1)
        let pts = pieces[0]
        compare(pts.length, 101)
        fuzzyCompare(pts[100].x, 300, 0.01, "the newest at the right edge")
        fuzzyCompare(pts[0].x, 0, 0.01, "the window's start at the left")
        fuzzyCompare(pts[40].x, 300 - 6000 / 10000 * 300, 0.01, "the spike at its time")
        fuzzyCompare(pts[40].y, 2, 0.01, "at the top")
        g.samples = every100(102, i => i === 40 ? 90 : 20).slice(2)
        pts = g.tracePoints(300, 80)[0]
        fuzzyCompare(pts[39].x, 300 - 6100 / 10000 * 300, 0.01, "one sample later")
        fuzzyCompare(pts[39].y, 2, 0.01, "still at the top")
        for (const pt of pts)
            verify(pt.y >= 0 && pt.y <= 80 && isFinite(pt.y), "a point inside the box")
        g.samples = every100(51, i => 20)
        fuzzyCompare(g.tracePoints(300, 80)[0][0].x, 150, 0.01, "the oldest at its time")
        const flat = make(sparkC, { windowS: 10, from: 50, to: 50 })
        flat.samples = [0, 50, 100, 50]
        for (const pt of flat.tracePoints(300, 80)[0])
            compare(pt.y, 40, "a flat range draws a midline")
    }

    function test_onlyABreakEndsAPiece() {
        const g = make(sparkC, { windowS: 120 })
        g.samples = [0, 10, 3000, 20, 9000, 30, 9500, NaN, 12000, 90, 12500, NaN,
                     15000, 50, 18000, 60]
        const pieces = g.tracePoints(300, 80)
        compare(pieces.length, 3, "slices 3 and 6 s apart are no break")
        compare(pieces[0].length, 3)
        compare(pieces[1].length, 2, "the lone point drawn as a dot")
        fuzzyCompare(Math.abs(pieces[1][1].x - pieces[1][0].x), 1, 0.01, "1 px long")
        compare(pieces[1][1].y, pieces[1][0].y)
        fuzzyCompare(pieces[1][0].y, 2, 0.01, "at its value: the top")
        compare(pieces[2].length, 2)
        g.samples = [0, 10, 100, NaN, 200, 20]
        const dot = g.tracePoints(300, 80)[1]
        verify(dot[0].x <= 300 && dot[1].x <= 300, "a dot at the right edge stays in the box")
        compare(make(sparkC, {}).tracePoints(300, 80).length, 0, "no samples, no trace")
    }

    function test_theTraceOutlivesItsPage() {
        const s = source(every100(30, i => i))
        const g = make(sparkC, { windowS: 10, traceSource: s, signalId: 3 })
        g.hasValue = true
        tryVerify(() => g.samples.length === 60, 2000)
        g.resetPeaks()
        compare(g.samples.length, 60, "Reset peaks keeps it")
        g.shown = false
        const calls = s.calls
        wait(350)
        compare(s.calls, calls, "no read while the page isn't shown")
        compare(g.samples.length, 60, "a page left keeps it")
        s.samples = every100(40, i => i)
        g.shown = true
        wait(1)
        compare(g.samples.length, 80, "read again at once as it shows, not 100 ms later")
        g.visible = false
        const hidden = s.calls
        wait(350)
        compare(s.calls, hidden, "none while hidden")
        compare(g.samples.length, 80, "and kept")
    }

    function test_theReadoutDoesNotMoveOnTheNewKinds_data() {
        return [{ tag: "segments", c: segmentsC, v: 6000, from: 7000, at: 6000 },
                { tag: "sparkline", c: sparkC, v: 80, from: 85, at: 80 }]
    }
    function test_theReadoutDoesNotMoveOnTheNewKinds(data) {
        const g = make(data.c, {})
        g.hasValue = true
        g.value = data.v
        g.unit = "rpm"
        g.dangerFrom = data.from
        waitForRendering(g)
        const readout = find(g, "readout")
        const unit = find(g, "unit")
        const where = () => ({ x: readout.mapToItem(g, 0, 0).x, u: unit.mapToItem(g, 0, 0).x })
        const before = where()
        g.dangerFrom = data.at
        verify(find(g, "dangerMark").opacity === 1, "the mark is up")
        waitForRendering(g)
        const after = where()
        fuzzyCompare(after.x, before.x, 0.5, "the readout's x")
        fuzzyCompare(after.u, before.u, 0.5, "the unit's x")
    }

    function test_aShortDigitalTileShowsItsLabelAndValueAlone() {
        const g = make(digitalC, { width: 91, height: 60 })
        g.hasValue = true
        g.value = 50
        g.label = "Coolant"
        g.unit = "C"
        waitForRendering(g)
        verify(g.brief, "brief at 60")
        const value = find(g, "readout")
        const top = value.mapToItem(g, 0, 0).y
        verify(top >= 14, "below the label: " + top)
        verify(top + value.height <= g.height + 1, "inside the tile: " + (top + value.height))
        verify(!find(g, "trace").visible, "no trace")
        verify(!find(g, "footer").visible, "no footer")

        const tall = make(digitalC, { width: 180, height: 122 })
        waitForRendering(tall)
        verify(!tall.brief, "a tile with the room keeps its trace")
        verify(find(tall, "trace").visible, "the trace")
        verify(find(tall, "footer").visible, "the footer")
        const edge = make(digitalC, { width: 180, height: 84 })
        verify(!edge.brief, "84 is enough")
        edge.height = 83
        verify(edge.brief, "83 isn't")
    }

    function test_everyNewKindLoadsAtTwoSizesInEachTheme_data() {
        const rows = []
        for (const n of ["dark"])
            for (const k of [{ t: "segments", c: segmentsC }, { t: "seven-segment", c: readoutC },
                             { t: "sparkline", c: sparkC }])
                for (const s of [{ w: 300, h: 110 }, { w: 120, h: 64 }])
                    rows.push({ tag: k.t + " " + s.w + "x" + s.h + " " + n, c: k.c, w: s.w, h: s.h, theme: n })
        return rows
    }
    function test_everyNewKindLoadsAtTwoSizesInEachTheme(data) {
        usePalette(data.theme)
        const g = make(data.c, { width: data.w, height: data.h })
        g.hasValue = true
        g.value = g.dangerFrom + 1   // in the danger zone: the mark's slot is in use
        g.label = "Engine speed"
        g.unit = "rpm"
        waitForRendering(g)
        same(g.accent, Theme.gaugeValue, "the lit color")
        verify(g.width === data.w && g.height === data.h)
        const past = []
        const walk = (item) => {
            for (let i = 0; i < item.children.length; ++i) {
                const c = item.children[i]
                if (c.visible && c.width > 0 && c.height > 0) {
                    const r = c.mapToItem(g, c.width, c.height)
                    if (r.x > g.width + 1)
                        past.push((c.objectName || c.toString()) + " ends at " + r.x.toFixed(0))
                    if (r.y > g.height + 1)
                        past.push((c.objectName || c.toString()) + " ends below, at " + r.y.toFixed(0))
                }
                walk(c)
            }
        }
        walk(g)
        compare(past.join("; "), "", "nothing past the edges at " + data.w + " x " + data.h)
    }

    function test_thePeakShowsOnTheBarAndTheRing_data() {
        return [{ tag: "bar", c: barC }, { tag: "ring", c: ringC }]
    }
    function test_thePeakShowsOnTheBarAndTheRing(data) {
        const g = make(data.c, {})
        g.hasValue = true
        g.value = 70
        g.windowHigh = 70
        const mark = find(g, "peakMark")
        verify(!mark.visible, "no peak asked for")
        g.showPeak = true
        tryVerify(() => !isNaN(g.peakValue), 2000, "a peak is held")
        waitForRendering(g)
        verify(mark.visible, "the mark shows")
        same(mark.color, Theme.gaugeTick, "no zone's color")
        if (data.tag === "bar") {
            const bar = find(g, "bar")
            fuzzyCompare(mark.x + mark.width / 2, bar.x + 0.7 * bar.width, 1, "at 70 % along the bar")
        } else {
            fuzzyCompare(mark.x + mark.width / 2, g.px(g.angleOf(70), g.zoneRadius), 1, "at the peak's angle, x")
            fuzzyCompare(mark.y + mark.height / 2, g.py(g.angleOf(70), g.zoneRadius), 1, "at the peak's angle, y")
        }
        g.resetPeaks()
        verify(!mark.visible, "Reset peaks clears it")
    }

    function test_aPickedColorTintsEachTitleWithNoValue_data() {
        return [ { tag: "digital", comp: digitalC, name: "gaugeTitle" },
                 { tag: "bar", comp: barC, name: "gaugeTitle" },
                 { tag: "spark", comp: sparkC, name: "gaugeTitle" },
                 { tag: "analog", comp: analogC, name: "gaugeCaption" } ]
    }
    function test_aPickedColorTintsEachTitleWithNoValue(data) {
        for (const look of ["dark", "daylight"]) {
            usePalette(look)
            const pick = Theme.gaugeColor("stone")
            const g = make(data.comp, { label: "Boost", caption: "Boost", picked: pick })
            const title = find(g, data.name)
            same(title.color, pick, data.tag + " in " + look)
            verify(Theme.gaugeContrast(String(pick), look) >= 4.5, "the pick reads as text in " + look)
            g.hasValue = true
            same(title.color, Theme.textDim, data.tag + " with a value")
            g.hasValue = false
            g.picked = ""
            same(title.color, Theme.textDim, data.tag + " with no pick")
        }
    }

    function test_anAlertColorsTheValueAndMarksDanger_data() {
        const kinds = [{ k: "dial", c: analogC }, { k: "ring", c: ringC },
                       { k: "number", c: digitalC }, { k: "bar", c: barC },
                       { k: "cells", c: segmentsC, value: 1000 }, { k: "sparkline", c: sparkC },
                       { k: "digits", c: readoutC, digits: true }]
        const rows = []
        for (const p of ["dark"])
            for (const k of kinds)
                for (const zones of [true, false])
                    rows.push(Object.assign({ tag: k.k + ", " + p + (zones ? "" : ", no zones"),
                                              palette: p, zones: zones }, k))
        return rows
    }
    function test_anAlertColorsTheValueAndMarksDanger(data) {
        usePalette(data.palette)
        const props = { label: "Coolant", value: data.value ?? 10, hasValue: true }
        if (!data.zones)
            Object.assign(props, { warnFrom: NaN, dangerFrom: NaN })
        const g = make(data.c, props)
        const drawn = () => data.digits ? g.digitColor : find(g, "readout").color
        const mark = find(g, "dangerMark")
        const normal = drawn()
        compare(mark.opacity, 0, "no alert, no mark")
        compare(mark.visible, data.zones, "a danger zone keeps the mark's slot")

        g.alertLevel = 1
        same(drawn(), Theme.alertWarnFill, "a warning's role")
        compare(mark.opacity, 0, "a warning has no mark")
        compare(mark.visible, data.zones, "a warning opens no slot")
        verify(g.Accessible.name.indexOf(", warning alert") > 0, g.Accessible.name)

        g.alertLevel = 2
        same(drawn(), Theme.alertDangerFill, "a danger's role")
        verify(mark.visible, "a danger shows the mark, with or without a zone")
        compare(mark.opacity, 1, "a danger has the mark")
        verify(g.Accessible.name.indexOf(", danger alert") > 0, g.Accessible.name)
        same(g.zoneColor(g.value, "#123456"), "#123456", "the zones stay the value's")

        g.hasValue = false
        same(drawn(), Theme.textDim, "no value: no alert's color")
        compare(mark.opacity, 0, "and no mark")
        g.hasValue = true
        g.alertLevel = 0
        same(drawn(), normal, "back to its own color")
    }

    function test_theDigitsKeepTheirSizeAsTheValueComes() {
        const g = make(readoutC, { digits: 3, unit: "mph", dangerFrom: 85 })
        waitForRendering(g)
        const row = find(g, "digits")
        const before = { h: row.height, x: row.x, u: find(g, "unitBox").x }
        g.hasValue = true
        g.value = 50
        waitForRendering(g)
        compare(row.height, before.h, "the first value")
        g.value = 90
        verify(find(g, "dangerMark").opacity === 1, "the mark is up")
        waitForRendering(g)
        compare(row.height, before.h, "the danger mark")
        fuzzyCompare(find(g, "unitBox").x, before.u, 0.5, "the unit's box")
        g.hasValue = false
        waitForRendering(g)
        compare(row.height, before.h, "no value again")
    }
}
