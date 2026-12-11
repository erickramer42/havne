import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: root
    readonly property bool complete: charger.checked && accessories.checked
                                     && keyOn.checked && cable.checked
    readonly property alias chargerChecked: charger.checked
    readonly property alias keyOnChecked: keyOn.checked

    function clear() {
        charger.checked = false
        accessories.checked = false
        keyOn.checked = false
        cable.checked = false
    }

    spacing: 6

    Label {
        textFormat: Text.PlainText
        objectName: "recoverChecklistTitle"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: qsTr("Before recovering, check each of these:")
        font.weight: Font.DemiBold
        color: Theme.text
    }
    ThemedCheckBox {
        id: charger
        objectName: "recoverCharger"
        Layout.fillWidth: true
        text: qsTr("A battery charger of 10 to 12 A is connected and on")
    }
    ThemedCheckBox {
        id: accessories
        objectName: "recoverAccessories"
        Layout.fillWidth: true
        text: qsTr("Accessories are off: lights, radio, climate control, seat heaters")
    }
    ThemedCheckBox {
        id: keyOn
        objectName: "recoverKeyOn"
        Layout.fillWidth: true
        text: qsTr("The key is ON and the engine is off")
    }
    ThemedCheckBox {
        id: cable
        objectName: "recoverCable"
        Layout.fillWidth: true
        text: qsTr("The adapter's cable is seated firmly at the car and at this device")
    }
    Label {
        textFormat: Text.PlainText
        objectName: "recoverDontUnplug"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: qsTr("Don't unplug the cable and don't pull a fuse until the recovery ends: either can leave the module unable to start.")
        color: Theme.warning
    }
}
