import QtQuick

MouseArea {
    id: area
    required property var panes
    required property int row
    signal tapped()
    objectName: "paneDragArea"
    preventStealing: true
    cursorShape: dragging ? Qt.ClosedHandCursor : Qt.OpenHandCursor
    property point pressAt: Qt.point(0, 0)
    property bool dragging: false
    onPressed: mouse => {
        pressAt = mapToItem(null, mouse.x, mouse.y)
        dragging = false
    }
    onPositionChanged: mouse => {
        const at = mapToItem(null, mouse.x, mouse.y)
        if (!dragging && Math.hypot(at.x - pressAt.x, at.y - pressAt.y) < Application.styleHints.startDragDistance)
            return
        dragging = true
        area.panes.dragOver(area.row, at)
    }
    onReleased: {
        if (dragging)
            area.panes.dragEnd(area.row)
        else
            area.tapped()
        dragging = false
    }
    onCanceled: {
        if (dragging)
            area.panes.dragCancel()
        dragging = false
    }
}
