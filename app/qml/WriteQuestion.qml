import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

Rectangle {
    id: root
    property bool quitting: false
    signal keepChosen()
    signal leaveChosen()

    implicitHeight: body.implicitHeight + 2 * Theme.pageMargin
    radius: Theme.radius
    color: Theme.surface
    border.width: 1
    border.color: Theme.danger

    ColumnLayout {
        id: body
        anchors.fill: parent
        anchors.margins: Theme.pageMargin
        spacing: 10
        Label {
            textFormat: Text.PlainText
            objectName: "writeQuestionText"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            text: root.quitting
                  ? qsTr("A module is being written. Quitting now ends the session and leaves its software part-written: the vehicle can't be driven until the module is recovered.")
                  : qsTr("A module is being written. Disconnecting now leaves its software part-written: the vehicle can't be driven until the module is recovered.")
            color: Theme.text
        }
        Flow {
            Layout.fillWidth: true
            spacing: Theme.spacing
            ThemedButton {
                objectName: "writeKeep"
                focus: true
                text: qsTr("Keep writing")
                onClicked: root.keepChosen()
            }
            ThemedButton {
                objectName: "writeLeave"
                text: root.quitting ? qsTr("Quit anyway") : qsTr("Disconnect anyway")
                onClicked: root.leaveChosen()
            }
        }
    }
}
