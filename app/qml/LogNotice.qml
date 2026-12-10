
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

RowLayout {
    id: notice
    required property string name
    readonly property real touchMin: Theme.touchTarget
    objectName: name
    Layout.fillWidth: true
    visible: Bridge.logNotice !== ""
    spacing: 10
    Rectangle {
        implicitWidth: 8; implicitHeight: 8   // layout-managed
        radius: 4
        color: Theme.warning
    }
    Label {
        textFormat: Text.PlainText
        objectName: notice.name + "Text"
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.text
        font.pixelSize: Theme.fontCaption
        text: Bridge.logNotice
    }
    ThemedButton {
        objectName: notice.name + "Dismiss"
        compact: true
        text: qsTr("Dismiss")
        Accessible.name: qsTr("Dismiss the log's notice")
        onClicked: Bridge.clearLogNotice()
    }
}
