
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: idTable
    required property var ids
    property bool refreshing: false
    property string emptyText: ""
    signal idTapped(var id, bool extended)
    property Component head: null
    property bool headScrolls: false
    property Item namesSlot: null
    readonly property ListView list: idList

    function rateText(rate) {
        return rate <= 0 ? "-" : rate < 10 ? rate.toFixed(1) + "/s" : Math.round(rate) + "/s"
    }

    function markedPayload(hex, changed) {
        if (!changed || changed.length === 0)
            return hex
        const bytes = hex.split(" ")
        for (const at of changed) {
            if (at < bytes.length)
                bytes[at] = "<font color=\"" + Theme.warning + "\"><b>" + bytes[at] + "</b></font>"
        }
        return bytes.join(" ")
    }

    Layout.fillWidth: true
    Layout.fillHeight: true
    radius: Theme.radius
    color: Theme.surface
    clip: true

    Timer {
        interval: 500
        repeat: true
        running: idTable.refreshing && idTable.visible
        onTriggered: idTable.ids.refresh()
    }

    Rectangle {
        id: idHeader
        objectName: "idColumnNames"
        parent: idTable.headScrolls && idTable.namesSlot ? idTable.namesSlot : idTable
        width: parent ? parent.width : 0
        height: 32
        z: 2
        color: Theme.elevated

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 8
            Label { textFormat: Text.PlainText; text: qsTr("ID"); color: Theme.textDim; font.pixelSize: Theme.fontCaption;
                    Layout.preferredWidth: 104 }   // a 29-bit ID and its E
            Label { textFormat: Text.PlainText; text: qsTr("Frames"); color: Theme.textDim; font.pixelSize: Theme.fontCaption;
                    Layout.preferredWidth: 52 }
            Label { textFormat: Text.PlainText; text: qsTr("Rate"); color: Theme.textDim; font.pixelSize: Theme.fontCaption;
                    Layout.preferredWidth: 52 }
            Label { textFormat: Text.PlainText; text: qsTr("Last payload"); color: Theme.textDim; font.pixelSize: Theme.fontCaption;
                    Layout.fillWidth: true; elide: Text.ElideRight }
        }
    }

    ListView {
        id: idList
        objectName: "idList"
        anchors { top: parent.top; left: parent.left
                  right: parent.right; bottom: parent.bottom }
        anchors.margins: 4
        anchors.topMargin: idTable.headScrolls ? 4 : idHeader.height + 4
        clip: true
        header: idTable.head !== null ? idHeadHolder : null
        Component {
            id: idHeadHolder
            Column {
                width: idList.width
                Loader {
                    width: parent.width
                    sourceComponent: idTable.head
                }
                Item {
                    id: idNames
                    width: parent.width
                    height: idTable.headScrolls ? idHeader.height : 0
                    Component.onCompleted: idTable.namesSlot = idNames
                }
            }
        }
        model: idTable.ids
        Accessible.name: qsTr("Frames by ID")
        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

        delegate: Rectangle {
            id: idRow
            readonly property bool narrow: ListView.view !== null
                                           && ListView.view.width < 480
            width: ListView.view !== null ? ListView.view.width : 0
            height: Math.max(Theme.rowHeight, idPayload.implicitHeight + 8)
            radius: 4
            color: "transparent"

            required property var model
            required property int index

            MouseArea {
                objectName: "idRowArea"
                anchors.fill: parent
                onClicked: idTable.idTapped(idRow.model.arbId, idRow.model.extended)
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 8
                Label {
                    textFormat: Text.PlainText
                    Accessible.ignored: true
                    text: "0x" + idRow.model.arbId.toString(16).toUpperCase()
                          + (idRow.model.extended ? " E" : "")
                    color: Theme.text
                    font.family: Theme.monoFamily; font.pixelSize: Theme.fontCaption
                    Layout.preferredWidth: 104
                    elide: Text.ElideRight
                }
                Label {
                    textFormat: Text.PlainText
                    Accessible.ignored: true
                    text: idRow.model.frames
                    color: Theme.textDim
                    font.family: Theme.monoFamily; font.pixelSize: Theme.fontCaption
                    Layout.preferredWidth: 52
                }
                Label {
                    textFormat: Text.PlainText
                    Accessible.ignored: true
                    text: idTable.rateText(idRow.model.rate)
                    color: Theme.textDim
                    font.family: Theme.monoFamily; font.pixelSize: Theme.fontCaption
                    Layout.preferredWidth: 52
                }
                Label {
                    Accessible.ignored: true
                    id: idPayload
                    objectName: "idPayload"
                    text: idTable.markedPayload(idRow.model.payloadHex,
                                             idRow.model.changedBytes)
                    textFormat: Text.StyledText
                    color: Theme.text
                    font.family: Theme.monoFamily; font.pixelSize: Theme.fontCaption
                    Layout.fillWidth: true
                    wrapMode: idRow.narrow ? Text.Wrap : Text.NoWrap   // between bytes
                    elide: idRow.narrow ? Text.ElideNone : Text.ElideRight
                }
            }
        }

        Label {
            textFormat: Text.PlainText
            anchors.centerIn: parent
            visible: idList.count === 0
            text: idTable.emptyText
            color: Theme.textDim
        }
    }
}
