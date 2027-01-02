
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ApplicationWindow {
    id: root
    width: Theme.mobile ? Screen.desktopAvailableWidth
                        : Math.min(1280, Screen.desktopAvailableWidth - 16)
    height: Theme.mobile ? Screen.desktopAvailableHeight
                         : Math.min(800, Screen.desktopAvailableHeight - 48)
    visible: true
    title: qsTr("Havne")
    color: Theme.bg

    property string writeAsked: ""
    onClosing: close => {
        if (WriteGuard.stopForClose()) {
            close.accepted = false
            writeAsked = "quit"
        }
    }
    Connections {
        target: WriteGuard
        function onAsked(quitting) { root.writeAsked = quitting ? "quit" : "disconnect" }
        function onWritingChanged() {
            if (!WriteGuard.writing)
                root.writeAsked = ""
        }
        function onRunningChanged() {
            if (!WriteGuard.running)
                root.writeAsked = ""
        }
    }
    Binding {
        target: Bridge.operation
        property: "vinSalt"
        value: settingsView.vehicles.salt ?? ""
    }
    function recoverJournal(journal) {
        if (Bridge.connected)
            openRecover(journal.ecu)
        else
            openConnect()
    }
    function openRecover(ecu) {
        gotoPage(diagnosticsPage)
        diagnosticsView.recoverOpen(ecu)
    }

    palette.window: Theme.bg
    palette.windowText: Theme.text
    palette.base: Theme.elevated
    palette.alternateBase: Theme.surface
    palette.text: Theme.text
    palette.button: Theme.elevated
    palette.buttonText: Theme.text
    palette.brightText: Theme.text
    palette.highlight: Theme.primary
    palette.highlightedText: Theme.textOnPrimary
    palette.placeholderText: Theme.textDim
    palette.toolTipBase: Theme.elevatedLight
    palette.toolTipText: Theme.text
    palette.light: Theme.elevatedLight
    palette.midlight: Theme.elevatedLight
    palette.mid: Theme.outline
    palette.dark: Theme.textDim
    palette.shadow: "#000000"
    palette.link: Theme.info
    palette.linkVisited: Theme.info
    palette.disabled.windowText: Theme.textDim
    palette.disabled.text: Theme.textDim
    palette.disabled.buttonText: Theme.textDim

    property bool testMobile: false
    property bool driveMobile: false
    Binding { target: Theme; property: "driveMobile"; value: root.driveMobile }
    readonly property bool phoneForm: (Theme.mobile || testMobile)
                                      && Math.min(root.width, root.height) < 600
    readonly property bool isCompact: phoneForm || zoomRoot.width < 720
    readonly property bool isShort: zoomRoot.height - zoomRoot.insetTop - zoomRoot.insetBottom < 480
    Binding { target: Theme; property: "dense"; value: root.isCompact || root.isShort }
    Binding { target: Theme; property: "shortLayout"; value: root.isShort }
    Binding { target: Theme; property: "compact"; value: root.isCompact }
    Binding {
        target: Theme
        property: "phoneLandscape"
        value: root.phoneForm && root.isShort && zoomRoot.width > zoomRoot.height
    }
    readonly property bool dashSide: currentPage === dashboardPage && dashboardView.sideTools

    property var testWindowSafe: ({ left: 0, top: 0, right: 0, bottom: 0 })
    readonly property real insetTop: zoomRoot.insetTop
    readonly property real insetBottom: zoomRoot.insetBottom
    readonly property DashboardPage dashboardItem: dashboardView
    readonly property var windowSafe: {
        const s = SafeArea.margins
        const t = testWindowSafe
        return { left: Math.max(s.left, t.left), top: Math.max(s.top, t.top),
                 right: Math.max(s.right, t.right), bottom: Math.max(s.bottom, t.bottom) }
    }
    property var testInsets: ({ left: 0, top: 0, right: 0, bottom: 0 })
    readonly property var insets: {
        const s = SafeArea.margins
        const t = testInsets
        return { left: Math.max(s.left, t.left), top: Math.max(s.top, t.top),
                 right: Math.max(s.right, t.right), bottom: Math.max(s.bottom, t.bottom) }
    }
    readonly property int currentPage: stack.currentIndex

    readonly property bool driving: dashboardView.drivePart.driving
    readonly property real barsShown: dashboardView.drivePart.barsShown

    readonly property int homePage: 0
    readonly property int dashboardPage: 1
    readonly property int livePage: 2
    readonly property int diagnosticsPage: 3
    readonly property int logPage: 4
    readonly property int recordingsPage: 5
    readonly property int settingsPage: 6

    readonly property var tabs: [
        { label: qsTr("Dash"), page: dashboardPage, icon: "dashboard" },
        { label: qsTr("Live"), page: livePage, icon: "live" },
        { label: qsTr("Codes"), page: 3, icon: "diagnostics" },
        { label: qsTr("Recs"), page: recordingsPage, icon: "recordings" },
        { label: qsTr("Settings"), page: settingsPage, icon: "settings" }
    ]
    readonly property var navPages: [
        { label: qsTr("Home"), page: homePage, icon: "home" },
        { label: qsTr("Dashboard"), page: dashboardPage, icon: "dashboard" },
        { label: qsTr("Live"), page: livePage, icon: "live" },
        { label: qsTr("Diagnostics"), page: diagnosticsPage, icon: "diagnostics" },
        { label: qsTr("Activity"), page: logPage, icon: "activity" },
        { label: qsTr("Recordings"), page: recordingsPage, icon: "recordings" },
        { label: qsTr("Settings"), page: settingsPage, icon: "settings" }
    ]
    readonly property string navForm: isShort ? "drawer" : isCompact ? "bar" : "rail"
    property bool menuOpen: false
    property bool menuWide: false
    onMenuWideChanged: if (zoomRestored) uiSettings.menuWide = menuWide

    function gotoPage(index) { stack.currentIndex = index }
    function leaveHomeForTheTabs() {
        if (navForm === "bar" && stack.currentIndex === 0)
            gotoPage(dashboardPage)
    }
    onNavFormChanged: {
        menuOpen = false
        leaveHomeForTheTabs()
    }
    property int cameFrom: -1
    property int lastPage: 0
    property int cameFromBeforeLog: -1
    onCurrentPageChanged: {
        const backFromLog = lastPage === logPage && currentPage === settingsPage
                            && cameFrom === settingsPage
        if (currentPage === logPage && lastPage === settingsPage)
            cameFromBeforeLog = cameFrom
        cameFrom = backFromLog ? cameFromBeforeLog : lastPage
        lastPage = currentPage
        if (settingsView && currentPage !== logPage && currentPage !== settingsPage)
            settingsView.backLeaves = false
        if (Theme.mobile || testMobile)
            zoomRoot.forceActiveFocus()
    }
    function leaveSettings() {
        const to = cameFrom
        settingsView.backLeaves = false
        settingsView.closeShown()
        if (to >= 0)
            gotoPage(to)
    }
    property var reviewScreen: ({})
    property string reviewSha: ""
    readonly property var consentScreen: Bridge.consent.waiting
        ? JSON.parse(JSON.stringify(Bridge.consent.ask)) : reviewScreen
    readonly property bool consentOpen: consentScreen.id !== undefined
    function reviewConsent(sha) {
        const screen = Bridge.consent.screenFor(sha)
        if (screen.id === undefined)
            return
        reviewSha = sha
        reviewScreen = Object.assign(JSON.parse(JSON.stringify(screen)), {
            review: true,
            reading: (screen.again ?? "") === ""
                     && Bridge.consent.records.some(r => r.fingerprint === screen.fingerprint) })
    }
    function consentAnswer(allow) {
        if (Bridge.consent.waiting) {
            Bridge.consent.answer(allow)
            return
        }
        if (allow)
            Bridge.consent.give(reviewSha)
        reviewScreen = ({})
        reviewSha = ""
    }
    Connections {
        target: Bridge.consent
        function onAskChanged() {
            if (Bridge.consent.waiting) {
                root.reviewScreen = ({})
                root.reviewSha = ""
            }
        }
    }

    function goBack() {
        if (consentOpen) {
            consentAnswer(false)
            return true
        }
        if (menuOpen) {
            menuOpen = false
            return true
        }
        if (currentPage === dashboardPage)
            return dashboardView.drivePart.goBack()
        if (currentPage === settingsPage) {
            if (!settingsView.backLeaves)
                return settingsView.closeShown()
            leaveSettings()
            return true
        }
        if (currentPage === logPage && cameFrom >= 0) {
            gotoPage(cameFrom)
            return true
        }
        if (currentPage === recordingsPage && recordingsView.viewing) {
            recordingsView.openPart.backToList()
            return true
        }
        return false
    }
    onActiveFocusItemChanged: {
        const f = activeFocusItem
        if (active && (Theme.mobile || testMobile)
                && (f === null || f === contentItem || f.parent === null))
            zoomRoot.forceActiveFocus()
    }
    function openConnect() {
        settingsView.showAdapters()
        gotoPage(settingsPage)
    }
    function listAdapters() {
        settingsView.refreshDevices()
        Bluetooth.refresh(false)
    }
    function openLog() {
        logView.showActivityEnd()
        gotoPage(logPage)
    }
    readonly property var logBackTab: (navForm === "bar" ? tabs : navPages).find(t => t.page === cameFrom)
                                      ?? tabs[0]
    function logBack() {
        if (logBackTab.page !== cameFrom || !goBack())
            gotoPage(dashboardPage)
    }
    function openAlertDraft(condition) {
        const why = settingsView.openAlertDraft(condition)
        dashboardView.alertNote = why
        if (why === "")
            gotoPage(settingsPage)
    }
    function openConnectFromDash() {
        openConnect()
        settingsView.backLeaves = true
    }
    Connections {
        target: settingsView
        function onAutoConnected() {
            if (root.currentPage === root.dashboardPage)
                dashboardView.drivePart.enterDrive()
        }
    }
    property string replayPending: ""
    function replayKey(uri) {
        const u = String(uri).trim()
        const q = u.indexOf("?")
        return q < 0 ? u : u.substring(0, q)
    }
    function replayRecording(uri) {
        settingsView.pickRecording(uri)
        replayPending = replayKey(uri)
        settingsView.connectFromPart.requestConnect(uri)
    }
    Connections {
        target: Bridge
        function onConnectResult(uri, error) {
            const replay = root.replayPending !== "" && root.replayKey(uri) === root.replayPending
            if (error === "" && root.currentPage === root.settingsPage && settingsView.backLeaves
                    && !replay) {
                root.leaveSettings()
                return
            }
            if (!replay)
                return
            root.replayPending = ""
            if (error === "") {
                root.gotoPage(root.livePage)
                return
            }
            root.gotoPage(root.settingsPage)
            settingsView.backLeaves = true
        }
    }
    function logTimeText(ms) {
        const s = Number.isFinite(ms) ? Math.max(0, Math.floor(ms / 1000)) : 0
        const two = n => (n < 10 ? "0" : "") + n
        return s >= 3600 ? Math.floor(s / 3600) + ":" + two(Math.floor(s / 60) % 60) + ":" + two(s % 60)
                         : Math.floor(s / 60) + ":" + two(s % 60)
    }
    readonly property int logSizeShownBytes: 104858
    readonly property bool logReadoutOneLine: headerBar.row.width >= 560
    function shortStatusWord(state) {
        if (state !== "ok")
            return Theme.linkShortLabel(state)
        return Bridge.currentUri.toLowerCase().startsWith("replay://") ? qsTr("Replaying")
                                                                       : qsTr("Connected")
    }
    readonly property bool headerHasRoom: headerBar.row.width >= 720
    function logReadoutText(ms, bytes, oneLine) {
        const time = logTimeText(ms)
        const size = logSizeText(bytes)
        if (size === "")
            return time
        return oneLine ? qsTr("%1 · %2").arg(time).arg(size) : time + "\n" + size
    }
    function logSizeText(bytes) {
        return bytes >= logSizeShownBytes ? qsTr("%1 MB").arg((bytes / (1024 * 1024)).toFixed(1)) : ""
    }
    Connections {
        target: Bridge
        function onLogStopped(folder, byUser) {
            if (!byUser || root.driving)
                return
            root.gotoPage(root.recordingsPage)
            recordingsView.openPart.openFolder(folder)
        }
    }

    Settings {
        id: uiSettings
        category: "ui"
        property real zoom: 1.0
        property int unitSystem: 1
        property string flippedUnits: "[]"
        property bool developerMode: false
        property int minSweepMs: 0
        property bool menuWide: false
    }
    property bool zoomRestored: false
    Component.onCompleted: {
        if (!Theme.mobile) {
            width = width
            height = height
        }
        Theme.zoom = Theme.clampZoom(uiSettings.zoom)
        menuWide = uiSettings.menuWide
        zoomRestored = true
        Bridge.unitSystem = uiSettings.unitSystem   // anything but 0 or 1 is ignored
        try {
            const kept = JSON.parse(uiSettings.flippedUnits)
            Bridge.signalModel.setFlippedKeys(Array.isArray(kept) ? kept.map(String) : [])
        } catch (e) {
            Bridge.signalModel.setFlippedKeys([])
        }
        Theme.developerMode = uiSettings.developerMode
        Bridge.minSweepMs = uiSettings.minSweepMs   // anything but a choice is ignored
        leaveHomeForTheTabs()
        Qt.callLater(() => settingsView.setupPart.offerIfFresh())
    }
    Connections {
        target: Bridge.signalModel
        function onFlippedKeysChanged() {
            uiSettings.flippedUnits = JSON.stringify(Bridge.signalModel.flippedKeys())
        }
    }
    Connections {
        target: Bridge
        function onUnitSystemChanged() { uiSettings.unitSystem = Bridge.unitSystem }
        function onMinSweepMsChanged() { uiSettings.minSweepMs = Bridge.minSweepMs }
    }
    Connections {
        target: Theme
        function onZoomChanged() {
            uiSettings.zoom = Theme.zoom
            if (root.zoomRestored)
                zoomBadge.show()
        }
        function onDeveloperModeChanged() {
            uiSettings.developerMode = Theme.developerMode
            if (Theme.mobile && Theme.developerMode)
                displayTimer.restart()
        }
    }
    Shortcut { sequences: [StandardKey.ZoomIn, "Ctrl+="]; onActivated: Theme.stepZoom(1) }
    Shortcut { sequences: [StandardKey.ZoomOut]; onActivated: Theme.stepZoom(-1) }
    Shortcut { sequence: "Ctrl+0"; onActivated: Theme.zoom = 1 }

    function orientationName(o) {
        return o === Qt.PortraitOrientation ? "portrait"
             : o === Qt.LandscapeOrientation ? "landscape"
             : o === Qt.InvertedPortraitOrientation ? "portrait, inverted"
             : o === Qt.InvertedLandscapeOrientation ? "landscape, inverted" : "unknown"
    }
    readonly property string displayLine: "Display: " + (root.phoneForm ? "phone" : "desktop")
        + " form, " + orientationName(Screen.orientation)
    onDisplayLineChanged: if (Theme.mobile && Theme.developerMode) displayTimer.restart()
    Timer {
        id: displayTimer
        interval: 500
        onTriggered: Bridge.logEvent(root.displayLine)
    }

    component BarTouch: MouseArea {
        enabled: root.driving
        onPressed: mouse => {
            dashboardView.drivePart.barTouched()
            mouse.accepted = false
        }
    }

    Item {
        id: zoomRoot
        objectName: "zoomRoot"
        readonly property var safe: root.insets
        focus: true
        Keys.onBackPressed: event => {
            event.accepted = event.isAutoRepeat || root.goBack()
        }
        readonly property real insetTop: safe.top / Theme.zoom
        readonly property real insetBottom: safe.bottom / Theme.zoom
        readonly property var qtSafe: root.windowSafe
        x: 0
        y: -qtSafe.top
        width: parent.width / Theme.zoom
        height: (parent.height + qtSafe.top + qtSafe.bottom) / Theme.zoom
        scale: Theme.zoom
        transformOrigin: Item.TopLeft

        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            enabled: !root.consentOpen && !root.menuOpen

            Item {
                id: headerHolder
                Layout.fillWidth: true
                Layout.preferredHeight: root.driving || root.dashSide ? 0 : headerBar.height
                z: 1
                MainHeader {
                    id: headerBar
                    parent: root.dashSide ? dashboardView.headerSlot : headerHolder
                    host: root
                }
            }

            AlertBand {
                id: alertBand
                objectName: "alertBand"
                Layout.fillWidth: true
                Layout.leftMargin: Theme.barGap
                Layout.rightMargin: Theme.barGap
                Layout.topMargin: Theme.barGap
                visible: shown && !root.driving
            }

            HeldBand {
                objectName: "heldBand"
                Layout.fillWidth: true
                Layout.leftMargin: Theme.barGap
                Layout.rightMargin: Theme.barGap
                Layout.topMargin: Theme.barGap
                visible: shown
                canRecover: diagnosticsView.canOperate
                onRecoverRequested: ecu => root.openRecover(ecu)
            }

            WriteQuestion {
                objectName: "writeQuestion"
                Layout.fillWidth: true
                Layout.leftMargin: Theme.barGap
                Layout.rightMargin: Theme.barGap
                Layout.topMargin: Theme.barGap
                visible: root.writeAsked !== ""
                quitting: root.writeAsked === "quit"
                onKeepChosen: root.writeAsked = ""
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                NavRail {
                    visible: root.navForm === "rail" && !root.driving
                    Layout.fillHeight: true
                    Layout.preferredWidth: implicitWidth
                    host: root
                    pages: root.navPages
                }

                StackLayout {
                    id: stack
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    HomePage {
                        objectName: "homePage"
                        recents: settingsView.connectFromPart.connectUris
                        vehicleUri: settingsView.connectFromPart.vehicleUri
                        adapters: settingsView.connectFromPart.connectAdapters
                        profileWords: settingsView.connectFromPart.connectProfileWords
                        profileNames: settingsView.uriPart.profileNames
                        onConnectToUri: uri => settingsView.connectFromPart.connectFromList(uri)
                        onOtherAddressRequested: root.openConnectFromDash()
                        onLogRequested: root.openLog()
                        onListShown: root.listAdapters()
                        onDashboardRequested: root.gotoPage(root.dashboardPage)
                        vehicles: settingsView.vehicles
                        canRecover: diagnosticsView.canOperate
                        onRecoverRequested: j => root.recoverJournal(j)
                    }
                    Item {
                    id: dashFrame
                    objectName: "dashFrame"
                    Rectangle {
                        objectName: "dashFrameEdge"
                        visible: dashboardView.phoneEdit
                        x: dashboardView.x - 1
                        width: dashboardView.width + 2
                        height: parent.height
                        color: "transparent"
                        border.color: Theme.outline
                        border.width: 1
                        radius: Theme.radiusCard
                    }
                    DashboardPage {
                        id: dashboardView
                        objectName: "dashboardPage"
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: phoneEdit ? phoneFrameWidth : dashFrame.width
                        height: dashFrame.height
                        Binding {
                            target: Bridge
                            property: "pickGauges"
                            value: dashboardView.pickRefs
                        }
                        offlineUri: settingsView.uriPart.offlineUri
                        pickedSets: settingsView.uriPart.pickedSets
                        profileNames: settingsView.uriPart.profileNames
                        vehicles: settingsView.vehicles
                        settingsHost: settingsView
                        connectUris: settingsView.connectFromPart.connectUris
                        connectVehicleUri: settingsView.connectFromPart.vehicleUri
                        connectAdapters: settingsView.connectFromPart.connectAdapters
                        connectProfileWords: settingsView.connectFromPart.connectProfileWords
                        reconnectOffer: settingsView.connectLastOffer
                        onReconnectAnswered: yes => settingsView.setConnectLast(yes)
                        setupOffer: settingsView.setupPart.offer
                        onSetupOfferAnswered: yes => settingsView.setupPart.answerOffer(yes)
                        onConnectListShown: root.listAdapters()
                        onConnectToUri: uri => settingsView.connectFromPart.connectFromList(uri)
                        Connections {
                            target: settingsView.connectFromPart
                            function onRefusedWords(words) { dashboardView.showConnectRefusal(words) }
                        }
                        onOtherAddressRequested: root.openConnectFromDash()
                        onLogRequested: root.openLog()
                        onAlertRequested: condition => root.openAlertDraft(condition)
                        driveHideMs: settingsView.driveHideMs
                        driveOrientation: settingsView.driveOrientation
                        driveInsetTop: zoomRoot.insetTop
                        driveInsetBottom: zoomRoot.insetBottom
                        driveLogTime: root.logTimeText(Bridge.logElapsedMs)
                        driveLogSize: root.logSizeText(Bridge.logBytes)
                    }
                    }
                    LiveViewPage {
                        objectName: "livePage"
                        roomPages: dashboardView.roomPages
                        onConnectRequested: root.openConnect()
                    }
                    DiagnosticsPage {
                        id: diagnosticsView
                        objectName: "diagnosticsPage"
                        vehicles: settingsView.vehicles
                        onConnectRequested: root.openConnect()
                        onBackupsRequested: {
                            settingsView.open("advanced")
                            root.gotoPage(root.settingsPage)
                        }
                    }
                    LogPage {
                        id: logView
                        objectName: "logPage"
                        backShown: root.isCompact
                        backName: qsTr("Back to %1").arg(root.logBackTab.label)
                        onBackRequested: root.logBack()
                    }
                    RecordingsPage {
                        id: recordingsView
                        objectName: "recordingsPage"
                        vehicles: settingsView.vehicles
                        onReplayRequested: uri => root.replayRecording(uri)
                        onVehiclesEdited: doc => settingsView.saveVehicles(doc)
                    }
                    SettingsPage {
                        id: settingsView
                        objectName: "settingsPage"
                        carryGauges: (beside, has) => dashboardView.carryOver(beside, has)
                        setupLayouts: () => dashboardView.layoutFilePart.storedLayouts()
                        restoreLayouts: docs => dashboardView.layoutFilePart.restoreLayouts(docs)
                        onLogRequested: root.openLog()
                        onLeaveRequested: root.leaveSettings()
                        onReviewRequested: sha => root.reviewConsent(sha)
                        Connections {
                            target: settingsView.setupPart
                            function onSurfaced() {
                                settingsView.open("advanced")
                                root.gotoPage(root.settingsPage)
                            }
                        }
                    }
                }
            }

            MainTabBar {
                id: tabSlot
                host: root
            }
            Item {
                visible: root.navForm !== "bar" && !root.driving
                Layout.fillWidth: true
                Layout.preferredHeight: zoomRoot.insetBottom
            }
        }

        NavDrawer {
            anchors.fill: parent
            z: 15
            host: root
            pages: root.navPages
        }

        ConsentDialog {
            objectName: "consentDialog"
            anchors.fill: parent
            z: 20
            shown: root.consentOpen && !root.isCompact
            screen: root.consentScreen
            onAllowed: root.consentAnswer(true)
            onDeclined: root.consentAnswer(false)
        }
        ConsentPage {
            objectName: "consentPageView"
            anchors.fill: parent
            anchors.topMargin: zoomRoot.insetTop
            anchors.bottomMargin: zoomRoot.insetBottom
            z: 20
            shown: root.consentOpen && root.isCompact
            screen: root.consentScreen
            onAllowed: root.consentAnswer(true)
            onDeclined: root.consentAnswer(false)
        }
    }

    KeepAwake {
        mobile: root.phoneForm || root.driving
        connected: Bridge.connected
        dashShown: root.currentPage === root.dashboardPage
    }

    Rectangle {
        id: zoomBadge
        objectName: "zoomBadge"
        function show() { opacity = 1; zoomBadgeTimer.restart() }
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 24
        width: zoomBadgeLabel.implicitWidth + 32
        height: 36
        radius: Theme.radius
        color: Theme.elevatedLight
        border.color: Theme.outline
        opacity: 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 150 } }
        Label {
            textFormat: Text.PlainText
            id: zoomBadgeLabel
            anchors.centerIn: parent
            text: qsTr("Zoom %1 %").arg(Math.round(Theme.zoom * 100))
            color: Theme.text
        }
        Timer { id: zoomBadgeTimer; interval: 1200; onTriggered: zoomBadge.opacity = 0 }
    }

    property int framesThisSecond: 0
    property int framesPerSecond: 0
    Connections {
        target: root
        enabled: Theme.developerMode
        function onFrameSwapped() { root.framesThisSecond += 1 }
    }
    Timer {
        interval: 1000
        repeat: true
        running: Theme.developerMode
        onTriggered: {
            root.framesPerSecond = root.framesThisSecond
            root.framesThisSecond = 0
        }
        onRunningChanged: {
            root.framesThisSecond = 0
            root.framesPerSecond = 0
        }
    }
}
