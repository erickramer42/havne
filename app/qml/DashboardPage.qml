
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

Page {
    id: root
    background: Rectangle { color: Theme.bg }

    readonly property bool compact: width < 600
    readonly property real margin: Theme.pageMargin
    readonly property real toolRowFull: 272
    readonly property real gap: compact ? 10 : 16
    readonly property bool joined: true
    readonly property real cellGap: joined ? 0 : gap
    readonly property real topGap: drive.driving ? 0 : phoneForm ? 12 + (sideTools ? drive.driveInsetTop : 0) : margin
    readonly property bool sideTools: phoneForm && Theme.phoneLandscape && !drive.driving && !editing
    readonly property real sideToolsWidth: 136
    readonly property Item headerSlot: sideHeaderSlot
    readonly property Item toolSlot: sideToolSlot
    readonly property Item sideBarItem: sideBar
    readonly property bool stripShown: !phoneForm && (pages.length > 1 || editing)
    readonly property bool stripMeetsPanel: !phoneForm && stripShown && panel === "" && !drive.driving
    readonly property real gridTop: stripMeetsPanel ? 0 : topGap
    readonly property real panelMargin: drive.driving ? 0 : margin
    readonly property real sideColumnWidth: 340
    property real sideCellMinWidth: 140
    readonly property real pixel: 1 / ((Screen.devicePixelRatio || 1) * Theme.zoom)
    readonly property real hairlineWidth: Math.max(1, Math.round(1 / pixel)) * pixel
    function snap(v) { return Math.round(v / pixel) * pixel }

    property string form: Theme.mobile || phoneEdit ? "phone" : "desktop"
    property bool phoneEdit: false
    readonly property real phoneFrameWidth: 384
    readonly property bool phoneSwitchShown: !Theme.mobile && editing
                                             && (phoneEdit || width >= phoneFrameWidth + 48)

    SignalHub { id: hub }
    readonly property SignalHub signalHub: hub
    readonly property var layoutStore: store
    readonly property DashHistory historyPart: history
    readonly property DashLayoutFile layoutFilePart: layoutFile
    readonly property DashAddFlow addFlowPart: addFlow
    readonly property DashEdits editsPart: edits
    readonly property DashDrive drivePart: drive
    readonly property Item topBarItem: topBar
    readonly property Item driveStatusItem: driveStatus
    readonly property Item indicatorItem: indicator

    Settings {
        id: store
        objectName: "dashStore"
        category: "dashboards"
        property string phone: ""
        property string desktop: ""
        property int phonePage: 0
        property int desktopPage: 0
        property string phoneUnread: ""
        property string desktopUnread: ""
        property bool phoneDrive: false
        property int driveHints: 0
    }
    property var vehicles: VehicleBook.empty()
    property string offlineUri: ""
    onOfflineUriChanged: if (panel === "signal" || panel === "cell") addFlow.refreshRows()
    property var pickedSets: []
    property var profileNames: ({})

    function profileOf(uri) {
        const at = uri.indexOf("?")
        let profile = ""
        for (const pair of (at < 0 ? [] : uri.slice(at + 1).split("&"))) {
            if (pair.startsWith("profile="))
                profile = pair.slice("profile=".length)
        }
        if (profile !== "")
            return profile
        const scheme = uri.slice(0, Math.max(0, uri.indexOf("://")))
        return scheme === "mock" ? "mock"
             : scheme === "replay" || scheme === "socketcan" ? "raw" : "obd2"
    }
    function profileName(profile) {
        return SessionLabel.nameIn(profileNames, profile) ?? profile
    }
    readonly property string sessionProfile: Bridge.connected ? profileOf(Bridge.currentUri) : ""
    readonly property var neededSets: {
        const needed = {}
        if (sessionProfile === "")
            return needed
        const reading = profileName(sessionProfile)
        for (const s of pickedSets) {
            if (s.profile === sessionProfile)
                continue
            const name = s.name === reading && s.variant
                         ? qsTr("variant %1").arg(s.variant) : s.name
            for (const row of Bridge.profileSignals("mock://?profile=" + s.profile)) {
                if (row.ref !== "" && needed[row.ref] === undefined)
                    needed[row.ref] = name
            }
        }
        return needed
    }
    property SettingsPage settingsHost: null
    DashNeeds {
        id: needs
        host: root
    }
    readonly property DashNeeds needsPart: needs
    function missingNote(refs, from) {
        for (const ref of refs) {
            if (neededSets[ref] !== undefined)
                return qsTr("needs %1").arg(neededSets[ref])
        }
        let listed = undefined
        for (const ref of refs) {
            const n = needs.named[ref]
            if (sessionProfile !== "" && n !== undefined && n.profile !== sessionProfile)
                return qsTr("needs %1").arg(n.name)
            if (listed === undefined && n === undefined && ref.startsWith("key:"))
                listed = needs.fromName(from, ref)
        }
        if (listed !== undefined)
            return qsTr("needs %1").arg(listed)
        if (refs.some(ref => ref.startsWith("key:")))
            return qsTr("needs a plugin")
        return qsTr("not in %1").arg(profileName(sessionProfile))
    }

    readonly property var parsed: DashboardBook.parse(storedText, form)
    property var doc: parsed.doc
    readonly property string problem: parsed.problem
    readonly property bool builtInShown: doc === parsed.doc && problem !== ""
                                         && problem !== "dropped"
    readonly property string droppedWords: droppedText(parsed.dropped)
    function droppedText(d) {
        if (!d)
            return ""
        const words = []
        if (d.pages > 0)
            words.push(d.pages === 1 ? qsTr("1 page") : qsTr("%1 pages").arg(d.pages))
        if (d.cells > 0)
            words.push(d.cells === 1 ? qsTr("1 gauge") : qsTr("%1 gauges").arg(d.cells))
        return words.join(qsTr(" and "))
    }
    readonly property var pages: doc && Array.isArray(doc.pages) ? doc.pages : []
    readonly property var pickRefs: {
        const all = []
        for (const p of pages) {
            for (const c of (Array.isArray(p.cells) ? p.cells : []))
                all.push(lookupRefs(c && Array.isArray(c.refs) ? c.refs : []))
        }
        return all
    }
    readonly property var roomPages: pages.map(p => ({
        name: String(p.name),
        cells: (Array.isArray(p.cells) ? p.cells : []).map(c => lookupRefs(c && Array.isArray(c.refs) ? c.refs : []))
    }))
    property bool problemDismissed: false
    readonly property string storedText: form === "phone" ? store.phone : store.desktop
    onStoredTextChanged: problemDismissed = false

    property bool editing: false
    property int selected: -1        // the cell edited, on the page shown
    property int selectedDigits: 4   // the selected Digits card's count
    property int selectedCount: 15   // the selected Shift lights card's lights
    property string panel: ""        // "", "cell", "add", "signal"
    property string addKind: ""      // Add's kind; "" when changing a cell's signal
    property bool changingKind: false  // the kind list picks the selected cell's kind
    property bool moreShown: false
    signal pageNameWanted()
    property bool confirmReset: false
    property int confirmExport: 0
    property bool confirmRemovePage: false
    property string presetList: ""
    property string confirmReplaceKey: ""
    property bool fileAdds: false

    property int held: -1            // the cell lifted on the page shown, -1 for none
    property int dropAt: -1          // the place a drag would drop it; -1 until it moves
    property var copied: null        // { form, cell }
    readonly property bool canPaste: copied !== null && copied.form === form
                                     && DashboardEdit.canAddCell(doc, pageIndex)

    DashHistory {
        id: history
        host: root
    }
    onFormChanged: history.clearHistory()

    function cellName(c) {
        return c && c.label ? c.label : c ? (kindNames[c.kind] ?? c.kind) : ""
    }

    readonly property var drawnKinds: ["analog", "ring", "bar", "segments", "digital",
                                       "seven-segment", "sparkline", "shift-light", "blank"]
    function kindComponent(kind) {
        return kind === "analog" ? analogKind
             : kind === "ring" ? ringKind
             : kind === "bar" ? barKind
             : kind === "digital" ? digitalKind
             : kind === "shift-light" ? shiftKind
             : kind === "segments" ? segmentsKind
             : kind === "seven-segment" ? readoutKind
             : kind === "sparkline" ? sparkKind
             : kind === "blank" ? blankKind
             : null
    }
    readonly property var peakKinds: ["analog", "ring", "bar", "segments"]
    readonly property var kindNames: ({
        "analog": qsTr("Dial"), "ring": qsTr("Ring"), "bar": qsTr("Bar"),
        "digital": qsTr("Number"), "shift-light": qsTr("Shift lights"),
        "segments": qsTr("Cells"), "seven-segment": qsTr("Digits"), "sparkline": qsTr("Sparkline"),
        "blank": qsTr("Blank")
    })
    readonly property bool phoneForm: form === "phone"
    readonly property int spanScale: phoneForm ? DashboardBook.phoneSpanScale : 1
    readonly property var newSpans: {
        const spans = {
            "analog": [1, 4], "ring": [1, 4], "bar": [2, 2], "digital": [1, 4],
            "shift-light": [12, 1], "segments": [2, 3], "seven-segment": [1, 2], "sparkline": [2, 3],
            "blank": [1, 4]
        }
        for (const k in spans)
            spans[k] = [Math.min(DashboardBook.maxColumns, spans[k][0] * spanScale),
                        spans[k][1] * spanScale]
        return spans
    }

    readonly property string formKey: form === "phone" ? "phone" : "desktop"
    readonly property var shownCells: pages[pageIndex] && Array.isArray(pages[pageIndex].cells)
                                      ? pages[pageIndex].cells : []
    readonly property var selectedCell: selected >= 0 && selected < shownCells.length
                                        ? shownCells[selected] : null
    onSelectedCellChanged: if (selectedCell === null && panel === "cell") panel = ""

    function startEditing() {
        if (panel === "needs")
            panel = ""
        editing = true
    }
    function setPhoneEdit(on) {
        if (on === phoneEdit || (on && !phoneSwitchShown))
            return
        commitTyping()
        cancelHold()
        restored = false
        phoneEdit = on
        history.showStoredLayout()
        selected = -1
        panel = ""
        addKind = ""
        confirmReset = false
        confirmExport = 0
        confirmRemovePage = false
        presetList = ""
        confirmReplaceKey = ""
        layoutFile.noteLayout("")
        history.clearHistory()
        goTo(form === "phone" ? store.phonePage : store.desktopPage)
        restored = true
    }
    function stopEditing() {
        commitTyping()
        cancelHold()
        setPhoneEdit(false)
        editing = false
        selected = -1
        panel = ""
        moreShown = false
        confirmReset = false
        confirmExport = 0
        confirmRemovePage = false
        presetList = ""
        confirmReplaceKey = ""
        layoutFile.noteLayout("")
        history.clearHistory()
    }

    function commitTyping() {
        if (!editing && panel === "")
            return
        const f = Window.activeFocusItem
        if (f !== null && (f instanceof TextInput || f instanceof TextEdit))
            f.focus = false
        // qmllint disable missing-property
        Qt.inputMethod.hide()
        // qmllint enable missing-property
    }

    function sourced(d) {
        const keyed = DashboardBook.isObject(d) && Array.isArray(d.pages)
            && d.pages.some(p => DashboardBook.isObject(p) && Array.isArray(p.cells)
                                 && p.cells.some(c => DashboardBook.keyRefs(c).length > 0 || c.from !== undefined))
        if (!keyed && (!DashboardBook.isObject(d) || d.files === undefined))
            return { doc: d, leftOut: 0 }
        return DashboardBook.withSources(d, keyed ? needs.storeFiles() : [])
    }
    function sourcedWithin(changed) {
        const r = sourced(changed)
        return r.leftOut > 0 && r.leftOut > sourced(doc).leftOut ? null : r.doc
    }
    function edit(changed, step) {
        const now = DashboardBook.serialize(doc)
        if (DashboardBook.serialize(changed) === now)
            return false
        const next = sourcedWithin(changed)
        if (next === null) {
            layoutFile.noteFilesFull(qsTr("Not changed"))
            return false
        }
        const after = DashboardBook.serialize(next)
        if (after === now)
            return false
        if (step)
            history.record(history.shownText(), after, step)
        const texts = DashboardBook.saveTexts(problem, store[formKey], next)
        if (texts.unread !== "")
            store[formKey + "Unread"] = texts.unread
        store[formKey] = texts.text
        doc = next
        return true
    }

    function carryOver(beside, has) {
        let count = 0
        for (const key of ["phone", "desktop"]) {
            const read = DashboardBook.parse(store[key], key)
            if (store[key] === "" || read.problem !== "")
                continue
            const r = DashboardBook.carryOver(read.doc, beside, has)
            if (r.count === 0)
                continue
            const next = sourced(r.doc).doc
            store[key] = DashboardBook.serialize(next)
            if (key === formKey)
                doc = next
            count += r.count
        }
        return count
    }

    DashLayoutFile {
        id: layoutFile
        host: root
    }

    function select(i) {
        commitTyping()
        selected = i
        if (!Bridge.connected && (addFlow.profileRows.length === 0 || addFlow.rowsFor !== offlineUri))
            addFlow.refreshRows()
        panel = "cell"
    }

    function cancelHold() {
        held = -1
        dropAt = -1
    }
    onDocChanged: cancelHold()

    function closePanel() {
        commitTyping()
        const shown = selected
        panel = ""
        if (!editing)
            selected = -1
        else if (shown >= 0)
            revealRequested(shown)
    }
    signal revealRequested(int cell)

    signal alertRequested(var condition)
    function alertOf(cell, name) {
        if (cell === null || cell.kind === "blank" || !Array.isArray(cell.refs) || cell.refs.length === 0)
            return null
        const o = cell.options ?? ({})
        const range = DashboardEdit.defaultRange(cell.unit ?? "")
        return ConditionBook.alertFromLevels(name, cell.refs, cell.unit ?? "", o,
                                             typeof o.from === "number" ? o.from : range.from,
                                             typeof o.to === "number" ? o.to : range.to, [])
    }
    property string alertNote: ""
    onSelectedChanged: alertNote = ""

    DashDrive {
        id: drive
        host: root
    }
    property alias driveHideMs: drive.driveHideMs
    property alias driveInsetBottom: drive.driveInsetBottom
    property alias driveInsetTop: drive.driveInsetTop
    property alias driveLogSize: drive.driveLogSize
    property alias driveLogTime: drive.driveLogTime
    property alias driveOrientation: drive.driveOrientation

    function copySelected() {
        const c = DashboardEdit.copyCell(doc, pageIndex, selected)
        if (c !== null)
            copied = { form: form, cell: c }
    }
    function pasteAfter(i) {
        if (!canPaste)
            return
        commitTyping()
        edit(DashboardEdit.pasteCell(doc, pageIndex, i, copied.cell),
             history.stepOf("", qsTr("pasted %1").arg(cellName(copied.cell)), -1, i + 1))
    }

    DashAddFlow {
        id: addFlow
        host: root
    }
    property var alertLevels: {
        const levels = Bridge.alertLevels, copy = {}
        for (const id in levels)
            copy[id] = levels[id]
        return copy
    }
    readonly property var gaugeSets: DashboardEdit.copySets(Bridge.gaugeSignals)
    function counterparts(ref) {
        return DashboardEdit.counterparts(ref, gaugeSets)
    }
    function lookupRefs(refs) {
        return DashboardEdit.lookupRefs(refs, gaugeSets)
    }
    function labelFor(row) {
        return Array.from(String(row.name)).slice(0, DashboardBook.maxLabel).join("")
    }
    function keyOfRef(ref) {
        return DashboardEdit.keyOfRef(ref, gaugeSets)
    }
    DashEdits {
        id: edits
        host: root
    }

    property int pageIndex: 0
    property bool restored: false
    function goTo(i) {
        const n = Math.max(1, pages.length)
        const to = Math.max(0, Math.min(n - 1, Math.round(i)))
        if (to !== pageIndex)
            commitTyping()
        pageIndex = to
    }
    onPagesChanged: goTo(pageIndex)
    onPageIndexChanged: {
        edits.closePresets()
        cancelHold()
        selected = -1
        panel = ""
        addKind = ""
        if (swipe.count > pageIndex && swipe.currentIndex !== pageIndex)
            swipe.setCurrentIndex(pageIndex)
        const strip = topBar.stripLoader.item as DashPageStrip
        if (strip && strip.holdsFocus())
            strip.focusTab(pageIndex)
        if (!restored) return
        if (form === "phone") store.phonePage = pageIndex
        else store.desktopPage = pageIndex
    }

    readonly property bool typing: {
        const f = Window.activeFocusItem
        return f !== null && (f instanceof TextInput || f instanceof TextEdit)
    }
    readonly property bool pageKeys: visible && form === "desktop" && pages.length > 1 && !typing
    Shortcut {
        sequence: "Left"
        enabled: root.pageKeys
        onActivated: root.goTo(root.pageIndex - 1)
    }
    Shortcut {
        sequence: "Right"
        enabled: root.pageKeys
        onActivated: root.goTo(root.pageIndex + 1)
    }
    readonly property bool undoKeys: visible && form === "desktop" && !typing && !drive.driving
    Shortcut {
        id: undoKey
        sequence: "Ctrl+Z"
        enabled: root.undoKeys && history.canUndo
        onActivated: history.undo()
    }
    Shortcut {
        id: redoKey
        sequence: "Ctrl+Shift+Z"
        enabled: root.undoKeys && history.canRedo
        onActivated: history.redo()
    }
    Shortcut {
        sequence: "Ctrl+Y"
        enabled: root.undoKeys && history.canRedo
        onActivated: history.redo()
    }

    signal sweepRequested()
    signal peaksResetRequested()

    property bool sweptThisSession: false
    property double sweptAt: 0
    property int sweepMs: 1550
    function sweepIsOn() { return Date.now() - sweptAt < sweepMs }
    function maybeSweep() {
        if (!Bridge.connected) {
            sweptThisSession = false
            sweptAt = 0
            return
        }
        if (!visible || sweptThisSession) return
        sweptThisSession = true
        sweptAt = Date.now()
        sweepRequested()
    }
    function resetPeaks() { peaksResetRequested() }
    onVisibleChanged: {
        maybeSweep()
        if (!visible) {
            drive.leaveDrive(true)
            if (!editing)
                history.clearHistory()
        }
    }
    Component.onCompleted: {
        goTo(form === "phone" ? store.phonePage : store.desktopPage)
        restored = true
        maybeSweep()
    }
    Connections {
        target: Bridge
        function onConnectedChanged() {
            if (Bridge.connected) root.resetPeaks()
            root.maybeSweep()
            if (!Bridge.connected)
                drive.leaveDrive(false)
            else if (store.phoneDrive && root.visible && !drive.isReplay(Bridge.currentUri))
                drive.enterDrive()
        }
        function onUnitSystemChanged() { root.resetPeaks() }
    }

    function systemOf(entry) {
        return entry ? entry.unitSystem : Bridge.unitSystem
    }
    function shown(unit, v, system) {
        const s = system ?? Bridge.unitSystem
        return s === 0 ? v : Bridge.displayValueIn(s, unit, v)
    }
    function shownUnit(unit, system) {
        const s = system ?? Bridge.unitSystem
        return s === 0 ? unit : Bridge.displayUnitIn(s, unit)
    }
    function stored(unit, v, system) {
        const s = system ?? Bridge.unitSystem
        return s === 0 ? v : DashboardEdit.roundStored(Bridge.decodedValueIn(s, unit, v))
    }
    function fieldText(v, places) {
        return typeof v === "number" && isFinite(v) ? String(Number(v.toFixed(places ?? 4))) : ""
    }
    function niceStep(step) {
        if (!(step > 0) || !isFinite(step)) return 1
        const p = Math.pow(10, Math.floor(Math.log(step) / Math.LN10))
        const m = step / p
        return (m < 1.5 ? 1 : m < 3.5 ? 2 : m < 7.5 ? 5 : 10) * p
    }

    DashPages {
        id: swipe
        host: root
    }
    property var connectUris: []
    property string connectVehicleUri: ""
    property var connectAdapters: []
    property var connectProfileWords: ({})
    property string connectTapped: ""
    readonly property bool connectShown: form === "phone" && !Bridge.connected && !editing
    property bool reconnectOffer: false
    signal reconnectAnswered(bool yes)
    property bool setupOffer: false
    signal setupOfferAnswered(bool yes)
    readonly property real setupOfferRoom: connectShown && setupOfferRow.visible ? setupOfferRow.height + 8 : 0
    readonly property bool headerConnects: swipe.headerConnects
    function connectFromHeader() { return swipe.connectFromHeader() }
    function showConnectRefusal(words) { swipe.showRefusal(words) }
    signal connectToUri(string uri)
    signal otherAddressRequested()
    signal logRequested()
    signal connectListShown()
    onConnectUrisChanged: connectTapped = ""
    onConnectVehicleUriChanged: connectTapped = ""
    Component { id: analogKind; AnalogGauge {} }
    Component { id: ringKind; RingGauge {} }
    Component { id: barKind; BarGauge {} }
    Component { id: digitalKind; DigitalGauge {} }
    Component { id: shiftKind; ShiftLightBar {} }
    Component { id: segmentsKind; SegmentGauge {} }
    Component { id: readoutKind; SegmentReadout {} }
    Component { id: sparkKind; SparkGauge {} }
    Component {
        id: blankKind
        GaugeBase {
            Accessible.ignored: !root.editing
            Accessible.name: root.kindNames["blank"]
            Accessible.description: ""
            Rectangle {
                objectName: "blankOutline"
                anchors.fill: parent
                visible: root.editing
                color: "transparent"
                border.color: Theme.outline
                border.width: 1
                radius: Theme.radius
            }
        }
    }

    Component { id: toolNight; NightSwitch {} }
    readonly property Component nightSwitch: toolNight

    DashDriveStatus {
        id: driveStatus
        host: root
    }

    AlertBand {
        id: driveAlertBand
        objectName: "driveAlertBand"
        visible: drive.driving && shown
        z: 2
        x: Theme.barGap
        y: driveStatus.y + driveStatus.height
        width: root.width - 2 * Theme.barGap
    }

    DashDriveSheet {
        id: driveSheet
        host: root
    }

    DashTopBar {
        id: topBar
        host: root
    }

    Rectangle {
        id: sideBar
        objectName: "dashSideTools"
        visible: root.sideTools
        z: 2
        anchors { top: parent.top; bottom: parent.bottom; right: parent.right }
        width: visible ? root.sideToolsWidth : 0
        color: Theme.surface
        Rectangle {
            anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
            width: root.hairlineWidth
            color: Theme.hairline
        }
        Flickable {
            id: sideFlick
            objectName: "dashSideToolsScroll"
            anchors.fill: parent
            anchors.leftMargin: 4
            anchors.rightMargin: 4
            clip: true
            contentWidth: width
            contentHeight: sideColumn.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {
                policy: sideFlick.contentHeight > sideFlick.height ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded
            }
            Column {
                id: sideColumn
                width: sideFlick.width
                spacing: 4
                Item {
                    id: sideHeaderSlot
                    objectName: "dashSideHeaderSlot"
                    width: parent.width
                    height: children.length > 0 ? (children[0] as Item).height : 0
                }
                Rectangle {
                    width: parent.width
                    height: root.hairlineWidth
                    color: Theme.hairline
                    visible: sideHeaderSlot.height > 0
                }
                Item {
                    id: sideToolSlot
                    objectName: "dashSideToolSlot"
                    width: parent.width
                    height: children.length > 0 ? (children[0] as Item).implicitHeight : 0
                }
            }
        }
    }

    Rectangle {
        id: undoOverlay
        z: 2
        x: swipe.x + (swipe.width - width) / 2
        anchors.bottom: swipe.bottom
        width: Math.max(0, swipe.width - 2 * root.margin)
        height: Theme.touchTarget + 8
        visible: history.undoLine !== "" && !drive.driving
        color: Theme.surface
        border.width: 1
        border.color: Theme.hairline
        radius: Theme.radiusCard
        RowLayout {
            objectName: "dashUndoLine"
            readonly property real touchMin: Theme.touchTarget
            anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter
                      leftMargin: 8; rightMargin: 8 }
            spacing: 10
            Label {
                textFormat: Text.PlainText
                objectName: "dashUndoLineText"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.text
                font.pixelSize: Theme.fontGlance
                text: history.undoLine
            }
            Label {
                textFormat: Text.PlainText
                objectName: "dashUndoLineKeys"
                visible: root.editing && root.form === "desktop"
                color: Theme.textDim
                font.pixelSize: Theme.fontGlance
                text: undoKey.nativeText + "  " + redoKey.nativeText
            }
            ThemedButton {
                objectName: "dashUndoLineUndo"
                compact: true
                visible: !root.editing
                enabled: history.canUndo
                text: qsTr("Undo")
                Accessible.name: history.canUndo ? qsTr("Undo: %1").arg(history.undoWords) : qsTr("Undo")
                onClicked: history.undo()
            }
        }
    }

    Rectangle {
        id: reconnectOffer
        objectName: "dashReconnectOffer"
        z: 2
        x: swipe.x + (swipe.width - width) / 2
        anchors.bottom: swipe.bottom
        anchors.bottomMargin: undoOverlay.visible ? undoOverlay.height + 8 : 0
        width: Math.max(0, swipe.width - 2 * root.margin)
        height: offerRow.implicitHeight + 16
        visible: root.reconnectOffer && Bridge.connected && !drive.driving && !root.editing
        color: Theme.surface
        border.width: 1
        border.color: Theme.hairline
        radius: Theme.radiusCard
        RowLayout {
            id: offerRow
            anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter
                      leftMargin: 8; rightMargin: 8 }
            spacing: 10
            Label {
                textFormat: Text.PlainText
                objectName: "dashReconnectOfferText"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.text
                font.pixelSize: Theme.fontGlance
                text: qsTr("Connect to this adapter when Havne opens?")
            }
            ThemedButton {
                objectName: "dashReconnectOfferNo"
                compact: true
                flat: true
                text: qsTr("Not now")
                onClicked: root.reconnectAnswered(false)
            }
            ThemedButton {
                objectName: "dashReconnectOfferYes"
                compact: true
                highlighted: true
                text: qsTr("Yes")
                onClicked: root.reconnectAnswered(true)
            }
        }
    }

    DashSetupOffer {
        id: setupOfferRow
        host: root
        z: 2
        x: swipe.x + (swipe.width - width) / 2
        anchors.bottom: swipe.bottom
        anchors.bottomMargin: root.setupOfferRoom > 0 ? -root.setupOfferRoom
                                                      : undoOverlay.visible ? undoOverlay.height + 8 : 0
        width: Math.max(0, swipe.width - 2 * root.margin)
        wanted: root.setupOffer
        onAnswered: yes => root.setupOfferAnswered(yes)
    }

    PageIndicator {
        id: indicator
        objectName: "dashIndicator"
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        visible: root.form === "phone" && root.pages.length > 1 && !drive.driving
        count: swipe.count
        currentIndex: swipe.currentIndex
    }
}
