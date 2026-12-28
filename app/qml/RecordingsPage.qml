
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import App

pragma ComponentBehavior: Bound

Page {
    id: root
    background: Rectangle { color: Theme.bg }

    property alias refreshPart: refreshPart
    property alias comparePart: comparePart
    property alias decodePart: decodePart
    property alias rowInfoPart: rowInfoPart
    property alias formatPart: formatPart
    property alias textsPart: textsPart
    property alias seriesPart: seriesPart
    property alias settle: recordingWatchers.settle
    property alias framesRefill: recordingWatchers.framesRefill
    property alias cursorsPart: cursorsPart
    property alias signalFilter: signalFilter
    property alias openPart: openPart
    property alias paneMenu: paneMenu
    property alias panesPart: panesPart
    property alias scroller: scroller
    property alias exportPanel: exportPanel
    property alias compare: recordingViews.compare
    property alias reportPart: reportPart
    property alias frameTestPart: frameTestPart
    property alias spanStatsHome: spanStatsHome
    property alias recording: recordingViews.recording
    property alias chartFrame: chartFrame
    property alias switchRowSlot: switchRowSlot
    property alias spanRowDesktop: zoomBlock.spanRowDesktop
    property alias spanRowPhone: zoomBlock.spanRowPhone
    property alias spanStatsPinned: zoomBlock.spanStatsPinned
    property alias zoomSwitchSlot: zoomBlock.zoomSwitchSlot
    property alias spanStatsBlock: spanStatsBlock
    property alias zoomHome: zoomHome
    property alias column: column
    property alias filterCount: filterCount
    property alias framesFilterPanel: viewerFrames.framesFilterPanel
    property alias viewerFrameIds: viewerFrames.viewerFrameIds
    property alias viewerFrameTable: viewerFrames.viewerFrameTable
    property alias framesHeadComponent: framesHeadComponent
    property alias idsHeadComponent: idsHeadComponent
    property alias viewFrames: recordingWatchers.viewFrames
    property alias aboutActions: aboutBlock.aboutActions
    property alias alignChoice: aboutBlock.alignChoice
    property alias aboutHome: aboutHome
    property alias compareSlot: compareSlot
    property alias topNote: topNote
    property alias guessPreview: importPanel.guessPreview
    property alias importInterface: importPanel.importInterface
    property alias importLabel: importPanel.importLabel
    property alias importDialog: recordingDialogs.importDialog
    property alias mapDialog: recordingDialogs.mapDialog
    property alias reportDialog: recordingDialogs.reportDialog
    property alias chart: chartFrame.chart
    property alias pan: chartFrame.pan
    property alias pinch: chartFrame.pinch
    property alias conditionsPanel: conditionsPanel
    property alias viewerSettings: viewerSettings

    signal replayRequested(string uri)

    property var vehicles: VehicleBook.empty()
    signal vehiclesEdited(var doc)
    readonly property var pickedVehicle: VehicleBook.picked(vehicles)
    readonly property string baselineFolder: pickedVehicle !== null ? pickedVehicle.baseline : ""
    property var baselineRow: null
    readonly property bool baselineGone: baselineFolder !== "" && baselineRow === null
    readonly property bool isBaseline: baselineFolder !== "" && recording.folder === baselineFolder
    onBaselineFolderChanged: openPart.checkBaseline()

    readonly property int recordingsListed: 20

    property url importFile: ""
    property string importFileName: ""
    property int importKind: RecordingImport.Csv
    property url importMap: ""
    property string importMapFileName: ""
    property bool importOpen: false
    property bool importGuessing: false
    readonly property bool importUsesGuess: importKind === RecordingImport.Csv
                                            && importMap.toString() === ""
                                            && guessPreview.guess !== null
    property var savedMaps: []
    property bool importAsksInterface: false
    property string importNote: ""
    property string paneNote: ""
    property bool importStopping: false
    property bool importCanceled: false
    property bool importFailed: false
    property var recordings: []
    property string openedTitle: ""
    property string openedUri: ""
    readonly property bool viewing: recording.state !== RecordingView.Closed
    readonly property bool sessionIdle: !Bridge.connected && !Bridge.connecting
                                        && !Bridge.disconnecting && !Relay.running
    readonly property string replayWhy: Relay.running ? qsTr("Stop the relay to replay")
                                      : Bridge.connected ? qsTr("Disconnect to replay") : ""
    readonly property string replayText: replayWhy !== "" ? replayWhy : qsTr("Replay")
    property bool maximizedTall: false
    property bool maximizedShort: true
    readonly property bool chartMaximized: recording.state === RecordingView.Open
                                           && (Theme.shortLayout ? maximizedShort : maximizedTall)
    readonly property bool switchInZoomRow: column.width >= 480
    readonly property bool boxFocused: root.Window.activeFocusItem !== null
                                       && root.Window.activeFocusItem.popup !== undefined
    readonly property bool cursorKeys: root.visible && recording.state === RecordingView.Open
                                       && !Theme.mobile
    readonly property bool editKeys: cursorKeys && !root.boxFocused
    RecordingKeys { id: recordingKeys; host: root }
    Settings {
        id: viewerSettings
        category: "recordings"
        property real chartHeight: -1
        property bool stripFolded: false
        property string views: "{}"
        property bool spanHintSeen: false
        property string stretchRules: "{}"
        property int stretchRulesUnits: -1
    }
    property alias chartHeight: viewerSettings.chartHeight
    property alias stripFolded: viewerSettings.stripFolded
    property alias spanHintSeen: viewerSettings.spanHintSeen
    readonly property real phoneChartFloor: 3 * ChartLayout.paneMinH + 2 * ChartLayout.paneGap
                                            + ChartLayout.top + ChartLayout.axisHCursor
                                            + ChartLayout.bottomPad + 8
    readonly property real defaultChartHeight: phoneShape ? Math.max(phoneChartFloor, scroller.height * 0.4 - 8)
                                                          : Math.max(200, scroller.height * 0.45)
    readonly property real pinnedListMin: 2 * rowHeight

    readonly property int paneCount: viewEntry !== undefined && viewEntry.count !== undefined ? viewEntry.count
                                                                                              : ChartLayout.paneMax
    readonly property int paneLimit: phoneShape && !chartMaximized ? Math.min(3, paneCount) : paneCount
    property var paneRanges: ({})
    readonly property var viewsBook: ChartViews.viewsParse(viewerSettings.views)
    readonly property string viewName: recording.state === RecordingView.Open ? panesPart.viewNameOf(recording.folder) : ""
    readonly property var viewEntry: viewName !== "" ? viewsBook[viewName] : undefined
    readonly property var viewAssign: viewEntry !== undefined ? viewEntry.assign : ({})
    readonly property var paneShares: viewEntry !== undefined ? viewEntry.shares : ({})
    readonly property bool panesByKey: recording.info.format >= 4
    property var paneMenuSignal: ({ index: -1, key: "", name: "" })
    property var paneMenuItems: []
    readonly property string paneFoldNote: {
        const l = chart.drawn
        if (!l)
            return ""
        const folded = {}
        for (const tr of l.traces) {
            const k = tr.pane !== undefined ? l.panes[tr.pane].key : ""
            if (k === "mixed" || k === "difference")
                folded[String(tr.paneKey)] = true
        }
        const n = Object.keys(folded).length
        return n === 0 ? ""
             : n === 1 ? qsTr("1 pane is folded into the last one: maximize the chart or move a signal")
                       : qsTr("%1 panes are folded into the last one: maximize the chart or move a signal").arg(n)
    }
    property var paneBoxes: []
    property real viewT0: 0
    property real viewT1: 1000
    property string detailView: "values"
    property bool decodeReopen: false
    readonly property bool framesShown: detailView === "frames"
                                        && recording.state === RecordingView.Open
                                        && recording.hasFrames
    property bool framesById: false
    property bool framesFilterOpen: false
    onViewT0Changed: cursorsPart.refillFramesSoon()
    onViewT1Changed: cursorsPart.refillFramesSoon()
    onFramesShownChanged: {
        if (framesShown)
            cursorsPart.refillFrames()
        else
            viewFrames.clear()
    }
    property real cursorMs: NaN
    readonly property bool hasCursor: !isNaN(cursorMs)
    property real cursorBMs: NaN
    readonly property bool hasCursorB: !isNaN(cursorBMs)
    readonly property bool hasSpan: hasCursor && hasCursorB && cursorMs !== cursorBMs
    readonly property real spanFromMs: Math.min(cursorMs, cursorBMs)
    readonly property real spanToMs: Math.max(cursorMs, cursorBMs)
    property bool arrowsMoveB: false
    property var readoutB: ({})
    readonly property var readoutFrom: hasSpan && cursorBMs < cursorMs ? readoutB : readout
    readonly property var readoutTo: hasSpan && cursorBMs < cursorMs ? readout : readoutB
    property var spanStats: ({})
    property int statsAsk: 0
    property bool stepsB: false
    property int stepAsk: 0
    property real stepFrom: NaN
    property var spanDots: []
    property real boxFromMs: NaN
    property real boxToMs: NaN
    readonly property var spanRows: hasSpan
        ? recording.signalList.filter(s => !s.isText && root.plotted[s.index] === true) : []
    property bool spanHintUp: false
    readonly property bool spanLineUp: recording.state === RecordingView.Open && !exportShown
                                       && (hasSpan || (spanHintUp && hasCursor))
    Timer {
        objectName: "spanHintTimer"
        interval: 6000
        running: root.spanHintUp
        onTriggered: root.spanHintUp = false
    }
    property var plotted: ({})
    property var slots: ({})
    onPlottedChanged: panesPart.reconcileSlots()
    readonly property var shownSignals: {
        const f = signalFilter
        if (!f.active)
            return recording.signalList
        const marks = f.plottedOnly ? root.plotted : ({})
        return recording.signalList.filter(s => f.matches(s.name, s.unit, s.group,
                                                          marks[s.index] === true))
    }
    property var readout: ({})
    readonly property real minSpanMs: 200
    readonly property real cursorDotR: 3.5
    readonly property bool phoneShape: Theme.mobile || Theme.compact
    readonly property real touchMin: phoneShape ? Theme.touchTarget : 0
    readonly property real rowHeight: phoneShape ? Theme.touchTarget : Theme.dense ? 36 : 40
    readonly property real segmentHeight: phoneShape ? Theme.touchTarget : 30

    readonly property bool pinnedViewer: phoneShape && !Theme.shortLayout && !chartMaximized
                                         && recording.state === RecordingView.Open && !exportShown
    readonly property bool aboutShown: pinnedViewer && detailView === "about"
    property ViewHead valuesHead: null
    property Item valuesFoot: null
    property ViewHead framesHead: null
    property ViewHead idsHead: null
    property ViewHead aboutHead: null
    readonly property ViewHead currentHead: !pinnedViewer ? null
                                      : aboutShown ? aboutHead
                                      : framesShown ? (framesById ? idsHead : framesHead)
                                      : valuesHead
    Component {
        id: framesHeadComponent
        ViewHead { role: "frames"; list: viewerFrameTable.list; host: root }
    }
    Component {
        id: idsHeadComponent
        ViewHead { role: "ids"; list: viewerFrameIds.list; host: root }
    }
    readonly property int rawRowsPerFrame: 20000
    property int rawRowsCached: 150000
    property real rowsPerSecond: 0

    readonly property bool comparing: compare.state !== RecordingView.Closed
    property string compareTitle: ""
    property bool compareOpen: false
    property bool compareAligned: false
    property real compareOffsetMs: 0
    property string compareStatus: ""
    property var comparePairs: []
    property real compareRowsPerSecond: 0
    property bool differenceShown: false
    property var difference: null
    property var differenceWanted: null
    property var differenceAsk: null
    property var differenceRefused: null
    property var compareReadout: ({})
    property string alignOn: "start"
    property string alignLabel: ""
    property string alignSignal: ""
    property string alignSignalName: ""
    property real alignLevel: NaN
    property real alignHysteresis: 0
    property var pullsHere: null
    property var pullsThere: null
    property var stretchList: null
    property bool stretchFailed: false
    property int stretchAsk: 0
    property bool bandsShown: true
    function stretchRulesNow() {
        return recording.stretchRulesIn(
            refreshPart.readRules(viewerSettings.stretchRules),
            viewerSettings.stretchRulesUnits < 0 ? Bridge.unitSystem : viewerSettings.stretchRulesUnits,
            Bridge.unitSystem)
    }
    readonly property var stretchRules: stretchRulesNow()
    property bool stretchesOpen: false
    property string rulesProblem: ""
    property var askedRules: ({})
    property int stretchUnits: 0
    property string jumpKind: ""
    property int jumpIndex: -1
    onStretchListChanged: chart.requestPaint()
    onBandsShownChanged: chart.requestPaint()
    onJumpIndexChanged: chart.requestPaint()
    property bool conditionsOpen: false
    property int conditionPick: -1
    onConditionPickChanged: chart.requestPaint()
    property bool pullsHereFailed: false
    property bool pullsThereFailed: false
    property int pullsThereAsk: 0
    property int alignPullHere: 0
    property int alignPullThere: 0
    onAlignPullHereChanged: comparePart.align()
    onAlignPullThereChanged: comparePart.align()
    onAlignOnChanged: comparePart.align()
    onAlignLabelChanged: comparePart.align()
    onAlignSignalChanged: comparePart.align()
    onAlignLevelChanged: comparePart.align()
    onAlignHysteresisChanged: comparePart.align()

    property real frameTestSeconds: 6
    property string frameTestResult: ""
    property var frameTest: null
    readonly property bool frameTesting: frameTest !== null

    RecordingFrameTest { id: frameTestPart; host: root }

    RecordingReport { id: reportPart; host: root }

    ChartPanes { id: panesPart; host: root; onMaximizeRequested: refreshPart.toggleMaximized() }

    RecordingOpen { id: openPart; host: root }

    RecordingCursors { id: cursorsPart; host: root }

    RecordingSeries { id: seriesPart; host: root }

    RecordingTexts { id: textsPart; host: root }

    RecordingFormat { id: formatPart; host: root }

    RecordingRowInfo { id: rowInfoPart; host: root }

    RecordingDecode { id: decodePart; host: root }

    RecordingCompare { id: comparePart; host: root }

    readonly property bool importReady: importKind === RecordingImport.Candump
                                        || importMap.toString() !== ""
                                        || (importUsesGuess && guessPreview.ready)

    readonly property int settleMs: 150
    readonly property real handleDropPx: 4
    property var chartFindings: recording.findings.map(f => ({ kind: f.kind, atMs: f.atMs,
                                                                lengthMs: f.lengthMs }))
    property var chartMarkers: recording.markers.map(m => ({ timeMs: m.timeMs, label: m.label }))

    readonly property var conditionList: recording.conditionSpans.map(s => ({
        key: s.key, name: s.name, level: s.level, on: s.on, fromMs: s.fromMs, toMs: s.toMs,
        heldStart: s.heldStart, openEnd: s.openEnd,
        stale: Array.from(s.stale, p => ({ fromMs: p.fromMs, toMs: p.toMs })) }))
    readonly property var conditionsByLevel: conditionList.slice()
        .sort((a, b) => (a.on ? a.level : -1) - (b.on ? b.level : -1))
    function drawConditions(ctx, y, left, right, xOf, spans) {
        const dashed = (top, origin, x0, x1) => {
            for (let x = origin + Math.max(0, Math.floor((x0 - origin) / 6)) * 6; x < x1; x += 6) {
                const a = Math.max(x, x0), b = Math.min(x + 3, x1)
                if (b > a)
                    ctx.fillRect(a, top, b - a, 4)
            }
        }
        for (const s of spans) {
            const from = xOf(s.fromMs), to = Math.max(xOf(s.toMs), from + 2)
            const x0 = Math.max(left, from), x1 = Math.min(right, to)
            if (x1 <= x0)
                continue
            const top = s.on && s.level > 0 ? y : y - 6
            ctx.fillStyle = conditionsPanel.colorOf(s)
            if (!s.on) {
                dashed(top, from, x0, x1)
                continue
            }
            let at = x0
            for (const p of s.stale) {
                const p0 = Math.max(at, xOf(p.fromMs)), p1 = Math.min(x1, xOf(p.toMs))
                if (p1 <= p0)
                    continue
                ctx.fillRect(at, top, p0 - at, 4)
                dashed(top, xOf(p.fromMs), p0, p1)
                at = p1
            }
            if (x1 > at)
                ctx.fillRect(at, top, x1 - at, 4)
        }
    }

    RecordingDialogs { id: recordingDialogs; host: root }

    SignalFilter {
        id: signalFilter
    }

    property bool exportOpen: false
    readonly property bool exportShown: exportOpen && recording.state === RecordingView.Open
                                        && !chartMaximized
    readonly property var plottedNames: recording.signalList
        .filter(s => !s.isText && root.plotted[s.index] === true).map(s => panesPart.idOf(s))
    readonly property var plottedNoValues: {
        const plotted = recording.signalList.filter(s => !s.isText && root.plotted[s.index] === true)
        return plotted.length > 0 && plotted.every(s => !reportPart.draws(s)) ? plotted.map(s => s.name) : []
    }
    property string reportNote: ""
    property bool reportFailed: false

    RecordingRefresh { id: refreshPart; host: root }

    RecordingViews { id: recordingViews; host: root }

    RecordingEvents { id: recordingEvents; host: root }

    onVisibleChanged: if (visible && !viewing) refreshPart.refresh()
    Component.onCompleted: {
        if (viewerSettings.stretchRulesUnits < 0)
            viewerSettings.stretchRulesUnits = Bridge.unitSystem
        refreshPart.refresh()
    }

    RecordingWatchers { id: recordingWatchers; host: root }

    Flickable {
        id: scroller
        objectName: "recordingsScroll"
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: root.pinnedViewer ? height
                                         : Math.max(height, column.implicitHeight + 2 * Theme.pageMargin)
        flickableDirection: Flickable.VerticalFlick
        boundsBehavior: Flickable.StopAtBounds
        interactive: !root.pinnedViewer && contentHeight > height && !pan.active && !pinch.active
        ScrollBar.vertical: ScrollBar {
            policy: scroller.contentHeight > scroller.height ? ScrollBar.AlwaysOn
                                                             : ScrollBar.AsNeeded
        }
    }

    ColumnLayout {
        id: column
        parent: scroller.contentItem
        x: Theme.pageMargin
        y: Theme.pageMargin
        width: scroller.width - 2 * Theme.pageMargin
        height: scroller.contentHeight - 2 * Theme.pageMargin
        spacing: 10

        PageHeader {
            objectName: "recordingsHeader"
            title: qsTr("Recordings")
            visible: !root.chartMaximized && !(root.viewing && Theme.compact)
            Item { Layout.fillWidth: true }
            ThemedButton {
                objectName: "importButton"
                visible: !root.viewing
                text: qsTr("Import")
                enabled: !Bridge.recordingImport.busy
                onClicked: importDialog.open()
            }
        }

        RecordingImportPanel {
            id: importPanel
            host: root
        }

        Label {
            textFormat: Text.PlainText
            objectName: "importNote"
            visible: root.importNote !== ""
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: root.importFailed ? Theme.danger
                   : root.importCanceled ? Theme.textDim : Theme.success
            text: root.importNote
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
            objectName: "recordingsHint"
            visible: !root.viewing
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textDim
            text: root.recordings.length > 0
                  ? qsTr("Newest first. Open one to look through it, or replay it as a session.")
                  : qsTr("No recordings yet. Start log, in the top bar while connected, makes one; Settings, Recording keeps every session; Import brings in another logger's file.")
        }

        RecordingBaselineGone { id: recordingBaselineGone; host: root }

        RecordingList {
            id: recordingList
            host: root
        }

        RecordingViewerTitle { id: recordingViewerTitle; host: root }

        ColumnLayout {
            id: topNote
            visible: !Theme.compact && root.reportNote !== ""
            Layout.fillWidth: true
        }

        RowLayout {
            visible: recording.state === RecordingView.Opening
            Layout.fillWidth: true
            ProgressBar {
                objectName: "openProgress"
                value: recording.progress
                Layout.fillWidth: true
            }
            ThemedButton {
                objectName: "cancelOpen"
                text: qsTr("Cancel")
                onClicked: openPart.backToList()
            }
        }

        Label {
            textFormat: Text.PlainText
            objectName: "openError"
            visible: recording.state === RecordingView.Failed
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.danger
            text: qsTr("This recording can't be opened: %1").arg(recording.error)
        }

        RecordingExportPanel {
            id: exportPanel
            objectName: "exportPanel"
            visible: root.exportShown
            Layout.fillWidth: true
            view: recording
            plottedNames: root.plottedNames
            onCloseRequested: reportPart.closeExport()
        }

        ColumnLayout {
            id: compareSlot
            objectName: "compareSlot"
            visible: root.compareOpen && recording.state === RecordingView.Open && !root.exportShown
            Layout.fillWidth: true
            spacing: Theme.spacing
        }

        StretchesPanel {
            id: stretchesPanel
            objectName: "stretchesPanel"
            visible: root.stretchesOpen && recording.state === RecordingView.Open && !root.exportShown
            Layout.fillWidth: true
            Layout.fillHeight: Theme.compact
            view: recording
            rules: root.stretchRules
            problem: root.rulesProblem
            bandsShown: root.bandsShown
            onBandsToggled: root.bandsShown = !root.bandsShown
            onApplyRequested: rules => {
                if (!comparePart.applyStretchRules(rules))
                    stretchesPanel.keepEnd()
            }
            onCloseRequested: root.stretchesOpen = false
        }
        ConditionsPanel {
            id: conditionsPanel
            objectName: "conditionsPanel"
            visible: root.conditionsOpen && recording.state === RecordingView.Open && !root.exportShown
            Layout.fillWidth: true
            Layout.fillHeight: Theme.compact
            spans: root.conditionList
            info: recording.info
            timeText: ms => formatPart.timeText(ms, true)
            lengthText: ms => formatPart.lengthText(ms)
            picked: root.conditionPick
            onShowRequested: i => cursorsPart.showCondition(i)
            onCloseRequested: root.conditionsOpen = false
        }

        ColumnLayout {
            id: jumpAbove
            visible: chartFrame.visible && !Theme.compact
            Layout.fillWidth: true
            spacing: 0
        }
        RecordingJumpRow {
            id: jumpRow
            objectName: "jumpRow"
            parent: Theme.compact ? jumpBelow : jumpAbove
            visible: chartFrame.visible
            Layout.fillWidth: true
            status: root.textsPart.jumpStatus
            statusSpoken: root.textsPart.jumpStatusSpoken
            canPreviousPull: comparePart.previousStretch("pull") >= 0
            canNextPull: comparePart.nextStretch("pull") >= 0
            canPreviousCruise: comparePart.previousStretch("cruise") >= 0
            canNextCruise: comparePart.nextStretch("cruise") >= 0
            bandsShown: root.bandsShown
            stretchesOpen: root.stretchesOpen
            conditionsShown: root.conditionList.length > 0 || recording.info.conditionEventsLost > 0
            conditionsOpen: root.conditionsOpen
            onJumpRequested: (kind, direction) => comparePart.jump(kind, direction)
            onBandsToggled: root.bandsShown = !root.bandsShown
            onStretchesToggled: {
                root.stretchesOpen = !root.stretchesOpen
                if (root.stretchesOpen)
                    root.conditionsOpen = false
            }
            onConditionsToggled: {
                root.conditionsOpen = !root.conditionsOpen
                if (root.conditionsOpen)
                    root.stretchesOpen = false
            }
        }

        RecordingChart {
            id: chartFrame
            host: root
        }

        PaneMenu { id: paneMenu; panes: panesPart }

        RecordingSplitter { id: recordingSplitter; host: root }
        ColumnLayout {
            id: jumpBelow
            visible: chartFrame.visible && Theme.compact
            Layout.fillWidth: true
            Layout.topMargin: root.phoneShape ? 8 : 0
            spacing: 0
        }

        RowLayout {
            id: switchRowSlot
            visible: root.chartMaximized && recording.hasFrames && !root.switchInZoomRow
        }

        RecordingSpanLine { id: recordingSpanLine; host: root }

        ColumnLayout {
            id: zoomHome
            visible: zoomBlock.parent === zoomHome && recording.state === RecordingView.Open
            Layout.fillWidth: true
            Layout.fillHeight: false
            RecordingZoomRow {
                id: zoomBlock
                host: root
            }
        }

        RecordingDetailRow { id: recordingDetailRow; host: root }
        RecordingFramesView {
            id: viewerFrames
            host: root
        }

        RecordingSignalRows {
            id: signalRows
            host: root
        }

        ColumnLayout {
            id: filterCountHome
            visible: filterCount.parent === filterCountHome && filterCount.shown
            Layout.fillWidth: true
            Layout.fillHeight: false
            Label {
                textFormat: Text.PlainText
                id: filterCount
                objectName: "filterCount"
                readonly property bool shown: recording.state === RecordingView.Open && signalFilter.active
                                              && !root.chartMaximized && !root.framesShown && !root.aboutShown
                parent: root.pinnedViewer && root.valuesFoot !== null ? root.valuesFoot : filterCountHome
                visible: shown
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textDim
                text: (Theme.compact ? qsTr("%1 of %2 shown · %3 plotted")
                                     : qsTr("Showing %1 of %2 signals · plotting %3"))
                      .arg(root.shownSignals.length).arg(recording.signalList.length)
                      .arg(recording.signalList.filter(s => root.plotted[s.index] === true).length)
            }
        }

        ColumnLayout {
            id: spanStatsHome
            visible: spanStatsBlock.parent === spanStatsHome && spanStatsBlock.shown
            Layout.fillWidth: true
            Layout.fillHeight: false
            RecordingSpanStats {
                id: spanStatsBlock
                host: root
            }
        }

        ColumnLayout {
            id: aboutHome
            visible: aboutBlock.parent === aboutHome && !root.pinnedViewer && !root.chartMaximized
                     && root.viewing
            Layout.fillWidth: true
            Layout.fillHeight: false
            RecordingAbout {
                id: aboutBlock
                host: root
            }
        }
        RecordingFindings {
            id: findingList
            host: root
        }

        Item {
            visible: root.viewing && !root.chartMaximized && !root.pinnedViewer
            Layout.fillHeight: true
        }
    }
}
