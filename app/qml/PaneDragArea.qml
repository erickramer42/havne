import QtQuick

MouseArea {
    id: area
    required property var panes
    required property int row
    signal tapped()
    objectName: "paneDragArea"
    // trap: a touch press keeps the list's flick until the drag is plain: a hold, or a first move mostly across
    preventStealing: dragging || held || byMouse
    cursorShape: dragging ? Qt.ClosedHandCursor : Qt.OpenHandCursor
    property point pressAt: Qt.point(0, 0)
    property bool dragging: false
    property bool byMouse: false
    property bool held: false
    property bool passed: false
    onPressed: mouse => {
        pressAt = mapToItem(null, mouse.x, mouse.y)
        byMouse = mouse.source === Qt.MouseEventNotSynthesized
        dragging = false
        held = false
        passed = false
    }
    onPressAndHold: if (!dragging && !passed) held = true
    onPositionChanged: mouse => {
        const at = mapToItem(null, mouse.x, mouse.y)
        if (!dragging) {
            const dx = Math.abs(at.x - pressAt.x)
            const dy = Math.abs(at.y - pressAt.y)
            if (passed || Math.hypot(dx, dy) < Application.styleHints.startDragDistance)
                return
            if (!byMouse && !held && dx <= dy) {
                passed = true
                return
            }
        }
        dragging = true
        area.panes.dragOver(area.row, at)
    }
    onReleased: {
        if (dragging)
            area.panes.dragEnd(area.row)
        else if (!passed)
            area.tapped()
        dragging = false
        held = false
    }
    onCanceled: {
        if (dragging)
            area.panes.dragCancel()
        dragging = false
        held = false
    }
}
