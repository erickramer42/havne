import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

Rectangle {
    id: band
    property var held: JSON.parse(JSON.stringify(Bridge.operation.held))
    property var candidates: JSON.parse(JSON.stringify(Bridge.operation.candidates))
    readonly property bool shown: held.length > 0 || candidates.length > 0
    readonly property string firstEcu: held.length > 0 ? held[0].ecu : candidates.length > 0 ? candidates[0].ecu : ""
    readonly property string words: {
        const seen = []
        const lead = "a flash of this module didn't finish: "
        for (const h of held) {
            let w = h.words ?? ""
            if (w.startsWith(lead))
                w = w.charAt(lead.length).toUpperCase() + w.slice(lead.length + 1)
            if (w !== "" && seen.indexOf(w) < 0)
                seen.push(w)
        }
        return seen.length > 0 ? " " + seen.join(" ") : ""
    }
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
            text: band.held.length === 0
                  ? qsTr("Unfinished flashes were found, but this car's VIN can't be read: pick the right one to recover?")
                  : band.held.length > 1
                  ? qsTr("Flashes of %1 modules didn't finish: recover them?").arg(band.held.length) + band.words
                  : qsTr("A flash of ECU %1 didn't finish: recover it?").arg(band.held[0]?.ecu ?? "") + band.words
            color: Theme.textOnDanger
            font.weight: Font.DemiBold
        }
        ThemedButton {
            objectName: "heldBandRecover"
            compact: true
            enabled: band.canRecover
            text: qsTr("Recover…")
            onClicked: band.recoverRequested(band.firstEcu)
        }
    }
}
