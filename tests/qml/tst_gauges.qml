
import QtQuick
import QtQuick.Shapes
import QtTest
import App

TestCase {
    id: testCase
    name: "Gauges"

    function usePalette(name) {
        const night = Theme.nightPalettes.indexOf(name) >= 0
        Theme.night = night ? "on" : "off"
        if (night)
            Theme.nightStyle = name === "nightRed" ? "red" : "amber"
        else
            Theme.look = name
    }
    when: windowShown

    Component { id: analogC; AnalogGauge { width: 300; height: 300; from: 0; to: 100; warnFrom: 60; dangerFrom: 80 } }
    Component { id: barC;    BarGauge    { width: 300; height: 72;  from: 0; to: 100; warnFrom: 60; dangerFrom: 80 } }
    Component { id: digitalC; DigitalGauge { width: 300; height: 120; from: 0; to: 100; warnFrom: 60; dangerFrom: 80 } }
    Component { id: ringC;   RingGauge   { width: 240; height: 220; from: 0; to: 100; warnFrom: 60; dangerFrom: 80 } }
    Component { id: shiftC;  ShiftLightBar { width: 400; height: 40; from: 0; to: 100 } }
    Component { id: sparkC; SparkGauge { width: 300; height: 120; from: 0; to: 100; value: 50; hasValue: true } }

    readonly property var kinds: [
        { tag: "analog", c: analogC }, { tag: "bar", c: barC },
        { tag: "digital", c: digitalC }, { tag: "ring", c: ringC }]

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

    function same(actual, expected, what) {
        verify(Qt.colorEqual(actual, expected), what + ": " + actual + ", expected " + expected)
    }

    function gaugeOf(kind, value) {
        const g = createTemporaryObject(kind.c, testCase.parent)
        verify(g, kind.tag + " loads")
        g.hasValue = true
        g.value = value
        return g
    }

    function test_everyKindTakesItsColorsFromTheme_data() {
        const rows = []
        for (const k of kinds)
            for (const name of ["dark"])
                rows.push({ tag: k.tag + ", " + name, kind: k, theme: name })
        return rows
    }
    function test_everyKindTakesItsColorsFromTheme(data) {
        usePalette(data.theme)
        const g = gaugeOf(data.kind, 30)
        same(g.accent, Theme.gaugeValue, "the lit color")
        same(find(g, "readout").color, Theme.gaugeReadout, "a value in the normal zone")
        g.value = 70
        same(find(g, "readout").color, Theme.gaugeWarn, "past the warning")
        g.value = 90
        same(find(g, "readout").color, Theme.gaugeDanger, "past the danger")
        const other = Theme.paletteNames[(Theme.paletteNames.indexOf(data.theme) + 1) % Theme.paletteNames.length]
        usePalette(other)
        same(g.accent, Theme.gaugeValue, "after the switch to " + other)
        same(find(g, "readout").color, Theme.gaugeDanger, "the danger readout after the switch")
        g.value = 30
        same(find(g, "readout").color, Theme.gaugeReadout, "the normal readout after the switch")
    }

    function lowGaugeOf(kind, value, extra) {
        const g = gaugeOf(kind, value)
        for (const name in extra)
            g[name] = extra[name]
        return g
    }
    function test_everyKindColorsBelowItsLowLevels_data() {
        return kinds.filter(k => k.tag === "analog" || k.tag === "ring").map(k => ({ tag: k.tag, kind: k }))
    }
    function test_everyKindColorsBelowItsLowLevels(data) {
        const g = lowGaugeOf(data.kind, 50, { warnFrom: NaN, dangerFrom: NaN, warnBelow: 40, dangerBelow: 20 })
        const readout = find(g, "readout")
        same(readout.color, Theme.gaugeReadout, "between the levels")
        g.value = 40
        same(readout.color, Theme.gaugeReadout, "at warnBelow is not below it")
        g.value = 39
        same(readout.color, Theme.gaugeWarn, "below warnBelow")
        g.value = 20
        same(readout.color, Theme.gaugeWarn, "at dangerBelow is not below it")
        g.value = 19
        same(readout.color, Theme.gaugeDanger, "below dangerBelow")
        verify(g.inDanger, "the danger state follows")
        g.value = 50
        verify(!g.inDanger, "and clears")
    }
    function test_theLowZonesOrderDangerWarningCold() {
        const g = lowGaugeOf(kinds[0], 5, { warnFrom: NaN, dangerFrom: NaN, coldBelow: 30,
                                            warnBelow: 25, dangerBelow: 10 })
        const readout = find(g, "readout")
        same(readout.color, Theme.gaugeDanger, "danger beats warning and cold")
        g.value = 15
        same(readout.color, Theme.gaugeWarn, "warning beats cold")
        g.value = 28
        same(readout.color, Theme.info, "cold where no level is crossed")
        g.value = 60
        same(readout.color, Theme.gaugeReadout, "normal above them")
    }
    function test_theDialHasNoBezelOrFace() {
        const g = gaugeOf(kinds[0], 30)
        for (let i = 0; i < g.children.length; ++i) {
            const c = g.children[i]
            verify(!(c instanceof Rectangle && c.width >= g.size * 0.9 && c.radius > 0),
                   "a disc of " + c.width + " px at child " + i)
            if (!(c instanceof Shape) || c.width < g.width)
                continue
            for (const p of c.data)
                verify(!(p instanceof ShapePath) || !p.fillGradient,
                       "a filled face in the shape at child " + i)
        }
    }

    function test_aTraceIsItsLineAlone_data() {
        return [{ tag: "digital", component: digitalC }, { tag: "sparkline", component: sparkC }]
    }
    function test_aTraceIsItsLineAlone(data) {
        const g = createTemporaryObject(data.component, testCase)
        const trace = findChild(g, "trace")
        verify(trace instanceof Shape, "the trace")
        let paths = 0
        for (const p of trace.data) {
            if (!(p instanceof ShapePath))
                continue
            ++paths
            verify(!p.fillGradient, "a gradient fill in " + data.tag)
            compare(p.fillColor.a, 0, "a solid fill in " + data.tag)
        }
        verify(paths > 0, "the trace has its paths")
    }

    function test_theBarOutlinesItsDangerZone() {
        const g = gaugeOf(kinds[1], 50)
        const segs = []
        const walk = (item) => {
            for (let i = 0; i < item.children.length; ++i) {
                const c = item.children[i]
                if (c.objectName === "segment")
                    segs.push(c)
                walk(c)
            }
        }
        walk(g)
        verify(segs.length > 4, "the segments are there")
        let outlined = 0
        for (const s of segs) {
            const dangerous = s.inDangerZone
            compare(s.border.width, dangerous ? 2 : 0)
            if (dangerous) {
                ++outlined
                verify(s.border.color.a > 0)
            }
        }
        verify(outlined > 0 && outlined < segs.length, "some, not all: " + outlined + " of " + segs.length)
    }

    function test_theShiftLightsTakeTheRoles() {
        for (const name of ["dark", "nightRed"]) {
            usePalette(name)
            const bar = createTemporaryObject(shiftC, testCase.parent)
            verify(bar, "the strip loads")
            const slots = []
            const walk = (item) => {
                for (let i = 0; i < item.children.length; ++i) {
                    const c = item.children[i]
                    if (c.objectName === "slot")
                        slots.push(c)
                    walk(c)
                }
            }
            walk(bar)
            compare(slots.length, 15)
            same(slots[0].hue, Theme.success, name + " first")
            same(slots[8].hue, Theme.gaugeWarn, name + " middle")
            same(slots[14].hue, Theme.gaugeDanger, name + " last")
            bar.destroy()
        }
    }

    function test_theNumbersFooterHoldsItsLowAndPeak() {
        const g = createTemporaryObject(digitalC, testCase.parent)
        const low = find(g, "lowHold")
        const peak = find(g, "peakHold")
        compare(low.text, "MIN  \u2014", "no value yet")
        compare(peak.text, "MAX  \u2014", "no value yet")
        g.value = 30
        g.hasValue = true
        g.value = 70
        g.value = 10
        compare(low.text, "MIN  " + g.format(10))
        compare(peak.text, "MAX  " + g.format(70))
        g.resetPeaks()
        compare(low.text, "MIN  \u2014", "after Reset peaks")
        compare(peak.text, "MAX  \u2014", "after Reset peaks")
    }

    function test_aNarrowTileKeepsBothHoldsWholeBeforeAnythingElides() {
        const g = createTemporaryObject(digitalC, testCase.parent, { width: 96 })
        g.lowValue = 1.99
        g.peakValue = 1.99
        const low = find(g, "lowHold")
        const peak = find(g, "peakHold")
        const full = low.implicitWidth + peak.implicitWidth + 14
        verify(full <= g.width, "roomy at first")
        g.width = full - 4
        compare(low.text, "MIN  " + g.format(1.99))
        verify(!low.truncated && !peak.truncated, "the whole values show: " + low.width + " " + peak.width)
        tryVerify(() => peak.x + peak.width <= g.width, 1000, "inside the tile")
        verify(low.font.pixelSize < Theme.fontGlanceSmall, "the font stepped down first")
    }

    Component { id: a11yAnalogC;   AnalogGauge { width: 300; height: 300 } }
    Component { id: a11yRingC;     RingGauge { width: 240; height: 220 } }
    Component { id: a11yBarC;      BarGauge { width: 300; height: 72 } }
    Component { id: segmentsC; SegmentGauge { width: 300; height: 110 } }
    Component { id: a11yDigitalC;  DigitalGauge { width: 180; height: 160 } }
    Component { id: readoutC;  SegmentReadout { width: 260; height: 90 } }
    Component { id: a11ySparkC;    SparkGauge { width: 300; height: 110 } }
    Component { id: a11yShiftC;    ShiftLightBar { width: 400; height: 40 } }

    readonly property var a11yKinds: [
        { tag: "analog", c: a11yAnalogC }, { tag: "ring", c: a11yRingC },
        { tag: "bar", c: a11yBarC }, { tag: "segments", c: segmentsC },
        { tag: "digital", c: a11yDigitalC }, { tag: "seven-segment", c: readoutC },
        { tag: "sparkline", c: a11ySparkC }, { tag: "shift-light", c: a11yShiftC }]

    function rowsOfKinds() {
        return a11yKinds.map(k => ({ tag: k.tag, kind: k }))
    }

    function a11yGaugeOf(kind) {
        const g = createTemporaryObject(kind.c, testCase.parent, {
            label: "Test", unit: "u", from: 0, to: 100,
            warnFrom: 60, dangerFrom: 80, showPeak: true, smoothingMs: 0 })
        verify(g, kind.tag + " loads")
        g.hasValue = true
        g.value = 0
        return g
    }

    function itemsOf(item, out) {
        for (let i = 0; i < item.children.length; ++i) {
            out.push(item.children[i])
            itemsOf(item.children[i], out)
        }
        return out
    }

    function isText(item) { return item.textFormat !== undefined }

    readonly property var sweep: {
        const out = []
        for (let v = 0; v <= 120; v += 4) out.push(v)
        for (let v = 120; v >= -20; v -= 4) out.push(v)
        for (let v = -20; v <= 100; v += 10) out.push(v)
        return out
    }

    function tick(g) {
        if (g.samples !== undefined)
            g.samples = g.samples.concat([g.samples.length * 50, g.value])
        if (g.shiftNow)
            g.flashOn = !g.flashOn
    }

    function test_aValueSweepShowsHidesMakesAndDestroysNothing_data() { return rowsOfKinds() }
    function test_aValueSweepShowsHidesMakesAndDestroysNothing(data) {
        const g = a11yGaugeOf(data.kind)
        wait(0)
        const items = itemsOf(g, [])
        const shown = items.map(it => it.visible)
        verify(items.length > 0, "the gauge has parts")
        for (const v of sweep) {
            g.value = v
            tick(g)
            wait(0)
            compare(g.fraction, g.fractionOf(v), "drawn at " + v)
            const now = itemsOf(g, [])
            compare(now.length, items.length, "the items at " + v)
            for (let i = 0; i < items.length; ++i) {
                verify(now[i] === items[i], "item " + i + " kept at " + v + ": " + String(items[i]))
                compare(now[i].visible, shown[i], "item " + i + " (" + String(items[i])
                        + ") keeps its visibility at " + v)
            }
        }
        g.value = 42
        compare(g.Accessible.name, "Test: " + g.valueText + " u")
        g.value = 90
        compare(g.Accessible.name, "Test: " + g.valueText + " u, danger")
        let texts = 0
        for (const it of itemsOf(g, [])) {
            if (isText(it)) {
                ++texts
                verify(it.Accessible.ignored, "a part is ignored: " + String(it) + " '" + it.text + "'")
            } else if (it.objectName === "dangerMark") {
                verify(it.Accessible.ignored, "the danger mark is ignored")
            }
        }
        if (data.tag !== "shift-light")
            verify(texts > 0, "the gauge's texts were walked")
    }

}
