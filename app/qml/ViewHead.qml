
import QtQuick
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: head
    required property RecordingsPage host
    required property string role
    readonly property alias zoomSlot: zoomSlotItem
    readonly property alias switchSlot: switchSlotItem
    readonly property alias toolsSlot: toolsSlotItem
    property ListView list: null
    property bool listAtStart: true
    property bool settling: false
    visible: head.host.pinnedViewer
    height: visible ? implicitHeight + 10 : 0
    spacing: 10
    function settle() {
        head.settling = true
        Qt.callLater(head.toStart)
    }
    function toStart() {
        head.settling = false
        if (head.visible && head.list !== null && head.list.visible && head.listAtStart)
            head.list.positionViewAtBeginning()
    }
    onHeightChanged: head.settle()
    Connections {
        target: head.list
        function onContentYChanged() {
            head.listAtStart = head.list.contentY
                               <= head.list.originY + 1 + (head.settling ? head.height : 0)
        }
        function onHeightChanged() { head.settle() }
        function onOriginYChanged() { head.settle() }
        function onVisibleChanged() { head.settle() }
    }
    ColumnLayout {
        id: zoomSlotItem
        Layout.fillWidth: true
        spacing: 0
    }
    RowLayout {
        id: switchSlotItem
        Layout.fillWidth: true
    }
    ColumnLayout {
        id: toolsSlotItem
        Layout.fillWidth: true
        spacing: 0
    }
    Component.onCompleted: head.host.refreshPart.noteHead(role, head)
}
