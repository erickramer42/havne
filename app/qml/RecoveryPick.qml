import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: root
    property var candidates: []
    property var vehicles: ({})
    property int picked: -1
    property bool sameCar: false
    property bool flashing: false
    readonly property var answers: [qsTr("Yes: the flash began on the car connected now"),
                                    qsTr("No, or I'm not sure")]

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
        objectName: root.sameCar ? "recoverSameCarTitle" : "recoverPickTitle"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: qsTr("Is this the car connected now?")
        font.weight: Font.DemiBold
        color: Theme.text
    }
    Label {
        textFormat: Text.PlainText
        objectName: root.sameCar ? "recoverSameCarWhy" : "recoverPickWhy"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: root.sameCar && root.flashing
              ? qsTr("The module holds a flash begun before the car's VIN was read, so its journal can't be tied to this car, and the module's boot ids may not place it. Yes flashes the module by the journal's ids, every sector written: say yes only if this is the car the flash began on; a boot id that differs from the journal's still stops the flash before anything is erased. No flashes it only where the module answers its own ids and the plan lists them; else nothing is erased or written and the module stays held.")
              : root.sameCar
              ? qsTr("This flash began before the car's VIN was read, so its journal can't be tied to this car, and the module's boot ids may not place it. Yes recovers the module by the journal's ids, every sector written: say yes only if this is the car the flash began on. No recovers it only where its bootloader answers an id the journal holds; else nothing is erased or written and the bench package is left. Either way a boot id that differs from the journal's stops the recovery before anything is erased.")
              : qsTr("The car's VIN can't be read, so Havne can't tell whose journal this is. Pick the journal of the car connected now. A wrong pick makes the recovery fail: the module's boot ids are checked against the journal's, and nothing is erased or written when they differ.")
        color: Theme.warning
    }
    Repeater {
        model: root.sameCar ? root.answers : root.candidates
        ThemedCheckBox {
            id: row
            required property var modelData
            required property int index
            objectName: (root.sameCar ? "recoverSameCar_" : "recoverCandidate_") + index
            Layout.fillWidth: true
            text: root.sameCar ? row.modelData : root.rowText(row.modelData)
            checked: root.picked === row.index
            onClicked: root.picked = row.index
            onToggled: toggle()
        }
    }
}
