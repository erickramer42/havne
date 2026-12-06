
import QtCore
import QtQuick
import QtTest
import App
import AppTest
TestCase {
    id: testCase
    name: "Theme"

    function sameColor(actual, expected, what) {
        verify(Qt.colorEqual(actual, expected), what + ": " + actual + ", expected " + expected)
    }

    function test_linkState_data() {
        return [
            { tag: "ok",           state: "ok",           color: Theme.success, label: "Session active", word: "Live" },
            { tag: "quiet",        state: "quiet",        color: Theme.warning, label: "Link quiet", word: "Quiet" },
            { tag: "refused",      state: "refused",      color: Theme.warning, label: "Nothing to read" },
            { tag: "requests",     state: "requests",     color: Theme.warning, label: "Requests failing", word: "Failing" },
            { tag: "stopped",      state: "stopped",      color: Theme.warning, label: "Replay stopped", word: "Stopped" },
            { tag: "disconnected", state: "disconnected", color: Theme.textDim, label: "No session", word: "No session" },
            { tag: "fault",        state: "fault",        color: Theme.danger, label: "Adapter fault", word: "Fault" },
            { tag: "degraded",     state: "degraded",     color: Theme.danger, label: "Link degraded", word: "Degraded" },
            { tag: "unknown",      state: "a later state", color: Theme.danger, label: "Link degraded", word: "Degraded" },
        ]
    }
    function test_linkState(data) {
        sameColor(Theme.linkColor(data.state), data.color, data.state)
        compare(Theme.linkLabel(data.state), data.label)
        if (data.word !== undefined)
            compare(Theme.linkShortLabel(data.state), data.word, data.state)
    }

    function test_staleMsIsCores() {
        compare(Theme.staleMs, 3000)
        compare(Bridge.valueStaleMs, 3000)
    }

    function test_seriesColorsLeaveOutTheDangerHue_data() {
        return Theme.lookNames.map(n => ({ tag: n, name: n }))
    }
    function test_seriesColorsLeaveOutTheDangerHue(data) {
        usePalette(data.name)
        const colors = Theme.seriesColors
        verify(colors.length > 1)
        for (let i = 0; i < colors.length; ++i) {
            for (let j = i + 1; j < colors.length; ++j)
                verify(!Qt.colorEqual(colors[i], colors[j]),
                       "series colors " + i + " and " + j + " are both " + colors[i] + " in " + data.name)
        }
        const danger = Qt.color(Theme.danger).hsvHue
        for (const c of Theme.seriesColors) {
            const color = Qt.color(c)
            if (color.hsvSaturation < 0.2) continue   // grays and near-white
            const d = Math.abs(color.hsvHue - danger)
            const degrees = Math.min(d, 1 - d) * 360
            verify(degrees > 20, c + " is " + degrees.toFixed(0) + "° from the danger color in " + data.name)
        }
    }

    function usePalette(name) {
        const night = Theme.nightPalettes.indexOf(name) >= 0
        Theme.night = night ? "on" : "off"
        if (night)
            Theme.nightStyle = name === "nightRed" ? "red" : "amber"
        else
            Theme.look = name
    }
    function cleanup() {
        Theme.stateSource = Qt.application
        Theme.now = () => new Date()
        Theme.night = "off"
        Theme.nightStyle = "amber"
        Theme.nightFrom = "19:00"
        Theme.nightUntil = "07:00"
        Theme.look = "dark"
    }

    readonly property var roles: [
        "bg", "surface", "elevated", "elevatedLight", "outline", "primary", "textOnPrimary",
        "hairline", "text", "textDim", "success", "warning", "danger", "info",
        "gaugeValue", "gaugeReadout", "gaugeNeedle",
        "gaugeTick", "gaugeWarn", "gaugeDanger",
        "alertWarnFill", "alertDangerFill", "textOnAlertWarn", "textOnAlertDanger"]

    function test_paletteNamesAndClamps() {
        compare(Theme.paletteNames.join(","), "dark,nightAmber,nightRed,daylight")
        compare(Theme.lookNames.join(","), "dark,daylight")
        compare(Theme.nightPalettes.join(","), "nightAmber,nightRed")
        compare(Theme.look, "dark", "dark until chosen")
        compare(Theme.night, "off")
        compare(Theme.nightStyle, "amber")
        compare(Theme.active, "dark")
        compare(Theme.clampNight("schedule"), "schedule")
        compare(Theme.clampNight("nonsense"), "off", "an unknown mode reads as off")
        compare(Theme.clampNight(undefined), "off")
        compare(Theme.clampStyle("red"), "red")
        compare(Theme.clampStyle("nonsense"), "amber", "an unknown style reads as amber")
        compare(Theme.clampLook("nonsense"), "dark", "an unknown look reads as dark")
        compare(Theme.clampLook("daylight"), "daylight")
        compare(Theme.clampLook("nightAmber"), "dark", "a night palette is not a look")
    }

    function test_daylightIsThePaperPalette() {
        usePalette("daylight")
        compare(Theme.active, "daylight")
        const want = {
            bg: "#f3f3f1", surface: "#ffffff", elevated: "#e4e4e8", elevatedLight: "#d3d3da",
            outline: "#5f5f6a", text: "#141416", textDim: "#5b5b66",
            success: "#1b7a3e", warning: "#8c5a00", danger: "#b9262b", info: "#2458b8",
            gaugeValue: "#141416", gaugeReadout: "#141416", gaugeNeedle: "#d2232a",
            gaugeTick: "#141416"
        }
        for (const r in want)
            sameColor(Theme[r], want[r], r)
        sameColor(Theme.primary, Theme.text, "primary")
        sameColor(Theme.textOnPrimary, Theme.bg, "textOnPrimary")
        sameColor(Theme.gaugeWarn, Theme.warning, "gaugeWarn")
        sameColor(Theme.gaugeDanger, Theme.danger, "gaugeDanger")
        const series = ["#1f5fc8", "#1e7d3f", "#0f7f84", "#8a6d00", "#8a3fa8", "#b85c00",
                        "#3c3c44", "#5b48c9", "#4f7a0a", "#a81f8c"]
        for (let i = 0; i < series.length; ++i)
            sameColor(Theme.seriesColor(i), series[i], "row " + i)
    }

    function paletteRows() {
        return Theme.paletteNames.map(n => ({ tag: n, name: n }))
    }
    function test_everyThemeDefinesEveryRole_data() { return paletteRows() }
    function test_everyThemeDefinesEveryRole(data) {
        usePalette(data.name)
        for (const r of roles) {
            const c = Theme[r]
            verify(c !== undefined && c !== null, r + " is defined in " + data.name)
            verify(Qt.color(c).a === 1, r + " is opaque in " + data.name)
        }
        compare(Theme.radius, 4)
        compare(Theme.radiusCard, 6)
        const pairs = [["gaugeValue", "gaugeWarn"], ["gaugeValue", "gaugeDanger"],
                       ["gaugeWarn", "gaugeDanger"], ["surface", "gaugeReadout"],
                       ["surface", "gaugeNeedle"], ["surface", "gaugeTick"],
                       ["bg", "surface"], ["surface", "elevated"], ["bg", "text"],
                       ["text", "textDim"], ["warning", "danger"],
                       ["alertWarnFill", "alertDangerFill"]]
        for (const [a, b] of pairs)
            verify(!Qt.colorEqual(Theme[a], Theme[b]), a + " and " + b + " are both " + Theme[a]
                   + " in " + data.name)
        verify(!Qt.colorEqual(Theme.stretchPull, Theme.stretchCruise), "pull and cruise differ")
        const sa = Qt.color(Theme.stretchPull), sb = Qt.color(Theme.stretchCruise)
        const apart = Math.abs(sa.r - sb.r) + Math.abs(sa.g - sb.g) + Math.abs(sa.b - sb.b)
        verify(apart > 0.25, "pull and cruise are " + apart.toFixed(2) + " apart in " + data.name)
        for (const c of Theme.seriesColors) {
            verify(!Qt.colorEqual(Theme.stretchPull, c) && !Qt.colorEqual(Theme.stretchCruise, c),
                   "a stretch role is a series color in " + data.name)
        }
    }

    function lum(c) {
        const f = x => x <= 0.04045 ? x / 12.92 : Math.pow((x + 0.055) / 1.055, 2.4)
        const k = Qt.color(c)
        return 0.2126 * f(k.r) + 0.7152 * f(k.g) + 0.0722 * f(k.b)
    }
    function contrast(a, b) {
        const x = lum(a), y = lum(b)
        return (Math.max(x, y) + 0.05) / (Math.min(x, y) + 0.05)
    }

    function test_textContrastIsAtLeast4_5_data() { return paletteRows() }
    function test_textContrastIsAtLeast4_5(data) {
        usePalette(data.name)
        const rows = [["text", "bg"], ["text", "surface"], ["text", "elevated"],
                      ["textDim", "bg"], ["textDim", "surface"],
                      ["gaugeReadout", "surface"], ["gaugeTick", "surface"],
                      ["gaugeWarn", "surface"], ["gaugeDanger", "surface"],
                      ["warning", "bg"], ["danger", "bg"],
                      ["success", "surface"], ["info", "surface"], ["textDim", "elevated"]]
        for (const [fg, bgName] of rows) {
            const c = contrast(Theme[fg], Theme[bgName])
            verify(c >= 4.5, fg + " on " + bgName + " is " + c.toFixed(2) + ":1 in " + data.name)
        }
        const textOnPrimary = contrast(Theme.textOnPrimary, Theme.primary)
        verify(textOnPrimary >= 4.2, "textOnPrimary on primary is " + textOnPrimary.toFixed(2) + ":1 in " + data.name)
        const textOnDanger = contrast(Theme.textOnDanger, Theme.danger)
        verify(textOnDanger >= 4.5, "textOnDanger on danger is " + textOnDanger.toFixed(2) + ":1 in " + data.name)
        for (const [fg, fill] of [["textOnAlertWarn", "alertWarnFill"],
                                  ["textOnAlertDanger", "alertDangerFill"]]) {
            const c = contrast(Theme[fg], Theme[fill])
            verify(c >= 4.5, fg + " on " + fill + " is " + c.toFixed(2) + ":1 in " + data.name)
        }
        for (const [fg, bgName] of [["outline", "bg"], ["gaugeValue", "surface"],
                                    ["gaugeNeedle", "surface"], ["stretchPull", "surface"],
                                    ["stretchCruise", "surface"]]) {
            const c = contrast(Theme[fg], Theme[bgName])
            verify(c >= 3, fg + " on " + bgName + " is " + c.toFixed(2) + ":1 in " + data.name)
        }
    }

    Component {
        id: storeComponent
        Settings {
            category: "ui"
            property string look: "unset"
            property string night: "unset"
            property string nightStyle: "unset"
            property string nightFrom: "unset"
            property string nightUntil: "unset"
            property string nightOverride: "unset"
            property double nightOverrideUntil: -1
        }
    }
    function stored(key) {
        const reader = storeComponent.createObject(null)
        const value = reader[key]
        reader.destroy()
        return value
    }

    function test_switchingMovesTheRoles() {
        const dark = Qt.color(Theme.bg)
        usePalette("nightRed")
        verify(!Qt.colorEqual(Theme.bg, dark), "bg moved")
        sameColor(Theme.gaugeValue, "#ff5a4a", "red's lit color")
        usePalette("nightAmber")
        sameColor(Theme.gaugeValue, "#f0a53a", "amber's lit color")
        usePalette("dark")
        sameColor(Theme.bg, dark, "back to dark")
    }

    function at(h, m) { return new Date(2026, 10, 10, h, m, 0, 0) }
    function tomorrowAt(h, m) { return new Date(2026, 10, 11, h, m, 0, 0) }
    function setClock(date) { Theme.now = () => date }
    function schedule(from, until) {
        Theme.night = "schedule"
        Theme.nightFrom = from
        Theme.nightUntil = until
    }

    function test_theSwitchHoldsTheOppositeUntilTheBoundary() {
        schedule("19:00", "07:00")
        setClock(at(18, 0))
        Theme.refreshNight()
        compare(Theme.nightActive, false, "the schedule says off at 18:00")
        Theme.toggleNight()
        compare(Theme.nightOverride, "on")
        compare(Theme.nightActive, true, "the tap shows night")
        compare(Theme.nightOverrideUntil, at(19, 0).getTime(), "until the next boundary")
        Theme.toggleNight()
        compare(Theme.nightOverride, "", "a second tap clears it")
        compare(Theme.nightActive, false, "the schedule rules again")
        Theme.toggleNight()
        compare(Theme.nightOverride, "on", "a third tap holds night again, not off")
        Theme.toggleNight()
        compare(Theme.nightOverride, "")
        setClock(at(20, 0))
        Theme.refreshNight()
        compare(Theme.nightActive, true)
        Theme.toggleNight()
        compare(Theme.nightOverride, "off")
        compare(Theme.nightActive, false)
        compare(Theme.nightOverrideUntil, tomorrowAt(7, 0).getTime(), "until 07:00 tomorrow")
    }

    function test_theOverrideEndsAtTheBoundaryThroughTheTick() {
        schedule("19:00", "07:00")
        setClock(at(18, 0))
        Theme.refreshNight()
        Theme.toggleNight()
        compare(Theme.nightActive, true)
        setClock(at(18, 59))
        Theme.ticker.triggered()
        compare(Theme.nightOverride, "on", "still held before the boundary")
        setClock(at(19, 0))
        Theme.ticker.triggered()
        compare(Theme.nightOverride, "", "gone at the boundary")
        compare(Theme.nightActive, true, "and the window is open: nothing visible changes")
        setClock(tomorrowAt(7, 0))
        Theme.ticker.triggered()
        compare(Theme.nightActive, false, "closed at 07:00")
    }

    function test_theOverrideIsStored() {
        schedule("19:00", "07:00")
        setClock(at(18, 0))
        Theme.refreshNight()
        Theme.toggleNight()
        tryVerify(() => stored("nightOverride") === "on", 2000, "stored")
        tryVerify(() => stored("nightOverrideUntil") === at(19, 0).getTime(), 2000, "with its expiry")
        setClock(at(19, 30))
        Theme.ticker.triggered()
        compare(Theme.nightOverride, "")
        tryVerify(() => stored("nightOverride") === "", 2000, "and the store follows its end")
    }

    function loaded(over) {
        const base = { look: "", night: "", nightStyle: "", nightFrom: "", nightUntil: "",
                       nightOverride: "", nightOverrideUntil: 0, theme: "" }
        Theme.loadStored(Object.assign(base, over))
    }
    function test_theLoadReadsTheOldThemeOnceAndClamps() {
        loaded({ theme: "lowGlare" })
        compare(Theme.night, "on")
        compare(Theme.nightStyle, "amber")
        compare(Theme.active, "nightAmber")
        loaded({ theme: "night" })
        compare(Theme.nightStyle, "red")
        compare(Theme.active, "nightRed")
        loaded({ theme: "dark" })
        compare(Theme.night, "off")
        loaded({ theme: "night", night: "off", nightStyle: "amber", look: "dark" })
        compare(Theme.night, "off")
        compare(Theme.active, "dark")
        loaded({ night: "nonsense", nightStyle: "nonsense", look: "nonsense", nightFrom: "20:00", nightUntil: "06:00" })
        compare(Theme.night, "off")
        compare(Theme.nightStyle, "amber")
        compare(Theme.nightFrom, "20:00")
        compare(Theme.nightUntil, "06:00")
        loaded({ night: "schedule", nightFrom: "25:00", nightUntil: "06:00" })
        compare(Theme.nightFrom, "19:00", "a bad stored time keeps the default")
        loaded({ night: "schedule", nightFrom: "08:00", nightUntil: "08:00" })
        compare(Theme.nightFrom, "19:00", "an equal stored pair keeps the default")
        compare(Theme.nightUntil, "07:00")
        loaded({ look: "daylight" })
        compare(Theme.look, "daylight", "a stored look is read back")
        compare(Theme.active, "daylight")
        loaded({ look: "nonsense" })
        compare(Theme.look, "dark", "an unknown one is Dark")
        setClock(at(18, 0))
        loaded({ night: "schedule", nightOverride: "on", nightOverrideUntil: at(19, 0).getTime() })
        compare(Theme.nightOverride, "on", "kept across a restart")
        compare(Theme.nightActive, true)
        loaded({ night: "schedule", nightOverride: "on", nightOverrideUntil: at(17, 0).getTime() })
        compare(Theme.nightOverride, "", "an expired one is dropped on load")
        compare(Theme.nightActive, false)
        loaded({ night: "schedule", nightOverride: "sideways", nightOverrideUntil: at(19, 0).getTime() })
        compare(Theme.nightOverride, "", "an unknown one is dropped")
    }

    Component {
        id: metricsComponent
        TextMetrics {}
    }
    function widthOf(text, family, features) {
        const m = createTemporaryObject(metricsComponent, testCase)
        m.font.family = family
        m.font.pixelSize = 28
        m.font.features = features
        m.text = text
        return m.advanceWidth
    }
    function test_tabularFiguresGiveEveryDigitTheSameWidth() {
        const fam = Theme.valueFamily
        const digits = "0123456789"
        const w = []
        for (const d of digits)
            w.push(widthOf(d + d + d + d, fam, Theme.valueFeatures))
        for (let i = 1; i < w.length; ++i)
            compare(w[i], w[0], "digit " + i + " with tnum")
        verify(widthOf("1111", fam, {}) !== widthOf("0000", fam, {}),
               "without tnum a 1 and a 0 differ in width")
    }
}
