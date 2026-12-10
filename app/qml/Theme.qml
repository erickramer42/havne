pragma Singleton
import QtCore
import QtQuick

QtObject {
    id: theme
    property string look: "dark"
    property string night: "off"
    property string nightStyle: "amber"
    property string nightFrom: "19:00"
    property string nightUntil: "07:00"
    property string nightOverride: ""
    property double nightOverrideUntil: 0
    property var now: () => new Date()
    property bool shownNight: false
    readonly property bool nightActive: shownNight
    readonly property string active: nightActive ? (clampStyle(nightStyle) === "red" ? "nightRed" : "nightAmber")
                                                 : clampLook(look)

    readonly property var lookNames: ["dark", "daylight"]
    readonly property var nightModes: ["off", "on", "schedule"]
    readonly property var nightStyles: ["amber", "red"]
    readonly property var paletteNames: ["dark", "nightAmber", "nightRed", "daylight"]
    readonly property var nightPalettes: ["nightAmber", "nightRed"]
    function clampLook(name) { return lookNames.indexOf(name) >= 0 ? name : "dark" }
    function clampNight(name) { return nightModes.indexOf(name) >= 0 ? name : "off" }
    function clampStyle(name) { return nightStyles.indexOf(name) >= 0 ? name : "amber" }

    function migrateTheme(name) {
        return name === "lowGlare" ? { night: "on", nightStyle: "amber" }
             : name === "night"    ? { night: "on", nightStyle: "red" }
             :                       { night: "off", nightStyle: "amber" }
    }

    function minutesOf(text) {
        const m = /^([01]\d|2[0-3]):([0-5]\d)$/.exec(String(text))
        return m === null ? -1 : Number(m[1]) * 60 + Number(m[2])
    }
    function inWindow(date, from, until) {
        const f = minutesOf(from), u = minutesOf(until)
        if (f < 0 || u < 0 || f === u)
            return false
        const m = date.getHours() * 60 + date.getMinutes()
        return f < u ? (m >= f && m < u) : (m >= f || m < u)
    }
    function nextBoundary(date, from, until) {
        let best = null
        for (const t of [from, until]) {
            const m = minutesOf(t)
            if (m < 0)
                continue
            const d = new Date(date.getTime())
            d.setHours(Math.floor(m / 60), m % 60, 0, 0)
            if (d.getTime() <= date.getTime())
                d.setDate(d.getDate() + 1)
            if (best === null || d.getTime() < best.getTime())
                best = d
        }
        return best
    }

    function nightNow() {
        const mode = clampNight(night)
        if (mode !== "schedule")
            return mode === "on"
        if (nightOverride === "on" || nightOverride === "off")
            return nightOverride === "on"
        return inWindow(now(), nightFrom, nightUntil)
    }
    function refreshNight() {
        if (nightOverride !== "" && now().getTime() >= nightOverrideUntil)
            clearOverride()
        shownNight = nightNow()
    }
    function clearOverride() {
        nightOverride = ""
        nightOverrideUntil = 0
    }
    function toggleNight() {
        const mode = clampNight(night)
        if (mode === "on") {
            night = "off"
        } else if (mode === "off") {
            night = "on"
        } else if (nightOverride !== "") {
            clearOverride()
        } else {
            const when = now()
            const boundary = nextBoundary(when, nightFrom, nightUntil)
            nightOverride = shownNight ? "off" : "on"
            nightOverrideUntil = boundary === null ? when.getTime() : boundary.getTime()
        }
        refreshNight()
    }
    function nightWords() {
        const mode = clampNight(night)
        if (mode !== "schedule")
            return mode === "on" ? qsTr("On") : qsTr("Off")
        return nightActive ? qsTr("On until %1").arg(nightUntil) : qsTr("Off until %1").arg(nightFrom)
    }
    function scheduleWords() {
        return nightOverride !== "" ? nightWords() : qsTr("Scheduled %1 to %2").arg(nightFrom).arg(nightUntil)
    }
    function lookSummary() {
        return clampLook(look) === "daylight" ? qsTr("Light") : ""
    }
    function nightSummary() {
        const mode = clampNight(night)
        if (mode === "off")
            return qsTr("Night off")
        if (mode === "on")
            return clampStyle(nightStyle) === "red" ? qsTr("Night on, red") : qsTr("Night on, amber")
        return nightOverride !== "" ? qsTr("Night %1").arg(nightWords().toLowerCase())
                                    : qsTr("Night scheduled %1 to %2").arg(nightFrom).arg(nightUntil)
    }
    function nightSwitchName() {
        const state = clampNight(night) === "schedule" ? nightWords().toLowerCase()
                                                       : nightActive ? qsTr("on") : qsTr("off")
        return qsTr("Night is %1. %2").arg(state).arg(nightActive ? qsTr("Turn it off") : qsTr("Turn it on"))
    }

    property Settings store: Settings {
        category: "ui"
        property string look: ""
        property string night: ""
        property string nightStyle: ""
        property string nightFrom: ""
        property string nightUntil: ""
        property string nightOverride: ""
        property double nightOverrideUntil: 0
        property string theme: ""
    }
    property bool loading: true
    // qmllint disable missing-property
    function loadStored(src) {
        loading = true
        if (src.night === "") {
            const m = migrateTheme(src.theme)
            night = m.night
            nightStyle = m.nightStyle
        } else {
            night = clampNight(src.night)
            nightStyle = clampStyle(src.nightStyle)
        }
        look = clampLook(src.look)
        const okTimes = minutesOf(src.nightFrom) >= 0 && minutesOf(src.nightUntil) >= 0
                        && src.nightFrom !== src.nightUntil
        nightFrom = okTimes ? src.nightFrom : "19:00"
        nightUntil = okTimes ? src.nightUntil : "07:00"
        if ((src.nightOverride === "on" || src.nightOverride === "off")
                && src.nightOverrideUntil > now().getTime()) {
            nightOverride = src.nightOverride
            nightOverrideUntil = src.nightOverrideUntil
        } else {
            clearOverride()
        }
        loading = false
        store.look = look
        store.night = night
        store.nightStyle = nightStyle
        store.nightFrom = nightFrom
        store.nightUntil = nightUntil
        store.nightOverride = nightOverride
        store.nightOverrideUntil = nightOverrideUntil
        refreshNight()
    }
    Component.onCompleted: loadStored(store)
    onLookChanged: if (!loading) { store.look = look; refreshNight() }
    onNightChanged: if (!loading) { clearOverride(); store.night = night; refreshNight() }
    onNightStyleChanged: if (!loading) store.nightStyle = nightStyle
    onNightFromChanged: if (!loading) { clearOverride(); store.nightFrom = nightFrom; refreshNight() }
    onNightUntilChanged: if (!loading) { clearOverride(); store.nightUntil = nightUntil; refreshNight() }
    onNightOverrideChanged: if (!loading) store.nightOverride = nightOverride
    onNightOverrideUntilChanged: if (!loading) store.nightOverrideUntil = nightOverrideUntil
    // qmllint enable missing-property

    property Timer ticker: Timer {
        interval: 30000
        repeat: true
        running: true
        onTriggered: theme.refreshNight()
    }
    property QtObject stateSource: Qt.application
    property Connections wake: Connections {
        target: theme.stateSource
        function onStateChanged() {
            // qmllint disable missing-property
            if (theme.stateSource.state === Qt.ApplicationActive)
                theme.refreshNight()
            // qmllint enable missing-property
        }
    }

    readonly property var palettes: ({
        dark: {
            bg: "#141416", surface: "#1b1b1e", elevated: "#26262b", elevatedLight: "#323238",
            outline: "#65656f",   // control borders; 3:1 on bg
            primary: "#ebebee", textOnPrimary: "#141416", textOnDanger: "#141416", text: "#ebebee", textDim: "#9a9aa3",
            success: "#4ade80", warning: "#ffd166", danger: "#f87171", info: "#60a5fa",
            gaugeValue: "#ebebee",
            gaugeReadout: "#ebebee", gaugeNeedle: "#ff5a5f", gaugeTick: "#ebebee",
            gaugeWarn: "#ffd166", gaugeDanger: "#f87171",
            stretchPull: "#e0b050", stretchCruise: "#7aa2d6",
            alertWarnFill: "#ffd166", alertDangerFill: "#f87171",
            textOnAlertWarn: "#141416", textOnAlertDanger: "#141416",
            series: ["#4aa3ff",   // blue
                     "#31d08c",   // green
                     "#5dd9d0",   // aqua
                     "#f0e442",   // yellow
                     "#e39ac9",   // reddish purple
                     "#ffa94d",   // orange
                     "#f2f2f2",   // near-white
                     "#b08cff",   // violet
                     "#a3e635",   // lime
                     "#e879f9"]   // fuchsia
        },
        nightAmber: {
            bg: "#0d0a07", surface: "#18120c", elevated: "#261c12", elevatedLight: "#31241a",
            outline: "#85694a", primary: "#7f440d", textOnPrimary: "#f3c895", textOnDanger: "#0d0a07", text: "#f3c895", textDim: "#b58f64",
            success: "#f0a53a", warning: "#ff8a3a", danger: "#ff4a38", info: "#d2a86a",
            gaugeValue: "#f0a53a",
            gaugeReadout: "#f3c895", gaugeNeedle: "#ff7a2e", gaugeTick: "#e9bf8a",
            gaugeWarn: "#ff8a3a", gaugeDanger: "#ff4a38",
            stretchPull: "#e09a3a", stretchCruise: "#a8825a",
            alertWarnFill: "#d9782e", alertDangerFill: "#e8463a",
            textOnAlertWarn: "#0d0a07", textOnAlertDanger: "#0d0a07",
            series: ["#f0b45a", "#ff4000", "#e6c200", "#9e5d47", "#d17d00",
                     "#9e9147", "#ffb299", "#d9c27a", "#ff794d", "#b89c00"]
        },
        nightRed: {
            bg: "#080404", surface: "#130909", elevated: "#201010", elevatedLight: "#2b1616",
            outline: "#934a44", primary: "#7a241c", textOnPrimary: "#ff9484", textOnDanger: "#080404", text: "#ff9484", textDim: "#c46a5e",
            success: "#e08a6e", warning: "#ff8a4a", danger: "#ff3030", info: "#d98a78",
            gaugeValue: "#ff5a4a",
            gaugeReadout: "#ff9484", gaugeNeedle: "#ff4a3a", gaugeTick: "#f08a7a",
            gaugeWarn: "#ff8a4a", gaugeDanger: "#ff3030",
            stretchPull: "#ff8a6a", stretchCruise: "#b8695a",
            alertWarnFill: "#d9703f", alertDangerFill: "#f03030",
            textOnAlertWarn: "#080404", textOnAlertDanger: "#080404",
            series: ["#ee9a7c", "#ff0000", "#9e5b18", "#ff7373", "#9e7777",
                     "#ff8000", "#e08a4a", "#d1431f", "#b86253", "#d9a3a3"]
        },
        daylight: {
            bg: "#f3f3f1", surface: "#ffffff", elevated: "#e4e4e8", elevatedLight: "#d3d3da",
            outline: "#5f5f6a",
            primary: "#141416", textOnPrimary: "#f3f3f1", textOnDanger: "#f3f3f1", text: "#141416", textDim: "#5b5b66",
            success: "#1b7a3e", warning: "#8c5a00", danger: "#b9262b", info: "#2458b8",
            gaugeValue: "#141416",
            gaugeReadout: "#141416", gaugeNeedle: "#d2232a", gaugeTick: "#141416",
            gaugeWarn: "#8c5a00", gaugeDanger: "#b9262b",
            stretchPull: "#8a5a00", stretchCruise: "#2458b8",
            alertWarnFill: "#8c5a00", alertDangerFill: "#b9262b",
            textOnAlertWarn: "#f3f3f1", textOnAlertDanger: "#f3f3f1",
            series: ["#1f5fc8",   // blue
                     "#1e7d3f",   // green
                     "#0f7f84",   // aqua
                     "#8a6d00",   // ochre, for Dark's yellow
                     "#8a3fa8",   // reddish purple
                     "#b85c00",   // orange
                     "#3c3c44",   // graphite, for Dark's near-white
                     "#5b48c9",   // violet
                     "#4f7a0a",   // olive, for Dark's lime
                     "#a81f8c"]   // fuchsia
        }
    })
    readonly property var colors: palettes[active]

    readonly property var gaugeColorNames: ["teal", "green", "lime", "cyan", "pink", "magenta", "stone",
                                            "red", "blue", "yellow", "truegreen", "lightblue"]
    readonly property var gaugePalettes: ({
        dark: { teal: "#3fd1c0", green: "#4ade80", lime: "#b5e04a", cyan: "#5ad8e8",
                pink: "#f48fb1", magenta: "#e879c8", stone: "#a8a8b3",
                red: "#ff601f", blue: "#34cafb", yellow: "#e5fd15",
                truegreen: "#39ff14", lightblue: "#60a5fa" },
        daylight: { teal: "#0f7f84", green: "#1e7d3f", lime: "#4f7a0a", cyan: "#0a7d95",
                    pink: "#b83a73", magenta: "#a81f8c", stone: "#5b5b66",
                    red: "#fc5d1c", blue: "#1f9ec6", yellow: "#946c00",
                    truegreen: "#38a721", lightblue: "#2458b8" }
    })
    function gaugeColorLabel(name) {
        switch (name) {
        case "teal": return qsTr("Teal")
        case "green": return qsTr("Light green")
        case "lime": return qsTr("Lime")
        case "cyan": return qsTr("Cyan")
        case "pink": return qsTr("Pink")
        case "magenta": return qsTr("Magenta")
        case "stone": return qsTr("Stone")
        case "red": return qsTr("Red")
        case "blue": return qsTr("Blue")
        case "yellow": return qsTr("Yellow")
        case "truegreen": return qsTr("Green")
        case "lightblue": return qsTr("Light blue")
        default: return name
        }
    }
    function isGaugeHex(value) {
        return typeof value === "string" && /^#[0-9a-f]{6}$/.test(value)
    }
    function gaugeColor(name) {
        const set = gaugePalettes[active]
        if (set === undefined)
            return ""
        if (isGaugeHex(name))
            return name
        return typeof name === "string" && Object.prototype.hasOwnProperty.call(set, name) ? set[name] : ""
    }
    function gaugeSwatch(name) {
        if (isGaugeHex(name))
            return name
        const set = gaugePalettes[active] ?? gaugePalettes[nightActive ? "dark" : active]
        return set !== undefined && Object.prototype.hasOwnProperty.call(set, name) ? set[name] : "transparent"
    }
    function gaugeContrast(hex, look) {
        const lin = v => v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
        const lum = c => 0.2126 * lin(c.r) + 0.7152 * lin(c.g) + 0.0722 * lin(c.b)
        const a = lum(Qt.color(hex)), b = lum(Qt.color(palettes[look ?? (nightActive ? "dark" : active)].surface))
        return (Math.max(a, b) + 0.05) / (Math.min(a, b) + 0.05)
    }

    function gaugeTextReadable(hex) {
        if (nightActive || palettes[active] === undefined)
            return false
        const lin = v => v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
        const lum = c => 0.2126 * lin(c.r) + 0.7152 * lin(c.g) + 0.0722 * lin(c.b)
        const a = lum(Qt.color(hex))
        return ["surface", "bg"].every(k => {
            const b = lum(Qt.color(palettes[active][k]))
            return (Math.max(a, b) + 0.05) / (Math.min(a, b) + 0.05) >= 4.5
        })
    }

    readonly property color bg:             colors.bg
    readonly property color surface:        colors.surface
    readonly property color elevated:       colors.elevated
    readonly property color elevatedLight:  colors.elevatedLight
    readonly property color outline:        colors.outline
    readonly property color primary:        colors.primary
    readonly property color textOnPrimary:      colors.textOnPrimary
    readonly property color textOnDanger:       colors.textOnDanger
    readonly property color text:           colors.text
    readonly property color textDim:        colors.textDim
    readonly property color success:        colors.success
    readonly property color warning:        colors.warning
    readonly property color danger:         colors.danger
    readonly property color info:           colors.info
    readonly property color hairline:       Qt.tint(surface, Qt.alpha(outline, 0.55))
    readonly property int radius:           4
    readonly property int radiusCard:       6

    readonly property color gaugeValue:     colors.gaugeValue
    readonly property color gaugeReadout:   colors.gaugeReadout
    readonly property color gaugeNeedle:    colors.gaugeNeedle
    readonly property color gaugeTick:      colors.gaugeTick
    readonly property color gaugeWarn:      colors.gaugeWarn
    readonly property color gaugeDanger:    colors.gaugeDanger
    readonly property color stretchPull:    colors.stretchPull
    readonly property color stretchCruise:  colors.stretchCruise
    readonly property color alertWarnFill:     colors.alertWarnFill
    readonly property color alertDangerFill:   colors.alertDangerFill
    readonly property color textOnAlertWarn:   colors.textOnAlertWarn
    readonly property color textOnAlertDanger: colors.textOnAlertDanger

    property bool dense: false
    property bool shortLayout: false
    property bool compact: false
    readonly property int spacing:          dense ? 6 : 8
    readonly property int pageMargin:       dense ? 10 : 16
    readonly property int controlHeight:    dense ? 32 : 36
    readonly property int rowHeight:        dense ? 36 : 44
    readonly property real toolBarHeight:   mobile || compact ? touchTarget : dense ? 40 : 48
    readonly property int sidebarWidth:     dense ? 150 : 220
    property FontLoader barlowRegular: FontLoader { source: "../fonts/Barlow-Regular.ttf" }
    property FontLoader barlowMedium: FontLoader { source: "../fonts/Barlow-Medium.ttf" }
    property FontLoader barlowSemiBold: FontLoader { source: "../fonts/Barlow-SemiBold.ttf" }
    property FontLoader barlowBold: FontLoader { source: "../fonts/Barlow-Bold.ttf" }
    property FontLoader barlowCondensedBold: FontLoader { source: "../fonts/BarlowSemiCondensed-Bold.ttf" }
    readonly property string fontFamily: barlowRegular.status === FontLoader.Ready ? "Barlow" : ""
    readonly property string valueFamily: barlowCondensedBold.status === FontLoader.Ready
                                          ? "Barlow Semi Condensed" : fontFamily
    readonly property var valueFeatures: ({ "tnum": 1 })

    readonly property int fontCaption:      12
    readonly property int fontBody:         14
    readonly property int fontEmphasis:     16
    readonly property int fontTitle:        20
    readonly property int fontHero:         28
    readonly property real touchTarget:     mobile || compact ? 48 * Math.max(1, 1 / zoom)
                                                              : controlHeight
    readonly property real barGap:          8 * Math.max(1, 1 / zoom)

    readonly property bool mobile: Qt.platform.os === "android" || Qt.platform.os === "ios"

    readonly property int staleMs:          Bridge.valueStaleMs

    property real zoom: 1.0
    readonly property var zoomSteps: [0.5, 0.67, 0.75, 0.8, 0.9, 1.0, 1.1, 1.25, 1.5, 1.75, 2.0]
    function clampZoom(z) {
        const v = Number(z)
        return isFinite(v) && v > 0 ? Math.max(zoomSteps[0], Math.min(zoomSteps[zoomSteps.length - 1], v))
                                    : 1.0
    }
    function stepZoom(direction) {
        if (direction > 0) {
            for (const s of zoomSteps)
                if (s > zoom + 0.001) { zoom = s; return }
        } else {
            for (let i = zoomSteps.length - 1; i >= 0; --i)
                if (zoomSteps[i] < zoom - 0.001) { zoom = zoomSteps[i]; return }
        }
    }

    property bool developerMode: false

    readonly property string monoFamily: Qt.platform.os === "windows" ? "Consolas"
                                       : Qt.platform.os === "osx" || Qt.platform.os === "ios"
                                         ? "Menlo"
                                         : "monospace"

    readonly property var seriesColors: colors.series
    readonly property var traceDashes: [[], [8, 4], [2, 3]]
    function seriesColor(row: int): color {
        return seriesColors[row % seriesColors.length]
    }
    function seriesDash(row: int): var {
        return traceDashes[Math.floor(row / seriesColors.length) % traceDashes.length]
    }
    function seriesCompareDash(row: int): var {
        return traceDashes[(Math.floor(row / seriesColors.length) + 1) % traceDashes.length]
    }

    function linkColor(state: string): color {
        switch (state) {
        case "ok":              return success
        case "quiet":
        case "refused":
        case "requests":
        case "stopped":         return warning
        case "disconnected":    return textDim
        default:                return danger
        }
    }

    function linkShortLabel(state: string): string {
        switch (state) {
        case "ok":              return qsTr("Live")
        case "fault":           return qsTr("Fault")
        case "requests":        return qsTr("Failing")
        case "quiet":           return qsTr("Quiet")
        case "refused":         return qsTr("Refused")
        case "stopped":         return qsTr("Stopped")
        case "disconnected":    return qsTr("No session")
        default:                return qsTr("Degraded")
        }
    }
    function linkLabel(state: string): string {
        switch (state) {
        case "ok":              return qsTr("Session active")
        case "fault":           return qsTr("Adapter fault")
        case "requests":        return qsTr("Requests failing")
        case "quiet":           return qsTr("Link quiet")
        case "refused":         return qsTr("Nothing to read")
        case "stopped":         return qsTr("Replay stopped")
        case "disconnected":    return qsTr("No session")
        default:                return qsTr("Link degraded")
        }
    }
}
