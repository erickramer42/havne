import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: root
    property var candidates: []
    property var vehicles: ({})
    property int picked: -1

    function carLabel(c) {
        if (!c.vinKnown)
            return qsTr("A car whose VIN wasn't recorded")
        const list = root.vehicles.list ?? []
        const v = c.vinKey !== "" ? list.find(e => e.vinKey === c.vinKey) : undefined
        return v !== undefined && v.label !== "" ? v.label : qsTr("A car not saved here")
    }
    function rowText(c) {
        const when = Qt.formatDateTime(new Date(c.utc * 1000), "yyyy-MM-dd HH:mm")
        return qsTr("%1, started %2, ECU %3: %4 of %5 sectors written")
            .arg(carLabel(c)).arg(when).arg(c.ecu).arg(c.sectorsWritten).arg(c.sectors)
    }

    spacing: 6

    Label {
        textFormat: Text.PlainText
        objectName: "recoverPickTitle"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: qsTr("Is this the car connected now?")
        font.weight: Font.DemiBold
        color: Theme.text
    }
    Label {
        textFormat: Text.PlainText
        objectName: "recoverPickWhy"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: qsTr("The car's VIN can't be read, so Havne can't tell whose journal this is. Pick the journal of the car connected now. A wrong pick makes the recovery fail: the module's boot ids are checked against the journal's, and nothing is erased or written when they differ.")
        color: Theme.warning
    }
    Repeater {
        model: root.candidates
        ThemedCheckBox {
            id: row
            required property var modelData
            required property int index
            objectName: "recoverCandidate_" + index
            Layout.fillWidth: true
            text: root.rowText(row.modelData)
            checked: root.picked === row.index
            onClicked: root.picked = row.index
            onToggled: toggle()
        }
    }
}
