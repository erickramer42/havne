
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: table
    objectName: "frameTable"
    required property var frames
    property bool live: true
    property string emptyText: ""
    // qmllint disable missing-property
    readonly property real touchMin: {
        for (let p = table.parent; p; p = p.parent) {
            if (p.touchMin !== undefined)
                return p.touchMin
        }
        return 0
    }
    // qmllint enable missing-property
    readonly property bool narrowTable: frameList.width < 480   // the rows' narrow too
    readonly property int flagsWidth: 96
    signal rowClicked(int index, int modifiers, real timestampUs)
    property Component head: null
    property bool headScrolls: false
    property Item namesSlot: null
    readonly property ListView list: frameList

    Layout.fillWidth: true
    Layout.fillHeight: true
    radius: Theme.radius
    color: Theme.surface
    clip: true

    Rectangle {
        id: columnHeader
        objectName: "frameColumnNames"
        parent: table.headScrolls && table.namesSlot ? table.namesSlot : table
        width: parent ? parent.width : 0
        height: Math.max(32, table.touchMin)
        z: 2
        color: Theme.elevated

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 8

            AbstractButton {
                id: orderToggle
                objectName: "orderToggle"
                Layout.preferredWidth: table.narrowTable ? 64 : 96
                Layout.fillHeight: true
                Accessible.name: table.frames.newestFirst
                                 ? qsTr("Time, newest first") : qsTr("Time, oldest first")
                contentItem: Label {
                    textFormat: Text.PlainText
                    text: (table.frames.newestFirst ? qsTr("Time ↓") : qsTr("Time ↑"))
                          + (table.narrowTable ? "" : qsTr(" (s)"))
                    color: Theme.text
                    font.pixelSize: Theme.fontCaption
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
                background: Rectangle {
                    color: "transparent"
                    border.width: orderToggle.visualFocus ? 2 : 0
                    border.color: Theme.text
                }
                onClicked: {
                    table.frames.newestFirst = !table.frames.newestFirst
                    Qt.callLater(table.live ? frameList.jumpToLatest : frameList.positionViewAtBeginning)
                }
            }
            Label { textFormat: Text.PlainText; text: qsTr("DLC"); color: Theme.textDim; font.pixelSize: Theme.fontCaption;
                    visible: !table.narrowTable
                    Layout.preferredWidth: 36 }
            Label { textFormat: Text.PlainText; text: qsTr("Ext"); color: Theme.textDim; font.pixelSize: Theme.fontCaption;
                    Layout.preferredWidth: table.narrowTable ? 20 : 36 }
            Label { textFormat: Text.PlainText; text: qsTr("ID"); color: Theme.textDim; font.pixelSize: Theme.fontCaption;
                    Layout.preferredWidth: table.narrowTable ? 80 : 96 }
            Label { textFormat: Text.PlainText; text: qsTr("Payload"); color: Theme.textDim; font.pixelSize: Theme.fontCaption;
                    Layout.fillWidth: true }
            Label { textFormat: Text.PlainText; text: qsTr("Flags"); color: Theme.textDim; font.pixelSize: Theme.fontCaption;
                    visible: !table.narrowTable
                    Layout.preferredWidth: table.flagsWidth }
        }
    }

    ListView {
        id: frameList
        objectName: "frameList"
        anchors { top: parent.top; left: parent.left
                  right: parent.right; bottom: parent.bottom }
        anchors.margins: 4
        anchors.topMargin: table.headScrolls ? 4 : columnHeader.height + 4
        clip: true
        header: table.head !== null ? headHolder : null
        Component {
            id: headHolder
            Column {
                width: frameList.width
                Loader {
                    width: parent.width
                    sourceComponent: table.head
                }
                Item {
                    id: names
                    width: parent.width
                    height: table.headScrolls ? columnHeader.height : 0
                    Component.onCompleted: table.namesSlot = names
                }
            }
        }
        model: table.visible ? table.frames : null
        Accessible.name: qsTr("Frames")

        property bool follow: true
        readonly property bool tailing: !table.frames.newestFirst

        function jumpToLatest() {
            if (tailing)
                positionViewAtEnd()
            else
                positionViewAtBeginning()
            follow = true
        }
        function followTail() { if (follow) jumpToLatest() }

        property real keptSeq: -1
        property bool keptFollow: true
        property bool rebinding: false
        onContentYChanged: if (table.visible && count > 0) keptSeq = table.frames.seqAt(indexAt(1, contentY + 1))
        onFollowChanged: if (table.visible && count > 0) keptFollow = follow
        function restoreTop() {
            if (!follow && count > 0 && keptSeq >= 0)
                positionViewAtIndex(table.frames.rowAtSeq(keptSeq), ListView.Beginning)
        }

        onCountChanged: {
            if (!table.visible) {
                rebinding = true   // unbound while hidden, not cleared
            } else if (count === 0) {
                follow = true
                keptFollow = true
                keptSeq = -1
            } else if (rebinding) {
                rebinding = false
                follow = keptFollow
                if (!follow)
                    Qt.callLater(frameList.restoreTop)
                else if (table.live && tailing)
                    Qt.callLater(frameList.followTail)
            } else if (table.live && tailing && follow) {
                Qt.callLater(frameList.followTail)
            }
        }
        onMovementStarted: follow = false
        onMovementEnded: follow = atYEnd

        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
            onPressedChanged: frameList.follow = !pressed && frameList.atYEnd
        }

        delegate: Rectangle {
            id: frameRow
            readonly property bool narrow: ListView.view !== null
                                           && ListView.view.width < 480
            width: ListView.view !== null ? ListView.view.width : 0
            height: narrow ? Math.max(26, payloadColumn.implicitHeight + 8) : 26
            radius: 4
            color: frameRow.model.selected ? Qt.alpha(Theme.text, 0.12) : "transparent"

            required property var model    // role access
            required property int  index

            MouseArea {
                objectName: "frameRowArea"
                anchors.fill: parent
                onClicked: mouse => table.rowClicked(frameRow.index, mouse.modifiers,
                                                     frameRow.model.timestampUs)
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 8

                Label {
                    textFormat: Text.PlainText
                    text: (frameRow.model.timestampUs / 1e6).toFixed(3)
                    Accessible.ignored: true
                    color: Theme.textDim
                    font.family: Theme.monoFamily; font.pixelSize: Theme.fontCaption
                    Layout.preferredWidth: frameRow.narrow ? 64 : 96
                    elide: Text.ElideRight
                }
                Label {
                    textFormat: Text.PlainText
                    text: frameRow.model.dlc
                    Accessible.ignored: true
                    visible: !frameRow.narrow
                    color: Theme.text
                    font.family: Theme.monoFamily; font.pixelSize: Theme.fontCaption
                    Layout.preferredWidth: 36
                }
                Label {
                    textFormat: Text.PlainText
                    text: frameRow.model.extended ? "E" : "-"
                    Accessible.ignored: true
                    color: frameRow.model.extended ? Theme.success : Theme.textDim
                    font.family: Theme.monoFamily; font.pixelSize: Theme.fontCaption
                    Layout.preferredWidth: frameRow.narrow ? 20 : 36
                }
                Label {
                    textFormat: Text.PlainText
                    text: "0x" + frameRow.model.arbId.toString(16).toUpperCase()
                    Accessible.ignored: true
                    color: Theme.textDim
                    font.family: Theme.monoFamily; font.pixelSize: Theme.fontCaption
                    Layout.preferredWidth: frameRow.narrow ? 80 : 96
                    elide: Text.ElideRight
                }
                Column {
                    id: payloadColumn
                    Layout.fillWidth: true
                    Label {
                        textFormat: Text.PlainText
                        id: payloadLabel
                        width: parent.width
                        text: frameRow.model.payloadHex   // spaced uppercase bytes, from the bridge
                        Accessible.ignored: true
                        color: Theme.text
                        font.family: Theme.monoFamily; font.pixelSize: Theme.fontCaption
                        wrapMode: frameRow.narrow ? Text.WrapAnywhere : Text.NoWrap
                        elide: frameRow.narrow ? Text.ElideNone : Text.ElideRight
                    }
                    Label {
                        textFormat: Text.PlainText
                        objectName: "rowFlagsNarrow"
                        width: parent.width
                        visible: frameRow.narrow && text !== ""
                        text: frameRow.model.flagsText
                        Accessible.ignored: true
                        color: Theme.textDim
                        font.pixelSize: Theme.fontCaption
                        elide: Text.ElideRight
                    }
                }
                Label {
                    textFormat: Text.PlainText
                    objectName: "rowFlags"
                    visible: !frameRow.narrow
                    text: frameRow.model.flagsText
                    Accessible.ignored: true
                    color: Theme.textDim
                    font.pixelSize: Theme.fontCaption
                    Layout.preferredWidth: table.flagsWidth
                    elide: Text.ElideRight
                }
            }
        }

        Label {
            textFormat: Text.PlainText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, parent.width - 16)
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            visible: frameList.count === 0
            text: table.emptyText
            color: Theme.textDim
        }
    }

    ThemedButton {
        objectName: "latestButton"
        anchors { right: parent.right; bottom: parent.bottom; margins: 12 }
        z: 3
        visible: table.live && frameList.count > 0
                 && (frameList.tailing ? !frameList.follow : !frameList.atYBeginning)
        text: frameList.tailing ? qsTr("Latest ↓") : qsTr("Latest ↑")
        onClicked: frameList.jumpToLatest()
    }
}
