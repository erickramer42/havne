
import QtQuick

ThemedButton {
    id: control
    objectName: "nightSwitch"

    readonly property bool shown: Theme.nightActive
    readonly property real rowHeight: 32
    readonly property real dotSize: Theme.compact ? 14 : 10

    compact: true
    checkable: true
    checked: shown
    implicitHeight: Math.max(Theme.touchTarget, rowHeight)
    implicitWidth: Math.max(Theme.touchTarget, words.implicitWidth + dotSize + 18)
    text: qsTr("Night")
    Accessible.name: Theme.nightSwitchName()
    onClicked: Theme.toggleNight()

    background: Rectangle {
        color: "transparent"
        border.width: control.visualFocus ? 2 : 0
        border.color: Theme.text
    }

    contentItem: Row {
        spacing: 6
        Rectangle {
            id: dot
            width: control.dotSize
            height: control.dotSize
            radius: width / 2
            anchors.verticalCenter: parent.verticalCenter
            color: control.shown ? Theme.text : "transparent"
            border.width: 1.5
            border.color: control.shown ? Theme.text : Theme.textDim
        }
        Text {
            textFormat: Text.PlainText
            id: words
            anchors.verticalCenter: parent.verticalCenter
            text: control.text
            font.pixelSize: Theme.fontGlance
            color: control.shown ? Theme.text : Theme.textDim
        }
    }
}
