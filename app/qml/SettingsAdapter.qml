
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: root
    objectName: "adapterSection"
    required property SettingsPage host
    property bool mobile: Theme.mobile
    readonly property int bluetoothFound: root.host.bluetoothAdapters.filter(a => a.other !== true).length
    Layout.fillWidth: true
    spacing: Theme.spacing * 2


    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.spacing

        Label {
            textFormat: Text.PlainText
            objectName: "deviceCount"
            text: root.host.devicesShown === 0
                  ? qsTr("None found: install a Pass-Thru driver (Windows), plug in "
                         + "or pair an ELM327 adapter, or pick one below")
                  : root.mobile
                    ? qsTr("Bluetooth: %1 found; tap one, then Connect")
                          .arg(root.bluetoothFound)
                  : qsTr("J2534 interfaces: %1, serial ports: %2%3; select one to "
                         + "put its address in the field above, then Connect")
                        .arg(root.host.j2534Devices.length).arg(root.host.serialPorts.length)
                        .arg((root.host.canInterfaces.length > 0
                              ? qsTr(", CAN interfaces: %1").arg(root.host.canInterfaces.length)
                              : "")
                             + (Bluetooth.available || root.bluetoothFound > 0
                                ? qsTr(", Bluetooth: %1").arg(root.bluetoothFound)
                                : ""))
            color: root.host.devicesShown === 0 ? Theme.textDim : Theme.text
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
        ThemedButton {
            objectName: "deviceRefresh"
            text: qsTr("Refresh")
            onClicked: {
                root.host.refreshDevices()
                Bluetooth.userRefresh()
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.spacing
        visible: Bluetooth.available

        Label {
            textFormat: Text.PlainText
            objectName: "bluetoothStatus"
            text: Bluetooth.status !== ""
                  ? Bluetooth.status
                  : qsTr("Paired adapters are listed; pair one in %1")
                        .arg(Bluetooth.pairingPlace)
            color: Bluetooth.statusWarns ? Theme.warning : Theme.textDim
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
        ThemedButton {
            objectName: "bleScanButton"
            visible: Bluetooth.bleScan
            text: Bluetooth.scanning ? qsTr("Scanning…") : qsTr("Scan for BLE")
            enabled: root.host.ownPart.idle && !Bluetooth.scanning
            onClicked: Bluetooth.scan()
        }
    }
    ThemedButton {
        objectName: "bluetoothSettingsButton"
        text: qsTr("Open settings")
        visible: Bluetooth.available && Bluetooth.needsSettings
        onClicked: Bluetooth.openSettings()
    }

    ListView {
        id: deviceList
        objectName: "deviceList"
        currentIndex: -1
        highlightFollowsCurrentItem: false
        Layout.fillWidth: true
        Layout.preferredHeight: contentHeight
        Layout.maximumHeight: root.mobile ? contentHeight
                              : root.host.deviceRowsShown * (root.host.deviceRowHeight + spacing) - spacing
        visible: count > 0
        clip: true
        spacing: 2
        boundsBehavior: Flickable.StopAtBounds
        model: root.host.deviceRows

        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        delegate: Rectangle {
            id: row
            required property var modelData
            width: deviceList.width
            height: root.host.deviceRowHeight
            radius: Theme.radius
            color: mouse.containsMouse ? Theme.elevatedLight : Theme.elevated
            border.width: root.host.isChosen(row.modelData.base) ? 2 : 0
            border.color: Theme.primary

            MouseArea {
                id: mouse
                objectName: "deviceRowArea"
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                enabled: root.host.ownPart.idle
                onClicked: {
                    root.host.uriPart.fillUri(root.host.deviceAddress(row.modelData))
                    root.host.showUriField()
                }
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: Theme.spacing
                spacing: 2

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.spacing

                    Label {
                        textFormat: Text.PlainText
                        objectName: "deviceTitle"
                        text: row.modelData.title
                        color: root.host.ownPart.idle ? Theme.text : Theme.textDim
                    }
                    Label {
                        textFormat: Text.PlainText
                        objectName: "deviceVersions"
                        visible: text !== ""
                        text: row.modelData.versions === ""
                              ? "" : qsTr("last seen: %1").arg(row.modelData.versions)
                        color: Theme.textDim
                        font.pixelSize: Theme.fontCaption
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignRight
                        rightPadding: Theme.spacing   // clear of the list's scroll bar
                        Layout.fillWidth: true
                    }
                }
                Label {
                    textFormat: Text.PlainText
                    objectName: "deviceDetail"
                    text: row.modelData.detail
                    color: Theme.textDim
                    font.pixelSize: Theme.fontCaption
                    elide: Text.ElideMiddle
                    Layout.fillWidth: true
                }
            }
        }
    }

    ThemedButton {
        objectName: "deviceOtherDevices"
        visible: root.host.deviceRowsFolded.length > 0
        flat: true
        Layout.fillWidth: true
        enabled: !root.host.devicesOtherHeld
        text: (root.host.devicesOtherShown && !root.host.devicesOtherHeld ? qsTr("Hide other devices (%1)")
                                                                          : qsTr("Other devices (%1)"))
              .arg(root.host.deviceRowsFolded.length)
        Accessible.name: text
        onClicked: root.host.devicesOtherOpen = !root.host.devicesOtherShown
    }

    ColumnLayout {
        objectName: "relayBox"
        visible: Relay.available && Theme.developerMode
        Layout.fillWidth: true
        spacing: Theme.spacing

        Label {
            textFormat: Text.PlainText
            objectName: "relayStatus"
            text: Relay.running
                  ? Relay.status
                  : qsTr("Relay to a computer over USB: select a paired adapter above, "
                         + "Relay, then on the computer adb forward tcp:%1 tcp:%1 "
                         + "and havne-cli on elm327://127.0.0.1:%1")
                        .arg(Relay.defaultPort)
            color: Relay.running ? Theme.text : Theme.textDim
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacing

            Label {
                textFormat: Text.PlainText
                objectName: "relayTraffic"
                visible: Relay.running
                text: qsTr("%1 from the adapter, %2 to it")
                      .arg(root.host.byteText(Relay.bytesIn))
                      .arg(root.host.byteText(Relay.bytesOut))
                color: Theme.textDim
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            ThemedButton {
                objectName: "relayButton"
                text: Relay.running ? qsTr("Stop relaying") : qsTr("Relay")
                enabled: Relay.running
                         || (root.host.ownPart.idle && /^(elm327|dvi):\/\/bt:/i.test(root.host.connectPart.uriField.text))
                onClicked: {
                    if (Relay.running) {
                        Relay.stop()
                        return
                    }
                    const why = Relay.start(root.host.connectPart.uriField.text)
                    root.host.connectPart.errorLabel.text = why
                    root.host.connectPart.errorLabel.visible = why !== ""
                    if (why !== "")
                        Bridge.logEvent(qsTr("Relay: %1").arg(why))
                    root.host.connectPart.logExplains = why !== ""
                }
            }
        }
    }

    property bool presetsOpen: false
    property bool j2534Offered: Qt.platform.os === "windows" || Qt.platform.os === "linux"
    LabeledFlow {
        ThemedButton {
            objectName: "presetsToggle"
            Accessible.role: Accessible.Button
            Accessible.checkable: true
            Accessible.checked: root.presetsOpen
            text: root.presetsOpen ? qsTr("WiFi and other addresses: hide") : qsTr("WiFi and other addresses: show")
            onClicked: root.presetsOpen = !root.presetsOpen
        }
        Repeater {
            model: [
                { name: "mock", uri: "mock://demo", label: "mock://demo", hint: "" },
                { name: "j2534", uri: "j2534://", label: Qt.platform.os === "linux" ? qsTr("j2534:// (type a library path)")
                                                    : qsTr("j2534:// (first device)"), hint: "" },
                { name: "elm327", uri: "elm327://", label: qsTr("elm327:// (type an address)"), hint: "" },
                { name: "wifi_obdx", uri: "elm327://192.168.4.1:23",
                  label: qsTr("WiFi: OBDX"), hint: "192.168.4.1:23" },
                { name: "wifi_elm", uri: "elm327://192.168.0.10:35000",
                  label: qsTr("WiFi: other adapters"), hint: "192.168.0.10:35000" }
            ]
            ThemedButton {
                id: preset
                required property var modelData
                objectName: "preset_" + modelData.name
                text: modelData.label
                Accessible.name: modelData.hint !== "" ? modelData.label + " " + modelData.hint
                                                       : modelData.label
                width: Math.min(implicitWidth, parent.width)
                visible: root.presetsOpen
                         && (modelData.name !== "j2534" || root.j2534Offered)
                enabled: root.host.ownPart.idle
                onClicked: {
                    root.host.uriPart.fillUri(modelData.uri)
                    root.host.showUriField()
                }
                contentItem: Item {
                    implicitWidth: Math.max(nameText.implicitWidth, hintText.implicitWidth)
                    implicitHeight: nameText.height + (hintText.visible ? hintText.height : 0)
                    Text {
                        textFormat: Text.PlainText
                        id: nameText
                        width: parent.width
                        text: preset.text
                        font.pixelSize: Theme.fontBody
                        color: Theme.text
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter
                    }
                    Text {
                        textFormat: Text.PlainText
                        id: hintText
                        y: nameText.height
                        width: parent.width
                        visible: preset.modelData.hint !== ""
                        text: preset.modelData.hint
                        font.pixelSize: Theme.fontCaption
                        color: Theme.textDim
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter
                    }
                }
            }
        }
    }
}
