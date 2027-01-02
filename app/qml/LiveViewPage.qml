
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

Page {
    id: root
    background: Rectangle { color: Theme.bg }

    signal connectRequested()

    readonly property var chartWindows: [10, 30, 60, 120]
    readonly property int chartWindowS: chartWindows.includes(liveSettings.chartWindowS)
                                        ? liveSettings.chartWindowS : 30
    onChartWindowSChanged: {
        if (paused)
            viewEndMs = clampedEnd(viewEndMs)
        chart.held = null
        chart.requestPaint()
    }
    function stepWindow(direction) {
        const i = chartWindows.indexOf(chartWindowS)
        const next = Math.max(0, Math.min(chartWindows.length - 1, i + (direction > 0 ? 1 : -1)))
        liveSettings.chartWindowS = chartWindows[next]
    }
    Settings {
        id: liveSettings
        category: "live"
        property int chartWindowS: 30
        property real listShare: -1
        property bool pauseHintSeen: false
        property string views: "{}"
    }

    property alias chart: chart
    property alias panesPart: panesPart
    property alias paneMenu: paneMenu
    readonly property var viewerSettings: liveSettings
    readonly property bool phoneShape: Theme.mobile || Theme.compact
    readonly property bool panesByKey: true
    readonly property int paneCount: viewEntry !== undefined && viewEntry.count !== undefined ? viewEntry.count
                                                                                              : ChartLayout.paneMax
    readonly property int paneCap: phoneShape && !chartMaximized && !sideways ? 3 : ChartViews.viewsMaxPanes
    readonly property int paneLimit: Math.min(paneCap, paneCount)
    readonly property var recording: liveRows
    QtObject {
        id: liveRows
        property var signalList: []
    }
    property var plotted: ({})
    property var paneRanges: ({})
    property var paneBoxes: []
    property var paneMenuSignal: ({ index: -1, key: "", name: "" })
    property var paneMenuItems: []
    property string paneNote: ""
    readonly property string viewName: Bridge.connected ? vehicleKey() : ""
    readonly property var viewsBook: ChartViews.viewsParse(liveSettings.views)
    readonly property var viewEntry: viewName !== "" ? viewsBook[viewName] : undefined
    readonly property var viewAssign: viewEntry !== undefined ? viewEntry.assign : ({})
    readonly property var paneShares: viewEntry !== undefined ? viewEntry.shares : ({})
    onViewNameChanged: paneRanges = ({})
    function vehicleKey() {
        if (Bridge.vehicleLabel !== "")
            return Bridge.vehicleLabel
        const found = /[?&]profile=([^&]+)/.exec(Bridge.currentUri)
        return found ? found[1] : Bridge.currentUri
    }
    Instantiator {
        id: modelRows
        model: Bridge.signalModel
        delegate: QtObject {
            required property int row
            required property string key
            required property string name
            required property bool isText
            required property bool hidden
            required property bool subscribed
            required property bool hasValue
            readonly property bool plotted: subscribed && !isText && !hidden && hasValue
            onPlottedChanged: root.noteRows()
        }
        onObjectAdded: root.noteRows()
        onObjectRemoved: root.noteRows()
    }
    function untyped(item) {
        return item
    }
    function noteRows() {
        Qt.callLater(root.readRows)
    }
    function readRows() {
        const rows = [], marks = {}
        for (let i = 0; i < modelRows.count; ++i) {
            const r = root.untyped(modelRows.objectAt(i))
            if (r === null)
                continue
            rows.push({ index: r.row, key: r.key, name: r.name, isText: r.isText })
            if (r.plotted)
                marks[r.row] = true
        }
        liveRows.signalList = rows
        plotted = marks
    }
    ChartPanes {
        id: panesPart
        host: root
        onMaximizeRequested: root.toggleMaximized()
    }
    PaneMenu { id: paneMenu; panes: panesPart }

    property alias listShare: liveSettings.listShare
    property bool maximizedTall: false
    property bool maximizedShort: true
    readonly property bool chartMaximized: Theme.shortLayout ? maximizedShort : maximizedTall
    function toggleMaximized() {
        if (Theme.shortLayout)
            maximizedShort = !maximizedShort
        else
            maximizedTall = !maximizedTall
    }
    Shortcut {
        sequence: "F"
        enabled: root.visible && !Theme.mobile
        onActivated: root.toggleMaximized()
    }

    property var snapshot: null
    readonly property bool paused: snapshot !== null
    property double snapshotEndMs: 0     // the newest sample's session time
    property double snapshotStartMs: 0   // the oldest sample's time (<= 0)
    property double viewEndMs: 0
    property double pausedLeadMs: 0
    property double cursorMs: NaN        // the tapped time, NaN for none
    property double pausedAt: 0          // Date.now() at the pause, for its age
    property double clockNow: 0
    property bool hintShown: false
    readonly property bool startLogOffered: !(Bridge.recordingActive
        || Bridge.currentUri.toLowerCase().startsWith("replay://"))

    function pause() {
        if (paused || !Bridge.connected)
            return
        const series = Bridge.signalModel.chartData(0, 0)
        let start = Infinity, end = -Infinity
        for (const s of series) {
            if (s.samples.length < 2)
                continue
            start = Math.min(start, s.samples[0])
            end = Math.max(end, s.samples[s.samples.length - 2])
        }
        if (!isFinite(end))
            return
        const lead = Math.min(Math.max(0, liveClock.endMs() - end), staleMs)
        const kept = []
        for (const s of series) {
            const samples = []
            for (let i = 0; i + 1 < s.samples.length; i += 2)
                samples.push(s.samples[i] - end, s.samples[i + 1])
            kept.push({ row: s.row, unit: s.unit, decimals: s.decimals, samples: samples })
        }
        snapshotEndMs = end
        snapshotStartMs = start - end
        viewEndMs = lead
        pausedLeadMs = lead
        cursorMs = NaN
        pausedAt = Date.now()
        clockNow = pausedAt
        hintShown = startLogOffered && !liveSettings.pauseHintSeen
        if (hintShown) {
            liveSettings.pauseHintSeen = true
            liveSettings.setValue("pauseHintSeen", true)
        }
        snapshot = kept
        chart.requestPaint()
    }
    function resume() {
        if (!paused)
            return
        snapshot = null
        viewEndMs = 0
        pausedLeadMs = 0
        cursorMs = NaN
        hintShown = false
        chart.held = null
        chart.requestPaint()
    }
    function clampedEnd(end) {
        const least = Math.min(0, snapshotStartMs + chartWindowS * 1000)
        return Math.max(least, Math.min(pausedLeadMs, end))
    }
    function setViewEnd(end) {
        viewEndMs = clampedEnd(end)
        chart.requestPaint()
    }
    function plotWidth() {
        return chart.drawn ? chart.drawn.plotW : Math.max(1, chart.shownW)
    }
    function timeAt(x) {
        const w = chartWindowS * 1000
        const t = viewEndMs - w + (x - chart.x) / Math.max(1, plotWidth() - 1) * w
        return Math.max(viewEndMs - w, Math.min(viewEndMs, t))
    }
    function setCursor(t) {
        cursorMs = t
        chart.requestPaint()
    }
    function cursorSample(samples) {
        if (isNaN(cursorMs))
            return -1
        let lo = 0, hi = samples.length >> 1
        while (lo < hi) {
            const mid = (lo + hi) >> 1
            if (samples[mid * 2] < cursorMs) lo = mid + 1
            else hi = mid
        }
        let best = lo > 0 ? (lo - 1) * 2 : -1
        if (lo < samples.length >> 1
                && (best < 0 || Math.abs(samples[lo * 2] - cursorMs) < Math.abs(samples[best] - cursorMs)))
            best = lo * 2
        return best >= 0 && Math.abs(samples[best] - cursorMs) <= staleMs ? best : -1
    }
    function pausedSeries(widthPx) {
        const w = chartWindowS * 1000
        const t1 = viewEndMs, t0 = t1 - w
        const colMs = w / Math.max(1, widthPx)
        const out = []
        for (const s of snapshot) {
            const sp = s.samples
            const picked = []
            let col = NaN, lo = -1, hi = -1, last = -1
            const flush = () => {
                const keep = [lo, hi, last].filter((v, k, all) => all.indexOf(v) === k)
                for (const i of keep.sort((a, b) => a - b))
                    picked.push(sp[i], sp[i + 1])
            }
            let first = 0, end = sp.length >> 1
            while (first < end) {
                const mid = (first + end) >> 1
                if (sp[mid * 2] < t0) first = mid + 1
                else end = mid
            }
            for (let i = first * 2; i + 1 < sp.length; i += 2) {
                if (sp[i] > t1)
                    break
                const c = Math.floor(sp[i] / colMs)
                if (c !== col) {
                    if (!isNaN(col))
                        flush()
                    col = c
                    lo = hi = last = i
                    continue
                }
                if (sp[i + 1] < sp[lo + 1]) lo = i
                if (sp[i + 1] > sp[hi + 1]) hi = i
                last = i
            }
            if (!isNaN(col))
                flush()
            const series = { row: s.row, unit: s.unit, decimals: s.decimals, samples: picked }
            const at = cursorSample(sp)
            if (at >= 0) {
                series.labelValue = sp[at + 1]
                series.labelMs = sp[at]
            }
            out.push(series)
        }
        return out
    }
    function cursorMarks(ctx, l) {
        const w = chartWindowS * 1000
        const xOf = t => (t - (viewEndMs - w)) / w * (l.plotW - 1)
        const x = xOf(cursorMs)
        if (x < 0 || x > l.plotW)
            return
        ctx.strokeStyle = Theme.text
        ctx.lineWidth = 1
        ctx.beginPath()
        ctx.moveTo(x, l.top)
        ctx.lineTo(x, l.top + l.plotH)
        ctx.stroke()
        for (const tr of l.traces) {
            if (tr.labelMs === undefined)
                continue
            const at = xOf(tr.labelMs)
            let near = null
            for (const seg of tr.segments) {
                for (const p of seg) {
                    if (!near || Math.abs(p.x - at) < Math.abs(near.x - at))
                        near = p
                }
            }
            if (!near)
                continue
            ctx.fillStyle = Theme.seriesColor(tr.row)
            ctx.beginPath()
            ctx.arc(near.x, near.y, 3.5, 0, 2 * Math.PI)
            ctx.fill()
        }
    }
    function pausedText() {
        const line = qsTr("Paused · %1 s ago").arg(Math.max(0, Math.round((clockNow - pausedAt) / 1000)))
        if (isNaN(cursorMs))
            return line
        return line + " · " + qsTr("cursor at −%1 s")
                                  .arg(Number(-cursorMs / 1000).toLocaleString(Qt.locale(), 'f', 1))
    }
    Timer {
        interval: 1000
        repeat: true
        running: root.paused && root.visible
        onTriggered: root.clockNow = Date.now()
    }
    Shortcut {
        sequence: "Space"
        enabled: root.visible && !Theme.mobile
                 && !(root.Window.activeFocusItem !== null
                      && typeof root.Window.activeFocusItem.checkable === "boolean")
        onActivated: root.paused ? root.resume() : root.pause()
    }
    onVisibleChanged: if (!visible) resume()
    Connections {
        target: Bridge
        function onConnectedChanged() { root.resume() }
        function onUnitSystemChanged() { root.resume() }
    }
    Connections {
        target: Bridge.signalModel
        function onModelReset() { root.resume() }
    }

    property var roomPages: []
    property int ticksRev: 0
    Connections {
        target: Bridge.signalModel
        function onTicksChanged() { ++root.ticksRev }
    }
    function noRoomText() {
        const words = Bridge.roomHolders(roomPages).words
        if (!Bridge.logActive)
            return words
        const names = Bridge.signalModel.noRoomNames()
        if (names.length === 0)
            return words
        return (names.length === 1 ? qsTr("Logging 1 signal the adapter has no room for: %1: their columns stay empty.")
                                   : qsTr("Logging %1 signals the adapter has no room for: %2: their columns stay empty.")
                                         .arg(names.length))
                   .arg(names.join(qsTr(", "))) + " " + words
    }

    readonly property bool sideways: Theme.phoneLandscape
    readonly property bool filterShown: Bridge.connected && Bridge.liveSignalModel.shownCount > 0
    readonly property real listPaneWidth: Math.round(Math.min(320, width * 0.38))
    readonly property real railWidth: 2 * Theme.touchTarget + 16
    readonly property int rowHeight: sideways ? Theme.touchTarget : Theme.rowHeight
    readonly property int chartMinHeight: 120

    readonly property int staleMs: Theme.staleMs

    property var alertLevels: {
        const levels = Bridge.alertLevels, copy = {}
        for (const id in levels)
            copy[id] = levels[id]
        return copy
    }

    readonly property int minSpanUnits: 20
    readonly property var paneOpts: ({ max: paneLimit, minH: ChartLayout.paneMinH,
                                       shares: paneShares, ranges: paneRanges,
                                       assign: panesPart.assignRows(),
                                       mixedLabel: qsTr("mixed") })

    function seriesColor(row) { return Theme.seriesColor(row) }
    function seriesDash(row) { return Theme.seriesDash(row) }

    function statusText() {
        if (root.paused) return root.pausedText()
        if (Bridge.connecting) return qsTr("Connecting…")
        if (Bridge.disconnecting) return qsTr("Disconnecting…")
        if (!Bridge.connected) return qsTr("Connect a session to read live values")
        if (Bridge.liveSignalModel.shownCount === 0)
            return qsTr("This profile decodes no signals; its frames are on the Activity page")
        const unnamed = Bridge.refusedUnnamed !== "" ? " · " + Bridge.refusedUnnamed : ""
        if (Bridge.logActive)
            return (Bridge.signalModel.tickedCount === 1 ? qsTr("Logging the 1 ticked signal")
                    : qsTr("Logging the %1 ticked signals").arg(Bridge.signalModel.tickedCount)) + unnamed
        const logNote = !startLogOffered
            ? "" : (Theme.compact ? qsTr(" · Start log records them")
                                  : qsTr(" · Start log records the ticked ones"))
        if (Bridge.liveSignalModel.filter.active)
            return (Theme.compact ? qsTr("%1 of %2 shown · %3 plotted")
                                  : qsTr("Showing %1 of %2 signals · plotting %3"))
                       .arg(signalList.count).arg(Bridge.liveSignalModel.shownCount)
                       .arg(Bridge.signalModel.subscribedCount) + unnamed
                       + (Theme.compact ? "" : logNote)   // the phone's line is one line: the count first
        if (Theme.compact)
            return qsTr("%1 of %2 plotted")
                       .arg(Bridge.signalModel.subscribedCount).arg(Bridge.liveSignalModel.shownCount) + unnamed + logNote
        return qsTr("Plotting %1 of %2 signals · values update at 10 Hz")
                   .arg(Bridge.signalModel.subscribedCount).arg(Bridge.liveSignalModel.shownCount) + unnamed + logNote
    }

    function bannerText(state, episodes, errorCode) {
        switch (state) {
        case "quiet":    return qsTr("Vehicle not responding: quiet bus; check the ignition")
        case "refused":  return qsTr("Nothing left to read: the vehicle refused every request")
        case "requests": return qsTr("Requests failing: check the vehicle connection and ignition")
        case "fault":    return episodes === 1 ? qsTr("Adapter fault: 1 episode, retrying with backoff")
                                               : qsTr("Adapter fault: %1 episodes, retrying with backoff").arg(episodes)
        case "stopped":  return qsTr("Replay stopped: the recording changed after it was opened")
        default:         return qsTr("Link degraded (error %1)").arg(errorCode)
        }
    }

    function chartEmptyText() {
        if (!Bridge.connected) return qsTr("No session")
        if (Bridge.liveSignalModel.shownCount === 0) return qsTr("No decoded signals")
        if (Bridge.signalModel.subscribedCount === 0)
            return qsTr("No signals plotted; tick a row to plot it")
        return qsTr("Waiting for data…")
    }

    PageHeader {
        id: filterHeader
        parent: root.sideways ? sideFilterSlot : filterSlot
        width: parent ? parent.width : 0
        title: root.sideways ? "" : qsTr("Live signals")
        titleShrinks: Theme.compact

        SignalFilterBar {
            objectName: "liveFilter"
            Layout.fillWidth: true
            visible: root.filterShown
            filter: Bridge.liveSignalModel.filter
            codes: Bridge.liveSignalModel.groups
            modules: Bridge.liveSignalModel.modules
            askedShown: true
        }
    }

    RowLayout {
        objectName: "liveSideways"
        visible: root.sideways
        anchors.fill: parent
        anchors.margins: Theme.pageMargin
        spacing: 12

        ColumnLayout {
            objectName: "liveListPane"
            visible: !root.chartMaximized
            Layout.preferredWidth: root.listPaneWidth
            Layout.maximumWidth: root.listPaneWidth
            Layout.fillHeight: true
            spacing: Theme.spacing
            Item {
                id: sideFilterSlot
                Layout.fillWidth: true
                Layout.preferredHeight: filterHeader.implicitHeight
                visible: root.filterShown
            }
            Item {
                id: sideListSlot
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: signalList.oneRow
            }
            Item {
                id: sideNotesSlot
                Layout.fillWidth: true
                Layout.preferredHeight: listNotes.implicitHeight
                visible: listNotes.anyShown
            }
        }
        Item {
            id: chartSlot
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
        Item {
            id: sideRailSlot
            Layout.preferredWidth: root.railWidth
            Layout.fillHeight: true
        }
    }

    ColumnLayout {
        id: column
        parent: root.sideways ? chartSlot : root.contentItem
        anchors.fill: parent
        anchors.margins: root.sideways ? 0 : Theme.pageMargin
        spacing: 12

        Item {
            id: filterSlot
            visible: !root.chartMaximized && !root.sideways
            Layout.fillWidth: true
            Layout.preferredHeight: filterHeader.implicitHeight
        }

        Rectangle {
            objectName: "linkBanner"
            visible: Bridge.connected && Bridge.linkState !== "ok"
            Layout.fillWidth: true
            implicitHeight: Theme.controlHeight + 4
            radius: Theme.radius
            color: Qt.alpha(Theme.linkColor(Bridge.linkState), 0.15)

            Label {
                textFormat: Text.PlainText
                objectName: "linkBannerText"
                anchors.centerIn: parent
                text: root.bannerText(Bridge.linkState, Bridge.errorEpisodes, Bridge.linkErrorCode)
                color: Theme.linkColor(Bridge.linkState)
                font.pixelSize: Theme.fontGlance
            }
        }

        RowLayout {
            objectName: "liveStatusRow"
            visible: root.sideways
                     ? root.paused || !Bridge.connected || Bridge.liveSignalModel.shownCount === 0
                     : !root.chartMaximized || root.paused
            Layout.fillWidth: true
            spacing: Theme.spacing

            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: root.statusText()
                color: Theme.textDim
            }
            ThemedButton {
                objectName: "liveConnect"
                visible: !Bridge.connected && !Bridge.connecting && !Bridge.disconnecting
                text: qsTr("Connect…")
                onClicked: root.connectRequested()
            }
        }
        Label {
            textFormat: Text.PlainText
            objectName: "paneNote"
            visible: root.paneNote !== ""
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.danger
            text: root.paneNote
        }
        Label {
            textFormat: Text.PlainText
            objectName: "pauseHint"
            visible: root.paused && root.hintShown
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textDim
            text: qsTr("Start log records the session for the viewer")
        }

        Item {
            id: listSlot
            visible: !root.chartMaximized && !root.sideways
            readonly property real oneRow: signalList.oneRow
            readonly property real roomAbove: column.height - y - column.spacing
                                              - (hiddenNote.visible ? hiddenNote.height + column.spacing : 0)
                                              - (noRoomNote.visible ? noRoomNote.height + column.spacing : 0)
                                              - windowSlot.height - column.spacing
                                              - root.chartMinHeight
            readonly property real dragged: liveSettings.listShare < 0 ? -1
                : Math.max(oneRow, Math.min(liveSettings.listShare * column.height, roomAbove,
                                            signalList.count * root.rowHeight))

            Layout.fillWidth: true
            Layout.preferredHeight: dragged >= 0 ? dragged : signalList.count * root.rowHeight
            Layout.maximumHeight: dragged >= 0 ? dragged
                : Math.max(oneRow, Math.min(Math.max(3 * root.rowHeight, column.height * 0.55),
                                            roomAbove))
            Layout.minimumHeight: oneRow
        }
        Item {
            id: notesSlot
            visible: !root.chartMaximized && !root.sideways && listNotes.anyShown
            Layout.fillWidth: true
            Layout.preferredHeight: listNotes.implicitHeight
        }
        Item {
            id: windowSlot
            visible: !root.sideways
            Layout.fillWidth: true
            Layout.preferredHeight: windowRow.implicitHeight
        }

        Rectangle {
            objectName: "chartFrame"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: root.chartMinHeight
            color: Theme.surface
            radius: 4
            border.color: Theme.textDim
            border.width: 1

            StripChart {
                id: chart
                objectName: "chart"
                x: 4
                y: 4
                shownW: parent.width - 8
                shownH: parent.height - 8
                emptyText: root.chartEmptyText()
                moving: pan.active
                holds: true
                fetch: function(widthPx, endMs) {
                    return root.paused ? root.pausedSeries(widthPx)
                                       : Bridge.signalModel.chartData(root.chartWindowS * 1000, widthPx, endMs)
                }
                windowEnd: function() { return root.paused ? -1 : liveClock.endMs() }
                onDrawnChanged: panesPart.notePanes(drawn)
                layoutOpts: root.paused
                    ? ({ gapMs: root.staleMs, minSpanUnits: root.minSpanUnits,
                         format: NumberText.valueText,
                         span: { t0: root.viewEndMs - root.chartWindowS * 1000, t1: root.viewEndMs },
                         absolute: true,
                         caption: s => s === 0 ? qsTr("paused") : qsTr("−%1 s").arg(-s),
                         panes: root.paneOpts })
                    : ({ gapMs: root.staleMs, minSpanUnits: root.minSpanUnits,
                         format: NumberText.valueText,
                         windowMs: root.chartWindowS * 1000,
                         caption: s => s === 0 ? qsTr("now") : qsTr("−%1 s").arg(s),
                         panes: root.paneOpts })
                decorate: root.paused && !isNaN(root.cursorMs) ? root.cursorMarks : null

                Connections {
                    target: Bridge.signalModel
                    function onValuesUpdated() {
                        liveClock.seen(Bridge.signalModel.newestMs())
                        if (!root.paused)
                            chart.requestPaint()
                    }
                    function onSubscribedCountChanged() { chart.requestPaint() }
                    function onModelReset() { liveClock.reset() }
                }
                Connections {
                    function onPaintTook(tookMs) { liveClock.painted(tookMs) }
                }
                LiveClock {
                    id: liveClock
                    objectName: "liveClock"
                    active: root.visible && !root.paused && Bridge.connected && !Bridge.replayFinished
                    onFrame: chart.requestPaint()
                }
                Connections {
                    target: Bridge
                    function onConnectedChanged() {
                        chart.held = null
                        chart.requestPaint()
                    }
                }
            }
            DoubleTapHandler {
                objectName: "chartDoubleTap"
                property point lastAt: Qt.point(0, 0)
                onTapped: eventPoint => {
                    lastAt = eventPoint.position
                    if (root.paused)
                        root.setCursor(root.timeAt(eventPoint.position.x))
                }
                onLongPressed: {
                    const at = point.position
                    const labeled = panesPart.labelRowAt(at.x - chart.x, at.y - chart.y)
                    if (labeled >= 0)
                        panesPart.openPaneMenu(labeled, chart)
                }
                onDoubleTap: panesPart.doubleTapAt(lastAt.x - chart.x, lastAt.y - chart.y)
            }
            DragHandler {
                id: pan
                objectName: "chartPan"
                // trap: QML-declared handlers all count as different types, so the pan would take a label's drag
                grabPermissions: PointerHandler.CanTakeOverFromItems | PointerHandler.ApprovesTakeOverByAnything
                target: null
                yAxis.enabled: false
                property real startEnd: 0
                property bool fromPinch: false
                onActiveChanged: {
                    if (!active)
                        return
                    fromPinch = windowPinch.active || Date.now() - windowPinch.endedAt < 300
                    if (fromPinch)
                        return
                    startEnd = root.viewEndMs
                }
                onActiveTranslationChanged: {
                    if (!active || fromPinch)
                        return
                    const end = startEnd - activeTranslation.x / Math.max(1, root.plotWidth() - 1)
                                * root.chartWindowS * 1000
                    if (!root.paused) {
                        if (end >= 0)
                            return
                        root.pause()
                    }
                    if (end > 0)
                        root.resume()
                    else
                        root.setViewEnd(end)
                }
            }
            PinchHandler {
                id: windowPinch
                objectName: "chartPinch"
                target: null
                readonly property real kPinchStep: 1.35
                property real fromScale: 1
                property double endedAt: 0
                property int pane: -1
                property var startPane: null
                property real startY: 0
                onActiveChanged: {
                    fromScale = 1
                    pane = -1
                    if (!active) {
                        endedAt = Date.now()
                        return
                    }
                    const l = chart.drawn
                    const a = fingerA.point.position, b = fingerB.point.position
                    if (!l || !fingerA.active || !fingerB.active
                            || Math.abs(b.y - a.y) <= Math.abs(b.x - a.x))
                        return
                    startY = centroid.position.y - chart.y
                    const i = ChartLayout.paneAt(l, startY)
                    if (i < 0 || !l.panes[i].axis)
                        return
                    pane = i
                    startPane = Object.assign({}, l.panes[i])
                }
                onActiveScaleChanged: {
                    if (!active || activeScale <= 0)
                        return
                    if (pane >= 0) {
                        panesPart.setPaneRange(startPane.key,
                                               ChartLayout.scaledRange(startPane, startY, 1 / activeScale))
                        return
                    }
                    if (activeScale / fromScale >= kPinchStep) {
                        root.stepWindow(-1)
                        fromScale = activeScale
                    } else if (fromScale / activeScale >= kPinchStep) {
                        root.stepWindow(1)
                        fromScale = activeScale
                    }
                }
            }
            PointHandler {
                id: fingerA
                acceptedDevices: PointerDevice.TouchScreen
            }
            PointHandler {
                id: fingerB
                acceptedDevices: PointerDevice.TouchScreen
            }
            WheelHandler {
                target: null
                property int pending: 0
                onWheel: event => {
                    const dy = event.angleDelta.y
                    if (dy === 0)
                        return
                    if (event.modifiers & Qt.ControlModifier) {
                        panesPart.scalePaneAt(event.y - chart.y, Math.pow(0.8, dy / 120))
                        return
                    }
                    if ((pending > 0) !== (dy > 0))
                        pending = 0
                    pending += dy
                    while (Math.abs(pending) >= 120) {
                        const up = pending > 0
                        root.stepWindow(up ? -1 : 1)
                        pending -= up ? 120 : -120
                    }
                }
            }
            PaneHandles { panes: panesPart; chart: chart }
        }
    }

    ListView {
        id: signalList
        objectName: "signalList"
        parent: root.sideways ? sideListSlot : listSlot
        anchors.fill: parent
        readonly property bool overflows: contentHeight > height
        readonly property real oneRow: Math.min(count, 1) * root.rowHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        currentIndex: -1
        highlightFollowsCurrentItem: false
        model: Bridge.liveSignalModel

        ScrollBar.vertical: ScrollBar {
            id: listBar
            policy: signalList.overflows ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded
        }

        delegate: LiveSignalRow {
            host: root
            width: signalList.width - (signalList.overflows ? listBar.width : 0)
        }
    }

    ColumnLayout {
        id: listNotes
        readonly property bool anyShown: hiddenNote.shown
            || (Bridge.connected && Bridge.signalModel.unaskedCount > 0) || noRoomNote.text !== ""
        parent: root.sideways ? sideNotesSlot : notesSlot
        width: parent ? parent.width : 0
        spacing: column.spacing

        HiddenSignals {
            id: hiddenNote
            visible: shown
            Layout.fillWidth: true
            rowHeight: root.rowHeight
        }
        Label {
            textFormat: Text.PlainText
            id: unaskedNote
            objectName: "unaskedNote"
            visible: Bridge.connected && Bridge.signalModel.unaskedCount > 0
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textDim
            text: Bridge.logActive
                  ? (Bridge.signalModel.unaskedCount === 1
                     ? qsTr("1 signal not asked while the log runs")
                     : qsTr("%1 signals not asked while the log runs")
                           .arg(Bridge.signalModel.unaskedCount))
                  : Bridge.signalModel.unaskedCount === 1
                  ? qsTr("1 signal not asked: tick its row to ask it")
                  : qsTr("%1 signals not asked: tick a row to ask it")
                        .arg(Bridge.signalModel.unaskedCount)
        }
        Label {
            textFormat: Text.PlainText
            id: noRoomNote
            objectName: "noRoomNote"
            visible: text !== ""
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textDim
            text: Bridge.connected && Bridge.signalModel.noRoomCount > 0 && root.ticksRev >= 0
                  ? root.noRoomText() : ""
        }
    }

    GridLayout {
        id: windowRow
        objectName: "chartWindowRow"
        readonly property real touchMin: Theme.touchTarget
        readonly property bool tight: root.paused && Theme.compact && !root.sideways
        readonly property bool rail: root.sideways
        readonly property bool smallButtons: tight || (Theme.compact && !rail)
        // trap: the fullest form is sized from the texts' widths, not the buttons' own, or the choice of form feeds back into it
        function asks(button, least, most) {
            const wide = smallButtons ? Math.max(40, button.implicitContentWidth + 12)
                                      : Math.max(120, button.implicitContentWidth + 16)
            return Math.min(most, Math.max(least, wide))
        }
        readonly property real buttonsWidth: {
            let w = 0
            for (let i = 0; i < measure.count; ++i)
                w += Math.min(120, Math.max(44, Math.ceil(measure.itemAt(i).implicitWidth + 2 * (Theme.dense ? 4 : 8))))
            return w + asks(maximizeChart, 52, 72)
                     + Math.max(asks(pauseButton, Math.max(48, Theme.touchTarget), 96),
                                asks(liveButton, Math.max(48, Theme.touchTarget), 96))
        }
        readonly property real fullWidth: buttonsWidth + 6 * (root.chartWindows.length + 2)
        readonly property bool squeezed: !tight && !rail && width < fullWidth
        readonly property bool labelRoom: !tight && !rail && root.width >= 360
                                          && width >= fullWidth + windowLabel.implicitWidth
        parent: rail ? sideRailSlot : windowSlot
        width: parent ? parent.width : 0
        columns: rail ? 2 : 99
        columnSpacing: rail ? 4 : tight || squeezed ? 4 : 6
        rowSpacing: 4
        Repeater {
            id: measure
            model: root.chartWindows
            // trap: a Text like the button's contentItem, not a Label, or the measure has another font than the text
            Text {
                required property int modelData
                textFormat: Text.PlainText
                visible: false
                font.pixelSize: Theme.fontBody
                text: qsTr("%1 s").arg(modelData)
            }
        }
        Label {
            id: windowLabel
            objectName: "chartWindowLabel"
            textFormat: Text.PlainText
            visible: windowRow.labelRoom
            text: qsTr("Window")
            color: Theme.textDim
        }
        Repeater {
            model: root.chartWindows
            ThemedButton {
                required property int modelData
                Layout.fillWidth: true
                // trap: never below the text's own width, or a wider font wraps it ("120 s" on two lines)
                Layout.minimumWidth: Math.max(windowRow.rail ? Theme.touchTarget : 44,
                                              Math.ceil(implicitContentWidth + leftPadding + rightPadding))
                Layout.maximumWidth: windowRow.rail ? Number.POSITIVE_INFINITY : 120
                horizontalPadding: Theme.dense ? 4 : 8
                objectName: "chartWindow_" + modelData
                text: windowRow.tight || windowRow.squeezed ? String(modelData) : qsTr("%1 s").arg(modelData)
                checkable: true
                checked: root.chartWindowS === modelData
                Accessible.name: qsTr("Show the last %1 seconds").arg(modelData)
                onClicked: liveSettings.chartWindowS = modelData
            }
        }
        Item { Layout.fillWidth: true; visible: !windowRow.tight && !windowRow.rail }
        ThemedButton {
            id: maximizeChart
            objectName: "maximizeChart"
            text: root.chartMaximized ? qsTr("List") : qsTr("Chart")
            compact: windowRow.smallButtons
            Layout.fillWidth: windowRow.rail
            Layout.minimumWidth: windowRow.tight || windowRow.rail ? 48 : 52
            Layout.maximumWidth: windowRow.rail ? Number.POSITIVE_INFINITY : 72
            Accessible.name: root.chartMaximized ? qsTr("Show the list again")
                                                 : qsTr("Give the chart the page")
            onClicked: root.toggleMaximized()
        }
        ThemedButton {
            id: pauseButton
            objectName: "pauseButton"
            visible: !root.paused
            enabled: Bridge.connected && chart.drawn !== null
            compact: windowRow.smallButtons
            text: qsTr("Pause")
            Layout.fillWidth: windowRow.rail
            Layout.minimumWidth: Math.max(48, Theme.touchTarget)
            Layout.maximumWidth: windowRow.rail ? Number.POSITIVE_INFINITY : 96
            Accessible.name: Theme.mobile ? qsTr("Pause the chart") : qsTr("Pause the chart (Space)")
            onClicked: root.pause()
        }
        ThemedButton {
            id: liveButton
            objectName: "liveButton"
            visible: root.paused
            highlighted: true
            compact: windowRow.smallButtons
            text: qsTr("Live")
            Layout.fillWidth: windowRow.rail
            Layout.minimumWidth: Math.max(48, Theme.touchTarget)
            Layout.maximumWidth: windowRow.rail ? Number.POSITIVE_INFINITY : 96
            Accessible.name: qsTr("Follow the live values again")
            onClicked: root.resume()
        }
    }

    Item {
        objectName: "listSplitter"
        visible: listSlot.visible && signalList.count > 0
        x: column.x + listSlot.x
        y: column.y + listSlot.y + listSlot.height + (column.spacing - height) / 2
        width: listSlot.width
        height: column.spacing
        Rectangle {
            anchors.centerIn: parent
            width: 40
            height: 4
            radius: 2
            color: splitDrag.active || splitHover.hovered ? Theme.textDim : Theme.outline
        }
        HoverHandler { id: splitHover; cursorShape: Qt.SizeVerCursor }
        DragHandler {
            id: splitDrag
            target: null
            xAxis.enabled: false
            property real startHeight: 0
            onActiveChanged: if (active) startHeight = signalList.height
            onActiveTranslationChanged: {
                if (active && column.height > 0)
                    liveSettings.listShare = Math.max(0, (startHeight + activeTranslation.y)
                                                         / column.height)
            }
        }
        DoubleTapHandler { onDoubleTap: liveSettings.listShare = -1 }
    }
}
