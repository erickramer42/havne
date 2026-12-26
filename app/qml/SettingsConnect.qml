
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: root
    required property SettingsPage host
    Layout.fillWidth: true
    spacing: Theme.spacing * 2

    property alias uriField: uriField
    property alias errorLabel: errorLabel
    property bool logExplains: false

    Label {
        textFormat: Text.PlainText
        objectName: "sessionStatus"
        text: Bridge.connected
              ? qsTr("Connected: %1").arg(Bridge.currentUri)
              : Bridge.connecting ? qsTr("Connecting…")
              : Bridge.disconnecting ? qsTr("Disconnecting…")
              : qsTr("No session")
        color: Theme.linkColor(Bridge.linkState)
        wrapMode: Text.WrapAnywhere
        Layout.fillWidth: true
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.spacing

        ThemedTextField {
            id: uriField
            objectName: "uriField"
            Layout.fillWidth: true
            placeholderText: qsTr("Address, e.g. mock://demo, elm327://COM5, "
                                  + "elm327://192.168.0.10:35000 or "
                                  + "j2534://Vendor?profile=raw&poll=0x0C")
            enabled: root.host.ownPart.idle
            color: Theme.text
            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            onTextChanged: {
                if (!root.host.uriPart.composing)
                    root.host.uriPart.readChoices()
            }
            onAccepted: root.host.connectFromPart.requestConnect(text)
        }

        ThemedButton {
            objectName: "connectButton"
            text: Bridge.connected ? qsTr("Disconnect")
                : Bridge.connecting ? qsTr("Connecting…")
                : Bridge.disconnecting ? qsTr("Disconnecting…")
                : qsTr("Connect")
            highlighted: !Bridge.connected
            enabled: Bridge.connected
                     || (root.host.ownPart.idle && uriField.text !== "" && !Relay.running)
            onClicked: {
                if (Bridge.connected) {
                    WriteGuard.disconnect()
                    errorLabel.visible = false
                    root.logExplains = false
                    errorLabel.text = ""
                } else {
                    root.host.connectFromPart.requestConnect(uriField.text)
                }
            }
        }
    }

    Label {
        textFormat: Text.PlainText
        objectName: "connectUses"
        visible: !Bridge.connected && uriField.text.trim() !== ""
        text: qsTr("Connect will use %1").arg(uriField.text.trim())
        color: Theme.textDim
        wrapMode: Text.WrapAnywhere
        Layout.fillWidth: true
    }

    Label {
        textFormat: Text.PlainText
        objectName: "connectProfileNote"
        readonly property string note: root.host.connectFromPart.profileMissingNote(uriField.text.trim())
        visible: !Bridge.connected && note !== ""
        text: note
        color: Theme.textDim
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    RowLayout {
        visible: errorLabel.text !== ""
        Layout.fillWidth: true
        spacing: Theme.spacing
        Label {
            textFormat: Text.PlainText
            id: errorLabel
            objectName: "errorLabel"
            visible: false
            color: Theme.danger
            wrapMode: Text.Wrap
            Layout.fillWidth: true
            text: ""
        }
        ThemedButton {
            objectName: "errorShowLog"
            visible: root.logExplains
            flat: true
            text: qsTr("Show activity")
            Layout.alignment: Qt.AlignTop
            onClicked: root.host.logRequested()
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 0
        ThemedCheckBox {
            id: reconnectBox
            objectName: "connectLastBox"
            Layout.fillWidth: true
            text: qsTr("Connect to the last adapter when Havne opens")
            checked: root.host.connectLast
            onToggled: {
                root.host.setConnectLast(checked)
                checked = Qt.binding(() => root.host.connectLast)
            }
            contentItem: Label {
                textFormat: Text.PlainText
                text: reconnectBox.text
                color: Theme.text
                wrapMode: Text.Wrap
                leftPadding: reconnectBox.indicator.width + reconnectBox.spacing
                verticalAlignment: Text.AlignVCenter
            }
        }
        Label {
            textFormat: Text.PlainText
            objectName: "connectLastNote"
            text: qsTr("One try, the picked vehicle's adapter first, never the demo or a recording.")
            color: Theme.textDim
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        ThemedCheckBox {
            id: awakeBox
            objectName: "keepAwakeBox"
            Layout.fillWidth: true
            text: Theme.mobile ? qsTr("Keep the phone awake while connected")
                               : qsTr("Keep the computer awake while connected")
            checked: Bridge.keepAwake
            onToggled: {
                Bridge.keepAwake = checked
                checked = Qt.binding(() => Bridge.keepAwake)
            }
            contentItem: Label {
                textFormat: Text.PlainText
                text: awakeBox.text
                color: Theme.text
                wrapMode: Text.Wrap
                leftPadding: awakeBox.indicator.width + awakeBox.spacing
                verticalAlignment: Text.AlignVCenter
            }
        }
        Label {
            textFormat: Text.PlainText
            objectName: "keepAwakeNote"
            text: !Theme.mobile ? qsTr("For an adapter. A closed lid still sleeps it.")
                  : Relay.running ? qsTr("A relay keeps the phone awake whatever this says.")
                  : qsTr("Reads on with the screen off")
            color: Theme.textDim
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }
}
