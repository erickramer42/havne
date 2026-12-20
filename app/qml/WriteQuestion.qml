import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

Rectangle {
    id: root
    property bool quitting: false
    signal keepChosen()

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
                  ? qsTr("A module is being written and its first erase has gone: the write runs to its end. Quit once it has ended; stopping now would leave the vehicle unable to run until the module is recovered.")
                  : qsTr("A module is being written and its first erase has gone: the write runs to its end. Disconnect once it has ended; stopping now would leave the vehicle unable to run until the module is recovered.")
            color: Theme.text
        }
        ThemedButton {
            objectName: "writeKeep"
            focus: true
            text: qsTr("Keep writing")
            onClicked: root.keepChosen()
        }
    }
}
