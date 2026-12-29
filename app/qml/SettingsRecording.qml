
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: root
    required property SettingsPage host
    Layout.fillWidth: true
    spacing: Theme.spacing * 2

    Label {
        textFormat: Text.PlainText
        objectName: "recordLockedNote"
        visible: !root.host.ownPart.idle
        text: qsTr("Disconnect to turn recording on or off.")
        color: Theme.textDim
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.spacing

        ThemedCheckBox {
            id: recordBox
            objectName: "recordBox"
            text: qsTr("Record sessions")
            checked: Bridge.recording
            enabled: root.host.ownPart.idle
            onToggled: {
                Bridge.recording = checked
                checked = Qt.binding(() => Bridge.recording)
            }
            contentItem: Label {
                textFormat: Text.PlainText
                text: recordBox.text
                color: recordBox.enabled ? Theme.text : Theme.textDim
                leftPadding: recordBox.indicator.width + recordBox.spacing
                verticalAlignment: Text.AlignVCenter
            }
        }
        Label {
            textFormat: Text.PlainText
            objectName: "recordStatus"
            Layout.fillWidth: true
            elide: Text.ElideMiddle
            color: Bridge.recordingActive ? Theme.success : Theme.textDim
            text: Bridge.armedActive
                  ? (Bridge.armedRecording ? qsTr("Armed: recording a window")
                                           : qsTr("Armed: waiting for a condition that records"))
                  : Bridge.recordingActive
                  ? qsTr("Recording to %1").arg(Bridge.recordingFolder)
                  : Bridge.recording && root.host.replayInField
                    ? qsTr("Replays aren't recorded")
                  : Bridge.recordingFolder !== ""
                    ? qsTr("Last: %1").arg(Bridge.recordingFolder)
                  : Bridge.recording
                    ? qsTr("Frames, values and events, from the next connect")
                  : ""
        }
        ThemedButton {
            objectName: "openRecordingFolder"
            text: qsTr("Open folder")
            visible: Bridge.recordingFolder !== "" && !Theme.mobile
            onClicked: Qt.openUrlExternally(Bridge.recordingFolderUrl)
        }
    }
    Label {
        textFormat: Text.PlainText
        objectName: "recordNote"
        text: qsTr("Keeps every session whole (frames, values, events), from the next connect. "
                   + "Start log isn't offered while it is on: the recording already holds every "
                   + "signal, and Mark adds a marker.")
        color: Theme.textDim
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
}
