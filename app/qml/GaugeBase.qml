
import QtQuick

Item {
    id: base

    property real value: 0
    property real windowHigh: value
    property real windowLow: value
    property bool hasValue: false   // false: parks at `from`, readout "—"
    property bool stale: false      // dims readouts and says so (LiveView's 3 s rule)
    property real from: 0
    property real to: 100
    property string label: ""
    property string unit: ""
    property string note: ""        // why there is no value, e.g. "not in profile"
    readonly property string shownNote: !hasValue ? note : stale ? qsTr("no new data") : ""
    TextMetrics {
        id: noteMetrics
        text: base.shownNote
        font.pixelSize: Theme.fontGlanceSmall
    }
    function noteTakesLine(titleWidth, room) {
        return !hasValue && shownNote !== "" && room - titleWidth - 10 < noteMetrics.advanceWidth
    }
    readonly property string titledNote: shownNote === "" || label === "" || shownNote.indexOf(label) >= 0
                                         ? shownNote : qsTr("%1: %2").arg(label).arg(shownNote)
    property int decimals: 0

    property real coldBelow: NaN
    property real warnFrom: NaN
    property real dangerFrom: NaN
    property real warnBelow: NaN
    property real dangerBelow: NaN
    readonly property real lowDangerEnd: isNaN(dangerBelow) ? from
                                         : Math.max(from, Math.min(to, dangerBelow))
    readonly property real lowWarnEnd: isNaN(warnBelow) ? lowDangerEnd
                                       : Math.max(lowDangerEnd, Math.min(to, warnBelow))
    readonly property bool hasDangerZone: !isNaN(dangerFrom) || !isNaN(dangerBelow)
    property color accent: Theme.gaugeValue   // normal-zone color
    property color readoutColor: Theme.gaugeReadout
    property string picked: ""
    readonly property color titleColor: !hasValue && picked !== "" && Theme.gaugeTextReadable(picked) ? picked : Theme.textDim
    property bool showPeak: false

    property int smoothingMs: 180

    readonly property real fraction: Math.max(sweepPos, fractionOf(smoothed))
    readonly property bool sweeping: sweepAnim.running
    readonly property bool inDanger: hasValue && inDangerAt(value)
    property int alertLevel: 0
    readonly property bool showsDanger: inDanger || (hasValue && alertLevel === 2)
    readonly property bool dangerSlot: hasDangerZone || alertLevel === 2
    readonly property color valueColor: valueColorWith(readoutColor)
    property string valueLabel: ""
    readonly property string valueText: hasValue ? (valueLabel !== "" ? valueLabel : format(value))
                                                 : qsTr("—")

    property real peakValue: NaN
    property real lowValue: NaN

    function fractionOf(v) { return Math.max(0, Math.min(1, (v - from) / (to - from))) }
    function format(v) { return Number(v).toLocaleString(Qt.locale(), 'f', decimals) }
    function formatScale(v) {
        const n = Number(v)
        const most = Math.abs(n) < 10 ? 2 : Math.abs(n) < 100 ? 1 : 0
        let d = 0
        while (d < most && Math.abs(n - Number(n.toFixed(d))) > 1e-9) ++d
        return n.toLocaleString(Qt.locale(), 'f', d)
    }
    function inDangerAt(v) {
        return (!isNaN(dangerFrom) && v >= dangerFrom) || (!isNaN(dangerBelow) && v < dangerBelow)
    }
    function valueColorWith(normal) {
        if (!hasValue) return Theme.textDim
        if (alertLevel === 2) return Theme.alertDangerFill
        if (alertLevel === 1) return Theme.alertWarnFill
        return zoneColor(value, normal)
    }
    function zoneColor(v, normal) {
        if (inDangerAt(v)) return Theme.gaugeDanger
        if ((!isNaN(warnFrom) && v >= warnFrom) || (!isNaN(warnBelow) && v < warnBelow))
            return Theme.gaugeWarn
        if (!isNaN(coldBelow) && v < coldBelow) return Theme.info
        return normal
    }
    function sweep() { sweepAnim.restart() }
    function resetPeaks() {
        peakValue = NaN
        lowValue = NaN
    }

    function traceExtent(samples) {
        let lo = Infinity, hi = -Infinity
        for (let i = 1; i < samples.length; i += 2) {
            const v = samples[i]
            if (!isFinite(v)) continue
            if (v < lo) lo = v
            if (v > hi) hi = v
        }
        if (lo > hi)
            return { lo: from, hi: to }
        const minSpan = (to - from) * 0.04
        if (hi - lo < minSpan) {
            const mid = (hi + lo) / 2
            lo = mid - minSpan / 2
            hi = mid + minSpan / 2
        }
        return { lo: lo, hi: hi }
    }
    function tracePieces(samples, windowMs, w, h, lo, hi) {
        const n = samples.length
        if (n < 2 || w <= 0 || windowMs <= 0)
            return []
        const newest = samples[n - 2]
        const range = hi - lo
        const pieces = []
        let piece = []
        const end = () => {
            if (piece.length === 1)
                piece.push(Qt.point(piece[0].x + (piece[0].x > w - 1 ? -1 : 1), piece[0].y))
            if (piece.length > 0)
                pieces.push(piece)
            piece = []
        }
        for (let i = 0; i < n; i += 2) {
            const v = samples[i + 1]
            if (!isFinite(v)) {
                end()
                continue
            }
            const y = range > 0 && isFinite(range) ? h - 2 - (v - lo) / range * (h - 4) : h / 2
            piece.push(Qt.point(w - (newest - samples[i]) / windowMs * w, y))
        }
        end()
        return pieces
    }

    property real smoothed: hasValue ? Math.max(from, Math.min(to, value)) : from
    Behavior on smoothed {
        NumberAnimation { duration: base.smoothingMs; easing.type: Easing.OutCubic }
    }

    property real sweepPos: 0
    property int sweepMs: 1550
    SequentialAnimation {
        id: sweepAnim
        NumberAnimation {
            target: base; property: "sweepPos"
            from: 0; to: 1; duration: base.sweepMs * 13 / 31; easing.type: Easing.InOutSine
        }
        PauseAnimation { duration: base.sweepMs * 3 / 31 }
        NumberAnimation {
            target: base; property: "sweepPos"
            to: 0; duration: base.sweepMs * 15 / 31; easing.type: Easing.InOutSine
        }
    }

    onWindowHighChanged: track()
    onWindowLowChanged: track()
    onHasValueChanged: track()
    function track() {
        if (!hasValue || stale) return
        if (isNaN(peakValue) || windowHigh > peakValue) peakValue = windowHigh
        if (isNaN(lowValue) || windowLow < lowValue) lowValue = windowLow
    }

    Accessible.role: Accessible.Indicator
    Accessible.name: hasValue ? qsTr("%1: %2 %3").arg(label).arg(valueText).arg(unit).trim()
                                + (inDanger ? qsTr(", danger") : "")
                                + (alertLevel === 2 ? qsTr(", danger alert") : alertLevel === 1 ? qsTr(", warning alert") : "")
                                + (stale ? qsTr(", no new data") : "")
                              : note !== "" ? qsTr("%1: %2").arg(label).arg(note) : label
}
