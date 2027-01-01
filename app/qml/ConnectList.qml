
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes

pragma ComponentBehavior: Bound

Rectangle {
    id: list
    objectName: "connectList"

    property var recents: []
    property string vehicleUri: ""
    property bool replayHint: true
    property var adapters: []
    property var profileWords: ({})
    property bool bluetoothAvailable: Bluetooth.available
    property string bluetoothPermission: Bluetooth.permission
    property bool bluetoothNeedsSettings: Bluetooth.needsSettings
    property bool bluetoothScanning: Bluetooth.scanning
    property bool bluetoothScan: Bluetooth.bleScan
    property string bluetoothPairing: Bluetooth.pairingPlace
    property real rowHeight: Theme.touchTarget
    readonly property int maxAdapterRows: 6

    signal connectTo(string uri)
    signal otherAddress()
    signal showLog()
    signal shown()
    signal picked(string uri)
    property string tapped: ""
    // trap: shown() refreshes, and what that starts (a connect) may unload this list: emitted from its own creation, the Loader would tear it down mid-incubation
    function announce() { if (visible) shown() }
    onVisibleChanged: if (visible) Qt.callLater(announce)
    Component.onCompleted: if (visible) Qt.callLater(announce)

    readonly property real touchMin: rowHeight
    readonly property bool busy: Bridge.connecting || Bridge.disconnecting

    property string errorText: ""
    Connections {
        target: Bridge
        function onConnectResult(uri, error) { list.errorText = error }
    }
    property int bluetoothAsks: 0

    function kindOf(uri) {
        return uri.startsWith("mock://") ? qsTr("Demo data")
             : uri.startsWith("replay://") ? qsTr("Recording")
             : uri.startsWith("j2534://") ? qsTr("J2534 adapter")
             : uri.startsWith("elm327://") ? qsTr("ELM327 adapter")
             : uri.startsWith("dvi://") ? qsTr("OBDX Pro in DVI")
             : uri.startsWith("socketcan://") ? qsTr("CAN interface")
             : ""
    }
    function baseOf(uri) {
        const query = uri.indexOf("?")
        return query < 0 ? uri : uri.substring(0, query)
    }

    function deviceOf(uri) {
        const base = baseOf(uri)
        return adapters.find(a => a.uri === base)
    }
    function profileWordOf(uri) {
        const query = uri.indexOf("?")
        const pairs = query < 0 ? [] : uri.substring(query + 1).split("&")
        const pair = pairs.find(p => p.startsWith("profile="))
        const name = pair === undefined ? "" : pair.substring(8)
        return name === "" ? qsTr("Default")
             : name === "raw" ? qsTr("Raw")
             : name === "uds-generic" ? qsTr("UDS DIDs")
             : name.startsWith("plugin.") ? qsTr("Plugin")
             : name
    }
    readonly property var recentRows: recents.map(u => {
        const device = deviceOf(u)
        if (device === undefined)
            return { uri: u, title: Bridge.uriLabelFor(u), kind: kindOf(u), adapter: false, detail: "" }
        const shared = recents.filter(r => baseOf(r) === baseOf(u)).length > 1
        return { uri: u, title: device.title, kind: device.kind, adapter: false,
                 detail: Bridge.uriLabelFor(u), profileWord: shared ? profileWordOf(u) : "" }
    })
    function folded(a) {
        return recents.length > 0 || a.other === true || a.likely === false
    }
    function strongerFirst(list) {
        const known = r => typeof r.rssi === "number" && r.rssi < 0
        const byStrength = list.filter(known).sort((a, b) => b.rssi - a.rssi)
        let next = 0
        return list.map(r => known(r) ? byStrength[next++] : r)
    }
    readonly property var likelyAdapters: strongerFirst(adapters.filter(a => notRecent(a) && !folded(a)))
    readonly property var adapterRows: {
        const rows = likelyAdapters.slice(0, maxAdapterRows)
            .map(a => ({ uri: a.uri, title: a.title, kind: a.kind, adapter: true }))
        rows.push({ uri: "mock://demo", title: Bridge.uriLabelFor("mock://demo"),
                   kind: qsTr("Demo data"), adapter: true, demo: true })
        return rows
    }
    readonly property var otherRows: likelyAdapters.slice(maxAdapterRows)
        .concat(strongerFirst(adapters.filter(a => notRecent(a) && folded(a))))
        .map(a => ({ uri: a.uri, title: a.title, kind: a.kind, adapter: true, other: true }))
    function notRecent(a) {
        return recents.map(baseOf).indexOf(a.uri) < 0
    }
    property bool otherOpen: false
    readonly property bool otherHeld: otherRows.some(r => r.uri === chosen)
    readonly property bool otherShown: otherOpen || otherHeld
    readonly property var rows: recentRows.concat(adapterRows).concat(otherRows)
    readonly property string chosen: {
        const uris = rows.map(r => r.uri)
        if (tapped !== "" && uris.indexOf(tapped) >= 0)
            return tapped
        if (vehicleUri !== "" && uris.indexOf(vehicleUri) >= 0)
            return vehicleUri
        if (recents.length > 0)
            return recents[0]
        const real = adapterRows.filter(r => r.demo !== true)
        return real.length === 1 ? real[0].uri : ""
    }

    readonly property bool canConnectChosen: busy || (chosen !== "" && !Relay.running)

    function connectChosen() {
        if (busy)
            return true
        if (!canConnectChosen)
            return false
        errorText = ""
        connectTo(chosen)
        return true
    }

    readonly property bool bluetoothAsk: bluetoothAvailable && bluetoothPermission !== "granted"
    readonly property bool bluetoothNone: bluetoothAvailable && bluetoothPermission === "granted"
        && !adapters.some(a => a.other !== true
                               && (a.uri.startsWith("elm327://bt:") || a.uri.startsWith("elm327://ble:")))
    function askBluetooth() {
        ++bluetoothAsks
        if (bluetoothNeedsSettings)
            Bluetooth.openSettings()
        else
            Bluetooth.userRefresh()
    }

    implicitHeight: column.implicitHeight + 24
    color: Theme.surface
    radius: Theme.radiusCard
    border.width: 1
    border.color: Theme.hairline

    Component {
        id: rowDelegate
        ThemedButton {
            id: row
            required property var modelData
            required property int index
            readonly property bool isChosen: list.chosen === modelData.uri
            objectName: "connectRow_" + (modelData.other ? list.recentRows.length + list.adapterRows.length + index
                                         : modelData.adapter ? list.recentRows.length + index : index)
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: list.rowHeight
            enabled: !list.busy
            checkable: true
            checked: isChosen
            leftPadding: 12
            rightPadding: 12
            readonly property string ownWord: list.profileWords[modelData.uri] !== undefined
                                              ? list.profileWords[modelData.uri] : ""
            readonly property string profileWord: ownWord !== "" ? ownWord
                : modelData.profileWord !== undefined ? modelData.profileWord : ""
            Accessible.name: (modelData.kind !== "" ? qsTr("%1, %2").arg(modelData.title).arg(modelData.kind)
                                                    : modelData.title)
                             + (profileWord !== "" ? ", " + profileWord : "")
            onClicked: list.picked(modelData.uri)
            contentItem: RowLayout {
                spacing: 10
                Item {
                    implicitWidth: 18; implicitHeight: 18   // layout-managed
                    Shape {
                        objectName: "connectRowMark"
                        visible: row.isChosen
                        anchors.centerIn: parent
                        width: 24; height: 24
                        scale: 0.75
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeColor: Theme.text
                            strokeWidth: 2.5
                            fillColor: "transparent"
                            capStyle: ShapePath.SquareCap
                            startX: 5; startY: 12
                            PathLine { x: 10; y: 17 }
                            PathLine { x: 19; y: 7 }
                        }
                    }
                }
                Label {
                    textFormat: Text.PlainText
                    objectName: "connectRowAddress"
                    Layout.fillWidth: true
                    Layout.minimumWidth: Math.min(implicitWidth, row.width * 0.5)
                    elide: Text.ElideRight
                    font.pixelSize: Theme.fontEmphasis
                    color: Theme.text
                    text: row.modelData.title
                }
                Label {
                    textFormat: Text.PlainText
                    objectName: "connectRowDetail"
                    visible: text !== "" && !Theme.compact
                    Layout.maximumWidth: row.width * 0.4
                    elide: Text.ElideMiddle
                    font.pixelSize: Theme.fontCaption
                    color: Theme.textDim
                    text: row.modelData.detail !== undefined ? row.modelData.detail : ""
                }
                Label {
                    textFormat: Text.PlainText
                    objectName: "connectRowKind"
                    visible: text !== ""
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    horizontalAlignment: Text.AlignRight
                    elide: Text.ElideRight
                    font.pixelSize: Theme.fontCaption
                    color: Theme.textDim
                    text: Theme.compact && row.profileWord !== "" ? row.profileWord
                        : row.ownWord === "" ? row.modelData.kind
                        : row.modelData.kind === "" ? row.ownWord
                        : qsTr("%1 · %2").arg(row.modelData.kind).arg(row.ownWord)
                }
            }
        }
    }

    ColumnLayout {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
        spacing: 10

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Label {
                textFormat: Text.PlainText
                text: qsTr("No session")
                font.pixelSize: Theme.fontEmphasis
                font.weight: Font.DemiBold
                color: Theme.text
            }
            Label {
                textFormat: Text.PlainText
                objectName: "connectHint"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                font.pixelSize: Theme.fontCaption
                color: Theme.textDim
                text: list.replayHint
                      ? qsTr("Pick a source, then connect. To play a recording back, open Recordings.")
                      : qsTr("The gauges fill when a session runs. Pick a source, then connect.")
            }
        }

        ColumnLayout {
            objectName: "connectRecent"
            Layout.fillWidth: true
            spacing: 4
            visible: list.recentRows.length > 0
            Label {
                textFormat: Text.PlainText
                text: qsTr("Recent")
                font.pixelSize: Theme.fontCaption
                color: Theme.textDim
            }
            Repeater {
                model: list.recentRows
                delegate: rowDelegate
            }
        }

        ColumnLayout {
            objectName: "connectAdapters"
            Layout.fillWidth: true
            spacing: 4
            visible: list.adapterRows.length > 0 || list.bluetoothAsk || list.bluetoothNone
            Label {
                textFormat: Text.PlainText
                text: qsTr("Adapters")
                font.pixelSize: Theme.fontCaption
                color: Theme.textDim
            }
            Repeater {
                model: list.adapterRows
                delegate: rowDelegate
            }
            ThemedButton {
                objectName: "connectOtherDevices"
                visible: list.otherRows.length > 0
                flat: true
                Layout.fillWidth: true
                Layout.preferredHeight: list.rowHeight
                enabled: !list.otherHeld
                text: (list.otherShown && !list.otherHeld ? qsTr("Hide other devices (%1)")
                                       : qsTr("Other devices (%1)")).arg(list.otherRows.length)
                Accessible.name: text
                onClicked: list.otherOpen = !list.otherShown
            }
            Repeater {
                model: list.otherShown ? list.otherRows : []
                delegate: rowDelegate
            }
            RowLayout {
                visible: list.bluetoothAsk
                Layout.fillWidth: true
                spacing: 8
                Label {
                    textFormat: Text.PlainText
                    objectName: "connectBluetoothWhy"
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font.pixelSize: Theme.fontCaption
                    color: Theme.textDim
                    text: qsTr("Havne needs permission to list paired adapters")
                }
                ThemedButton {
                    objectName: "connectAllow"
                    text: list.bluetoothNeedsSettings ? qsTr("Open settings") : qsTr("Allow")
                    enabled: !list.busy
                    onClicked: list.askBluetooth()
                }
            }
            RowLayout {
                visible: list.bluetoothNone
                Layout.fillWidth: true
                spacing: 8
                Label {
                    textFormat: Text.PlainText
                    objectName: "connectBluetoothNone"
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font.pixelSize: Theme.fontCaption
                    color: Theme.textDim
                    text: list.bluetoothScan
                          ? qsTr("Pair an adapter in %1, or scan").arg(list.bluetoothPairing)
                          : qsTr("Pair an adapter in %1, then Refresh").arg(list.bluetoothPairing)
                }
                ThemedButton {
                    objectName: "connectRefresh"
                    flat: true
                    visible: !list.bluetoothScan
                    enabled: !list.busy
                    text: qsTr("Refresh")
                    onClicked: list.askBluetooth()
                }
                ThemedButton {
                    objectName: "connectScan"
                    flat: true
                    visible: list.bluetoothScan
                    enabled: !list.bluetoothScanning && !list.busy
                    text: list.bluetoothScanning ? qsTr("Scanning…") : qsTr("Scan")
                    onClicked: Bluetooth.scan()
                }
            }
        }

        Label {
            textFormat: Text.PlainText
            objectName: "connectPickHint"
            visible: list.chosen === ""
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontCaption
            color: Theme.textDim
            text: qsTr("Pick a row, then connect")
        }

        Label {
            textFormat: Text.PlainText
            objectName: "connectRelayNote"
            visible: list.chosen !== "" && Relay.running
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontCaption
            color: Theme.textDim
            text: qsTr("Stop the relay to connect")
        }

        RowLayout {
            visible: list.errorText !== ""
            Layout.fillWidth: true
            spacing: 8
            Label {
                textFormat: Text.PlainText
                objectName: "connectError"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                elide: Text.ElideRight
                font.pixelSize: Theme.fontCaption
                color: Theme.danger
                text: list.errorText
            }
            ThemedButton {
                objectName: "connectShowLog"
                flat: true
                text: qsTr("Show activity")
                Layout.alignment: Qt.AlignTop
                onClicked: list.showLog()
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: 8
            ThemedButton {
                objectName: "connectOther"
                flat: true
                enabled: !list.busy
                text: qsTr("Other address…")
                onClicked: list.otherAddress()
            }
            ThemedButton {
                objectName: "connectGo"
                highlighted: list.chosen !== ""
                enabled: !list.busy && list.chosen !== "" && !Relay.running
                text: Bridge.connecting ? qsTr("Connecting…")
                    : Bridge.disconnecting ? qsTr("Disconnecting…")
                    : qsTr("Connect")
                onClicked: list.connectChosen()
            }
        }
    }
}
