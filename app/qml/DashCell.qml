
import QtQuick
import QtQuick.Controls

pragma ComponentBehavior: Bound

GaugeCard {
    id: card
    required property DashboardPage host
    required property var cell
    property bool later: false
    property bool shown: true
    property int pageNo: -1
    property int cellIndex: -1
    property bool released: false
    Component.onDestruction: card.released = true
    readonly property bool current: !released && pageNo === card.host.pageIndex
    readonly property bool editable: current && card.host.editing
    readonly property bool lifted: current && card.host.held === cellIndex
    readonly property bool chosen: current && card.host.selected === cellIndex
                                   && (card.host.editing || card.host.panel !== "")

    Binding {
        when: card.chosen
        target: card.host
        property: "selectedDigits"
        value: card.digits
    }
    Binding {
        when: card.chosen
        target: card.host
        property: "selectedCount"
        value: card.count
    }

    signal holdStarted(point scene)
    signal holdMoved(point scene)
    signal holdEnded(bool canceled)

    plain: (card.host.joined && !lifted) || kind === "blank"
    scale: lifted ? 1.03 : 1
    z: lifted ? 5 : 0

    function sweep() {
        if (gauge.item && kind !== "bar" && kind !== "digital"
                && kind !== "seven-segment" && kind !== "sparkline")
            (gauge.item as GaugeBase).sweep()
    }

    readonly property string kind: cell && typeof cell.kind === "string" ? cell.kind : ""
    readonly property var options: cell && cell.options ? cell.options : ({})
    readonly property string cellUnit: cell && typeof cell.unit === "string" ? cell.unit : ""
    readonly property string storedLabel: cell && typeof cell.label === "string" ? cell.label : ""
    readonly property string label: entry !== null && storedLabel === entry.name && entry.signalLabel !== ""
                                    ? entry.signalLabel : storedLabel
    readonly property SignalHub.Entry entry: card.host.signalHub.lookup(card.host.lookupRefs(cell && cell.refs ? cell.refs : []))

    readonly property bool hasValue: Bridge.connected && entry !== null && entry.hasValue
                                     && !entry.unasked
    readonly property real value: entry ? entry.value : 0
    readonly property real windowHigh: entry ? entry.windowHigh : 0
    readonly property real windowLow: entry ? entry.windowLow : 0
    readonly property var traceSource: Bridge.signalModel
    readonly property int signalId: entry ? entry.id : -1
    readonly property int alertLevel: signalId >= 0 && pageNo >= 0
                                      ? (card.host.alertLevels[String(signalId)] ?? 0) : 0
    readonly property bool stale: hasValue && entry.ageMs > Theme.staleMs
    readonly property string valueLabel: entry && entry.isEnum ? entry.label : ""

    readonly property int unitSystem: card.host.systemOf(entry)
    readonly property string expectedUnit: card.host.shownUnit(cellUnit, unitSystem)
    readonly property bool mismatch: entry !== null && entry.unit !== ""
                                     && expectedUnit !== "" && entry.unit !== expectedUnit
    readonly property string unit: entry && entry.unit !== "" ? entry.unit : expectedUnit
    readonly property int decimals: options.decimals !== undefined ? options.decimals
                                    : entry ? entry.decimals : 0

    readonly property bool needsShown: Bridge.connected && entry === null && !card.host.editing
                                       && (cell && Array.isArray(cell.refs) ? cell.refs : []).some(r => String(r).startsWith("key:"))
    readonly property string note: {
        let words = ""
        if (!Bridge.connected) words = qsTr("no session")
        else if (entry === null) words = card.host.missingNote(card.host.lookupRefs(cell && cell.refs ? cell.refs : []),
                                                                  cell ? cell.from : undefined)
        else if (entry.hidden) words = qsTr("not sent by this ECU")
        else if (entry.refusedCode !== "") words = qsTr("refused (%1)").arg(entry.refusedCode)
        else if (entry.unasked) words = qsTr("not asked")
        else if (!entry.hasValue) words = Bridge.replayFinished ? qsTr("not in this recording")
                                                                : qsTr("waiting for data")
        return words !== "" && mismatch ? qsTr("%1 (expected %2)").arg(words).arg(expectedUnit)
                                        : words
    }

    function opt(name, fallback) {
        return options[name] !== undefined ? options[name] : fallback
    }
    function zone(name) {
        return mismatch || options[name] === undefined ? NaN
                                                       : card.host.shown(cellUnit, options[name], unitSystem)
    }

    readonly property var axis: {
        let a = 0, b = 100
        let snap = false
        const d = DashboardEdit.defaultRange(cellUnit)
        const f = opt("from", d.from), t = opt("to", d.to)
        if (mismatch) {
            const lo = entry.rangeLow, hi = entry.rangeHigh
            if (isFinite(lo) && isFinite(hi) && lo < hi) {
                a = lo
                b = hi
            }
        } else {
            a = card.host.shown(cellUnit, f, unitSystem)
            b = card.host.shown(cellUnit, t, unitSystem)
            snap = kind === "analog" && unitSystem !== 0
        }
        if (!(a < b)) b = a + 1
        let major = opt("majorStep", NaN)
        if (!(major > 0) || (b - a) / major > 40)
            major = card.host.niceStep((b - a) / 8)
        if (snap) {
            const sa = a !== f ? Math.round(a / major) * major : a
            const sb = b !== t ? Math.round(b / major) * major : b
            if (sa < sb) {
                a = sa
                b = sb
            }
        }
        let minor = opt("minorStep", major / 2)
        if (!(minor > 0) || (b - a) / minor > 200)
            minor = major / 2
        return { from: a, to: b, major: major, minor: minor }
    }
    readonly property real from: axis.from
    readonly property real to: axis.to
    readonly property real majorStep: axis.major
    readonly property real minorStep: axis.minor
    readonly property real coldBelow: zone("coldBelow")
    readonly property real warnFrom: zone("warnFrom")
    readonly property real dangerFrom: zone("dangerFrom")
    readonly property real warnBelow: zone("warnBelow")
    readonly property real dangerBelow: zone("dangerBelow")
    readonly property string picked: Theme.gaugeColor(opt("color", ""))
    readonly property color accent: {
        if (picked !== "")
            return picked
        const a = opt("accent", "accent")
        return a === "success" ? Theme.success : Theme.gaugeValue
    }
    readonly property color readoutColor: picked !== "" ? picked : Theme.gaugeReadout
    readonly property color needleColor: picked !== "" ? picked : Theme.gaugeNeedle

    readonly property real labelDivisor: opt("labelDivisor", 1)
    readonly property string caption: opt("caption", label)
    readonly property string peakLabel: opt("peakLabel", qsTr("Peak"))
    readonly property bool showPeak: opt("peak", false)
    readonly property int cells: opt("cells", 24)
    readonly property real rise: opt("rise", 1.6)
    readonly property int digits: opt("digits", DashboardEdit.digitsFor(from, to, decimals))
    readonly property int windowS: opt("window", 30)
    readonly property bool vertical: opt("vertical", false)
    readonly property bool marks: opt("marks", true)
    readonly property bool showProgress: opt("progress", false)
    readonly property string description: opt("description", "")
    readonly property var scaleMarks: {
        const marks = []
        for (let i = 0; i <= 4; ++i)
            marks.push(from + (to - from) * i / 4)
        return marks
    }
    readonly property int count: opt("count", card.host.compact ? 11 : 15)
    readonly property real ledSpacing: card.host.compact ? 6 : 10

    readonly property bool drawn: gauge.sourceComponent !== null
    padding: kind === "shift-light" ? 8 : kind === "bar" ? 14 : 12

    readonly property var shared: ["value", "windowHigh", "windowLow", "hasValue", "stale",
                                   "from", "to", "label", "unit", "note", "decimals",
                                   "coldBelow", "warnFrom", "dangerFrom", "warnBelow", "dangerBelow", "accent", "readoutColor",
                                   "showPeak", "picked", "alertLevel"]
    readonly property var own: ({
        "analog": ["majorStep", "minorStep", "labelDivisor", "caption", "peakLabel",
                   "showProgress", "needleColor"],
        "bar": ["scaleMarks", "vertical", "marks"],
        "segments": ["cells", "rise"],
        "seven-segment": ["digits"],
        "sparkline": ["windowS", "shown", "traceSource", "signalId"],
        "digital": ["description", "valueLabel", "shown", "traceSource", "signalId"],
        "shift-light": ["count", "ledSpacing"]
    })

    onEntryChanged: if (gauge.item) (gauge.item as GaugeBase).resetPeaks()
    onUnitSystemChanged: if (gauge.item) (gauge.item as GaugeBase).resetPeaks()
    onUnitChanged: if (gauge.item) (gauge.item as GaugeBase).resetPeaks()

    Loader {
        id: gauge
        objectName: "gauge"
        anchors.fill: parent
        anchors.rightMargin: card.editable ? Theme.touchTarget - card.padding + 2 : 0
        active: !card.released
        asynchronous: card.later
        sourceComponent: card.host.kindComponent(card.kind)
        onLoaded: {
            const g = item
            for (const name of card.shared.concat(card.own[card.kind] ?? []))
                g[name] = Qt.binding(() => card[name])
            g.sweepMs = Qt.binding(() => card.host.sweepMs)
            if (card.host.sweepIsOn()) card.sweep()
        }
        Connections {
            target: card.host
            function onSweepRequested() { card.sweep() }
            function onPeaksResetRequested() {
                if (gauge.item) (gauge.item as GaugeBase).resetPeaks()
            }
        }
    }

    MouseArea {
        objectName: "cellTap"
        z: 1
        anchors.fill: parent
        anchors.margins: -card.padding
        enabled: card.pageNo === card.host.pageIndex && (card.kind !== "blank" || card.host.editing)
        property bool strayed: false
        property point pressedAt: Qt.point(0, 0)
        onPressed: (mouse) => {
            strayed = false
            pressedAt = Qt.point(mouse.x, mouse.y)
        }
        onClicked: {
            if (strayed)
                return
            if (card.host.drivePart.driving) {
                card.host.drivePart.driveTap()
                return
            }
            if (card.kind === "analog" && card.showPeak && gauge.item)
                (gauge.item as GaugeBase).resetPeaks()
            if (card.editable)
                card.host.select(card.cellIndex)
            else if (card.needsShown)
                card.host.needsPart.open()
        }
        onPressAndHold: (mouse) => {
            if (card.host.drivePart.driving)
                return
            if (strayed)
                mouse.accepted = false
            else
                card.holdStarted(mapToItem(null, mouse.x, mouse.y))
        }
        onPositionChanged: (mouse) => {
            if (card.lifted)
                card.holdMoved(mapToItem(null, mouse.x, mouse.y))
            else if (Math.hypot(mouse.x - pressedAt.x, mouse.y - pressedAt.y)
                     > Application.styleHints.startDragDistance)
                strayed = true
        }
        onReleased: if (card.lifted) card.holdEnded(false)
        onCanceled: if (card.lifted) card.holdEnded(true)
    }
    Loader {
        z: 2
        active: card.chosen || card.lifted
        anchors.fill: parent
        anchors.margins: -card.padding + 2
        sourceComponent: Rectangle {
            objectName: "cellSelected"
            color: "transparent"
            border.color: Theme.primary
            border.width: 2
            radius: Theme.radius
        }
    }
    Loader {
        objectName: "cellRemoveSlot"
        z: 3
        active: card.editable
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: -card.padding + 2
        width: Theme.touchTarget
        height: Theme.touchTarget
        sourceComponent: ThemedButton {
            id: removeBox
            objectName: "cellRemove"
            compact: true
            text: "\u00D7"
            Accessible.name: card.kind === "blank" ? qsTr("Remove blank cell")
                                                 : qsTr("Remove %1").arg(card.host.cellName(card.cell))
            onClicked: card.host.editsPart.removeCell(card.cellIndex)
            background: Item {
                Rectangle {
                    objectName: "cellRemoveFace"
                    anchors.centerIn: parent
                    width: 32
                    height: 32
                    radius: Theme.radius
                    color: removeBox.down ? removeBox.pressedColor
                         : removeBox.hovered ? removeBox.hoverColor
                         : removeBox.baseColor
                    border.width: removeBox.visualFocus ? 2 : 1
                    border.color: removeBox.visualFocus ? Theme.text : Theme.outline
                }
            }
            contentItem: Text {
                textFormat: Text.PlainText
                text: removeBox.text
                font.pixelSize: Theme.fontBody + 6
                font.weight: Font.DemiBold
                color: Theme.text
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }
    }

    Label {
        textFormat: Text.PlainText
        objectName: "unknownKind"
        visible: !card.drawn
        anchors.centerIn: parent
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        text: qsTr("a gauge this version of Havne doesn't have")
        color: Theme.textDim
        font.pixelSize: Theme.fontGlance
    }
}
