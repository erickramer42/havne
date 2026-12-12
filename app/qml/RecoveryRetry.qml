import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: root
    property int noAnswers: 0
    property bool exportable: true
    signal exportChosen()

    readonly property bool retry: noAnswers === 1
    readonly property bool bench: noAnswers >= 2
    readonly property var steps: [
        qsTr("Turn the key OFF."),
        qsTr("Press Recover."),
        qsTr("Turn the key ON within a few seconds.")
    ]

    visible: noAnswers > 0
    spacing: 6

    Label {
        textFormat: Text.PlainText
        objectName: "recoverNoAnswer"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: root.bench ? qsTr("The module's bootloader still doesn't answer.")
                         : qsTr("The module's bootloader didn't answer. Try once more, in this order:")
        font.weight: Font.DemiBold
        color: Theme.warning
    }
    Repeater {
        model: root.retry ? root.steps : []
        Label {
            required property string modelData
            required property int index
            objectName: "recoverRetryStep_" + index
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            text: qsTr("%1. %2").arg(index + 1).arg(modelData)
            color: Theme.text
        }
    }
    Label {
        textFormat: Text.PlainText
        objectName: "recoverBenchWords"
        visible: root.bench
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: qsTr("This module can't be reached through the car's diagnostic port. A bench tool that talks to the module directly is needed. The bench flash package holds the journal and its backup image, for whoever flashes it on the bench.")
        color: Theme.text
    }
    ThemedButton {
        objectName: "recoverBenchExport"
        visible: root.bench
        enabled: root.exportable
        text: qsTr("Export bench flash package…")
        onClicked: root.exportChosen()
    }
}
