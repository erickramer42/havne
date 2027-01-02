
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: part
    objectName: "hiddenSignals"

    property bool open: false
    readonly property int hiddenCount: Bridge.signalModel.hiddenCount
    property int maxRows: 4
    property real rowHeight: Theme.rowHeight
    readonly property var rows: part.open && part.hiddenCount >= 0
        ? JSON.parse(JSON.stringify(Bridge.signalModel.hiddenSignals())) : []

    function reasonText(why) {
        return why === "unsupported" ? qsTr("the ECU's supported-PID list leaves it out")
             : why === "absent" ? qsTr("its replies come without this field")
             : ""
    }

    readonly property var silent: Bridge.silentModules
    readonly property bool shown: part.hiddenCount > 0 || part.silent.length > 0

    spacing: 2
    onHiddenCountChanged: if (hiddenCount === 0) open = false

    RowLayout {
        visible: part.hiddenCount > 0
        Layout.fillWidth: true
        spacing: 8
        Label {
            textFormat: Text.PlainText
            id: note
            objectName: "hiddenNote"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textDim
            text: part.hiddenCount === 1
                  ? qsTr("1 signal hidden: the ECU doesn't send it")
                  : qsTr("%1 signals hidden: the ECU doesn't send them")
                        .arg(part.hiddenCount)
        }
        ThemedButton {
            objectName: "hiddenToggle"
            flat: true
            Layout.preferredHeight: Theme.touchTarget
            Layout.minimumWidth: Theme.touchTarget
            text: part.open ? qsTr("Hide") : qsTr("Show")
            Accessible.name: part.open ? qsTr("Hide the hidden signals")
                                       : qsTr("Show the hidden signals")
            onClicked: part.open = !part.open
        }
    }

    Repeater {
        model: part.silent
        delegate: Label {
            required property string modelData
            textFormat: Text.PlainText
            objectName: "silentModule"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textDim
            text: modelData
        }
    }

    ListView {
        id: list
        objectName: "hiddenList"
        visible: part.open
        Layout.fillWidth: true
        Layout.preferredHeight: part.open
                                ? Math.min(count, part.maxRows) * part.rowHeight * 1.5 : 0
        clip: true
        model: part.rows
        boundsBehavior: Flickable.StopAtBounds
        delegate: ColumnLayout {
            id: row
            required property var modelData
            width: ListView.view.width
            spacing: 0
            Accessible.role: Accessible.ListItem
            Accessible.name: (modelData.module ? qsTr("%1 on %2: %3").arg(modelData.name).arg(modelData.module)
                                               : qsTr("%1: %2").arg(modelData.name))
                             .arg(part.reasonText(modelData.why))
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    textFormat: Text.PlainText
                    objectName: "hiddenName"
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    color: Theme.text
                    text: row.modelData.name
                }
                Label {
                    textFormat: Text.PlainText
                    objectName: "hiddenModule"
                    visible: text !== ""
                    elide: Text.ElideRight
                    font.pixelSize: Theme.fontCaption
                    color: Theme.textDim
                    text: row.modelData.module ?? ""
                }
            }
            Label {
                textFormat: Text.PlainText
                objectName: "hiddenWhy"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                font.pixelSize: Theme.fontCaption
                color: Theme.textDim
                text: part.reasonText(row.modelData.why)
            }
            Item { Layout.preferredHeight: 6 }
        }
    }
}
