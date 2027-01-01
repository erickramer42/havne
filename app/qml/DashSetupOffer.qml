import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

Rectangle {
    id: row
    objectName: "dashSetupOffer"
    required property DashboardPage host

    property bool wanted: false
    signal answered(bool yes)

    readonly property bool sessionOn: Bridge.connected || Bridge.connecting

    visible: wanted && !sessionOn && !host.drivePart.driving && !host.editing
    height: line.implicitHeight + 16
    color: Theme.surface
    border.width: 1
    border.color: Theme.hairline
    radius: Theme.radiusCard

    RowLayout {
        id: line
        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter
                  leftMargin: 8; rightMargin: 8 }
        spacing: 10
        Label {
            textFormat: Text.PlainText
            objectName: "dashSetupOfferText"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.text
            font.pixelSize: Theme.fontGlance
            text: qsTr("Restore a setup file you saved before? Settings, Advanced has it later.")
        }
        ThemedButton {
            objectName: "dashSetupOfferNo"
            compact: true
            flat: true
            text: qsTr("Not now")
            onClicked: row.answered(false)
        }
        ThemedButton {
            objectName: "dashSetupOfferYes"
            compact: true
            highlighted: true
            text: qsTr("Restore a setup file…")
            onClicked: row.answered(true)
        }
    }
}
