import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: root
    property var journals: []
    property var vehicles: ({})
    property var plugins: []
    property bool connected: false
    property bool canRecover: true
    signal recoverRequested(var journal)

    function carLabel(j) {
        if (!j.vinKnown)
            return qsTr("A car whose VIN wasn't recorded")
        const list = root.vehicles.list ?? []
        const v = j.vinKey !== "" ? list.find(e => e.vinKey === j.vinKey) : undefined
        return v !== undefined && v.label !== "" ? v.label : qsTr("A car not saved here")
    }
    function pluginLabel(j) {
        const p = root.plugins.find(e => e.fingerprint === j.fingerprint)
        return p !== undefined ? p.name : qsTr("A plugin that isn't installed")
    }
    function moduleLabel(j) {
        return j.ecuName !== "" ? qsTr("%1 (ECU %2)").arg(j.ecuName).arg(j.ecu) : qsTr("ECU %1").arg(j.ecu)
    }
    function whenLabel(j) {
        return Qt.formatDateTime(new Date(j.utc * 1000), "yyyy-MM-dd HH:mm")
    }

    spacing: Theme.spacing

    Label {
        textFormat: Text.PlainText
        objectName: "homeJournalsTitle"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: root.journals.length === 1 ? qsTr("A flash didn't finish") : qsTr("Flashes that didn't finish")
        font.pixelSize: Theme.fontEmphasis
        font.weight: Font.DemiBold
        color: Theme.danger
    }
    Repeater {
        model: root.journals
        Rectangle {
            id: card
            required property var modelData
            required property int index
            objectName: "homeJournal_" + index
            Layout.fillWidth: true
            implicitHeight: cardColumn.implicitHeight + 2 * Theme.spacing
            radius: Theme.radiusCard
            color: Theme.surface
            border.width: 2
            border.color: Theme.danger

            ColumnLayout {
                id: cardColumn
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.spacing }
                spacing: 4
                Label {
                    textFormat: Text.PlainText
                    objectName: "homeJournalCar_" + card.index
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    text: root.carLabel(card.modelData)
                    font.weight: Font.DemiBold
                    color: Theme.text
                }
                Label {
                    textFormat: Text.PlainText
                    objectName: "homeJournalDetail_" + card.index
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    text: qsTr("Started %1 · %2 · %3 · %4 of %5 sectors written")
                          .arg(root.whenLabel(card.modelData)).arg(root.pluginLabel(card.modelData))
                          .arg(root.moduleLabel(card.modelData))
                          .arg(card.modelData.sectorsWritten).arg(card.modelData.sectors)
                    color: Theme.textDim
                    font.pixelSize: Theme.fontCaption
                }
                ThemedButton {
                    objectName: "homeRecover_" + card.index
                    Layout.alignment: Qt.AlignRight
                    Layout.topMargin: 4
                    text: qsTr("Recover")
                    enabled: !Bridge.disconnecting && (!root.connected || root.canRecover)
                    onClicked: root.recoverRequested(card.modelData)
                }
            }
        }
    }
    Label {
        textFormat: Text.PlainText
        objectName: "homeJournalsHint"
        visible: !root.connected
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: qsTr("Connect the car, then press Recover: the module is recovered over the connection.")
        color: Theme.textDim
        font.pixelSize: Theme.fontCaption
    }
}
