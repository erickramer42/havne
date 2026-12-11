import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

Rectangle {
    id: band
    property var held: JSON.parse(JSON.stringify(Bridge.operation.held))
    readonly property bool shown: held.length > 0
    property bool canRecover: true
    signal recoverRequested(string ecu)

    implicitHeight: row.implicitHeight + 2 * Theme.spacing
    radius: Theme.radius
    color: Theme.danger

    RowLayout {
        id: row
        anchors.fill: parent
        anchors.margins: Theme.spacing
        spacing: Theme.spacing
        Label {
            textFormat: Text.PlainText
            objectName: "heldBandText"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            text: band.held.length > 1
                  ? qsTr("Flashes of %1 modules didn't finish: recover them?").arg(band.held.length)
                  : qsTr("A flash of ECU %1 didn't finish: recover it?").arg(band.held[0]?.ecu ?? "")
            color: Theme.textOnDanger
            font.weight: Font.DemiBold
        }
        ThemedButton {
            objectName: "heldBandRecover"
            compact: true
            enabled: band.canRecover
            text: qsTr("Recover…")
            onClicked: band.recoverRequested(band.held[0].ecu)
        }
    }
}
