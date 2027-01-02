
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

Pane {
    id: page
    padding: 0
    background: Rectangle { color: Theme.bg }

    readonly property int driveHideMs: settingsDisplay.driveHideMs
    readonly property string driveOrientation: settingsDisplay.driveOrientation

    readonly property SettingsConnect connectPart: settingsConnect
    readonly property SettingsVehiclePicker vehiclePickerPart: settingsVehiclePicker
    readonly property SettingsSignals signalsPart: settingsSignals
    readonly property SettingsOwnForm ownFormPart: settingsOwnForm
    readonly property SettingsVinLookup vinLookupPart: settingsVinLookup
    readonly property SettingsProfile profilePart: settingsProfile
    readonly property SettingsSetup setupPart: settingsSetup

    readonly property int deviceRowHeight: 56
    readonly property int deviceRowsShown: 4   // the list scrolls past this

    property var j2534Devices: []

    property var serialPorts: []

    property var canInterfaces: []

    property var portNames: ({})

    property var bluetoothAdapters: Bluetooth.adapters

    property var seenVersions: ({})

    function sharedVendor(name) {
        return j2534Devices.filter(d => d.vendorName.toLowerCase() === name.toLowerCase()).length > 1
    }

    function pickedDevice(name) {
        const same = j2534Devices.filter(d => d.vendorName.toLowerCase() === name.toLowerCase())
        return same.find(d => d.architecture === "x64") || same[0] || null
    }

    function rowBase(base) {
        const pre = "j2534://"
        if (!base.startsWith(pre))
            return base
        const d = pickedDevice(base.substring(pre.length))
        return d !== null && sharedVendor(d.vendorName) ? pre + d.dllPath : base
    }

    function vendorBase(row) {
        const d = j2534Devices.find(x => "j2534://" + x.dllPath === row.base)
        return d !== undefined && pickedDevice(d.vendorName) === d ? "j2534://" + d.vendorName : ""
    }

    readonly property var devices: j2534Devices.map(d => withVersions({
            title: d.vendorName + (d.architecture ? "  (" + d.architecture + ")" : ""),
            detail: d.dllPath,
            kind: qsTr("J2534 adapter"),
            base: "j2534://" + (sharedVendor(d.vendorName) ? d.dllPath : d.vendorName)
        })).concat(serialPorts.map(p => withVersions({
            title: portNames[p.name] !== undefined ? qsTr("%1, %2").arg(p.name).arg(portNames[p.name]) : p.name,
            detail: p.device !== "" ? qsTr("Serial port, for elm327:// · %1").arg(p.device)
                                    : qsTr("Serial port, for elm327://"),
            kind: qsTr("Serial port"),
            base: "elm327://" + p.name
        }))).concat(canInterfaces.map(c => withVersions({
            title: c.name,
            detail: canDetail(c),
            kind: qsTr("CAN interface"),
            base: "socketcan://" + c.name
        }))).concat(bluetoothAdapters.map(a => withVersions({
            title: a.name !== "" ? a.name : a.address,
            detail: a.kind === "ble" ? qsTr("Bluetooth LE · %1").arg(a.address)
                                     : qsTr("Bluetooth, paired · %1").arg(a.address),
            kind: a.kind === "ble" ? qsTr("Bluetooth LE") : qsTr("Bluetooth"),
            base: "elm327://" + a.kind + ":" + a.address,
            other: a.other === true,
            likely: a.likely,
            rssi: a.rssi
        })))

    readonly property int devicesShown: devices.filter(d => d.other !== true).length

    property bool devicesOtherOpen: false
    function deviceRecentIndex(d) {
        return connectFrom.recentUris.findIndex(u => VehicleBook.deviceKey(u.split("?")[0]) === VehicleBook.deviceKey(d.base))
    }
    function deviceAddress(d) {
        const i = deviceRecentIndex(d)
        return i < 0 ? d.base : connectFrom.recentUris[i].split("?")[0]
    }
    readonly property bool devicesHaveRecent: devices.some(d => deviceRecentIndex(d) >= 0)
    function deviceFolded(d) {
        return deviceRecentIndex(d) < 0 && (devicesHaveRecent || d.other === true || d.likely === false)
    }
    function strongerFirst(list) {
        const known = r => typeof r.rssi === "number" && r.rssi < 0
        const byStrength = list.filter(known).sort((a, b) => b.rssi - a.rssi)
        let next = 0
        return list.map(r => known(r) ? byStrength[next++] : r)
    }
    function recentFirst(list) {
        return list.map((d, i) => ({ d: d, i: i, r: deviceRecentIndex(d) }))
            .sort((a, b) => a.r !== b.r ? a.r - b.r : a.i - b.i).map(x => x.d)
    }
    readonly property var deviceRowsFirst: {
        const shown = devices.filter(d => !deviceFolded(d))
        return devicesHaveRecent ? recentFirst(shown) : strongerFirst(shown)
    }
    readonly property var deviceRowsFolded: devices.filter(d => deviceFolded(d))
    readonly property bool devicesOtherHeld: deviceRowsFolded.some(d => isChosen(d.base))
    readonly property bool devicesOtherShown: devicesOtherOpen || devicesOtherHeld
    readonly property var deviceRows: devicesOtherShown ? deviceRowsFirst.concat(deviceRowsFolded) : deviceRowsFirst

    function canDetail(c) {
        if (c.kind === "vcan")
            return c.up ? qsTr("Virtual CAN bus, for socketcan://")
                        : qsTr("Virtual CAN bus, down: sudo ip link set %1 up").arg(c.name)
        const modes = c.modes || []
        const offers = m => !c.modesKnown || (c.modesSupported || []).indexOf(m) >= 0
        const listens = offers("listen-only")
        const sends = offers("one-shot")
        if (!listens && !sends)
            return qsTr("CAN interface: its driver offers neither listen-only nor one-shot mode, which socketcan:// needs")
        if (!c.up) {
            if (!sends)
                return qsTr("CAN interface, down: bring it up listen-only with ip link (its driver offers no one-shot mode, so it only listens)")
            if (!listens)
                return qsTr("CAN interface, down: bring it up one-shot with ip link (its driver offers no listen-only mode, so it only sends requests)")
            return qsTr("CAN interface, down: bring it up with ip link, listen-only to listen or one-shot to send requests")
        }
        const state = c.state && c.state !== "error-active" ? qsTr(", %1").arg(c.state) : ""
        if (modes.indexOf("listen-only") >= 0)
            return qsTr("CAN interface, listen-only at %1 bit/s%2, for listening").arg(c.bitrate).arg(state)
        if (modes.indexOf("one-shot") >= 0)
            return qsTr("CAN interface, one-shot at %1 bit/s%2, for requests").arg(c.bitrate).arg(state)
        if (!sends)
            return qsTr("CAN interface at %1 bit/s%2, not listen-only: its driver offers no one-shot mode, so bring it up listen-only to listen").arg(c.bitrate).arg(state)
        return qsTr("CAN interface at %1 bit/s%2, neither listen-only nor one-shot: socketcan:// refuses it until it is one").arg(c.bitrate).arg(state)
    }

    function byteText(n) {
        if (n < 1024)
            return qsTr("%1 B").arg(n)
        if (n < 1024 * 1024)
            return qsTr("%1 KB").arg((n / 1024).toFixed(1))
        return qsTr("%1 MB").arg((n / (1024 * 1024)).toFixed(1))
    }

    function withVersions(row) {
        row.versions = page.seenVersions[VehicleBook.deviceKey(row.base)] || page.seenVersions[row.base]
                       || page.seenVersions[vendorBase(row)] || ""
        return row
    }

    function rememberVersions(uri, versions) {
        if (versions === "")
            return
        const base = VehicleBook.deviceKey(rowBase(uriCompose.splitUri(uri).base))
        if (seenVersions[base] === versions)
            return
        const next = Object.assign({}, seenVersions)
        next[base] = versions
        seenVersions = next
        sessionSettings.adapterVersions = JSON.stringify(next)
    }

    property var vehicles: VehicleBook.empty()
    property var carryGauges: null
    property var setupLayouts: null
    property var restoreLayouts: null
    readonly property var pickedVehicle: VehicleBook.picked(vehicles)
    readonly property bool bookLater: VehicleBook.isLater(vehicles)
    property string confirming: ""
    property bool plottedApplied: false
    readonly property string typedLabel: settingsVehiclePicker.vehicleLabelField.text.trim()
    readonly property string newLabel: typedLabel !== "" ? typedLabel
                                                         : VehicleBook.defaultNewLabel(vehicles)
    readonly property string copyLabel: typedLabel !== "" || pickedVehicle === null
                                        ? typedLabel
                                        : VehicleBook.defaultCopyLabel(vehicles, pickedVehicle.label)

    function saveVehicles(doc) {
        if (bookLater)
            return
        vehicles = doc
        vehicleStore.book = VehicleBook.serialize(doc)
        Bridge.vehicleLabel = pickedVehicle !== null ? pickedVehicle.label : ""
    }

    SettingsPicks { id: picker; host: page }

    readonly property SettingsPicks picksPart: picker

    SettingsImport { id: importer; host: page }

    readonly property SettingsImport importPart: importer

    SettingsRowActions { id: rowActions; host: page }

    readonly property SettingsRowActions rowActionsPart: rowActions

    SettingsOwn { id: own; host: page }

    readonly property SettingsOwn ownPart: own

    readonly property var ownPlace: pickedVehicle === null || pickedVehicle.own === "" ? null
        : picker.placeOf(pickedVehicle.own)

    readonly property var ownFile: {
        if (ownPlace === null)
            return null
        const r = Bridge.pluginVariantText(ownPlace.plugin.sha256, ownPlace.variant)
        return r.ok ? SignalForm.parseFile(r.text) : null
    }

    readonly property var ownSignals: ownFile === null ? [] : ownFile.signals

    property string pageKey: ""    // "" is the list, on a phone
    readonly property bool twoPane: width >= 900
    readonly property string shownKey: twoPane && pageKey === "" ? "connection" : pageKey
    readonly property var pageList: [
        { key: "connection", title: qsTr("Connection"),
          summary: (devicesShown === 0 ? qsTr("none found") : qsTr("%1 found").arg(devicesShown))
                   + " · " + profileLabel() },
        { key: "vehicle", title: qsTr("Vehicle"),
          summary: (pickedVehicle !== null ? pickedVehicle.label : qsTr("None"))
                   + (vehicles.list.length > 0 ? qsTr(" · %1 saved").arg(vehicles.list.length) : "") },
        { key: "signals", title: qsTr("Signals"),
          summary: picker.signalsSummary(),
          warn: picker.missingPicks.length > 0 || picker.refusedPlugins.length > 0 },
        { key: "alerts", title: qsTr("Alerts"),
          summary: Bridge.conditionsProblem !== "" ? qsTr("doesn't load")
                   : settingsAlerts.conditions.length === 0 ? qsTr("none")
                   : settingsAlerts.conditions.length === 1 ? qsTr("1 condition")
                   : qsTr("%1 conditions").arg(settingsAlerts.conditions.length),
          warn: Bridge.conditionsProblem !== "" },
        { key: "recording", title: qsTr("Recording"),
          summary: !Bridge.recording ? qsTr("off")
                   : Bridge.armedActive ? qsTr("on · armed")
                   : Bridge.recordingActive && !Bridge.logActive ? qsTr("on · recording") : qsTr("on") },
        { key: "display", title: qsTr("Display"),
          summary: qsTr("%1 %").arg(Math.round(Theme.zoom * 100))
                   + (Bridge.unitSystem === 1 ? qsTr(" · imperial") : qsTr(" · metric"))
                   + (Theme.lookSummary() !== "" ? " · " + Theme.lookSummary() : "")
                   + " · " + Theme.nightSummary() },
        { key: "advanced", title: qsTr("Advanced"),
          summary: Theme.developerMode ? qsTr("developer mode") : qsTr("off") }
    ].concat(Theme.compact ? [{ key: "log", title: qsTr("Activity"), summary: "" }] : [])

    signal logRequested()
    signal leaveRequested()
    signal reviewRequested(string sha)
    property string lastActivity: qsTr("Ready.")
    Connections {
        target: Bridge
        function onLogMessage(message) {
            if (!message.startsWith("Display:"))
                page.lastActivity = message
        }
    }

    function open(key) {
        if (key === "log") {
            logRequested()
            return
        }
        pageKey = key
    }
    function back() {
        if (backLeaves && pageKey === "connection") {
            leaveRequested()
            return
        }
        pageKey = pageKey === "ownform" ? "signals" : pageKey === "alertedit" ? "alerts" : ""
    }
    function openAlertDraft(c) {
        if (pageKey === "alertedit" && settingsAlertEditor.changed())
            return qsTr("An alert's edit waits in Settings > Alerts: save or cancel it first.")
        return settingsAlerts.openDraft(c)
    }
    function openOwnForm() {
        open("ownform")
    }
    property int bluetoothAsks: 0
    function askBluetoothIfSeen() {
        if (visible && shownKey === "connection") {
            ++bluetoothAsks
            Bluetooth.refresh(true)
        }
    }
    property int bluetoothRechecks: 0
    function recheckBluetoothIfSeen() {
        if (visible && shownKey === "connection") {
            ++bluetoothRechecks
            Bluetooth.refresh(false)
        }
    }
    // qmllint disable missing-property
    Connections {
        target: Qt.application
        function onStateChanged() {
            if (Qt.application.state === Qt.ApplicationActive)
                page.recheckBluetoothIfSeen()
        }
    }
    // qmllint enable missing-property
    onShownKeyChanged: askBluetoothIfSeen()
    onVisibleChanged: askBluetoothIfSeen()

    property bool backLeaves: false
    onPageKeyChanged: if (pageKey !== "connection") backLeaves = false
    function closeShown() {
        if (twoPane || pageKey === "")
            return false
        back()
        return true
    }
    focus: true
    Keys.onBackPressed: event => {
        event.accepted = !backLeaves && closeShown()
    }

    function showAdapters() {
        open("connection")
        connectionPage.contentY = 0
    }

    function profileLabel() {
        for (const p of uriCompose.profiles) {
            if (p.name === uriCompose.profileChoice)
                return p.label
        }
        return uriCompose.profileChoice
    }

    readonly property bool replayInField: /^\s*replay:\/\//i.test(settingsConnect.uriField.text)

    function refreshDevices() {
        j2534Devices = Bridge.discoverJ2534Devices()
        serialPorts = Bridge.discoverSerialPorts()
        canInterfaces = Bridge.discoverCanInterfaces()
        portNames = Bluetooth.comPortNames()
    }

    function pickRecording(uri) {
        open("connection")
        settingsConnect.uriField.text = uri
        showUriField()
    }

    function isChosen(uri) {
        return uri !== "" && VehicleBook.deviceKey(rowBase(uriCompose.splitUri(settingsConnect.uriField.text).base))
                             === VehicleBook.deviceKey(uriCompose.splitUri(uri).base)
    }

    function showUriField() {
        const body = connectionPage.body
        const top = settingsConnect.uriField.mapToItem(body, 0, 0).y + body.y - Theme.spacing
                    - connectionPage.headerHeight
        if (top < connectionPage.contentY)
            connectionPage.contentY = Math.max(0, top)
    }

    SettingsUri { id: uriCompose; host: page }

    readonly property SettingsUri uriPart: uriCompose


    SettingsConnectFrom { id: connectFrom; host: page }

    readonly property SettingsConnectFrom connectFromPart: connectFrom


    Settings {
        id: sessionSettings
        category: "session"
        property string uri: ""
        property string recentUris: "[]"
        property bool recording: false
        property bool keepAwake: true
        property string adapterVersions: "{}"
        property bool connectLast: false
        property bool connectLastOffered: false
    }

    readonly property bool connectLast: sessionSettings.connectLast
    property bool connectLastOffer: false
    function setConnectLast(on) {
        sessionSettings.connectLast = on
        sessionSettings.connectLastOffered = true
        connectLastOffer = false
    }

    readonly property int autoConnectMs: 15000
    property bool autoPending: false
    signal autoConnected()
    function reconnectUri() {
        const live = u => typeof u === "string" && u !== "" && VehicleBook.isAdapterUri(u)
                          && connectFrom.keptUri(u)
        const v = pickedVehicle !== null ? pickedVehicle.uri : ""
        if (live(v))
            return v
        return connectFrom.recentUris.find(live) ?? ""
    }
    function reconnectOnOpen() {
        if (!sessionSettings.connectLast || Bridge.connected || Bridge.connecting)
            return
        const uri = reconnectUri()
        if (uri === "")
            return
        autoPending = true
        autoTimer.restart()
        Bridge.logEvent(qsTr("Connecting to the last adapter: %1").arg(Bridge.uriLabelFor(uri)))
        connectFrom.connectFromList(uri)
        if (!Bridge.connecting)
            autoPending = false
    }
    Timer {
        id: autoTimer
        interval: page.autoConnectMs
        onTriggered: page.autoPending = false
    }
    Settings {
        id: vehicleStore
        category: "vehicles"
        property string book: ""
    }

    Component.onCompleted: {
        try {
            const seen = JSON.parse(sessionSettings.adapterVersions)
            if (seen !== null && typeof seen === "object" && !Array.isArray(seen))
                seenVersions = seen
        } catch (e) {
        }
        vehicles = VehicleBook.parse(vehicleStore.book)
        const migrated = VehicleBook.migrate(vehicles)
        if (migrated.doc !== vehicles) {
            saveVehicles(migrated.doc)
            if (migrated.added > 0)
                Bridge.logEvent(migrated.added === 1
                    ? qsTr("Vehicles: obd2's standard signals added to the picks of 1 vehicle (once, at this version's first start)")
                    : qsTr("Vehicles: obd2's standard signals added to the picks of %1 vehicles (once, at this version's first start)")
                          .arg(migrated.added))
        }
        Bridge.vehicleLabel = pickedVehicle !== null ? pickedVehicle.label : ""
        refreshDevices()
        Bluetooth.refresh(false)   // asked for when Connection first opens
        if (!connectFrom.keptUri(sessionSettings.uri))
            sessionSettings.uri = ""
        if (settingsConnect.uriField.text === "")
            settingsConnect.uriField.text = connectFrom.listConnectUri(sessionSettings.uri)
        connectFrom.recentUris = connectFrom.parseRecentUris(sessionSettings.recentUris, sessionSettings.uri)
        if (JSON.stringify(connectFrom.recentUris) !== sessionSettings.recentUris)
            sessionSettings.recentUris = JSON.stringify(connectFrom.recentUris)
        Bridge.recording = sessionSettings.recording
        Bridge.keepAwake = sessionSettings.keepAwake
        Qt.callLater(reconnectOnOpen)
    }

    Connections {
        target: Bridge

        function onReadOnceResult(result) {
            if (own.readOnceFor === own.pickedId)
                own.readResult = result
        }
        function onConnectResult(uri, error) {
            const keeps = connectFrom.connectKeeps !== "" ? connectFrom.connectKeeps : uri
            const startupTry = page.autoPending
            page.autoPending = false
            autoTimer.stop()
            settingsConnect.errorLabel.text = error
            settingsConnect.errorLabel.visible = (error !== "")
            settingsConnect.logExplains = (error !== "")
            if (error === "") {
                if (connectFrom.keptUri(keeps)) {
                    sessionSettings.uri = keeps
                    connectFrom.recentUris = connectFrom.withRecentUri(connectFrom.recentUris, keeps)
                    sessionSettings.recentUris = JSON.stringify(connectFrom.recentUris)
                }
                if (VehicleBook.isAdapterUri(uri) && connectFrom.keptUri(keeps)
                        && !sessionSettings.connectLastOffered) {
                    sessionSettings.connectLastOffered = true
                    page.connectLastOffer = !sessionSettings.connectLast
                }
                if (startupTry)
                    page.autoConnected()
                page.rememberVersions(uri, Bridge.adapterVersions)
                if (VehicleBook.isAdapterUri(uri) && page.pickedVehicle !== null) {
                    page.saveVehicles(VehicleBook.rememberUri(page.vehicles, keeps))
                    Bridge.signalModel.setPlotChoices(page.pickedVehicle.plotted,
                                                      page.pickedVehicle.unplotted)
                }
                page.plottedApplied = true
            }
        }

        function onConnectedChanged() {
            if (!Bridge.connected)
                page.plottedApplied = false
            ++picker.vinRev
        }

        function onVehicleIdentified() {
            own.recognizeVehicle()
            ++picker.vinRev
            rowActions.noteVinMatches()
            importer.noteCarYear()
        }

        function onRecordingChanged() {
            sessionSettings.recording = Bridge.recording
        }

        function onKeepAwakeChanged() {
            sessionSettings.keepAwake = Bridge.keepAwake
        }

    }

    Connections {
        target: Bridge.signalModel

        function onTicksChanged() {
            if (page.plottedApplied && page.pickedVehicle !== null
                    && VehicleBook.isAdapterUri(Bridge.currentUri))
                own.rememberPlotting()
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Flickable {
            id: sideFlick
            objectName: "settingsSideFlick"
            visible: page.twoPane
            Layout.preferredWidth: 200
            Layout.fillWidth: false
            Layout.fillHeight: true
            Layout.margins: Theme.pageMargin
            clip: true
            contentWidth: width
            contentHeight: sideList.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {
                policy: sideFlick.contentHeight > sideFlick.height ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded
            }
            function reveal() {
                const row = sideList.rowFor(page.shownKey)
                if (!row)
                    return
                const top = row.mapToItem(sideList, 0, 0).y
                if (top < contentY)
                    contentY = top
                else if (top + row.height > contentY + height)
                    contentY = Math.max(0, top + row.height - height)
            }
            Connections {
                target: page
                function onShownKeyChanged() { sideFlick.reveal() }
            }
            SettingsList {
                id: sideList
                objectName: "settingsSideList"
                stacked: true
                width: sideFlick.width
                pages: page.pageList
                current: page.shownKey
                onChosen: key => page.open(key)
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            SettingsSubpage {
                objectName: "settingsListPage"
                anchors.fill: parent
                visible: !page.twoPane && page.pageKey === ""
                title: qsTr("Settings")

                SettingsList {
                    objectName: "settingsList"
                    Layout.fillWidth: true
                    pages: page.pageList
                    logSummary: page.lastActivity
                    onChosen: key => page.open(key)
                }

                Label {
                    textFormat: Text.PlainText
                    objectName: "settingsCoreVersion"
                    Layout.fillWidth: true
                    Layout.topMargin: Theme.spacing
                    font.pixelSize: Theme.fontCaption
                    color: Theme.textDim
                    text: qsTr("core %1").arg(Bridge.coreVersion)
                }
            }

            SettingsSubpage {
                id: connectionPage
                objectName: "settingsConnectionPage"
                anchors.fill: parent
                visible: page.shownKey === "connection"
                title: qsTr("Connection")
                backShown: !page.twoPane
                onBackRequested: page.back()

                SettingsConnect {
                    id: settingsConnect
                    host: page
                }

                SettingsAdapter {
                    host: page
                }

                SettingsProfile {
                    id: settingsProfile
                    host: page
                }
            }

            SettingsSubpage {
                objectName: "settingsVehiclePage"
                anchors.fill: parent
                visible: page.shownKey === "vehicle"
                title: qsTr("Vehicle")
                backShown: !page.twoPane
                onBackRequested: page.back()

                SettingsVehiclePicker {
                    id: settingsVehiclePicker
                    host: page
                }

                SettingsVinLookup {
                    id: settingsVinLookup
                    host: page
                }
            }

            SettingsSubpage {
                objectName: "settingsSignalsPage"
                anchors.fill: parent
                visible: page.shownKey === "signals"
                title: qsTr("Signals")
                backShown: !page.twoPane
                onBackRequested: page.back()

                SettingsSignals {
                    id: settingsSignals
                    host: page
                }

                SettingsOwnSignals {
                    host: page
                }
            }

            SettingsSubpage {
                objectName: "settingsOwnFormPage"
                anchors.fill: parent
                visible: page.shownKey === "ownform"
                title: qsTr("Add a signal")
                backName: qsTr("Back to Signals")
                backShown: true
                onBackRequested: page.back()

                SettingsOwnForm {
                    id: settingsOwnForm
                    host: page
                }
            }

            SettingsSubpage {
                objectName: "settingsAlertsPage"
                anchors.fill: parent
                visible: page.shownKey === "alerts"
                title: qsTr("Alerts")
                backShown: !page.twoPane
                onBackRequested: page.back()

                SettingsAlerts {
                    id: settingsAlerts
                    host: page
                }
            }

            SettingsSubpage {
                objectName: "settingsAlertEditPage"
                anchors.fill: parent
                visible: page.shownKey === "alertedit"
                title: settingsAlertEditor.isNew ? qsTr("New alert") : qsTr("Edit alert")
                backName: qsTr("Back to Alerts")
                backShown: true
                onBackRequested: page.back()

                SettingsAlertEditor {
                    id: settingsAlertEditor
                    host: page
                    alerts: settingsAlerts
                }
            }

            SettingsSubpage {
                objectName: "settingsRecordingPage"
                anchors.fill: parent
                visible: page.shownKey === "recording"
                title: qsTr("Recording")
                backShown: !page.twoPane
                onBackRequested: page.back()

                SettingsRecording {
                    host: page
                }
            }

            SettingsSubpage {
                objectName: "settingsDisplayPage"
                anchors.fill: parent
                visible: page.shownKey === "display"
                title: qsTr("Display")
                backShown: !page.twoPane
                onBackRequested: page.back()

                SettingsDisplay {
                    id: settingsDisplay
                    host: page
                }
            }

            SettingsSubpage {
                objectName: "settingsAdvancedPage"
                anchors.fill: parent
                visible: page.shownKey === "advanced"
                title: qsTr("Advanced")
                backShown: !page.twoPane
                onBackRequested: page.back()

                SettingsAdvanced {
                    host: page
                }

                SettingsSetup {
                    id: settingsSetup
                    host: page
                }

                SettingsBackups {
                    host: page
                }
            }
        }
    }
}
