import QtQuick
import QtQuick.Controls

pragma ComponentBehavior: Bound

Item {
    id: root
    required property var panes
    required property Item chart
    anchors.fill: parent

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
            Component.onDestruction: if (seamDrag.active) root.panes.resizeEnd(false)
            HoverHandler { id: seamHover; cursorShape: Qt.SizeVerCursor }
            DragHandler {
                id: seamDrag
                objectName: "seamDrag"
                target: null
                margin: root.panes.host.phoneShape ? Math.max(0, (Theme.touchTarget - seam.height) / 2) : 0
                xAxis.enabled: false
                property var startHeights: []
                property var startKeys: []
                property bool aborted: false
                // trap: a canceled touch says so after it goes inactive, so the end waits a turn to hear it
                function finish() {
                    root.panes.resizeEnd(!aborted)
                }
                onActiveChanged: {
                    if (active) {
                        aborted = false
                        startHeights = root.panes.host.paneBoxes.map(b => b.h)
                        startKeys = root.panes.host.paneBoxes.map(b => b.key)
                    } else if (!aborted) {
                        Qt.callLater(finish)
                    }
                }
                onCanceled: {
                    aborted = true
                    finish()
                }
                onActiveTranslationChanged: {
                    if (active && !aborted && startHeights.length > seam.index + 1)
                        root.panes.resizeTo(startKeys, ChartLayout.seamShares(
                            startHeights, seam.index, activeTranslation.y, ChartLayout.paneMinH))
                }
            }
            Shortcut {
                sequence: "Escape"
                enabled: seamDrag.active
                onActivated: {
                    seamDrag.aborted = true
                    root.panes.resizeEnd(false)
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
                // trap: taking a point over from the pinch makes the stacked grips trade a phone's second finger with it
                grabPermissions: PointerHandler.CanTakeOverFromItems | PointerHandler.ApprovesTakeOverByAnything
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
