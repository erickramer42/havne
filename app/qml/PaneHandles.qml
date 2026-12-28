import QtQuick
import QtQuick.Controls

pragma ComponentBehavior: Bound

Item {
    id: root
    required property var panes
    required property Item chart
    anchors.fill: parent

    component GripArea: MouseArea {
        id: area
        required property var panes
        required property int row
        signal tapped()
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

    Repeater {
        model: Theme.mobile ? 0 : root.panes.host.paneBoxes.length
        delegate: Item {
            id: paneAxis
            required property int index
            readonly property var box: root.panes.host.paneBoxes[index]
            objectName: "paneAxis_" + index
            visible: box !== undefined && box.axis
            x: root.chart.x
            y: root.chart.y + (box ? box.top : 0)
            width: box ? box.left : 0
            height: box ? box.h : 0
            HoverHandler { cursorShape: Qt.SizeVerCursor }
            DragHandler {
                target: null
                xAxis.enabled: false
                property var startRange: null
                onActiveChanged: {
                    const p = active && root.chart.drawn ? root.chart.drawn.panes[paneAxis.index] : null
                    startRange = p ? { vMin: p.vMin, vMax: p.vMax, key: p.key, h: p.h } : null
                }
                onActiveTranslationChanged: {
                    if (active && startRange)
                        root.panes.setPaneRange(startRange.key, ChartLayout.pannedRange(
                            startRange, startRange.h, activeTranslation.y))
                }
            }
        }
    }
    Repeater {
        model: Math.max(0, root.panes.host.paneBoxes.length - 1)
        delegate: Item {
            id: seam
            required property int index
            readonly property var box: root.panes.host.paneBoxes[index]
            objectName: "paneSeam_" + index
            x: root.chart.x + (box ? box.left : 0)
            y: root.chart.y + (box ? box.top + box.h + ChartLayout.paneGap / 2 : 0) - height / 2
            width: box ? box.plotW : 0
            height: 24
            Rectangle {
                anchors.centerIn: parent
                width: 40
                height: 4
                radius: 2
                color: seamDrag.active || seamHover.hovered ? Theme.textDim : Theme.outline
            }
            HoverHandler { id: seamHover; cursorShape: Qt.SizeVerCursor }
            DragHandler {
                id: seamDrag
                objectName: "seamDrag"
                target: null
                margin: root.panes.host.phoneShape ? Math.max(0, (Theme.touchTarget - seam.height) / 2) : 0
                xAxis.enabled: false
                property var startHeights: []
                onActiveChanged: if (active) startHeights = root.panes.host.paneBoxes.map(b => b.h)
                onActiveTranslationChanged: {
                    if (active && startHeights.length > seam.index + 1)
                        root.panes.setPaneShares(startHeights.length, ChartLayout.seamShares(
                            startHeights, seam.index, activeTranslation.y, ChartLayout.paneMinH))
                }
            }
        }
    }
    Repeater {
        // trap: a model of the boxes themselves remakes each delegate at every live repaint, ending a drag
        model: root.panes.labelBoxes.length
        delegate: Item {
            id: grip
            required property int index
            readonly property var box: root.panes.labelBoxes[index]
            objectName: "paneLabelGrip_" + index
            x: root.chart.x + (box ? box.x : 0) - 8
            y: root.chart.y + (box ? box.y : 0) - height / 2
            width: box ? Math.max(0, root.chart.width - box.x + 8) : 0
            height: ChartLayout.lineH
            HoverHandler { cursorShape: labelDrag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor }
            DragHandler {
                id: labelDrag
                objectName: "labelDrag"
                target: null
                margin: root.panes.host.phoneShape ? Math.max(0, (Theme.touchTarget - grip.height) / 2) : 0
                property int heldRow: -1
                onActiveChanged: {
                    if (active) {
                        heldRow = grip.box ? grip.box.row : -1
                        if (heldRow >= 0)
                            root.panes.dragOver(heldRow, centroid.scenePosition)
                    } else if (heldRow >= 0) {
                        root.panes.dragEnd(heldRow)
                        heldRow = -1
                    }
                }
                onCentroidChanged: if (active && heldRow >= 0) root.panes.dragOver(heldRow, centroid.scenePosition)
            }
        }
    }
    Rectangle {
        objectName: "paneDropMark"
        readonly property var box: root.panes.dragRow >= 0 && root.panes.dropPane >= 0
                                   ? root.panes.host.paneBoxes[root.panes.dropPane] : undefined
        visible: box !== undefined
        x: root.chart.x + (box ? box.left : 0)
        y: root.chart.y + (box ? box.top : 0)
        width: box ? box.plotW : 0
        height: box ? box.h : 0
        color: Qt.alpha(Theme.primary, 0.12)
        border.color: Theme.primary
        border.width: 2
        radius: 2
    }
    Label {
        objectName: "paneDragGhost"
        textFormat: Text.PlainText
        readonly property var held: root.panes.dragRow < 0 ? undefined
            : root.panes.host.recording.signalList.find(s => s.index === root.panes.dragRow)
        visible: held !== undefined && root.panes.dropPane >= 0
        text: held !== undefined ? held.name : ""
        x: root.chart.x + root.panes.dragAt.x + 12
        y: root.chart.y + root.panes.dragAt.y - height - 4
        padding: 4
        color: Theme.text
        background: Rectangle { color: Theme.elevated; border.color: Theme.outline; radius: 2 }
    }
}
