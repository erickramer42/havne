
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: picker
    property var rows: []
    property string emptyText: ""
    property real room: 0
    signal picked(var row)
    spacing: Theme.spacing
    Layout.fillWidth: true

    readonly property var shownRows: {
        const f = rowFilter
        const all = picker.rows
        if (!f.active)
            return all
        return all.filter(r => f.matches(r.name, r.unit, r.group, false))
    }

    SignalFilter { id: rowFilter }

    SignalFilterBar {
        objectName: "alertSignalFilter"
        Layout.fillWidth: true
        filter: rowFilter
        filterButtonShown: false
    }
    Label {
        textFormat: Text.PlainText
        objectName: "alertSignalNone"
        visible: picker.shownRows.length === 0
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.textDim
        text: picker.rows.length > 0 ? qsTr("No signal matches.") : picker.emptyText
    }
    Flow {
        Layout.fillWidth: true
        spacing: Theme.spacing
        Repeater {
            model: picker.shownRows
            ThemedButton {
                required property var modelData
                objectName: "alertPick_" + modelData.ref
                width: Math.min(implicitWidth, picker.room)
                readonly property string named: modelData.tag ? qsTr("%1, %2").arg(modelData.name, modelData.tag)
                                                              : modelData.name
                text: modelData.unit !== "" && modelData.unit !== modelData.name
                      ? qsTr("%1 (%2)").arg(named).arg(modelData.unit) : named
                onClicked: picker.picked(modelData)
            }
        }
    }
}
