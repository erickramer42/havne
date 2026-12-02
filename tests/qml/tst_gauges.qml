// File/layer: tests/qml/tst_gauges.qml | Qt Quick Test, QML tier
// Testing: the gauges' colors come from Theme's roles (ADR-0057 section 9):
//          switching the theme moves every gauge kind and Home's logo, the
//          zone colors and the danger mark past dangerFrom (and not below
//          it), the danger zone's heavier outline on the bar. No session.

import QtQuick
import QtQuick.Shapes
import QtTest
import App

TestCase {
    id: testCase
    name: "Gauges"

    // A palette by its name: Dark is Night off, the others Night on in a style
    function usePalette(name) {
        const night = Theme.nightPalettes.indexOf(name) >= 0
        Theme.night = night ? "on" : "off"
        if (night)
            Theme.nightStyle = name === "nightRed" ? "red" : "amber"
        else
            Theme.look = name
    }
    when: windowShown

    // Each kind with a range whose zones are warm from 60 and past danger
    // from 80, the value set by the case
    Component { id: analogC; AnalogGauge { width: 300; height: 300; from: 0; to: 100; warnFrom: 60; dangerFrom: 80 } }
    Component { id: barC;    BarGauge    { width: 300; height: 72;  from: 0; to: 100; warnFrom: 60; dangerFrom: 80 } }
    Component { id: digitalC; DigitalGauge { width: 300; height: 120; from: 0; to: 100; warnFrom: 60; dangerFrom: 80 } }
    Component { id: ringC;   RingGauge   { width: 240; height: 220; from: 0; to: 100; warnFrom: 60; dangerFrom: 80 } }
    Component { id: shiftC;  ShiftLightBar { width: 400; height: 40; from: 0; to: 100 } }
    Component { id: sparkC; SparkGauge { width: 300; height: 120; from: 0; to: 100; value: 50; hasValue: true } }
    Component { id: segmentC; SegmentGauge { width: 300; height: 120; from: 0; to: 100; value: 50; hasValue: true } }
    Component { id: homeC;   HomePage    { width: 400; height: 800; animated: false } }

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

    // A gauge's normal-zone color and readout are Theme's, whichever theme
    function test_everyKindTakesItsColorsFromTheme_data() {
        const rows = []
        for (const k of kinds)
            for (const name of Theme.paletteNames)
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
        // The same gauge follows a switch of the theme
        const other = Theme.paletteNames[(Theme.paletteNames.indexOf(data.theme) + 1) % Theme.paletteNames.length]
        usePalette(other)
        same(g.accent, Theme.gaugeValue, "after the switch to " + other)
        same(find(g, "readout").color, Theme.gaugeDanger, "the danger readout after the switch")
        g.value = 30
        same(find(g, "readout").color, Theme.gaugeReadout, "the normal readout after the switch")
    }

    // The low side: below warnBelow is the warning, below dangerBelow the
    // danger, each strictly, and a picked color or the cold zone never hides
    // them. Cold below sits under both low bands on one cell
    function lowGaugeOf(kind, value, extra) {
        const g = gaugeOf(kind, value)
        for (const name in extra)
            g[name] = extra[name]
        return g
    }
    function test_everyKindColorsBelowItsLowLevels_data() {
        return kinds.map(k => ({ tag: k.tag, kind: k }))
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
        // A high zone still works beside a low one
        const both = lowGaugeOf(kinds[2], 50, { warnBelow: 30, dangerBelow: 10 })
        const high = find(both, "readout")
        same(high.color, Theme.gaugeReadout, "the middle")
        both.value = 70
        same(high.color, Theme.gaugeWarn, "the high warning")
        both.value = 90
        same(high.color, Theme.gaugeDanger, "the high danger")
        both.value = 5
        same(high.color, Theme.gaugeDanger, "the low danger")
    }
    // Where the low bands end on the scale, and the ring's cold band above
    // them (the strip's order: low danger, low warning, cold, normal)
    function test_theLowBandsEndWhereTheirLevelsAre() {
        const g = lowGaugeOf(kinds[0], 50, { warnBelow: 40, dangerBelow: 20 })
        compare(g.lowDangerEnd, 20)
        compare(g.lowWarnEnd, 40)
        g.dangerBelow = NaN
        compare(g.lowDangerEnd, 0, "no danger level: the scale's start")
        compare(g.lowWarnEnd, 40)
        g.warnBelow = 500
        compare(g.lowWarnEnd, 100, "a level past the scale ends at its end")
        g.warnBelow = NaN
        g.dangerBelow = 20
        compare(g.lowWarnEnd, 20, "no warning level: the danger's end")
    }
    function test_theRingsColdBandStartsWhereTheLowBandsEnd() {
        const g = lowGaugeOf(kinds[3], 50, { coldBelow: 30, warnBelow: 40, dangerBelow: 20 })
        compare(g.coldEnd, 40, "cold below the warning level has no band of its own")
        g.warnBelow = 25
        compare(g.coldEnd, 30, "cold above it ends at its own level")
        g.coldBelow = NaN
        compare(g.coldEnd, 25, "no cold level: the low warning's end")
        g.warnBelow = NaN
        g.dangerBelow = NaN
        compare(g.coldEnd, 0, "no low levels: the scale's start")
    }

    // The built-in Battery: danger below 11.8 V and from 15.2 V, warning
    // below 12.4 V and from 14.8 V
    function test_theBuiltInBatteryColorsByItsFourLevels() {
        const cells = DashboardBook.builtIn("desktop").pages[0].cells
        const battery = cells.find(c => c.unit === "V")
        verify(battery, "the layout has a Battery")
        const g = gaugeOf(kinds[2], 14)
        Object.assign(g, battery.options)
        const readout = find(g, "readout")
        const at = (v, color, what) => { g.value = v; same(readout.color, color, what) }
        at(11.5, Theme.gaugeDanger, "11.5 V")
        at(12.0, Theme.gaugeWarn, "12.0 V")
        at(14.0, Theme.gaugeReadout, "14.0 V")
        at(15.5, Theme.gaugeDanger, "15.5 V")
        at(15.0, Theme.gaugeWarn, "15.0 V")
    }

    // A saved cell carries none of the low keys: the low bands are empty and
    // the colors are the high zones' alone
    function test_aGaugeWithoutLowLevelsDrawsAsBefore() {
        for (const kind of kinds) {
            const g = gaugeOf(kind, 5)
            verify(isNaN(g.warnBelow) && isNaN(g.dangerBelow), kind.tag + ": no low levels by default")
            compare(g.lowDangerEnd, 0, kind.tag + ": no low danger band")
            compare(g.lowWarnEnd, 0, kind.tag + ": no low warning band")
            same(find(g, "readout").color, Theme.gaugeReadout, kind.tag + ": a low value is normal")
            verify(!g.inDanger, kind.tag + ": and not in danger")
        }
    }

    // The needle's literal is a role now
    function test_theNeedleIsARole() {
        for (const name of Theme.paletteNames) {
            usePalette(name)
            same(gaugeOf(kinds[0], 10).needleColor, Theme.gaugeNeedle, name)
        }
    }

    // The dial draws on what's behind it: nothing of the dial's size paints
    // a disc under the ticks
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

    // The dial grows into its item and nothing it draws passes the item's
    // edge, at any size: a small dial is held in by the progress arc's
    // minimum width, a large one by the 6 % it may grow. The sizes are
    // worked out by hand: (box - 10) / 0.89 below 176.6 px, else 1.06 * box
    function test_theDialReachesItsItem_data() {
        return [
            { tag: "a cell still sizing up", w: 0, h: 0, size: 0 },
            { tag: "under the floor's own margin", w: 8, h: 8, size: 0 },
            { tag: "100 px", w: 100, h: 100, size: 101.1236 },
            { tag: "130 px", w: 130, h: 130, size: 134.8315 },
            { tag: "130 px high and wide", w: 400, h: 130, size: 134.8315 },
            { tag: "176 px", w: 176, h: 176, size: 186.5169 },
            { tag: "180 px", w: 180, h: 180, size: 190.8 },
            { tag: "300 px", w: 300, h: 300, size: 318 }
        ]
    }
    function test_theDialReachesItsItem(data) {
        const g = createTemporaryObject(analogC, testCase,
                                        { width: data.w, height: data.h, showProgress: true,
                                          value: 100 })
        fuzzyCompare(g.size, data.size, 1e-3, "the drawing's square")
        // The glow's outer edge: the ring's radius and half the 4x stroke,
        // from the drawing's own numbers, at its 2.5 px minimum width
        const edge = g.size / 2 * 0.89 + 2 * Math.max(2.5, g.size * 0.013)
        if (g.size > 0)
            verify(edge <= Math.min(data.w, data.h) / 2 + 1e-6,
                   "the progress glow reaches " + edge + " of " + Math.min(data.w, data.h) / 2)
    }

    // The needle and the hub are flat, in the theme's colors, in every
    // palette; the needle casts no shadow
    function test_theNeedleAndHubAreFlat_data() {
        return Theme.paletteNames.map(n => ({ tag: n, name: n }))
    }
    function test_theNeedleAndHubAreFlat(data) {
        usePalette(data.name)
        const g = gaugeOf(kinds[0], 30)
        const shapes = Array.from(g.children).filter(c => c instanceof Shape && c.width < g.width)
        compare(shapes.length, 1, "one needle, no shadow")
        const path = Array.from(shapes[0].data).filter(p => p instanceof ShapePath)[0]
        verify(!path.fillGradient, "no gradient on the needle")
        same(path.fillColor, Theme.gaugeNeedle, "the needle's color")
        const hub = findChild(g, "hub")
        verify(!hub.gradient, "no gradient on the hub")
        same(hub.color, Theme.elevatedLight, "the hub")
        same(findChild(g, "hubPin").color, Theme.gaugeNeedle, "the pin")
    }

    // The danger mark's point is cut out in the color the gauge sits on
    function test_theDangerMarksPointIsTheSurface() {
        for (const name of Theme.paletteNames) {
            usePalette(name)
            const mark = findChild(gaugeOf(kinds[0], 99), "dangerMark")
            const point = Array.from(mark.children).filter(c => c.text === "!")[0]
            same(point.color, Theme.surface, name)
        }
    }

    // A trace is its line alone: nothing fills the area under it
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

    // A lit segment is one flat color
    function test_aLitSegmentIsFlat_data() {
        return [{ tag: "bar", make: () => createTemporaryObject(barC, testCase, { value: 50, hasValue: true }) },
                { tag: "cells", make: () => createTemporaryObject(segmentC, testCase) }]
    }
    function test_aLitSegmentIsFlat(data) {
        const g = data.make()
        let segments = 0
        function walk(item) {
            for (let i = 0; i < item.children.length; ++i) {
                const c = item.children[i]
                if (c.objectName === "segment" || c.objectName === "cell") {
                    ++segments
                    const fill = c.children[0]
                    verify(!fill.gradient, "a gradient in " + data.tag)
                    same(fill.color, c.lit, "the " + data.tag + " segment's fill")
                }
                walk(c)
            }
        }
        walk(g)
        verify(segments > 0, "the segments were walked")
    }

    // Warning and danger differ by more than hue: a mark beside the readout
    // past dangerFrom, and none below it
    function test_theDangerMarkAppearsPastDangerFrom_data() {
        return kinds.map(k => ({ tag: k.tag, kind: k }))
    }
    function test_theDangerMarkAppearsPastDangerFrom(data) {
        const g = gaugeOf(data.kind, 30)
        const mark = find(g, "dangerMark")
        // Its slot stays (see test_theReadoutDoesNotMoveAsTheMarkAppears);
        // what appears is its opacity
        const shown = () => mark.visible && mark.opacity === 1
        verify(!shown(), "none in the normal zone")
        g.value = 79.9
        verify(!shown(), "none in the warning zone")
        g.value = 80
        verify(shown(), "at dangerFrom")
        g.value = 100
        verify(shown(), "past it")
        g.hasValue = false
        verify(!shown(), "none without a value")
        // A gauge with no danger zone never shows the mark
        const none = gaugeOf(kinds[2], 99)
        none.dangerFrom = NaN
        verify(!find(none, "dangerMark").visible, "no danger zone: no mark and no slot")
    }

    // The readout and its unit stay where they are as the mark appears:
    // a value hovering at dangerFrom never jitters the line
    function test_theReadoutDoesNotMoveAsTheMarkAppears_data() {
        return kinds.map(k => ({ tag: k.tag, kind: k }))
    }
    function test_theReadoutDoesNotMoveAsTheMarkAppears(data) {
        const g = gaugeOf(data.kind, 80)
        g.unit = "rpm"
        g.dangerFrom = 85   // the same value, below its danger zone
        waitForRendering(g)
        const readout = find(g, "readout")
        const unit = findChild(g, "unit")
        const where = () => ({ x: readout.mapToItem(g, 0, 0).x, w: readout.width,
                               u: unit ? unit.mapToItem(g, 0, 0).x : 0 })
        const before = where()
        g.dangerFrom = 80   // now at it: the same text
        verify(find(g, "dangerMark").visible && find(g, "dangerMark").opacity === 1, "the mark is up")
        waitForRendering(g)
        const after = where()
        fuzzyCompare(after.x, before.x, 0.5, "the readout's x")
        fuzzyCompare(after.w, before.w, 0.5, "the readout's width")
        fuzzyCompare(after.u, before.u, 0.5, "the unit's x")
    }

    // A Number tile draws no dot: one that is on whenever all is well says
    // nothing (qml.md), so its title runs to the edge, fresh or stale
    function test_aNumberTileHasNoStatusDot_data() {
        return [{ tag: "fresh", stale: false }, { tag: "stale", stale: true }]
    }
    function test_aNumberTileHasNoStatusDot(data) {
        const g = gaugeOf(kinds[2], 30)
        g.label = "Air flow"
        g.stale = data.stale
        const dots = []
        let title = null
        const walk = (item) => {
            for (let i = 0; i < item.children.length; ++i) {
                const c = item.children[i]
                if (c.visible && c.radius !== undefined && c.width > 0 && c.width <= 12
                        && c.radius >= c.width / 2)
                    dots.push(c)
                if (c.text === "Air flow")
                    title = c
                walk(c)
            }
        }
        walk(g)
        compare(dots.length, 0, "no round mark under 12 px")
        verify(title, "the title is there")
        fuzzyCompare(title.mapToItem(g, title.width, 0).x, g.width, 0.5, "the title runs to the edge")
    }

    // Dark renders the graphite look: the zone colors and the needle are the ones the gauges had, the lit color and readout the text color
    function test_darkRendersAsItDid() {
        usePalette("dark")
        const analog = gaugeOf(kinds[0], 30)
        same(analog.needleColor, "#ff5a5f", "the needle")
        same(analog.accent, "#ebebee", "the lit color")
        same(analog.zoneColor(70, "red"), "#ffd166", "the warning zone")
        same(analog.zoneColor(90, "red"), "#f87171", "the danger zone")
        same(find(analog, "readout").color, "#ebebee", "the readout")
        // The low shift lights and Home's logo keep the green
        same(Theme.success, "#4ade80", "success")
        const bar = createTemporaryObject(shiftC, testCase.parent)
        const hues = []
        const walk = (item) => {
            for (let i = 0; i < item.children.length; ++i) {
                if (item.children[i].objectName === "slot")
                    hues.push(item.children[i])
                walk(item.children[i])
            }
        }
        walk(bar)
        same(hues[0].hue, "#4ade80", "the first shift light")
        same(hues[8].hue, "#ffd166", "the middle")
        same(hues[14].hue, "#f87171", "the last")
        const home = createTemporaryObject(homeC, testCase.parent)
        const logo = find(home, "homeLogo")
        logo.rpm = 800
        same(logo.litColor, "#4ade80", "the logo's idle color")
    }

    // The bar's danger zone is outlined, the rest is not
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

    // The shift lights take the roles: the low LEDs the theme's success, the
    // middle the warning, the last the danger
    function test_theShiftLightsTakeTheRoles() {
        for (const name of Theme.paletteNames) {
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

    // Home's logo follows the theme
    function test_homesLogoFollowsTheTheme() {
        const home = createTemporaryObject(homeC, testCase.parent)
        verify(home, "Home loads")
        const logo = find(home, "homeLogo")
        logo.rpm = 800
        for (const name of Theme.paletteNames) {
            usePalette(name)
            same(logo.litColor, Theme.success, name + " idle")
            same(logo.color, Theme.surface, name + " panel")
        }
        logo.rpm = 5000
        same(logo.litColor, Theme.gaugeWarn, "warm")
        logo.rpm = 7000
        same(logo.litColor, Theme.gaugeDanger, "redline")
    }

    // A scale numeral keeps the decimals its value needs
    function test_scaleNumeralsKeepTheirDecimals() {
        const g = createTemporaryObject(analogC, testCase.parent,
                                        { from: 0, to: 5, majorStep: 0.5, minorStep: 0.25 })
        const texts = []
        for (let i = 0; i <= 10; ++i) {
            const t = g.formatScale(i * 0.5)
            texts.push(t)
        }
        compare(new Set(texts).size, 11, "eleven distinct numerals: " + texts)
        // The digits alone: the C locale (a CI runner's) writes no group
        // separator, though it names one
        compare(g.formatScale(1000).split(Qt.locale().groupSeparator).join(""), "1000")
        compare(g.formatScale(43.5), "43" + Qt.locale().decimalPoint + "5")
        compare(g.formatScale(95), "95")
    }

    // The caption keeps clear of the scale's numerals on a small dial, where
    // the text sizes' floors make the caption and the numerals as tall as
    // the face is wide
    function test_theCaptionClearsTheNumeralsOnASmallDial() {
        for (const side of [90, 120, 160, 300]) {
            const g = createTemporaryObject(analogC, testCase.parent,
                { width: side, height: side, from: 0, to: 120, majorStep: 20, minorStep: 10,
                  caption: "Coolant Temp", value: 60, hasValue: true })
            const caption = findChild(g, "gaugeCaption")
            verify(caption, "the caption is there")
            const box = { x: caption.x, y: caption.y, r: caption.x + caption.width, b: caption.y + caption.height }
            let shown = 0
            for (const t of g.children) {
                if (!(t instanceof Text) || t === caption || t.objectName !== "" || !t.visible)
                    continue
                ++shown
                const apart = t.x >= box.r || t.x + t.width <= box.x || t.y >= box.b || t.y + t.height <= box.y
                verify(apart, "numeral " + t.text + " clear of the caption at " + side + " px")
            }
            verify(shown > 2, "the numerals are counted at " + side + " px: " + shown)
        }
    }

    // A step that does not divide the range draws no tick past its end
    function test_aStepThatDoesNotDivideTheRangeStopsAtTheEnd() {
        const g = createTemporaryObject(analogC, testCase.parent,
                                        { from: 0, to: 7500, majorStep: 1000, minorStep: 500 })
        compare(g.majorCount, 8, "0 to 7000")
        compare(g.minorCount, 16, "0 to 7500")
        g.to = 8000
        compare(g.majorCount, 9, "an exact multiple keeps its last tick")
    }

    // Past the shift point every light flashes in its own stage's color
    function test_theLitShiftLightsKeepTheirStagesColor() {
        const bar = createTemporaryObject(shiftC, testCase.parent)
        const slots = []
        const walk = (item) => {
            for (let i = 0; i < item.children.length; ++i) {
                if (item.children[i].objectName === "slot")
                    slots.push(item.children[i])
                walk(item.children[i])
            }
        }
        walk(bar)
        verify(slots.length > 0, "the lights")
        bar.hasValue = true
        bar.value = 120
        tryVerify(() => bar.shiftNow, 3000, "past the shift point")
        for (const s of slots)
            verify(Qt.colorEqual(s.glow, s.hue), "a light in its stage's color: " + s.glow + " for " + s.hue)
        verify(!Qt.colorEqual(slots[0].glow, Theme.info), "never the cold blue")
    }

    // The shift lights flash at 3 Hz or under
    function test_theShiftLightsFlashAtThreeHertzOrUnder() {
        const g = createTemporaryObject(shiftC, testCase.parent)
        let flasher = null
        for (const o of g.data)
            if (o.hasOwnProperty("interval")) flasher = o
        verify(flasher, "the flasher timer")
        verify(2 * flasher.interval >= 1000 / 3, "a cycle is two toggles: " + flasher.interval)
    }

    // The gauge's own name says danger; the mark is never a node of its own
    function test_theDangerIsInTheGaugesName() {
        const g = gaugeOf(kinds[0], 10)
        g.label = "Oil"
        g.unit = "deg"
        const mark = find(g, "dangerMark")
        compare(g.Accessible.name, "Oil: 10 deg")
        compare(mark.Accessible.ignored, true, "value below danger")
        g.value = 90
        compare(g.Accessible.name, "Oil: 90 deg, danger")
        compare(mark.Accessible.ignored, true, "past danger too")
        g.hasValue = false
        g.note = "not in profile"
        compare(g.Accessible.name, "Oil: not in profile")
    }

    // The Number's footer: MIN the lowest value held, MAX the highest, a
    // dash before the first value and after Reset peaks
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

    // The Number's trace is the model's last 8 s of its def, read while its
    // page shows and kept when it doesn't, as the sparkline's
    Component {
        id: sourceC
        QtObject {
            property var samples: [0, 40, 100, 45]
            property int calls: 0
            property int askedWindowMs: 0
            function trace(id, windowMs, columns) {
                ++calls
                askedWindowMs = windowMs
                return samples
            }
        }
    }
    function test_theNumbersTraceReadsTheModelsHistory() {
        const s = createTemporaryObject(sourceC, testCase)
        const g = createTemporaryObject(digitalC, testCase.parent, { traceSource: s, signalId: 1 })
        tryVerify(() => g.samples.length === 4, 2000, "read at once")
        compare(s.askedWindowMs, 8000)
        g.resetPeaks()
        compare(g.samples.length, 4, "Reset peaks keeps the trace")
        g.shown = false
        const calls = s.calls
        wait(350)
        compare(s.calls, calls, "no read while its page isn't shown")
        compare(g.samples.length, 4, "and the trace is kept")
        const brief = createTemporaryObject(digitalC, testCase.parent,
                                            { height: 60, traceSource: s, signalId: 2 })
        verify(brief.brief, "a tile too short for a trace")
        const before = s.calls
        wait(350)
        compare(s.calls, before, "reads nothing")
    }

    // A value that isn't a number never blanks the trace: it ends a piece
    function test_theNumbersTraceKeepsOnlyNumbers() {
        const g = createTemporaryObject(digitalC, testCase.parent)
        g.samples = [0, 40, 100, 45, 200, Infinity, 300, NaN, 400, 42, 500, 44]
        const pieces = g.tracePoints(300, 40)
        compare(pieces.length, 2)
        for (const piece of pieces)
            for (const pt of piece)
                verify(isFinite(pt.x) && isFinite(pt.y), "a point that is a number")
    }

    Component { id: a11yAnalogC;   AnalogGauge { width: 300; height: 300 } }
    Component { id: a11yRingC;     RingGauge { width: 240; height: 220 } }
    Component { id: a11yBarC;      BarGauge { width: 300; height: 72 } }
    Component { id: segmentsC; SegmentGauge { width: 300; height: 110 } }
    Component { id: a11yDigitalC;  DigitalGauge { width: 180; height: 160 } }
    Component { id: readoutC;  SegmentReadout { width: 260; height: 90 } }
    Component { id: a11ySparkC;    SparkGauge { width: 300; height: 110 } }
    Component { id: a11yShiftC;    ShiftLightBar { width: 400; height: 40 } }
    Component { id: settingsC; SettingsPage { width: 1000; height: 1400 } }

    // Every kind DashboardPage draws but the blank, which has no parts
    readonly property var a11yKinds: [
        { tag: "analog", c: a11yAnalogC }, { tag: "ring", c: a11yRingC },
        { tag: "bar", c: a11yBarC }, { tag: "segments", c: segmentsC },
        { tag: "digital", c: a11yDigitalC }, { tag: "seven-segment", c: readoutC },
        { tag: "sparkline", c: a11ySparkC }, { tag: "shift-light", c: a11yShiftC }]


    function rowsOfKinds() {
        return a11yKinds.map(k => ({ tag: k.tag, kind: k }))
    }

    // A gauge with zones and a peak shown, at its range's start. No easing,
    // so the drawn position is the value as soon as it is set
    function a11yGaugeOf(kind) {
        const g = createTemporaryObject(kind.c, testCase.parent, {
            label: "Test", unit: "u", from: 0, to: 100,
            warnFrom: 60, dangerFrom: 80, showPeak: true, smoothingMs: 0 })
        verify(g, kind.tag + " loads")
        g.hasValue = true
        g.value = 0
        return g
    }

    // Every item under the gauge, in tree order
    function itemsOf(item, out) {
        for (let i = 0; i < item.children.length; ++i) {
            out.push(item.children[i])
            itemsOf(item.children[i], out)
        }
        return out
    }

    function isText(item) { return item.textFormat !== undefined }

    // Up past the range, back below it and up again: the zones, the danger
    // mark, a new peak and a new low each cross at least once
    readonly property var sweep: {
        const out = []
        for (let v = 0; v <= 120; v += 4) out.push(v)
        for (let v = 120; v >= -20; v -= 4) out.push(v)
        for (let v = -20; v <= 100; v += 10) out.push(v)
        return out
    }

    // What a kind's timers do, done at once: a trace's new sample and the
    // shift lights' flash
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

    // Settings > Signals' import fields are named for a screen reader: each
    // one's caption is a Label of its own
    function test_theSignalsImportFieldsHaveNames() {
        const page = createTemporaryObject(settingsC, testCase.parent)
        verify(page, "Settings loads")
        compare(findChild(page, "importVariantField").Accessible.name, "Variant name")
        compare(findChild(page, "obdbYearField").Accessible.name, "OBDb model year")
    }
}
