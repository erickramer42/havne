import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: root
    readonly property bool complete: keyOn.checked
    readonly property alias chargerChecked: charger.checked
    readonly property alias keyOnChecked: keyOn.checked

    function clear() {
        charger.checked = false
        keyOn.checked = false
    }

    spacing: 6

    Label {
        textFormat: Text.PlainText
        objectName: "recoverChecklistTitle"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: qsTr("Before recovering:")
        font.weight: Font.DemiBold
        color: Theme.text
    }
    ThemedCheckBox {
        id: keyOn
        objectName: "recoverKeyOn"
        Layout.fillWidth: true
        text: qsTr("The key is ON and the engine is off")
    }
    ThemedCheckBox {
        id: charger
        objectName: "recoverCharger"
        Layout.fillWidth: true
        text: qsTr("A battery charger of 10 to 12 A is connected and on")
    }
    Label {
        textFormat: Text.PlainText
        objectName: "recoverChargerWarning"
        visible: !charger.checked
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: qsTr("Without a charger the voltage can sag during the write; the recovery still runs.")
        color: Theme.warning
    }
    Label {
        textFormat: Text.PlainText
        objectName: "recoverAccessories"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: qsTr("Turn the accessories off (lights, radio, climate control, seat heaters) and seat the adapter's cable firmly at the car and at this device.")
        color: Theme.text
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
